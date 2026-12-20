/* input.c -- Prompts, cursor movement and mouse handling */

#include "kilo.h"

/*** input ***/

/* Called about ten times a second while waiting for a key. */
void editorIdle(void) {
    if (fatal_signal) editorHandleFatalSignal();
    if (E.idle_hook) E.idle_hook();   /* e.g. a search postponed while typing */
    int redraw = sigwinch_pending;
    if (!E.in_prompt && E.statusmsg[0] && time(NULL) - E.statusmsg_time >= 5) {
        E.statusmsg[0] = '\0';
        redraw = 1;
    }
    editorSwapTick();
    if (editorCheckDiskChanges()) redraw = 1;
    if (redraw && E.screencols > 0) editorRefreshScreen();
}

/* Ask a one-key question. Returns the (lower-case) key pressed, which is
   one of `choices`, or 0 if Esc was pressed. */
int editorConfirm(const char *msg, const char *choices) {
    E.in_prompt = 1;
    int answer = 0;
    while (1) {
        editorSetStatusMessage("%s", msg);
        editorRefreshScreen();
        int c = editorReadKey();
        if (c == '\x1b' || c == CTRL_KEY('c') || c == CTRL_KEY('q')) break;
        if (c > 0 && c < 128) {
            int lc = tolower(c);
            if (strchr(choices, lc)) { answer = lc; break; }
        }
    }
    E.in_prompt = 0;
    editorSetStatusMessage("");
    return answer;
}

/* Read a line of input in the message bar. `prompt` contains a %s where the
   text typed so far goes. Returns the text (caller frees) or NULL on Esc.
   An empty answer is only accepted if allow_empty is set. */
char *editorPromptEx(char *prompt, void (*callback)(char *, int), int allow_empty) {
    size_t bufsize = 128;
    char *buf = malloc(bufsize);

    size_t buflen = 0;
    buf[0] = '\0';
    E.in_prompt = 1;

    while (1) {
        editorSetStatusMessage(prompt, buf);
        editorRefreshScreen();

        int c = editorReadKey();
        if (c == MOUSE_EVENT) continue;

        if (E.prompt_alt_key && c == E.prompt_alt_key) {
            /* hand the text over to something else (Ctrl-F twice) */
            E.prompt_alt_key = 0;
            E.prompt_switched = 1;
            editorSetStatusMessage("");
            if (callback) callback(buf, '\x1b');
            E.in_prompt = 0;
            return buf;
        }

        if (c == PASTE_START) {
            /* paste the first line of the pasted text into the prompt */
            int plen;
            char *p = editorReadPaste(&plen);
            for (int i = 0; i < plen && p[i] != '\n'; i++) {
                if ((unsigned char)p[i] < 32 && p[i] != '\t') continue;
                if (buflen + 2 >= bufsize) {
                    bufsize *= 2;
                    buf = realloc(buf, bufsize);
                }
                buf[buflen++] = p[i];
            }
            buf[buflen] = '\0';
            free(p);
            c = 0;
        } else if (c == DEL_KEY || c == CTRL_KEY('h') || c == BACKSPACE) {
            /* remove one whole (possibly multi-byte) character */
            while (buflen > 0 && utf8_is_cont(buf[buflen - 1])) buflen--;
            if (buflen != 0) buflen--;
            buf[buflen] = '\0';
        } else if (c == '\x1b') {
            editorSetStatusMessage("");
            if (callback) callback(buf, c);
            free(buf);
            E.in_prompt = 0;
            E.prompt_alt_key = 0;
            return NULL;
        } else if (c == '\r') {
            if (buflen != 0 || allow_empty) {
                editorSetStatusMessage("");
                if (callback) callback(buf, c);
                E.in_prompt = 0;
                E.prompt_alt_key = 0;
                return buf;
            }
        } else if (c >= 32 && c < 256 && c != 127) {
            if (buflen + 2 >= bufsize) {
                bufsize *= 2;
                buf = realloc(buf, bufsize);
            }
            buf[buflen++] = c;
            buf[buflen] = '\0';
        }

        if (callback) callback(buf, c);
    }
}

char *editorPrompt(char *prompt, void (*callback)(char *, int)) {
    return editorPromptEx(prompt, callback, 0);
}

