/* edit.c -- Editing operations: typing, newlines, indentation, line commands, word motions */

#include "kilo.h"

/*** editor operations ***/

int editorWrapLimit(void) {
    int limit = editor_textcols;
    if (limit < 1) limit = 1;
    if (E.wrap_column > 0 && E.wrap_column < limit) limit = E.wrap_column;
    return limit;
}

void editorInsertCharRaw(int c) {
    if (CB->cy == CB->numrows) {
        editorInsertRow(CB->numrows, "", 0);
    }
    editorRowInsertChar(&CB->row[CB->cy], CB->cx, c);
    CB->cx++;
}

/* Auto-pair support: which closing char an opener introduces (0 = none). */
static int editorPairCloser(int c) {
    switch (c) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        case '"': return '"';
        default: return 0;
    }
}
static int editorIsCloser(int c) {
    return c == ')' || c == ']' || c == '}' || c == '"';
}

/* Insert a printable character; in hard-wrap mode, first move the current
   word onto a new line if the cursor is about to pass the wrap column. With
   auto-pairs on, typing an opener also inserts its partner, and typing a
   closer over an identical existing closer just skips past it. */
void editorInsertChar(int c) {
    if (CB->selecting) {
        editorDeleteSelection();
        editorInsertCharRaw(c);
        return;
    }

    if (E.auto_pairs) {
        int close = editorPairCloser(c);
        if (close) {
            editorInsertCharRaw(c);
            editorInsertCharRaw(close);
            CB->cx--; /* leave the cursor between the pair */
            return;
        }
        if (editorIsCloser(c) && CB->cy < CB->numrows &&
            CB->cx < CB->row[CB->cy].size &&
            (unsigned char)CB->row[CB->cy].chars[CB->cx] == c) {
            CB->cx++; /* skip over the existing closer */
            return;
        }
    }

    if (E.wrap_mode == WRAP_HARD && CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        int col = editorRowCxToCol(row, CB->cx);
        if (col + 1 > editorWrapLimit()) {
            /* scan back to the last space: that is where we break */
            int i = CB->cx;
            while (i > 0 && row->chars[i - 1] != ' ' && row->chars[i - 1] != '\t') i--;
            if (i > 0) {
                int old_cx = CB->cx;
                editorSplitRowAt(CB->cy, i - 1); /* tail keeps the separator */
                erow *cont = &CB->row[CB->cy + 1];
                /* drop the separator from the start of the continuation */
                if (cont->size > 0 &&
                    (cont->chars[0] == ' ' || cont->chars[0] == '\t')) {
                    editorRowDelChar(cont, 0);
                }
                CB->cy++;
                CB->cx = old_cx - i; /* where the cursor landed after the move */
            }
        }
        /* if no space was found, let the long word overflow instead of
           splitting it */
    }

    editorInsertCharRaw(c);
}

/* Soft indent: the Tab key inserts spaces up to the next tab stop. */
void editorInsertTab(void) {
    if (CB->selecting) editorDeleteSelection();

    if (CB->cy == CB->numrows) {
        editorInsertRow(CB->numrows, "", 0);
    }
    erow *row = &CB->row[CB->cy];
    int col = editorRowCxToCol(row, CB->cx);
    int n = E.tab_stop - (col % E.tab_stop);
    char spaces[65];
    memset(spaces, ' ', n);
    char *head = malloc(row->size + n + 1);
    memcpy(head, row->chars, CB->cx);
    memcpy(head + CB->cx, spaces, n);
    memcpy(head + CB->cx + n, row->chars + CB->cx, row->size - CB->cx);
    editorRowSetText(row, head, row->size + n);
    free(head);
    CB->cx += n;
}

/* Split the current row at the cursor without any auto-indentation. Used by
   pasting, and by editorInsertNewline() when indentation is not wanted. */
static void editorInsertNewlineRaw(void) {
    if (CB->cy == CB->numrows) {
        editorInsertRow(CB->numrows, "", 0);
        CB->cx = 0;
    } else if (CB->cx == 0) {
        editorInsertRow(CB->cy, "", 0);
    } else {
        editorSplitRowAt(CB->cy, CB->cx);
    }
    CB->cy++;
    CB->cx = 0;
}

/* Enter: split the row, giving the new line the same indentation as the
   current one, plus one extra level if the current line opens a block. */
