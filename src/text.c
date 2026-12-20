/* text.c -- Word completion, rewrapping paragraphs, case changes, transpose */

#include "kilo.h"

#include <wctype.h>

static int isWordByte(int c) {
    c = (unsigned char)c;
    return isalnum(c) || c == '_' || c >= 0x80;   /* UTF-8 letters count */
}

static struct undoTransaction *topUndo(void) {
    return CB->undo.count ? CB->undo.items[CB->undo.count - 1] : NULL;
}

/*** word completion (Ctrl-P) ***/

/* Ctrl-P completes the word before the cursor from words in the open
   files: the nearest earlier ones first, then later ones, then other
   buffers. Pressing it again swaps in the next candidate; after the last
   one it comes back to what was typed. Like Vim's Ctrl-P / Emacs's M-/. */

#define MAX_CANDIDATES 200

static struct {
    int valid;
    struct editorBuffer *buf;
    struct undoTransaction *txn;  /* the undo step of the current completion */
    int y, x0;                    /* where the word starts */
    char *prefix;
    char **cand;
    int ncand, idx;               /* idx: candidate shown, ncand = the prefix */
} comp;

static void compFree(void) {
    for (int i = 0; i < comp.ncand; i++) free(comp.cand[i]);
    free(comp.cand);
    free(comp.prefix);
    memset(&comp, 0, sizeof(comp));
}

/* Add a word if it extends the prefix and isn't in the list yet. */
static void compAdd(const char *w, int len) {
    int pl = strlen(comp.prefix);
    if (len <= pl || memcmp(w, comp.prefix, pl) != 0) return;
    if (comp.ncand >= MAX_CANDIDATES) return;
    for (int i = 0; i < comp.ncand; i++)
        if ((int)strlen(comp.cand[i]) == len && !memcmp(comp.cand[i], w, len)) return;
    comp.cand = realloc(comp.cand, sizeof(char *) * (comp.ncand + 1));
    comp.cand[comp.ncand] = malloc(len + 1);
    memcpy(comp.cand[comp.ncand], w, len);
    comp.cand[comp.ncand][len] = '\0';
    comp.ncand++;
}

/* Words of a row between byte offsets from and to, in order; if backwards
   is set, added right to left (nearest the cursor first). */
static void compRow(erow *row, int from, int to, int backwards) {
    int starts[512], lens[512], n = 0;
    int x = from;
    while (x < to && n < 512) {
        while (x < to && !isWordByte(row->chars[x])) x++;
        int s = x;
        while (x < to && isWordByte(row->chars[x])) x++;
        if (x > s) { starts[n] = s; lens[n] = x - s; n++; }
    }
    if (backwards)
        for (int i = n - 1; i >= 0; i--) compAdd(&row->chars[starts[i]], lens[i]);
    else
        for (int i = 0; i < n; i++) compAdd(&row->chars[starts[i]], lens[i]);
}

/* Replace the word being completed with `text`, as one undo step. */
static void compPut(const char *text) {
    erow *row = &CB->row[comp.y];
    int end = CB->cx;
    int tl = strlen(text);
    char *s = malloc(row->size - (end - comp.x0) + tl + 1);
    memcpy(s, row->chars, comp.x0);
    memcpy(s + comp.x0, text, tl);
    memcpy(s + comp.x0 + tl, row->chars + end, row->size - end);
    editorBeginTransaction(0, 0);
    editorRowSetText(row, s, row->size - (end - comp.x0) + tl);
    CB->cx = comp.x0 + tl;
    editorEndTransaction();
    free(s);
    comp.txn = topUndo();
}

