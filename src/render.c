/* render.c -- Screen layout and drawing */

#include "kilo.h"

/* Display layout, recomputed on every screen refresh. */
int editor_gw;        /* width of the line-number gutter (0 if off) */
int editor_textcols;  /* text columns available (screencols - gutter) */
int editor_wrap_cols; /* wrap width baked into erow.wrap data (0 = off) */
/* Matching-bracket highlight, recomputed every refresh. */
static int match_valid;
static int match_row1, match_cx1;
static int match_row2, match_cx2;

/*** append buffer ***/

void abAppend(struct abuf *ab, const char *s, int len) {
    char *newbuf = realloc(ab->b, ab->len + len);

    if (newbuf == NULL) return;
    memcpy(&newbuf[ab->len], s, len);
    ab->b = newbuf;
    ab->len += len;
}

void abFree(struct abuf *ab) {
    free(ab->b);
}

/*** output ***/

/* Compute the gutter width and the wrap width. If the wrap width changed
   (screen resize, gutter growth, config), recompute the wrap segments of
   every row in every buffer. */
void editorPrepareLayout(void) {
    int digits = 1;
    for (int n = CB->numrows; n >= 10; n /= 10) digits++;
    editor_gw = E.line_numbers ? digits + 1 : 0;

    int textcols = E.screencols - editor_gw;
    if (textcols < 1) textcols = 1;
    editor_textcols = textcols;

    int target = 0;
    if (E.wrap_mode != WRAP_NONE) {
        target = textcols;
        if (E.wrap_column > 0 && E.wrap_column < textcols) {
            target = E.wrap_column;
        }
    }

    if (target != editor_wrap_cols) {
        editor_wrap_cols = target;
        for (int b = 0; b < E.numbuffers; b++) {
            struct editorBuffer *bfr = &E.buf[b];
            for (int i = 0; i < bfr->numrows; i++) {
                editorRowComputeWrap(&bfr->row[i]);
            }
        }
    }
}

/* Number of display lines above the given file row. */
int editorVLine(int rowidx) {
    int y = 0;
    int n = (rowidx < CB->numrows) ? rowidx : CB->numrows;
    for (int i = 0; i < n; i++) y += CB->row[i].nwrap;
    return y;
}

/* Which display segment of a row contains render column rx. */
int editorRowSegAt(erow *row, int rx) {
    if (editor_wrap_cols <= 0 || row->wrap == NULL) return 0;
    int seg = 0;
    for (int i = 0; i < row->nwrap; i++) {
        if (row->wrap[i] <= rx) seg = i;
        else break;
    }
    return seg;
}

void editorScroll(void) {
    CB->rx = 0;
    int ccol = 0, cw = 1;
    if (CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        /* never leave the cursor inside a multi-byte character */
        CB->cx = editorSnapCx(row, CB->cx);
        CB->rx = editorRowCxToRx(row, CB->cx);
        ccol = editorRenderCol(row, CB->rx);
        if (CB->rx < row->rsize) {
            int cp;
            utf8_decode(&row->render[CB->rx], row->rsize - CB->rx, &cp);
            cw = utf8_width(cp);
            if (cw < 1) cw = 1;
        }
    }

    if (editor_wrap_cols <= 0) {
        /* horizontal scrolling (original kilo behaviour); coloff counts
           screen columns */
        if (ccol < CB->coloff) CB->coloff = ccol;
        if (ccol + cw > CB->coloff + editor_textcols)
            CB->coloff = ccol + cw - editor_textcols;
    } else {
        /* with soft wrap, long rows flow down the screen instead */
        CB->coloff = 0;
    }

    int cdy = editorVLine(CB->cy);
    if (CB->cy < CB->numrows) cdy += editorRowSegAt(&CB->row[CB->cy], CB->rx);

    /* sanity-clamp the stored scroll position */
    if (CB->rowoff > CB->numrows) { CB->rowoff = CB->numrows; CB->segoff = 0; }
    if (CB->rowoff < 0) { CB->rowoff = 0; CB->segoff = 0; }
    if (CB->rowoff < CB->numrows && CB->segoff >= CB->row[CB->rowoff].nwrap)
        CB->segoff = CB->row[CB->rowoff].nwrap - 1;
    if (CB->segoff < 0) CB->segoff = 0;

    int top = editorVLine(CB->rowoff) +
              ((CB->rowoff < CB->numrows) ? CB->segoff : 0);

    int center = E.scroll_center;
    E.scroll_center = 0;
    if (cdy < top || cdy >= top + E.screenrows) {
        /* A jump (search, go to line) puts the target in the middle of the
           screen so there is context above and below it; ordinary movement
           just scrolls far enough to keep the cursor on screen. */
        int desired = cdy;
        if (center) desired = cdy - E.screenrows / 2;
        else if (cdy >= top + E.screenrows) desired = cdy - E.screenrows + 1;
        if (desired < 0) desired = 0;

        int acc = 0, r = 0;
        while (r < CB->numrows && desired >= acc + CB->row[r].nwrap) {
            acc += CB->row[r].nwrap;
            r++;
        }
        CB->rowoff = r;
        CB->segoff = (r < CB->numrows) ? desired - acc : 0;
    }
}