void editorInsertNewline(void) {
    if (!E.auto_indent || CB->cy >= CB->numrows) {
        editorInsertNewlineRaw();
        return;
    }

    if (CB->cx == 0) {
        /* Blank line above; the text below keeps its own indentation. */
        editorInsertNewlineRaw();
        return;
    }

    erow *row = &CB->row[CB->cy];
    char *oldtext = editorUndoSnapRow(row);

    int indent = 0;
    while (indent < row->size &&
           (row->chars[indent] == ' ' || row->chars[indent] == '\t')) indent++;

    /* one extra indent level if the text before the cursor opens a block */
    int extra = 0;
    for (int j = CB->cx - 1; j >= 0; j--) {
        if (!isspace((unsigned char)row->chars[j])) {
            if (row->chars[j] == '{' || row->chars[j] == '(' || row->chars[j] == '[')
                extra = 1;
            break;
        }
    }

    int extra_len = extra ? (E.soft_tabs ? E.tab_stop : 1) : 0;
    int indlen = indent + extra_len;

    char *prefix = malloc(indlen + 1);
    memcpy(prefix, row->chars, indent);
    memset(&prefix[indent], E.soft_tabs ? ' ' : '\t', extra_len);
    prefix[indlen] = '\0';

    int taillen = row->size - CB->cx;
    char *tail = malloc(indlen + taillen + 1);
    memcpy(tail, prefix, indlen);
    memcpy(&tail[indlen], &row->chars[CB->cx], taillen);
    tail[indlen + taillen] = '\0';

    editorInsertRow(CB->cy + 1, tail, indlen + taillen);
    free(tail);
    free(prefix);

    row = &CB->row[CB->cy]; /* refetch: the array may have moved */
    row->size = CB->cx;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);

    CB->cy++;
    CB->cx = indlen;
}

void editorDelChar(void) {
    if (CB->cy == CB->numrows) return;
    if (CB->cx == 0 && CB->cy == 0) return;

    erow *row = &CB->row[CB->cy];
    if (CB->cx > 0) {
        int deleted = 0;

        /* soft indent: Backspace removes a Tab key's worth of spaces */
        if (E.soft_tabs) {
            int col = editorRowCxToCol(row, CB->cx);
            int n = ((col - 1) % E.tab_stop) + 1;
            if (n > CB->cx) n = CB->cx;
            if (n > 1) {
                int all_spaces = 1;
                for (int j = CB->cx - n; j < CB->cx; j++) {
                    if (row->chars[j] != ' ') {
                        all_spaces = 0;
                        break;
                    }
                }
                if (all_spaces) {
                    char *oldtext = editorUndoSnapRow(row);
                    memmove(&row->chars[CB->cx - n], &row->chars[CB->cx],
                            row->size - CB->cx + 1);
                    row->size -= n;
                    editorUpdateRow(row);
                    editorUndoRecordRow(row, oldtext);
                    CB->cx -= n;
                    deleted = 1;
                }
            }
        }

        if (!deleted) {
            int p = editorPrevCharStart(row, CB->cx);
            editorRowDelChar(row, p);
            CB->cx = p;
        }
    } else {
        CB->cx = CB->row[CB->cy - 1].size;
        editorRowAppendString(&CB->row[CB->cy - 1], row->chars, row->size);
        editorDelRow(CB->cy);
        CB->cy--;
    }
}

/*** line editing helpers ***/

void editorGoToLine(void) {
    char *input = editorPrompt("Go to line: %s (ESC to cancel)", NULL);
    if (input == NULL) return;
    int n = atoi(input);
    free(input);
    if (n <= 0) {
        editorSetStatusMessage("Line number must be positive");
        return;
    }
    if (n > CB->numrows) n = CB->numrows;
    editorJumpRecord();
    CB->cy = n - 1;
    CB->cx = 0;
    E.scroll_center = 1; /* show it mid-screen if it is off screen */
    editorSetStatusMessage("Line %d", n);
}

void editorDuplicateLine(void) {
    if (CB->cy >= CB->numrows) return;
    erow *row = &CB->row[CB->cy];
    char *copy = malloc(row->size + 1);
    memcpy(copy, row->chars, row->size);
    copy[row->size] = '\0';
    editorBeginTransaction(0, 0);
    editorInsertRow(CB->cy + 1, copy, row->size);
    editorEndTransaction();
    free(copy);
    /* cursor stays on the original line, at the same column */
}