void editorComplete(void) {
    if (CB->cy >= CB->numrows) return;

    /* pressed again straight after a completion: the next candidate */
    if (comp.valid && comp.buf == CB && comp.y == CB->cy && topUndo() == comp.txn &&
        E.prev_key == CTRL_KEY('p')) {
        editorUndo();                         /* take the last one back out */
        comp.idx = (comp.idx + 1) % (comp.ncand + 1);
        if (comp.idx == comp.ncand) {
            comp.txn = NULL;                  /* back to what was typed */
            editorSetStatusMessage("Back to \"%s\" (Ctrl-P cycles again)", comp.prefix);
            return;
        }
        compPut(comp.cand[comp.idx]);
        editorSetStatusMessage("Completion %d of %d (Ctrl-P for the next)",
                               comp.idx + 1, comp.ncand);
        return;
    }
    if (comp.valid && comp.idx == comp.ncand && comp.buf == CB && comp.y == CB->cy &&
        E.prev_key == CTRL_KEY('p') && CB->cx == comp.x0 + (int)strlen(comp.prefix)) {
        comp.idx = 0;                         /* went round: start again */
        compPut(comp.cand[0]);
        editorSetStatusMessage("Completion 1 of %d (Ctrl-P for the next)", comp.ncand);
        return;
    }

    compFree();
    erow *row = &CB->row[CB->cy];
    int x0 = CB->cx;
    while (x0 > 0 && isWordByte(row->chars[x0 - 1])) x0--;
    if (x0 == CB->cx) {
        editorSetStatusMessage("Ctrl-P completes the word before the cursor");
        return;
    }
    comp.prefix = malloc(CB->cx - x0 + 1);
    memcpy(comp.prefix, &row->chars[x0], CB->cx - x0);
    comp.prefix[CB->cx - x0] = '\0';
    comp.buf = CB;
    comp.y = CB->cy;
    comp.x0 = x0;

    /* nearest first: back to the top, then on to the end, then the other
       buffers */
    compRow(row, 0, x0, 1);
    for (int y = CB->cy - 1; y >= 0; y--) compRow(&CB->row[y], 0, CB->row[y].size, 1);
    compRow(row, CB->cx, row->size, 0);
    for (int y = CB->cy + 1; y < CB->numrows; y++)
        compRow(&CB->row[y], 0, CB->row[y].size, 0);
    for (int b = 0; b < E.numbuffers; b++) {
        if (&E.buf[b] == CB) continue;
        for (int y = 0; y < E.buf[b].numrows; y++)
            compRow(&E.buf[b].row[y], 0, E.buf[b].row[y].size, 0);
    }

    if (comp.ncand == 0) {
        editorSetStatusMessage("No words starting with \"%s\"", comp.prefix);
        compFree();
        return;
    }
    comp.valid = 1;
    comp.idx = 0;
    compPut(comp.cand[0]);
    if (comp.ncand == 1)
        editorSetStatusMessage("The only completion");
    else
        editorSetStatusMessage("Completion 1 of %d (Ctrl-P for the next)", comp.ncand);
}

/*** changing case (Alt-U, Alt-L, Alt-C) ***/

enum { CASE_UPPER, CASE_LOWER, CASE_CAPITAL };

/* Change the case of bytes [x1, x2) of a row; *capital_next carries
   "the next letter starts a word" across calls. Returns the new end. */
static int caseRange(erow *row, int x1, int x2, int mode, int *capital_next) {
    int cap = row->size * 2 + 8;     /* case changes can grow a little */
    char *s = malloc(cap + (row->size - x2));
    memcpy(s, row->chars, x1);
    int n = x1;
    for (int x = x1; x < x2;) {
        int cp;
        int l = utf8_decode(&row->chars[x], row->size - x, &cp);
        if (cp < 0) {
            s[n++] = row->chars[x];
            x += l;
            continue;
        }
        int letter = iswalpha((wint_t)cp) || iswdigit((wint_t)cp) || cp == '_';
        int out = cp;
        if (mode == CASE_UPPER) out = towupper((wint_t)cp);
        else if (mode == CASE_LOWER) out = towlower((wint_t)cp);
        else if (letter) out = *capital_next ? towupper((wint_t)cp) : towlower((wint_t)cp);
        *capital_next = !letter;
        if (n + 4 > cap) {
            cap *= 2;
            s = realloc(s, cap + (row->size - x2));
        }
        n += utf8_encode(out, &s[n]);
        x += l;
    }
    int end = n;
    memcpy(&s[n], &row->chars[x2], row->size - x2);
    n += row->size - x2;
    editorRowSetText(row, s, n);
    free(s);
    return end;
}

