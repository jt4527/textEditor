/* modal.c -- Modal (vi-style) normal-mode commands */

#include "kilo.h"

/*** modal editing: normal-mode commands ***/

void editorNormalCommand(int c) {
    static int pending = 0; /* remembers the 'd' of dd and the 'g' of gg */
    erow *row = (CB->cy < CB->numrows) ? &CB->row[CB->cy] : NULL;

    if (pending) {
        int p = pending;
        pending = 0;
        if (p == 'd' && c == 'd') {
            if (row) {
                editorDelRow(CB->cy);
                editorClearSelection();
                if (CB->numrows == 0) {
                    CB->cx = 0;
                } else {
                    if (CB->cy >= CB->numrows) CB->cy = CB->numrows - 1;
                    erow *r2 = &CB->row[CB->cy];
                    if (CB->cx > r2->size) CB->cx = r2->size;
                }
            }
        } else if (p == 'g' && c == 'g') {
            CB->cy = 0;
            CB->cx = 0;
        }
        /* any other follow-up key simply cancels the pending command */
        return;
    }

    switch (c) {
        case 'h': editorMoveCursor(ARROW_LEFT); break;
        case 'j': editorMoveCursor(ARROW_DOWN); break;
        case 'k': editorMoveCursor(ARROW_UP); break;
        case 'l': editorMoveCursor(ARROW_RIGHT); break;
        case '0': CB->cx = 0; break;
        case '$':
            if (row) CB->cx = row->size ? row->size - 1 : 0;
            break;
        case 'w': editorWordForward(); break;
        case 'b': editorWordBack(); break;
        case 'u': editorUndo(); break;
        case 'x':
            if (row && CB->cx < row->size) {
                editorRowDelChar(row, CB->cx);
                if (CB->cx > row->size) CB->cx = row->size;
            }
            break;
        case 'i': E.mode = MODE_INSERT; break;
        case 'I': E.mode = MODE_INSERT; CB->cx = 0; break;
        case 'a':
            E.mode = MODE_INSERT;
            if (row && CB->cx < row->size) CB->cx += editorCharLen(row, CB->cx);
            break;
        case 'A':
            E.mode = MODE_INSERT;
            if (row) CB->cx = row->size;
            break;
        case 'o':
            E.mode = MODE_INSERT;
            if (CB->cy >= CB->numrows) {
                editorInsertRow(CB->numrows, "", 0);
                CB->cy = CB->numrows - 1;
                CB->cx = 0;
            } else {
                CB->cx = CB->row[CB->cy].size;
                editorInsertNewline();
            }
            break;
        case 'O': {
            E.mode = MODE_INSERT;
            int ind = 0;
            if (row) {
                while (ind < row->size &&
                       (row->chars[ind] == ' ' || row->chars[ind] == '\t')) ind++;
            }
            char *pad = malloc(ind + 1);
            if (ind) memcpy(pad, row->chars, ind);
            pad[ind] = '\0';
            editorInsertRow(CB->cy, pad, ind);
            free(pad);
            CB->cx = ind; /* cursor stays on the inserted row */
            break;
        }
        case 'd': pending = 'd'; break;
        case 'g': pending = 'g'; break;
        case 'G':
            CB->cy = CB->numrows ? CB->numrows - 1 : 0;
            CB->cx = 0;
            break;
        case '/': editorFind(); break;
        default: break; /* unknown normal-mode commands are ignored */
    }
}