void editorDeleteWholeLine(void) {
    if (CB->numrows == 0) return;
    editorBeginTransaction(0, 0);
    if (CB->numrows == 1) {
        /* keep a single empty line rather than an empty buffer */
        erow *row = &CB->row[0];
        char *oldtext = editorUndoSnapRow(row);
        row->size = 0;
        row->chars[0] = '\0';
        editorUpdateRow(row);
        editorUndoRecordRow(row, oldtext);
    } else {
        editorDelRow(CB->cy);
        if (CB->cy >= CB->numrows) CB->cy = CB->numrows - 1;
    }
    editorEndTransaction();
    CB->cx = 0;
    editorClearSelection();
}

/* Indent (dedent == 0) or dedent one row by a single level. Returns the
   number of columns added (positive) or removed (negative). */
static int editorIndentLine(erow *row, int dedent) {
    if (row->size == 0) return 0; /* never add or remove on empty lines */

    char *oldtext = editorUndoSnapRow(row);
    int delta;

    if (!dedent) {
        int n = E.soft_tabs ? E.tab_stop : 1;
        char lead = E.soft_tabs ? ' ' : '\t';
        char *newtext = malloc(row->size + n + 1);
        for (int i = 0; i < n; i++) newtext[i] = lead;
        memcpy(newtext + n, row->chars, row->size);
        newtext[row->size + n] = '\0';
        free(row->chars);
        row->chars = newtext;
        row->size += n;
        delta = n;
    } else {
        int removed = 0;
        if (row->chars[0] == '\t') {
            removed = 1;
        } else {
            while (removed < row->size && removed < E.tab_stop &&
                   row->chars[removed] == ' ')
                removed++;
        }
        if (removed == 0) {
            free(oldtext);
            return 0;
        }
        memmove(&row->chars[0], &row->chars[removed], row->size - removed);
        row->size -= removed;
        row->chars[row->size] = '\0';
        delta = -removed;
    }

    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
    return delta;
}

/* Indent or dedent the current line, or every line of a multi-line selection.
   A multi-line selection is kept (and its endpoints adjusted) so Tab/Shift-Tab
   can be repeated. */
void editorIndentSelection(int dedent) {
    if (CB->cy >= CB->numrows) return;

    int sy1, sx1, sy2, sx2;
    int multi = CB->selecting &&
                editorSelectionRange(&sy1, &sx1, &sy2, &sx2) && (sy1 != sy2);

    editorBeginTransaction(0, 0);

    int anchor_row = CB->sy, cursor_row = CB->cy;
    int delta_s = 0, delta_c = 0;

    if (multi) {
        for (int r = sy1; r <= sy2; r++) {
            int d = editorIndentLine(&CB->row[r], dedent);
            if (r == anchor_row) delta_s = d;
            if (r == cursor_row) delta_c = d;
        }
        editorEndTransaction();

        int mx = CB->sx + delta_s;
        if (mx < 0) mx = 0;
        CB->sx = mx;
        if (CB->sy < CB->numrows && CB->sx > CB->row[CB->sy].size)
            CB->sx = CB->row[CB->sy].size;
    } else {
        delta_c = editorIndentLine(&CB->row[CB->cy], dedent);
        editorEndTransaction();
        editorClearSelection();
    }

    int cc = CB->cx + delta_c;
    if (cc < 0) cc = 0;
    CB->cx = cc;
    if (CB->cx > CB->row[CB->cy].size) CB->cx = CB->row[CB->cy].size;
}

/* Move the current line up (dir < 0) or down (dir > 0) by swapping it with
   its neighbour. The cursor follows the moved line. */
void editorMoveLine(int dir) {
    if (CB->cy < 0 || CB->cy >= CB->numrows) return;
    int a = CB->cy;
    int b = a + dir;
    if (b < 0 || b >= CB->numrows) return;

    editorClearSelection();
    editorBeginTransaction(0, 0);

    char *old_a = editorUndoSnapRow(&CB->row[a]);
    char *old_b = editorUndoSnapRow(&CB->row[b]);

    erow tmp = CB->row[a];
    CB->row[a] = CB->row[b];
    CB->row[b] = tmp;
    CB->row[a].idx = a;
    CB->row[b].idx = b;

    char *new_a = malloc(CB->row[a].size + 1);
    memcpy(new_a, CB->row[a].chars, CB->row[a].size + 1);
    char *new_b = malloc(CB->row[b].size + 1);
    memcpy(new_b, CB->row[b].chars, CB->row[b].size + 1);
    editorUndoPushRecord(UNDO_REPLACE_ROW, a, old_a, new_a);
    editorUndoPushRecord(UNDO_REPLACE_ROW, b, old_b, new_b);

    editorEndTransaction();

    CB->cy = b;
    if (CB->cx > CB->row[CB->cy].size) CB->cx = CB->row[CB->cy].size;

    editorRecomputeSyntaxAll();
}