/* Upper-case, lower-case or capitalise the selection, or else from the
   cursor to the end of the word (moving past it, like Emacs). */
void editorChangeCase(int key) {
    int mode = key == 'u' ? CASE_UPPER : key == 'l' ? CASE_LOWER : CASE_CAPITAL;
    int capital_next = 1;
    int sy1, sx1, sy2, sx2;
    editorBeginTransaction(0, 0);
    if (editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        int explicit = CB->sel_explicit;
        int end = sx2;
        for (int y = sy1; y <= sy2; y++) {
            erow *row = &CB->row[y];
            int a = (y == sy1) ? sx1 : 0;
            int b = (y == sy2) ? sx2 : row->size;
            if (b > row->size) b = row->size;
            int e = caseRange(row, a, b, mode, &capital_next);
            if (y == sy2) end = e;
            capital_next = 1;
        }
        /* keep the same text selected */
        CB->sy = sy1; CB->sx = sx1; CB->cy = sy2; CB->cx = end;
        CB->selecting = 1;
        CB->sel_explicit = explicit;
    } else if (CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        int a = CB->cx;
        while (a < row->size && !isWordByte(row->chars[a])) a++;   /* to the word */
        int b = a;
        while (b < row->size && isWordByte(row->chars[b])) b++;
        if (b > a) CB->cx = caseRange(row, a, b, mode, &capital_next);
        else CB->cx = row->size;
    }
    editorEndTransaction();
}

/*** transpose (Ctrl-T) ***/

/* Swap the character before the cursor with the one at it and move on
   (at the end of a line, swap the last two), like Emacs's C-t. */
void editorTranspose(void) {
    if (CB->cy >= CB->numrows) return;
    erow *row = &CB->row[CB->cy];
    int x = CB->cx;
    if (x >= row->size && row->size > 0) x = editorPrevCharStart(row, row->size);
    if (x <= 0 || x >= row->size) {
        editorSetStatusMessage("Ctrl-T swaps the two characters around the cursor");
        return;
    }
    int a = editorPrevCharStart(row, x);
    int la = x - a, lb = editorCharLen(row, x);
    char tmp[8];
    char *s = malloc(row->size + 1);
    memcpy(s, row->chars, row->size);
    memcpy(tmp, &row->chars[a], la);
    memcpy(&s[a], &row->chars[x], lb);
    memcpy(&s[a + lb], tmp, la);
    editorBeginTransaction(0, 0);
    editorRowSetText(row, s, row->size);
    CB->cx = a + la + lb;
    editorEndTransaction();
    free(s);
}

/*** rewrap a paragraph (Alt-Q) ***/

/* A line's "prefix": its indentation, a comment marker if any ("//", "#",
   " *" inside a block comment, "> " in a quote), and the spaces after it.
   Returns the prefix length; *marker gets the marker's length (0 if none)
   and *bullet the length of a list bullet after it ("- ", "1. "). */
static int linePrefix(erow *row, const char *markers[], int nmarkers,
                      int *marker, int *bullet) {
    int i = 0;
    while (i < row->size && (row->chars[i] == ' ' || row->chars[i] == '\t')) i++;
    *marker = 0;
    for (int m = 0; m < nmarkers; m++) {
        int ml = strlen(markers[m]);
        if (ml && i + ml <= row->size && !strncmp(&row->chars[i], markers[m], ml)) {
            *marker = ml;
            i += ml;
            break;
        }
    }
    while (i < row->size && row->chars[i] == ' ') i++;
    /* a list bullet: "- ", "* ", "+ " or "12. " */
    *bullet = 0;
    int j = i;
    if (j + 1 < row->size && strchr("-*+", row->chars[j]) && row->chars[j + 1] == ' ') {
        *bullet = 2;
    } else {
        while (j < row->size && isdigit((unsigned char)row->chars[j])) j++;
        if (j > i && j + 1 < row->size && row->chars[j] == '.' && row->chars[j + 1] == ' ')
            *bullet = j - i + 2;
    }
    return i;
}

