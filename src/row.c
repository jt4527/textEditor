/* row.c -- Rows: byte/render/column conversions, wrapping, row edits */

#include "kilo.h"

/*** row operations ***/

/* chars offset -> render offset */
int editorRowCxToRx(erow *row, int cx) {
    int rx = 0, col = 0;
    int j = 0;
    if (cx > row->size) cx = row->size;
    while (j < cx) {
        if (row->chars[j] == '\t') {
            int n = E.tab_stop - (col % E.tab_stop);
            rx += n;
            col += n;
            j++;
        } else {
            int cp;
            int l = utf8_decode(&row->chars[j], row->size - j, &cp);
            rx += l;
            col += utf8_width(cp);
            j += l;
        }
    }
    return rx;
}

/* render offset -> chars offset (start of the character containing it) */
int editorRowRxToCx(erow *row, int rx) {
    int cur_rx = 0, col = 0;
    int cx = 0;
    while (cx < row->size) {
        int l, adv;
        if (row->chars[cx] == '\t') {
            adv = E.tab_stop - (col % E.tab_stop);
            l = 1;
            col += adv;
        } else {
            int cp;
            l = utf8_decode(&row->chars[cx], row->size - cx, &cp);
            adv = l;
            col += utf8_width(cp);
        }
        if (cur_rx + adv > rx) return cx;
        cur_rx += adv;
        cx += l;
    }
    return cx;
}

/* Screen column (from the start of the row) of render offset rx. */
int editorRenderCol(erow *row, int rx) {
    if (rx > row->rsize) rx = row->rsize;
    return editorStrWidth(row->render, rx);
}

int editorRowCxToCol(erow *row, int cx) {
    return editorRenderCol(row, editorRowCxToRx(row, cx));
}

/* chars offset of the character drawn at screen column col (or the end of
   the row if it is shorter). */
int editorRowColToCx(erow *row, int col) {
    int c = 0, cx = 0;
    while (cx < row->size) {
        int l, w;
        if (row->chars[cx] == '\t') {
            w = E.tab_stop - (c % E.tab_stop);
            l = 1;
        } else {
            int cp;
            l = utf8_decode(&row->chars[cx], row->size - cx, &cp);
            w = utf8_width(cp);
        }
        if (c + w > col) return cx;
        c += w;
        cx += l;
    }
    return cx;
}

/* Split the render of a long row into display segments for soft wrapping.
   Segments never split a character. editor_wrap_cols is the width baked
   into the stored data; it is kept in sync with the actual screen width by
   editorPrepareLayout(). */
void editorRowComputeWrap(erow *row) {
    free(row->wrap);
    row->wrap = NULL;
    row->nwrap = 1;
    if (editor_wrap_cols <= 0) return;

    int max = editor_wrap_cols;
    int cap = 8;
    int *starts = malloc(sizeof(int) * cap);
    int n = 1;
    starts[0] = 0;
    int col = 0;

    for (int rx = 0; rx < row->rsize;) {
        int cp;
        int l = utf8_decode(&row->render[rx], row->rsize - rx, &cp);
        int w = utf8_width(cp);
        if (col > 0 && col + w > max) {
            if (n == cap) {
                cap *= 2;
                starts = realloc(starts, sizeof(int) * cap);
            }
            starts[n++] = rx;
            col = 0;
        }
        col += w;
        rx += l;
    }

    row->wrap = starts;
    row->nwrap = n;
}

void editorUpdateRow(erow *row) {
    int tabs = 0;
    int j;
    for (j = 0; j < row->size; j++)
        if (row->chars[j] == '\t') tabs++;

    free(row->render);
    row->render = malloc(row->size + tabs * (E.tab_stop - 1) + 1);

    int idx = 0, col = 0;
    for (j = 0; j < row->size;) {
        if (row->chars[j] == '\t') {
            int n = E.tab_stop - (col % E.tab_stop);
            for (int k = 0; k < n; k++) row->render[idx++] = ' ';
            col += n;
            j++;
        } else {
            int cp;
            int l = utf8_decode(&row->chars[j], row->size - j, &cp);
            memcpy(&row->render[idx], &row->chars[j], l);
            idx += l;
            col += utf8_width(cp);
            j += l;
        }
    }
    row->render[idx] = '\0';
    row->rsize = idx;

    editorUpdateSyntax(row);
    editorRowComputeWrap(row);
}