/*** word motions (used by modal editing) ***/

static int is_word_char(int c) {
    return isalnum(c) || c == '_' || c >= 0x80; /* UTF-8 letters count */
}

static int editorCharAt(int cy, int cx) {
    if (cy < 0 || cy >= CB->numrows) return 0;
    erow *row = &CB->row[cy];
    if (cx < 0 || cx >= row->size) return 0;
    return (unsigned char)row->chars[cx];
}

static void editorCursorAdvance(void) {
    if (CB->cy >= CB->numrows) return;
    erow *row = &CB->row[CB->cy];
    if (CB->cx < row->size) {
        CB->cx += editorCharLen(row, CB->cx);
    } else if (CB->cy + 1 < CB->numrows) {
        CB->cy++;
        CB->cx = 0;
    }
}

static void editorCursorRetreat(void) {
    if (CB->cx > 0) {
        CB->cx = (CB->cy < CB->numrows)
                     ? editorPrevCharStart(&CB->row[CB->cy], CB->cx)
                     : CB->cx - 1;
    } else if (CB->cy > 0) {
        CB->cy--;
        CB->cx = CB->row[CB->cy].size;
    }
}

void editorWordForward(void) {
    if (CB->cy >= CB->numrows) return;

    /* skip the rest of the current word, if any */
    while (is_word_char(editorCharAt(CB->cy, CB->cx))) editorCursorAdvance();

    /* skip spaces/punctuation until the start of the next word */
    while (CB->cy < CB->numrows) {
        int ch = editorCharAt(CB->cy, CB->cx);
        if (ch && is_word_char(ch)) break;
        if (CB->cy == CB->numrows - 1 && CB->cx >= CB->row[CB->cy].size) {
            CB->cx = CB->row[CB->cy].size;
            break;
        }
        editorCursorAdvance();
    }
}

void editorWordBack(void) {
    if (CB->cy == 0 && CB->cx == 0) return;

    editorCursorRetreat();

    /* skip spaces/punctuation backwards */
    while (!(CB->cy == 0 && CB->cx == 0)) {
        int ch = editorCharAt(CB->cy, CB->cx);
        if (ch && is_word_char(ch)) break;
        editorCursorRetreat();
    }

    /* land on the first character of the word */
    if (is_word_char(editorCharAt(CB->cy, CB->cx))) {
        while (!(CB->cy == 0 && CB->cx == 0)) {
            int py = CB->cy, px = CB->cx;
            editorCursorRetreat();
            if (!is_word_char(editorCharAt(CB->cy, CB->cx))) {
                CB->cy = py;
                CB->cx = px;
                break;
            }
        }
    }
}

/*** deleting by word (Ctrl-Backspace, Ctrl-Delete) ***/

/* What kind of character is at chars[i]: 0 space, 1 word, 2 punctuation. */
static int editorCharClass(erow *row, int i) {
    int c = (unsigned char)row->chars[i];
    if (c == ' ' || c == '\t') return 0;
    return is_word_char(c) ? 1 : 2;
}

/* Delete the word before the cursor: any spaces just before it, then a run
   of word characters (or of punctuation). At the start of a line this
   joins the line with the one above, like Backspace. */
void editorDeleteWordBack(void) {
    if (CB->selecting) {
        editorDeleteSelection();
        return;
    }
    if (CB->cy >= CB->numrows || CB->cx == 0) {
        editorDelChar();
        return;
    }
    erow *row = &CB->row[CB->cy];
    int start = CB->cx;
    while (start > 0 && editorCharClass(row, start - 1) == 0) start--;
    if (start > 0) {
        int cls = editorCharClass(row, editorPrevCharStart(row, start));
        while (start > 0) {
            int p = editorPrevCharStart(row, start);
            if (editorCharClass(row, p) != cls) break;
            start = p;
        }
    }
    int n = CB->cx - start;
    char *t = malloc(row->size - n + 1);
    memcpy(t, row->chars, start);
    memcpy(t + start, row->chars + CB->cx, row->size - CB->cx);
    editorRowSetText(row, t, row->size - n);
    free(t);
    CB->cx = start;
}