/* The part of a prefix that must match for lines to be one paragraph:
   indentation + marker, ignoring spaces after the marker. */
static int sameKind(erow *a, erow *b, const char *markers[], int nm) {
    int ma, mb, ba, bb;
    linePrefix(a, markers, nm, &ma, &ba);
    linePrefix(b, markers, nm, &mb, &bb);
    int ia = 0, ib = 0;
    while (ia < a->size && (a->chars[ia] == ' ' || a->chars[ia] == '\t')) ia++;
    while (ib < b->size && (b->chars[ib] == ' ' || b->chars[ib] == '\t')) ib++;
    if (ma != mb || (ma && strncmp(&a->chars[ia], &b->chars[ib], ma))) return 0;
    if (!ma && ia != ib && bb == 0 && ba == 0) {
        /* plain text: a change of indentation starts a new paragraph,
           except under a list item's first line */
        return 0;
    }
    return 1;
}

static int textAfterPrefix(erow *row, const char *markers[], int nm) {
    int m, b;
    int p = linePrefix(row, markers, nm, &m, &b);
    while (p < row->size && (row->chars[p] == ' ' || row->chars[p] == '\t')) p++;
    return p < row->size;   /* has words */
}

/* Alt-Q: refill the paragraph around the cursor (or the selected lines) to
   the wrap column (wrap-column in .kilorc, else the screen width). Works
   on plain text and Markdown, and on comments in code: the comment marker
   and indentation are kept on every line. */