/*** matching bracket highlight ***/

static int editorIsBracket(int c) {
    return c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}';
}
static int editorIsOpenBracket(int c) {
    return c == '(' || c == '[' || c == '{';
}
static int editorBracketMatch(int a, int b) {
    return (a == '(' && b == ')') || (a == '[' && b == ']') || (a == '{' && b == '}');
}

/* Move to the next non-empty cell; return 0 at end of file. */
static int editorBracketNext(int *cy, int *cx) {
    erow *r = &CB->row[*cy];
    if (*cx + 1 < r->size) { (*cx)++; return 1; }
    for (int y = *cy + 1; y < CB->numrows; y++) {
        if (CB->row[y].size > 0) { *cy = y; *cx = 0; return 1; }
    }
    return 0;
}
static int editorBracketPrev(int *cy, int *cx) {
    if (*cx > 0) { (*cx)--; return 1; }
    for (int y = *cy - 1; y >= 0; y--) {
        if (CB->row[y].size > 0) { *cy = y; *cx = CB->row[y].size - 1; return 1; }
    }
    return 0;
}

/* If the character at or just before the cursor is a bracket, find its partner
   and record both positions so the next draw can highlight them. */
static void editorUpdateMatchingBrackets(void) {
    match_valid = 0;
    if (CB->cy >= CB->numrows) return;

    int c = 0, bx = 0;
    erow *row = &CB->row[CB->cy];
    if (CB->cx < row->size) { c = (unsigned char)row->chars[CB->cx]; bx = CB->cx; }
    if (!editorIsBracket(c)) {
        if (CB->cx > 0) { c = (unsigned char)row->chars[CB->cx - 1]; bx = CB->cx - 1; }
    }
    if (!editorIsBracket(c)) return;

    int forward = editorIsOpenBracket(c);
    int y = CB->cy, x = bx;

    char stack[256];
    int sp = 0;
    stack[sp++] = (char)c;

    int fy = -1, fx = -1;
    while (sp > 0) {
        if (forward ? !editorBracketNext(&y, &x) : !editorBracketPrev(&y, &x))
            break;
        if (sp >= 256) break;
        int ch = (unsigned char)CB->row[y].chars[x];
        if (!editorIsBracket(ch)) continue;
        if (forward) {
            if (editorIsOpenBracket(ch)) {
                stack[sp++] = (char)ch;
            } else if (editorBracketMatch((unsigned char)stack[sp - 1], ch)) {
                if (--sp == 0) { fy = y; fx = x; break; }
            }
        } else {
            if (!editorIsOpenBracket(ch)) {
                stack[sp++] = (char)ch;
            } else if (editorBracketMatch(ch, (unsigned char)stack[sp - 1])) {
                if (--sp == 0) { fy = y; fx = x; break; }
            }
        }
    }

    if (fy == -1) return;

    match_valid = 1;
    match_row1 = CB->cy; match_cx1 = bx;
    match_row2 = fy;     match_cx2 = fx;
}