void editorInsertRow(int at, char *s, size_t len) {
    if (at < 0 || at > CB->numrows) return;

    CB->row = realloc(CB->row, sizeof(erow) * (CB->numrows + 1));
    memmove(&CB->row[at + 1], &CB->row[at], sizeof(erow) * (CB->numrows - at));
    for (int j = at + 1; j <= CB->numrows; j++) CB->row[j].idx++;

    CB->row[at].idx = at;
    CB->row[at].size = len;
    CB->row[at].chars = malloc(len + 1);
    memcpy(CB->row[at].chars, s, len);
    CB->row[at].chars[len] = '\0';

    CB->row[at].rsize = 0;
    CB->row[at].render = NULL;
    CB->row[at].hl = NULL;
    CB->row[at].hl_open_comment = 0;
    CB->row[at].hl_open_string = 0;
    CB->row[at].nwrap = 1;
    CB->row[at].wrap = NULL;
    editorUpdateRow(&CB->row[at]);

    if (E.txn != NULL && !E.in_undo) {
        char *text = malloc(len + 1);
        memcpy(text, s, len);
        text[len] = '\0';
        editorUndoPushRecord(UNDO_INSERT_ROW, at, NULL, text);
    }

    CB->numrows++;
}

void editorFreeRow(erow *row) {
    free(row->render);
    free(row->chars);
    free(row->hl);
    free(row->wrap);
}

void editorDelRow(int at) {
    if (at < 0 || at >= CB->numrows) return;

    char *text = NULL;
    if (E.txn != NULL && !E.in_undo) {
        text = malloc(CB->row[at].size + 1);
        memcpy(text, CB->row[at].chars, CB->row[at].size + 1);
    }

    editorFreeRow(&CB->row[at]);
    memmove(&CB->row[at], &CB->row[at + 1], sizeof(erow) * (CB->numrows - at - 1));
    for (int j = at; j < CB->numrows - 1; j++) CB->row[j].idx--;
    CB->numrows--;

    if (text != NULL) editorUndoPushRecord(UNDO_DELETE_ROW, at, text, NULL);
}

void editorRowInsertChar(erow *row, int at, int c) {
    if (at < 0 || at > row->size) at = row->size;
    char *oldtext = editorUndoSnapRow(row);
    row->chars = realloc(row->chars, row->size + 2);
    memmove(&row->chars[at + 1], &row->chars[at], row->size - at + 1);
    row->size++;
    row->chars[at] = c;
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

void editorRowAppendString(erow *row, char *s, size_t len) {
    char *oldtext = editorUndoSnapRow(row);
    row->chars = realloc(row->chars, row->size + len + 1);
    memcpy(&row->chars[row->size], s, len);
    row->size += len;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

/* Delete the whole (possibly multi-byte) character starting at `at`. */
void editorRowDelChar(erow *row, int at) {
    if (at < 0 || at >= row->size) return;
    int n = editorCharLen(row, at);
    char *oldtext = editorUndoSnapRow(row);
    memmove(&row->chars[at], &row->chars[at + n], row->size - at - n + 1);
    row->size -= n;
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

/* Replace a row's whole text, journalled for undo. */
void editorRowSetText(erow *row, const char *s, int len) {
    char *oldtext = editorUndoSnapRow(row);
    char *text = malloc(len + 1);
    memcpy(text, s, len);
    text[len] = '\0';
    free(row->chars);
    row->chars = text;
    row->size = len;
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

/* Move chars[col..) of row `at` onto a new row inserted below it. Used both
   by Enter and by hard-wrapping. */
void editorSplitRowAt(int at, int col) {
    if (at < 0 || at >= CB->numrows) return;
    erow *row = &CB->row[at];
    if (col < 0) col = 0;
    if (col > row->size) col = row->size;

    char *oldtext = editorUndoSnapRow(row);

    int taillen = row->size - col;
    char *tail = malloc(taillen + 1);
    memcpy(tail, &row->chars[col], taillen);
    tail[taillen] = '\0';

    editorInsertRow(at + 1, tail, taillen);
    free(tail);

    row = &CB->row[at]; /* refetch: editorInsertRow may have moved the array */
    row->size = col;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);

    editorUndoRecordRow(&CB->row[at], oldtext);
}