void editorRewrap(void) {
    if (CB->cy >= CB->numrows) return;
    struct editorSyntax *syn = CB->syntax;
    int prose = !syn || !strcmp(syn->filetype, "markdown");

    const char *markers[6];
    int nm = 0;
    if (syn && syn->singleline_comment_start && *syn->singleline_comment_start)
        markers[nm++] = syn->singleline_comment_start;
    if (syn && syn->singleline_comment_start2 && *syn->singleline_comment_start2)
        markers[nm++] = syn->singleline_comment_start2;
    if (syn && syn->multiline_comment_start && !strcmp(syn->multiline_comment_start, "/*"))
        markers[nm++] = "*";       /* the " * " lines of a block comment */
    if (prose) markers[nm++] = ">";

    int y1 = CB->cy, y2 = CB->cy;
    int sy1, sx1, sy2, sx2;
    if (editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        y1 = sy1;
        y2 = (sy2 > sy1 && sx2 == 0) ? sy2 - 1 : sy2;
    } else {
        if (!textAfterPrefix(&CB->row[y1], markers, nm)) {
            editorSetStatusMessage("Alt-Q rewraps the paragraph the cursor is in");
            return;
        }
        int m, b;
        while (y1 > 0 && textAfterPrefix(&CB->row[y1 - 1], markers, nm) &&
               sameKind(&CB->row[y1 - 1], &CB->row[y1], markers, nm)) {
            linePrefix(&CB->row[y1], markers, nm, &m, &b);
            if (b) break;                      /* a list item starts here */
            y1--;
        }
        while (y2 + 1 < CB->numrows && textAfterPrefix(&CB->row[y2 + 1], markers, nm) &&
               sameKind(&CB->row[y2], &CB->row[y2 + 1], markers, nm)) {
            linePrefix(&CB->row[y2 + 1], markers, nm, &m, &b);
            if (b) break;                      /* the next list item */
            y2++;
        }
    }

    /* in code, only comments: rewrapping code would wreck it */
    int m1, b1;
    int p1 = linePrefix(&CB->row[y1], markers, nm, &m1, &b1);
    if (!prose && m1 == 0) {
        editorSetStatusMessage("Alt-Q rewraps comments and plain text -- this looks like code");
        return;
    }

    /* the first line's prefix (with its bullet), and the continuation
       lines' prefix (spaces in place of the bullet) */
    int first_len = p1 + b1;
    char *first = malloc(first_len + 1);
    memcpy(first, CB->row[y1].chars, first_len);
    first[first_len] = '\0';
    char *cont = malloc(first_len + 1);
    memcpy(cont, CB->row[y1].chars, p1);
    memset(cont + p1, ' ', b1);
    cont[first_len] = '\0';
    int cont_len = first_len;

    /* the words, and how many non-blank characters come before the cursor
       (to put it back in the same place afterwards) */
    int cap = 64, nw = 0, before = 0;
    char **words = malloc(sizeof(char *) * cap);
    for (int y = y1; y <= y2; y++) {
        erow *row = &CB->row[y];
        int m, b;
        int x = linePrefix(row, markers, nm, &m, &b);
        if (y == y1) x += b1;
        while (x < row->size) {
            while (x < row->size && (row->chars[x] == ' ' || row->chars[x] == '\t')) x++;
            int s = x;
            while (x < row->size && row->chars[x] != ' ' && row->chars[x] != '\t') x++;
            if (x == s) break;
            if (nw == cap) words = realloc(words, sizeof(char *) * (cap *= 2));
            words[nw] = malloc(x - s + 1);
            memcpy(words[nw], &row->chars[s], x - s);
            words[nw][x - s] = '\0';
            nw++;
            if (y < CB->cy || (y == CB->cy && x <= CB->cx)) before += x - s;
            else if (y == CB->cy && s < CB->cx) before += CB->cx - s;
        }
    }

    /* fill the lines */
    int width = editorWrapLimit();
    int nlines = 0, lcap = 16;
    char **lines = malloc(sizeof(char *) * lcap);
    int *lens = malloc(sizeof(int) * lcap);
    struct abuf line = ABUF_INIT;
    abAppend(&line, first, first_len);
    int linew = editorStrWidth(first, first_len), has_word = 0;
    for (int i = 0; i <= nw; i++) {
        int wl = i < nw ? (int)strlen(words[i]) : 0;
        int ww = i < nw ? editorStrWidth(words[i], wl) : 0;
        if (i == nw || (has_word && linew + 1 + ww > width)) {
            if (nlines == lcap) {
                lcap *= 2;
                lines = realloc(lines, sizeof(char *) * lcap);
                lens = realloc(lens, sizeof(int) * lcap);
            }
            lines[nlines] = line.b;
            lens[nlines] = line.len;
            nlines++;
            if (i == nw) break;
            line.b = NULL;
            line.len = 0;
            abAppend(&line, cont, cont_len);
            linew = editorStrWidth(cont, cont_len);
            has_word = 0;
        }
        if (has_word) {
            abAppend(&line, " ", 1);
            linew++;
        }
        abAppend(&line, words[i], wl);
        linew += ww;
        has_word = 1;
    }

    /* replace the paragraph, as one undo step */
    editorClearSelection();
    editorBeginTransaction(0, 0);
    for (int y = y2; y >= y1; y--) editorDelRow(y);
    for (int i = 0; i < nlines; i++) editorInsertRow(y1 + i, lines[i], lens[i]);

    /* the cursor: after the same number of non-blank characters */
    CB->cy = y1 + nlines - 1;
    CB->cx = CB->row[CB->cy].size;
    int count = 0, done = 0;
    for (int i = 0; i < nlines && !done; i++) {
        erow *row = &CB->row[y1 + i];
        int x = (i == 0) ? first_len : cont_len;
        if (count >= before) {
            CB->cy = y1 + i;
            CB->cx = x;
            break;
        }
        for (; x < row->size; x++) {
            if (row->chars[x] != ' ') count++;
            if (count >= before) {
                CB->cy = y1 + i;
                CB->cx = x + 1;
                done = 1;
                break;
            }
        }
    }
    editorEndTransaction();
    editorSetStatusMessage("Rewrapped %d line%s into %d (width %d)", y2 - y1 + 1,
                           y2 == y1 ? "" : "s", nlines, width);

    for (int i = 0; i < nw; i++) free(words[i]);
    free(words);
    for (int i = 0; i < nlines; i++) free(lines[i]);
    free(lines);
    free(lens);
    free(first);
    free(cont);
}