static void editorDrawRowSegment(struct abuf *ab, erow *row, int seg, int filerow) {
    int rx0, rxend, maxcols, pad = 0;
    if (editor_wrap_cols > 0) {
        rx0 = (row->wrap && seg < row->nwrap) ? row->wrap[seg] : 0;
        rxend = (row->wrap && seg + 1 < row->nwrap) ? row->wrap[seg + 1] : row->rsize;
        maxcols = editor_wrap_cols;
    } else {
        /* skip characters scrolled off the left edge; coloff is a column */
        int col = 0;
        rx0 = 0;
        while (rx0 < row->rsize && col < CB->coloff) {
            int cp;
            int l = utf8_decode(&row->render[rx0], row->rsize - rx0, &cp);
            col += utf8_width(cp);
            rx0 += l;
        }
        pad = col - CB->coloff; /* half of a wide char hangs off the edge */
        rxend = row->rsize;
        maxcols = editor_textcols;
    }
    if (maxcols > editor_textcols) maxcols = editor_textcols;

    /* line-number gutter */
    if (editor_gw > 0) {
        char buf[40];
        int n;
        if (seg == 0) {
            n = snprintf(buf, sizeof(buf), "\x1b[90m%*d\x1b[39m ",
                         editor_gw - 1, filerow + 1);
        } else {
            n = snprintf(buf, sizeof(buf), "%*s", editor_gw, "");
        }
        abAppend(ab, buf, n);
    }

    int used = 0;
    while (pad-- > 0 && used < maxcols) {
        abAppend(ab, " ", 1);
        used++;
    }

    int sel1 = 0, sel2 = 0;
    int has_sel = editorSelectionRxRange(row, filerow, &sel1, &sel2);

    int m_rx1 = -1, m_rx2 = -1;
    if (match_valid) {
        if (match_row1 == filerow) m_rx1 = editorRowCxToRx(row, match_cx1);
        if (match_row2 == filerow) m_rx2 = editorRowCxToRx(row, match_cx2);
    }

    int current_color = -1;
    int j = rx0;
    while (j < rxend) {
        int cp;
        int l = utf8_decode(&row->render[j], rxend - j, &cp);
        int w = utf8_width(cp);
        if (used + w > maxcols) break;
        used += w;

        int selected = has_sel && j >= sel1 && j < sel2;
        int match = j == m_rx1 || j == m_rx2;

        if (utf8_is_control(cp)) {
            /* control characters and invalid bytes: inverse ^X or ? */
            unsigned char ch = (unsigned char)row->render[j];
            char sym = (cp >= 0 && ch <= 26) ? '@' + ch : '?';
            abAppend(ab, "\x1b[7m", 4);
            abAppend(ab, &sym, 1);
            abAppend(ab, "\x1b[m", 3);
            if (current_color != -1) {
                char buf[16];
                int clen = snprintf(buf, sizeof(buf), "\x1b[%dm", current_color);
                abAppend(ab, buf, clen);
            }
        } else if (selected) {
            abAppend(ab, "\x1b[7m", 4);
            abAppend(ab, &row->render[j], l);
            abAppend(ab, "\x1b[m", 3);
            if (current_color != -1) {
                char buf[16];
                int clen = snprintf(buf, sizeof(buf), "\x1b[%dm", current_color);
                abAppend(ab, buf, clen);
            }
        } else {
            int hl = row->hl[j];
            int color = match ? editorSyntaxToColor(HL_MATCH)
                              : (hl == HL_NORMAL ? -1 : editorSyntaxToColor(hl));
            if (color != current_color) {
                if (color == -1) {
                    abAppend(ab, "\x1b[39m", 5);
                } else {
                    char buf[16];
                    int clen = snprintf(buf, sizeof(buf), "\x1b[%dm", color);
                    abAppend(ab, buf, clen);
                }
                current_color = color;
            }
            abAppend(ab, &row->render[j], l);
        }
        j += l;
    }
    abAppend(ab, "\x1b[39m", 5);
}

static void editorDrawRows(struct abuf *ab) {
    int r = CB->rowoff, s = CB->segoff;
    if (r > CB->numrows) { r = CB->numrows; s = 0; }

    for (int y = 0; y < E.screenrows; y++) {
        if (r >= CB->numrows) {
            if (editor_gw > 0) {
                char pad[40];
                int n = snprintf(pad, sizeof(pad), "%*s", editor_gw, "");
                abAppend(ab, pad, n);
            }
            if (CB->numrows == 0 && y == E.screenrows / 3) {
                char welcome[80];
                int welcomelen = snprintf(welcome, sizeof(welcome),
                                          "Kilo editor -- version %s", KILO_VERSION);
                if (welcomelen > editor_textcols) welcomelen = editor_textcols;
                int padding = (editor_textcols - welcomelen) / 2;
                if (padding) {
                    abAppend(ab, "~", 1);
                    padding--;
                }
                while (padding--) abAppend(ab, " ", 1);
                abAppend(ab, welcome, welcomelen);
            } else {
                abAppend(ab, "~", 1);
            }
        } else {
            editorDrawRowSegment(ab, &CB->row[r], s, r);
            if (s + 1 < CB->row[r].nwrap) {
                s++;
            } else {
                r++;
                s = 0;
            }
        }

        abAppend(ab, "\x1b[K", 3);
        abAppend(ab, "\r\n", 2);
    }
}