void editorMoveCursor(int key) {
    erow *row = (CB->cy >= CB->numrows) ? NULL : &CB->row[CB->cy];

    switch (key) {
        case ARROW_LEFT:
            if (CB->cx != 0) {
                CB->cx = row ? editorPrevCharStart(row, CB->cx) : 0;
            } else if (CB->cy > 0) {
                CB->cy--;
                CB->cx = CB->row[CB->cy].size;
            }
            break;
        case ARROW_RIGHT:
            if (row && CB->cx < row->size) {
                CB->cx += editorCharLen(row, CB->cx);
            } else if (row && CB->cx == row->size) {
                CB->cy++;
                CB->cx = 0;
            }
            break;
        case ARROW_UP:
        case ARROW_DOWN: {
            /* Move one line on screen: with soft wrap that can be the next
               segment of the same long line. Aim for the column the cursor
               had when vertical movement started (want_col), measured from
               the start of the segment. */
            int seg = 0, col = 0;
            if (row) {
                int rx = editorRowCxToRx(row, CB->cx);
                seg = editorRowSegAt(row, rx);
                int segstart = (row->wrap && seg < row->nwrap) ? row->wrap[seg] : 0;
                col = editorRenderCol(row, rx) - editorRenderCol(row, segstart);
            }
            if (!CB->want_valid) {
                CB->want_col = col;
                CB->want_valid = 1;
            }

            int ty = CB->cy, tseg;
            if (key == ARROW_DOWN) {
                if (row && seg + 1 < row->nwrap) {
                    tseg = seg + 1;
                } else if (CB->cy < CB->numrows) {
                    ty = CB->cy + 1;
                    tseg = 0;
                } else {
                    break;
                }
            } else {
                if (row && seg > 0) {
                    tseg = seg - 1;
                } else if (CB->cy > 0) {
                    ty = CB->cy - 1;
                    tseg = CB->row[ty].nwrap - 1;
                } else {
                    break;
                }
            }

            CB->cy = ty;
            if (ty >= CB->numrows) {
                CB->cx = 0;
                break;
            }
            erow *t = &CB->row[ty];
            int segstart = (t->wrap && tseg < t->nwrap) ? t->wrap[tseg] : 0;
            int cx = editorRowColToCx(t, editorRenderCol(t, segstart) + CB->want_col);
            if (t->wrap && tseg + 1 < t->nwrap) {
                /* stay on this segment rather than spilling onto the next */
                int segend = editorRowRxToCx(t, t->wrap[tseg + 1]);
                if (cx >= segend) cx = editorPrevCharStart(t, segend);
            }
            CB->cx = cx;
            return;
        }
    }

    row = (CB->cy >= CB->numrows) ? NULL : &CB->row[CB->cy];
    int rowlen = row ? row->size : 0;
    if (CB->cx > rowlen) {
        CB->cx = rowlen;
    }
}

/* Page Up (dir < 0) / Page Down: move the cursor a screenful of lines and
   scroll the view by the same amount, so the cursor keeps its place on the
   screen. */
static void editorScrollView(int delta);

void editorPageMove(int dir) {
    editorClearSelection();
    int n = E.screenrows > 1 ? E.screenrows - 1 : 1;
    for (int i = 0; i < n; i++) editorMoveCursor(dir < 0 ? ARROW_UP : ARROW_DOWN);
    editorScrollView(dir < 0 ? -n : n);
}

/*** mouse ***/

/* Map a cell of the text area to a position in the buffer. */
static void editorScreenToPos(int sy, int sx, int *py, int *px) {
    if (CB->numrows == 0) { *py = 0; *px = 0; return; }
    int r = CB->rowoff, s = CB->segoff;
    if (r >= CB->numrows) { r = CB->numrows - 1; s = 0; }
    for (int i = 0; i < sy; i++) {
        if (s + 1 < CB->row[r].nwrap) {
            s++;
        } else if (r + 1 < CB->numrows) {
            r++;
            s = 0;
        } else {
            /* below the last line: end of the file */
            *py = r;
            *px = CB->row[r].size;
            return;
        }
    }
    erow *row = &CB->row[r];
    int col = sx - editor_gw;
    if (col < 0) col = 0;
    if (editor_wrap_cols > 0) {
        int segstart = (row->wrap && s < row->nwrap) ? row->wrap[s] : 0;
        int cx = editorRowColToCx(row, editorRenderCol(row, segstart) + col);
        if (row->wrap && s + 1 < row->nwrap) {
            /* clicked past the end of a wrapped segment: stay on it */
            int segend = editorRowRxToCx(row, row->wrap[s + 1]);
            if (cx >= segend) cx = editorPrevCharStart(row, segend);
        }
        *px = cx;
    } else {
        *px = editorRowColToCx(row, CB->coloff + col);
    }
    *py = r;
}