/* Delete the word after the cursor and the spaces following it (or just
   the spaces, if the cursor is on some). At the end of a line this joins
   the next line onto it, like Delete. */
void editorDeleteWordForward(void) {
    if (CB->selecting) {
        editorDeleteSelection();
        return;
    }
    if (CB->cy >= CB->numrows) return;
    erow *row = &CB->row[CB->cy];
    if (CB->cx >= row->size) {
        if (CB->cy + 1 < CB->numrows) {
            editorMoveCursor(ARROW_RIGHT);
            editorDelChar();
        }
        return;
    }
    int end = CB->cx;
    int cls = editorCharClass(row, end);
    if (cls != 0) {
        while (end < row->size && editorCharClass(row, end) == cls)
            end += editorCharLen(row, end);
    }
    while (end < row->size && editorCharClass(row, end) == 0) end++;
    int n = end - CB->cx;
    char *t = malloc(row->size - n + 1);
    memcpy(t, row->chars, CB->cx);
    memcpy(t + CB->cx, row->chars + end, row->size - end);
    editorRowSetText(row, t, row->size - n);
    free(t);
}

/*** whitespace ***/

/* Remove spaces and tabs from the ends of all lines, as one undo step.
   Returns the number of lines changed. */
int editorTrimTrailingWhitespace(void) {
    int changed = 0;
    editorBeginTransaction(0, 0);
    for (int y = 0; y < CB->numrows; y++) {
        erow *row = &CB->row[y];
        int len = row->size;
        while (len > 0 && (row->chars[len - 1] == ' ' || row->chars[len - 1] == '\t'))
            len--;
        if (len == row->size) continue;
        editorRowSetText(row, row->chars, len);
        changed++;
    }
    if (CB->cy < CB->numrows && CB->cx > CB->row[CB->cy].size)
        CB->cx = CB->row[CB->cy].size;
    editorEndTransaction();
    return changed;
}

/*** toggle comments (Ctrl-/) ***/

static int editorIndentLen(erow *row) {
    int i = 0;
    while (i < row->size && (row->chars[i] == ' ' || row->chars[i] == '\t')) i++;
    return i;
}

/* Length of the row without trailing blanks. */
static int editorTrimmedLen(erow *row) {
    int len = row->size;
    while (len > 0 && (row->chars[len - 1] == ' ' || row->chars[len - 1] == '\t')) len--;
    return len;
}

/* Fixed-format COBOL: columns 1-6 are a sequence number and column 7 an
   indicator, so code (and a "*>" comment marker) starts after them. Set by
   editorToggleComment for the lines it is working on. */
static int toggle_fixed = 0;

/* Where a row's code starts (its indentation). */
static int codeStart(erow *row) {
    if (!toggle_fixed) return editorIndentLen(row);
    int i = row->size < 7 ? row->size : 7;
    while (i < row->size && (row->chars[i] == ' ' || row->chars[i] == '\t')) i++;
    return i;
}

/* A row with no code on it (blank, or only a sequence number). */
static int codeBlank(erow *row) {
    return codeStart(row) >= editorTrimmedLen(row);
}

/* Is this (non-blank) row commented with open [... close]? */
static int editorRowIsCommented(erow *row, const char *open, const char *close) {
    int ind = codeStart(row);
    int ol = strlen(open);
    if (row->size - ind < ol || strncmp(&row->chars[ind], open, ol) != 0) return 0;
    if (!close) return 1;
    int cl = strlen(close);
    int end = editorTrimmedLen(row);
    return end - ind >= ol + cl && strncmp(&row->chars[end - cl], close, cl) == 0;
}

/* Shift a cursor or selection-anchor column on a row where `n` bytes were
   inserted at `at` (n > 0) or removed from [at, at - n) (n < 0). */
static int editorShiftCol(int x, int at, int n) {
    if (n > 0) return x >= at ? x + n : x;
    int end = at - n;
    if (x <= at) return x;
    if (x >= end) return x + n;
    return at;
}

