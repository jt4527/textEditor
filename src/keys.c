/* keys.c -- Key dispatch: what each key does */

#include "kilo.h"

/*** keypress dispatch ***/

void editorProcessKeypress(void) {
    static int quit_times = -1;
    static int last_key = 0;
    if (quit_times < 0) quit_times = E.quit_times;

    int c = editorReadKey();
    E.prev_key = last_key;     /* Ctrl-P twice cycles completions, etc. */
    last_key = c;
    if (!(E.modal && E.mode == MODE_NORMAL) && editorRectKey(c)) {
        /* a block (column) selection took the key */
        CB->want_valid = 0;
        editorPasteForget();
        quit_times = E.quit_times;
        return;
    }
    int normal_mode = E.modal && E.mode == MODE_NORMAL;
    int prev_was_char = E.last_char;
    E.last_char = 0;
    /* Up/Down-type keys keep the column they are aiming for; anything else
       forgets it */
    int vertical = (c == ARROW_UP || c == ARROW_DOWN || c == SHIFT_ARROW_UP ||
                    c == SHIFT_ARROW_DOWN || c == PAGE_UP || c == PAGE_DOWN ||
                    (normal_mode && (c == 'j' || c == 'k')));

    switch (c) {
        case '\r':
            if (normal_mode) break;
            editorBeginTransaction(0, 0);
            if (CB->selecting) editorDeleteSelection();
            editorInsertNewline();
            editorEndTransaction();
            break;

        case CTRL_KEY('q'): {
            int anydirty = 0;
            for (int i = 0; i < E.numbuffers; i++) {
                if (editorBufferDirty(&E.buf[i])) anydirty = 1;
            }
            if (anydirty && quit_times > 0) {
                editorSetStatusMessage("WARNING!!! File has unsaved changes. "
                    "Press Ctrl-Q %d more times to quit.", quit_times);
                quit_times--;
                return;
            }
            /* quitting on purpose discards the changes: drop recovery files */
            for (int i = 0; i < E.numbuffers; i++) {
                editorSwapRemove(&E.buf[i]);
                editorPlaceRemember(&E.buf[i]);
            }
            exit(0);
            break;
        }

        case CTRL_KEY('s'):
            editorSave();
            break;

        case CTRL_KEY('z'):
            editorUndo();
            break;

        case CTRL_KEY('r'):
            editorRedo();
            break;

        case HOME_KEY:
        case END_KEY:
        case SHIFT_HOME:
        case SHIFT_END:
            /* Shift extends the selection; plain Home/End drop a Shift one */
            if (c == SHIFT_HOME || c == SHIFT_END) {
                if (!CB->selecting) editorSetMark();
            } else if (CB->selecting && !CB->sel_explicit) {
                editorClearSelection();
            }
            if (c == HOME_KEY || c == SHIFT_HOME) CB->cx = 0;
            else if (CB->cy < CB->numrows) CB->cx = CB->row[CB->cy].size;
            break;

        case CTRL_KEY('f'):
            editorFind();
            break;

        case CTRL_KEY('g'):
            editorGoToLine();
            break;

        case CTRL_KEY('n'):
            editorAddBuffer(NULL);
            break;

        case CTRL_KEY('o'): {
            char *f = editorPickFile(NULL);
            if (f) {
                editorJumpRecord();
                editorAddBuffer(f);
                free(f);
            }
            break;
        }

        case CTRL_KEY('w'):
            editorCloseBuffer();
            break;

        case CTRL_KEY('d'):
            editorDuplicateLine();
            break;

        case CTRL_KEY('k'):
            editorDeleteWholeLine();
            break;

        case CTRL_KEY('c'):
            editorCopySelection();
            break;

        case CTRL_KEY('x'):
            editorCutSelection();
            break;

        case CTRL_KEY('\\'):
            editorReplace();
            break;

        case PASTE_START: {
            /* text pasted through the terminal: insert it exactly as it is,
               without auto-indent or auto-pairs, as one undo step */
            int len;
            char *text = editorReadPaste(&len);
            editorBeginTransaction(0, 0);
            editorInsertText(text, len);
            editorEndTransaction();
            free(text);
            break;
        }

        case MOUSE_EVENT:
            editorHandleMouse();
            break;

        case CTRL_KEY('v'):
            editorPasteTracked();
            break;

        case CTRL_KEY('p'):
            if (!normal_mode) editorComplete();
            break;

        case CTRL_KEY('t'):
            if (!normal_mode) editorTranspose();
            break;

        case 0: /* Ctrl-Space */
            editorSetMark();
            CB->sel_explicit = 1;
            editorSetStatusMessage("Mark set - move cursor to select, Ctrl-C to copy");
            break;

        case BACKSPACE:
        case CTRL_KEY('h'):
        case DEL_KEY:
            if (normal_mode) break;
            editorBeginTransaction(0, 0);
            if (c == CTRL_KEY('h') && E.orig_termios.c_cc[VERASE] != CTRL_KEY('h')) {
                /* Most terminals send ^H for Ctrl-Backspace (and ^? for
                   Backspace); if this terminal uses ^H for plain Backspace,
                   the check above keeps it an ordinary Backspace. */
                editorDeleteWordBack();
            } else if (CB->selecting) {
                editorDeleteSelection();
            } else {
                if (c == DEL_KEY) editorMoveCursor(ARROW_RIGHT);
                editorDelChar();
            }
            editorEndTransaction();
            break;

        case CTRL_DEL:
            if (normal_mode) break;
            editorBeginTransaction(0, 0);
            editorDeleteWordForward();
            editorEndTransaction();
            break;

        case CTRL_ARROW_LEFT:
        case CTRL_ARROW_RIGHT:
            if (CB->selecting && !CB->sel_explicit) editorClearSelection();
            if (c == CTRL_ARROW_LEFT) editorWordBack();
            else editorWordForward();
            break;

        case CTRL_SHIFT_ARROW_LEFT:
        case CTRL_SHIFT_ARROW_RIGHT:
            if (!CB->selecting) editorSetMark();
            if (c == CTRL_SHIFT_ARROW_LEFT) editorWordBack();
            else editorWordForward();
            break;

        case CTRL_HOME:
        case CTRL_END:
            if (CB->selecting && !CB->sel_explicit) editorClearSelection();
            editorJumpRecord();
            if (c == CTRL_HOME || CB->numrows == 0) {
                CB->cy = 0;
                CB->cx = 0;
            } else {
                CB->cy = CB->numrows - 1;
                CB->cx = CB->row[CB->cy].size;
            }
            break;

        case F1_KEY:
            editorShowHelp();
            break;

        case F7_KEY:
            editorCompile();
            break;

        case F8_KEY:
            editorCompileNext(1);
            break;

        case SHIFT_F8_KEY:
            editorCompileNext(-1);
            break;

        case F3_KEY:
            editorMacroStartStop();
            break;

        case F4_KEY:
            editorMacroPlay();
            break;

        case SHIFT_F4_KEY:
            editorMacroRepeat();
            break;

        case F5_KEY:
            editorReloadCurrent();
            break;

        case F6_KEY:
            editorSplitFocus(1 - editorSplitActive());
            break;

        case ALT_ARROW_LEFT:
        case ALT_ARROW_RIGHT:
            if (!editorSplitOn())
                editorSetStatusMessage("Not split -- Alt-\\ splits the screen");
            editorSplitFocus(c == ALT_ARROW_LEFT ? 0 : 1);
            break;

        case CTRL_KEY('_'): /* what terminals send for Ctrl-/ (and Ctrl-_) */
            editorToggleComment();
            break;

        case PAGE_UP:
        case PAGE_DOWN:
            editorPageMove(c == PAGE_UP ? -1 : 1);
            break;

        case SHIFT_ARROW_LEFT:
        case SHIFT_ARROW_RIGHT:
        case SHIFT_ARROW_UP:
        case SHIFT_ARROW_DOWN:
            if (!CB->selecting) editorSetMark();
            editorMoveCursor(c - 10);
            break;

        case ARROW_UP:
        case ARROW_DOWN:
        case ARROW_LEFT:
        case ARROW_RIGHT:
            /* a Shift-started selection collapses on plain movement; one
               started with Ctrl-Space keeps extending instead */
            if (CB->selecting && !CB->sel_explicit) editorClearSelection();
            editorMoveCursor(c);
            break;

        case '\t':
            if (normal_mode) break;
            {
                int sy1, sx1, sy2, sx2;
                if (CB->selecting &&
                    editorSelectionRange(&sy1, &sx1, &sy2, &sx2) && sy1 != sy2) {
                    editorIndentSelection(0);
                    break;
                }
            }
            editorBeginTransaction(1, prev_was_char);
            if (E.soft_tabs) {
                editorInsertTab();
            } else {
                if (CB->selecting) editorDeleteSelection();
                editorInsertChar('\t');
            }
            editorEndTransaction();
            E.last_char = 1;
            break;

        case SHIFT_TAB:
            if (normal_mode) break;
            editorIndentSelection(1);
            break;

        case ALT_ARROW_UP:
            editorMoveLine(-1);
            break;

        case ALT_ARROW_DOWN:
            editorMoveLine(1);
            break;

        case '\x1b':
            editorClearSelection();
            if (E.modal) {
                E.mode = MODE_NORMAL;
                if (CB->cx > 0) CB->cx--;
            }
            break;

        case CTRL_KEY('l'):
            break;

        default:
            if (c >= META_BASE && c < META_BASE + 0x100) {
                int k = c - META_BASE;
                if (k == 'r' || k == 'R') {
                    editorReplace();
                } else if (k == 'v' || k == 'y') {
                    if (!normal_mode) editorPastePrevious();  /* Alt-V, Alt-Y */
                } else if (k == 'q') {
                    if (!normal_mode) editorRewrap();         /* Alt-Q */
                } else if (k == 'u' || k == 'l' || k == 'c') {
                    if (!normal_mode) editorChangeCase(k);    /* Alt-U/L/C */
                } else if (k == 'x') {
                    editorCommandMenu();                      /* Alt-X */
                } else if (k == '|') {
                    if (!normal_mode) editorFilter();         /* Alt-| */
                } else if (k == ',') {
                    editorJumpBack();                         /* Alt-, */
                } else if (k == '.') {
                    editorJumpForward();                      /* Alt-. */
                } else if (k == '\\') {
                    editorSplitToggle();             /* Alt-\ */
                } else if (k == 'F') {
                    editorSearchFiles(NULL); /* Alt-Shift-F */
                } else if (k == '/') {
                    editorToggleComment(); /* Alt-/ too, for odd terminals */
                } else if (k == 127 && !normal_mode) {
                    /* Alt-Backspace: delete a word, as in shells */
                    editorBeginTransaction(0, 0);
                    editorDeleteWordBack();
                    editorEndTransaction();
                } else if (k == 'b' || k == 'f') {
                    /* Alt-b / Alt-f (what macOS terminals send for
                       Option-Left / Option-Right): word left / right */
                    if (CB->selecting && !CB->sel_explicit) editorClearSelection();
                    if (k == 'b') editorWordBack();
                    else editorWordForward();
                } else if (k >= '1' && k <= '9') {
                    int n = k - '1';
                    if (n < E.numbuffers) {
                        if (n != E.active) editorJumpRecord();
                        E.active = n;
                        editorSetStatusMessage("Buffer %d: %s", n + 1,
                            CB->filename ? CB->filename : "[No Name]");
                    } else {
                        editorSetStatusMessage("No buffer %d", n + 1);
                    }
                }
            } else if (normal_mode) {
                editorBeginTransaction(0, 0);
                editorNormalCommand(c);
                editorEndTransaction();
            } else if (c >= 0xC0 && c < 0xF8) {
                /* first byte of a UTF-8 character: insert all of it */
                char u[4];
                int n = editorReadUtf8Rest(c, u);
                editorBeginTransaction(1, prev_was_char);
                editorInsertChar((unsigned char)u[0]);
                for (int i = 1; i < n; i++) editorInsertCharRaw((unsigned char)u[i]);
                editorEndTransaction();
                E.last_char = 1;
            } else if (c >= 32 && c < 256 && c != 127) {
                editorBeginTransaction(1, prev_was_char);
                editorInsertChar(c);
                editorEndTransaction();
                E.last_char = 1;
            }
            break;
    }

    if (!vertical) CB->want_valid = 0;
    if (c != CTRL_KEY('v') && c != META_KEY('v') && c != META_KEY('y'))
        editorPasteForget();   /* Alt-V only swaps a paste just made */
    quit_times = E.quit_times;
}