/* Scroll the view by `delta` display lines without moving past either end,
   then pull the cursor back into view if it went off screen. */
static void editorScrollView(int delta) {
    if (CB->numrows == 0) return;
    int top = editorVLine(CB->rowoff) +
              ((CB->rowoff < CB->numrows) ? CB->segoff : 0);
    int total = editorVLine(CB->numrows);
    int maxtop = total - E.screenrows / 2;
    if (maxtop < 0) maxtop = 0;
    int want = top + delta;
    if (want > maxtop) want = maxtop;
    if (want < 0) want = 0;

    int acc = 0, r = 0;
    while (r < CB->numrows && want >= acc + CB->row[r].nwrap) {
        acc += CB->row[r].nwrap;
        r++;
    }
    CB->rowoff = r;
    CB->segoff = (r < CB->numrows) ? want - acc : 0;

    int cx = (CB->cy < CB->numrows) ? CB->cx : 0;
    int crx = (CB->cy < CB->numrows) ? editorRowCxToRx(&CB->row[CB->cy], cx) : 0;
    int cdy = editorVLine(CB->cy) +
              ((CB->cy < CB->numrows) ? editorRowSegAt(&CB->row[CB->cy], crx) : 0);
    if (cdy < want) {
        editorScreenToPos(0, editor_gw, &CB->cy, &CB->cx);
    } else if (cdy >= want + E.screenrows) {
        editorScreenToPos(E.screenrows - 1, editor_gw, &CB->cy, &CB->cx);
    }
}

void editorHandleMouse(void) {
    static int dragging = 0;
    static int anchor_y, anchor_x;

    int b = mouse_button;
    int button = b & 3;
    int motion = b & 32;
    int shift = b & 4;
    int press = !mouse_release && !motion && !(b & 64) && button == 0;

    /* split screen: which pane is the mouse over (-1: the divider)? */
    int pane = editorSplitPaneAt(mouse_x);
    int mx = mouse_x;
    if (editorSplitOn()) {
        int act = editorSplitActive();
        if (b & 64) {
            /* the wheel scrolls the pane it is over, without moving focus */
            if (pane >= 0 && pane != act && !mouse_release) {
                editorSplitFocus(pane);
                editorScrollView((b & 1) ? 3 : -3);
                editorSplitFocus(act);
                return;
            }
        } else if (press && pane >= 0 && pane != act) {
            editorSplitFocus(pane);   /* a click picks the pane */
            dragging = 0;
            act = pane;
        } else if (press && pane < 0) {
            return;                   /* on the divider */
        }
        /* coordinates within the active pane (a drag stays inside it) */
        int w = editorSplitPaneWidth();
        mx = mouse_x - editorSplitPaneX(act);
        if (mx < 0) mx = 0;
        if (mx > w - 1) mx = w - 1;
    }

    if (b & 64) { /* wheel: 64 up, 65 down */
        if (!mouse_release) editorScrollView((b & 1) ? 3 : -3);
        return;
    }
    if (mouse_y >= E.screenrows) { /* status or message bar */
        if (mouse_release) dragging = 0;
        return;
    }

    int y, x;
    editorScreenToPos(mouse_y, mx, &y, &x);

    /* Alt-drag: a block (column) selection */
    if ((b & 8) && button == 0 && !mouse_release && (!motion || CB->rect)) {
        int col = (editor_wrap_cols > 0 && y < CB->numrows)
                      ? editorRowCxToCol(&CB->row[y], x)
                      : mx - editor_gw + CB->coloff;
        editorRectMouse(!motion, y, col);
        dragging = 0;
        return;
    }

    if (mouse_release) {
        dragging = 0;
        return;
    }
    if (button != 0) return; /* only the left button does anything */

    if (!motion) {
        if (shift) {
            /* shift-click extends the selection */
            if (!CB->selecting) editorSetMark();
        } else {
            editorClearSelection();
            dragging = 1;
            anchor_y = y;
            anchor_x = x;
        }
        CB->cy = y;
        CB->cx = x;
    } else if (dragging) {
        if (!CB->selecting && (y != anchor_y || x != anchor_x)) {
            CB->sy = anchor_y;
            CB->sx = anchor_x;
            CB->selecting = 1;
            CB->sel_explicit = 0;
        }
        CB->cy = y;
        CB->cx = x;
    }
}