/* Comment out the current line, or every line of the selection, using the
   file type's line comment ("// ", "# ", ...), or wrapping each line in its
   block comment ("<!-- ... -->") where there is no line comment. If all
   the lines are commented already, uncomment them instead. Comment markers
   line up at the smallest indentation of the lines. One undo step. */
void editorToggleComment(void) {
    struct editorSyntax *syn = CB->syntax;
    const char *open = NULL, *close = NULL;
    if (syn && syn->singleline_comment_start && syn->singleline_comment_start[0]) {
        open = syn->singleline_comment_start;
    } else if (syn && syn->multiline_comment_start && syn->multiline_comment_start[0] &&
               syn->multiline_comment_end && syn->multiline_comment_end[0]) {
        open = syn->multiline_comment_start;
        close = syn->multiline_comment_end;
    }
    if (!open) {
        if (syn)
            editorSetStatusMessage("%s files have no comments", syn->filetype);
        else
            editorSetStatusMessage("Unknown file type: no comment marker to use");
        return;
    }

    int y1 = CB->cy, y2 = CB->cy;
    int sy1, sx1, sy2, sx2;
    if (editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        y1 = sy1;
        y2 = sy2;
        /* a selection ending at the start of a line doesn't include it */
        if (y2 > y1 && sx2 == 0 && CB->cy < CB->numrows) y2--;
    } else if (CB->cy >= CB->numrows) {
        return; /* past the last line, nothing selected */
    }

    /* fixed-format COBOL lines: every line starts with 6 digits/blanks */
    toggle_fixed = 0;
    if (syn->flags & HL_FIXED_FORM_COMMENTS) {
        toggle_fixed = 1;
        for (int y = y1; y <= y2; y++) {
            erow *row = &CB->row[y];
            for (int k = 0; k < 6 && k < row->size; k++)
                if (!isdigit((unsigned char)row->chars[k]) && row->chars[k] != ' ')
                    toggle_fixed = 0;
        }
    }

    int all = 1, any = 0, minind = INT_MAX;
    for (int y = y1; y <= y2; y++) {
        erow *row = &CB->row[y];
        if (codeBlank(row)) continue;
        any = 1;
        int ind = codeStart(row);
        if (ind < minind) minind = ind;
        if (!editorRowIsCommented(row, open, close)) all = 0;
    }
    if (!any) return;

    int ol = strlen(open), cl = close ? strlen(close) : 0;
    editorBeginTransaction(0, 0);
    for (int y = y1; y <= y2; y++) {
        erow *row = &CB->row[y];
        if (codeBlank(row)) continue;
        char *t = malloc(row->size + ol + cl + 3);
        int n = 0, at, delta;
        if (all) {
            /* remove "open " and " close" */
            int ind = codeStart(row);
            int end = editorTrimmedLen(row);
            int start = ind + ol;
            if (start < end && row->chars[start] == ' ') start++;
            int stop = end - cl;
            if (close && stop > start && row->chars[stop - 1] == ' ') stop--;
            if (stop < start) stop = start;
            memcpy(t, row->chars, ind);
            n = ind;
            memcpy(t + n, &row->chars[start], stop - start);
            n += stop - start;
            memcpy(t + n, &row->chars[end], row->size - end);
            n += row->size - end;
            at = ind;
            delta = -(start - ind);
        } else {
            /* insert "open " at the common indentation (and " close") */
            at = minind;
            memcpy(t, row->chars, at);
            n = at;
            memcpy(t + n, open, ol);
            n += ol;
            t[n++] = ' ';
            if (close) {
                int end = editorTrimmedLen(row);
                memcpy(t + n, &row->chars[at], end - at);
                n += end - at;
                t[n++] = ' ';
                memcpy(t + n, close, cl);
                n += cl;
                memcpy(t + n, &row->chars[end], row->size - end);
                n += row->size - end;
            } else {
                memcpy(t + n, &row->chars[at], row->size - at);
                n += row->size - at;
            }
            delta = ol + 1;
        }
        editorRowSetText(row, t, n);
        free(t);
        if (y == CB->cy) {
            CB->cx = editorShiftCol(CB->cx, at, delta);
            if (CB->cx > row->size) CB->cx = row->size;
        }
        if (CB->selecting && y == CB->sy) {
            CB->sx = editorShiftCol(CB->sx, at, delta);
            if (CB->sx > row->size) CB->sx = row->size;
        }
    }
    editorEndTransaction();
    editorSetStatusMessage(all ? "Uncommented" : "Commented");
}