static void editorDrawStatusBar(struct abuf *ab) {
    abAppend(ab, "\x1b[7m", 4);
    int cols = E.screencols;

    char pre[64];
    pre[0] = '\0';
    if (E.modal) {
        strcat(pre, (E.mode == MODE_INSERT) ? "-- INSERT -- " : "-- NORMAL -- ");
    }
    if (E.numbuffers > 1) {
        char bp[32];
        snprintf(bp, sizeof(bp), "[%d/%d] ", E.active + 1, E.numbuffers);
        strcat(pre, bp);
    }

    const char *name = CB->filename ? CB->filename : "[No Name]";
    char post[64];
    snprintf(post, sizeof(post), " - %d lines%s", CB->numrows,
             editorBufferDirty(CB) ? " (modified)" : "");

    int ccol = (CB->cy < CB->numrows) ? editorRowCxToCol(&CB->row[CB->cy], CB->cx) : 0;
    char rstatus[96];
    int rlen = snprintf(rstatus, sizeof(rstatus), "%s%s | %d/%d | col %d",
                        CB->syntax ? CB->syntax->filetype : "no ft",
                        CB->crlf ? " | crlf" : "",
                        CB->cy + 1, CB->numrows, ccol + 1);

    /* Shorten the file name from the left ("...ong/path/name.c") so the left
       part fits beside the right part; drop the right part if even that is
       not enough room. */
    int prew = editorStrWidth(pre, strlen(pre));
    int postw = strlen(post);
    int namelen = strlen(name);
    int namew = editorStrWidth(name, namelen);
    int room = cols - rlen - 1 - prew - postw;
    int show_right = 1;
    if (room < namew && room < 12) {
        /* not even a shortened name would fit: give the name the room */
        show_right = 0;
        room = cols - prew - postw;
    }
    const char *shown = name;
    int dots = 0;
    if (namew > room) {
        dots = 1;
        int want = room - 3;
        if (want < 0) want = 0;
        /* skip characters from the front until the rest fits */
        while (*shown && editorStrWidth(shown, strlen(shown)) > want) {
            int cp;
            shown += utf8_decode(shown, strlen(shown), &cp);
        }
    }

    char left[PATH_MAX + 200];
    int len = snprintf(left, sizeof(left), "%s%s%s%s", pre, dots ? "..." : "",
                       shown, post);
    if (len >= (int)sizeof(left)) len = sizeof(left) - 1;
    int fit = editorStrFit(left, len, cols);
    abAppend(ab, left, fit);
    int used = editorStrWidth(left, fit);

    if (show_right && used + 1 + rlen <= cols) {
        while (used < cols - rlen) {
            abAppend(ab, " ", 1);
            used++;
        }
        abAppend(ab, rstatus, rlen);
        used += rlen;
    }
    while (used < cols) {
        abAppend(ab, " ", 1);
        used++;
    }
    abAppend(ab, "\x1b[m", 3);
    abAppend(ab, "\r\n", 2);
}

static void editorDrawMessageBar(struct abuf *ab) {
    abAppend(ab, "\x1b[K", 3);
    int msglen = strlen(E.statusmsg);
    if (msglen && (E.in_prompt || time(NULL) - E.statusmsg_time < 5)) {
        msglen = editorStrFit(E.statusmsg, msglen, E.screencols);
        abAppend(ab, E.statusmsg, msglen);
    }
}

void editorRefreshScreen(void) {
    if (sigwinch_pending) {
        sigwinch_pending = 0;
        if (getWindowSize(&E.screenrows, &E.screencols) == 0) {
            E.screenrows -= 2;
            if (E.screenrows < 0) E.screenrows = 0;
        }
    }
    if (E.help_open) {
        editorDrawHelp();
        return;
    }
    editorPrepareLayout();
    editorScroll();
    editorUpdateMatchingBrackets();

    struct abuf ab = ABUF_INIT;

    /* begin synchronized update (terminals that don't know it ignore it) */
    abAppend(&ab, "\x1b[?2026h", 8);
    abAppend(&ab, "\x1b[?25l", 6);
    abAppend(&ab, "\x1b[H", 3);

    editorDrawRows(&ab);
    editorDrawStatusBar(&ab);
    editorDrawMessageBar(&ab);

    int cdy = editorVLine(CB->cy);
    if (CB->cy < CB->numrows) cdy += editorRowSegAt(&CB->row[CB->cy], CB->rx);
    int top = editorVLine(CB->rowoff) +
              ((CB->rowoff < CB->numrows) ? CB->segoff : 0);
    int scr_y = cdy - top;
    if (scr_y < 0) scr_y = 0;
    if (scr_y >= E.screenrows) scr_y = E.screenrows - 1;

    int ccol = 0, segcol = 0;
    if (CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        ccol = editorRenderCol(row, CB->rx);
        if (editor_wrap_cols > 0) {
            int seg = editorRowSegAt(row, CB->rx);
            int segstart = (row->wrap && seg < row->nwrap) ? row->wrap[seg] : 0;
            segcol = editorRenderCol(row, segstart);
        }
    }

    int scr_x = editor_gw + (ccol - segcol) - CB->coloff + 1;
    if (scr_x < 1) scr_x = 1;

    char buf[32];
    snprintf(buf, sizeof(buf), "\x1b[%d;%dH", scr_y + 1, scr_x);
    abAppend(&ab, buf, strlen(buf));

    abAppend(&ab, "\x1b[?25h", 6);
    abAppend(&ab, "\x1b[?2026l", 8);

    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

void editorSetStatusMessage(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.statusmsg, sizeof(E.statusmsg), fmt, ap);
    va_end(ap);
    E.statusmsg_time = time(NULL);
}
