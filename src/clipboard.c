/* clipboard.c -- Selection, copy, cut and paste */

#include "kilo.h"

/*** selection, copy and paste ***/

/* Normalized (top-left first) selection bounds, or 0 if there is none. */
int editorSelectionRange(int *sy1, int *sx1, int *sy2, int *sx2) {
    if (!CB->selecting) return 0;

    int ay = CB->sy, ax = CB->sx;
    int by = CB->cy, bx = CB->cx;
    if (ay > by || (ay == by && ax > bx)) {
        int ty = ay, tx = ax;
        ay = by; ax = bx;
        by = ty; bx = tx;
    }

    if (ay >= CB->numrows) return 0;
    if (by >= CB->numrows) {
        by = CB->numrows - 1;
        bx = CB->row[by].size;
    }
    /* Defensive clamp: undo/redo can leave a stale selection anchor past the
       end of a row whose length has since changed. */
    if (ax > CB->row[ay].size) ax = CB->row[ay].size;
    if (bx > CB->row[by].size) bx = CB->row[by].size;
    if (ay == by && ax >= bx) return 0;

    *sy1 = ay; *sx1 = ax;
    *sy2 = by; *sx2 = bx;
    return 1;
}

/* Render-column range of the selection on one row, for highlighting. */
int editorSelectionRxRange(erow *row, int filerow, int *rx1, int *rx2) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) return 0;
    if (filerow < sy1 || filerow > sy2) return 0;

    int c1 = (filerow == sy1) ? sx1 : 0;
    int c2 = (filerow == sy2) ? sx2 : row->size;
    if (c1 > row->size) c1 = row->size;
    if (c2 > row->size) c2 = row->size;
    if (c1 >= c2) return 0;

    *rx1 = editorRowCxToRx(row, c1);
    *rx2 = editorRowCxToRx(row, c2);
    return *rx1 < *rx2;
}

void editorSetMark(void) {
    CB->sx = CB->cx;
    CB->sy = CB->cy;
    CB->selecting = 1;
}

void editorClearSelection(void) {
    CB->selecting = 0;
    CB->sel_explicit = 0;
    CB->rect = 0;
}

void editorDeleteSelection(void) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        CB->selecting = 0;
        return;
    }

    if (sy1 == sy2) {
        erow *row = &CB->row[sy1];
        char *oldtext = editorUndoSnapRow(row);
        int n = sx2 - sx1;
        memmove(&row->chars[sx1], &row->chars[sx2], row->size - sx2 + 1);
        row->size -= n;
        editorUpdateRow(row);
        editorUndoRecordRow(row, oldtext);
    } else {
        erow *first = &CB->row[sy1];
        erow *last = &CB->row[sy2];
        char *oldtext = editorUndoSnapRow(first);
        int headlen = sx1;
        int taillen = last->size - sx2;

        char *merged = malloc(headlen + taillen + 1);
        memcpy(merged, first->chars, headlen);
        memcpy(&merged[headlen], &last->chars[sx2], taillen);
        merged[headlen + taillen] = '\0';

        free(first->chars);
        first->chars = merged;
        first->size = headlen + taillen;
        editorUpdateRow(first);
        editorUndoRecordRow(&CB->row[sy1], oldtext);

        for (int r = sy2; r > sy1; r--) editorDelRow(r);
    }

    CB->cy = sy1;
    CB->cx = sx1;
    editorClearSelection();
}

/* Ask supporting terminals (kitty, alacritty, wezterm, ...) to put the
   copied text on the system clipboard. Other terminals ignore it. */
void editorOsc52Copy(const char *data, int len) {
    if (len <= 0 || len > 60000) return;

    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    int outlen = ((len + 2) / 3) * 4;
    char *out = malloc(outlen + 1);
    int o = 0;

    for (int i = 0; i < len; i += 3) {
        int n = len - i;
        unsigned int b0 = (unsigned char)data[i];
        unsigned int b1 = (n > 1) ? (unsigned char)data[i + 1] : 0;
        unsigned int b2 = (n > 2) ? (unsigned char)data[i + 2] : 0;
        unsigned int v = (b0 << 16) | (b1 << 8) | b2;
        out[o++] = tbl[(v >> 18) & 63];
        out[o++] = tbl[(v >> 12) & 63];
        out[o++] = (n > 1) ? tbl[(v >> 6) & 63] : '=';
        out[o++] = (n > 2) ? tbl[v & 63] : '=';
    }

    if (write(STDOUT_FILENO, "\x1b]52;c;", 7) == 7 &&
        write(STDOUT_FILENO, out, o) == o) {
        if (write(STDOUT_FILENO, "\x07", 1) != 1) { /* terminal gone */ }
    }
    free(out);
}

void editorCopySelection(void) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        editorSetStatusMessage("No selection");
        return;
    }

    int total = 0;
    for (int r = sy1; r <= sy2; r++) {
        erow *row = &CB->row[r];
        int c1 = (r == sy1) ? sx1 : 0;
        int c2 = (r == sy2) ? sx2 : row->size;
        if (c2 > row->size) c2 = row->size;
        if (c2 > c1) total += c2 - c1;
        if (r < sy2) total++;
    }

    char *buf = malloc(total + 1);
    int p = 0;
    for (int r = sy1; r <= sy2; r++) {
        erow *row = &CB->row[r];
        int c1 = (r == sy1) ? sx1 : 0;
        int c2 = (r == sy2) ? sx2 : row->size;
        if (c2 > row->size) c2 = row->size;
        if (c2 > c1) {
            memcpy(&buf[p], &row->chars[c1], c2 - c1);
            p += c2 - c1;
        }
        if (r < sy2) buf[p++] = '\n';
    }
    buf[total] = '\0';

    free(E.clipboard);
    E.clipboard = buf;
    E.clipboard_len = total;
    E.clipboard_rect = 0;
    editorClipboardRemember(buf, total);

    editorClearSelection();
    if (E.osc52) editorOsc52Copy(buf, total);
    editorSetStatusMessage("Copied %d character%s", total, total == 1 ? "" : "s");
}

/* Insert a block of text at the cursor exactly as given (no auto-indent or
   auto-pairs), replacing any selection. '\n' starts a new line. Works a line
   at a time, so pasting a large block stays fast. */
void editorInsertText(const char *text, int len) {
    if (CB->selecting) editorDeleteSelection();
    if (len <= 0) return;
    if (CB->cy == CB->numrows) editorInsertRow(CB->numrows, "", 0);

    erow *row = &CB->row[CB->cy];
    int cx = CB->cx;
    if (cx > row->size) cx = row->size;

    /* the text after the cursor moves to the end of the inserted block */
    int taillen = row->size - cx;
    char *tail = malloc(taillen + 1);
    memcpy(tail, &row->chars[cx], taillen);
    tail[taillen] = '\0';

    const char *nl = memchr(text, '\n', len);
    int firstlen = nl ? (int)(nl - text) : len;

    if (!nl) {
        /* single line: head + text + tail */
        char *s = malloc(cx + len + taillen + 1);
        memcpy(s, row->chars, cx);
        memcpy(s + cx, text, len);
        memcpy(s + cx + len, tail, taillen);
        editorRowSetText(row, s, cx + len + taillen);
        free(s);
        CB->cx = cx + len;
        free(tail);
        return;
    }

    /* first line: head + text up to the first newline */
    char *s = malloc(cx + firstlen + 1);
    memcpy(s, row->chars, cx);
    memcpy(s + cx, text, firstlen);
    editorRowSetText(row, s, cx + firstlen);
    free(s);

    int y = CB->cy;
    const char *p = nl + 1;
    const char *end = text + len;
    while (1) {
        const char *q = memchr(p, '\n', end - p);
        y++;
        if (!q) {
            /* last line: rest of the text + tail */
            int l = (int)(end - p);
            char *last = malloc(l + taillen + 1);
            memcpy(last, p, l);
            memcpy(last + l, tail, taillen);
            editorInsertRow(y, last, l + taillen);
            free(last);
            CB->cy = y;
            CB->cx = l;
            break;
        }
        editorInsertRow(y, (char *)p, q - p);
        p = q + 1;
    }
    free(tail);
}

/* Copy the selection, then delete it. */
void editorCutSelection(void) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        editorSetStatusMessage("No selection");
        return;
    }
    int sx = CB->sx, sy = CB->sy, explicit = CB->sel_explicit;
    editorCopySelection(); /* clears the selection */
    CB->sx = sx;
    CB->sy = sy;
    CB->selecting = 1;
    CB->sel_explicit = explicit;
    int n = E.clipboard_len;
    editorBeginTransaction(0, 0);
    editorDeleteSelection();
    editorEndTransaction();
    editorSetStatusMessage("Cut %d character%s", n, n == 1 ? "" : "s");
}

void editorPaste(void) {
    if (E.clipboard == NULL || E.clipboard_len == 0) {
        editorSetStatusMessage("Clipboard is empty");
        return;
    }

    if (E.clipboard_rect) {        /* a copied block goes in as a block */
        editorRectPaste();
        return;
    }
    editorInsertText(E.clipboard, E.clipboard_len);

    editorSetStatusMessage("Pasted %d character%s",
                           E.clipboard_len, E.clipboard_len == 1 ? "" : "s");
}

/*** clipboard history (Alt-V after a paste) ***/

/* Every copy and cut is also kept here, newest first. Ctrl-V always pastes
   the newest; pressing Alt-V straight after a paste swaps the pasted text
   for the copy before it, and so on back (like Emacs's M-y). */

#define HISTORY_MAX 30

static char *history[HISTORY_MAX];
static int history_len[HISTORY_MAX];
static int nhistory = 0;

/* The paste that Alt-V may replace: which undo step it was, and the
   selection it replaced (if any), so a swap can replace that too. */
static struct {
    int valid;
    struct editorBuffer *buf;
    struct undoTransaction *txn;
    int idx;                        /* which history entry is pasted */
    int had_sel, sy1, sx1, sy2, sx2;
} last_paste;

void editorClipboardRemember(const char *text, int len) {
    if (nhistory > 0 && history_len[0] == len && !memcmp(history[0], text, len))
        return;                     /* the same as the last copy */
    if (nhistory == HISTORY_MAX) free(history[--nhistory]);
    memmove(&history[1], &history[0], sizeof(char *) * nhistory);
    memmove(&history_len[1], &history_len[0], sizeof(int) * nhistory);
    history[0] = malloc(len + 1);
    memcpy(history[0], text, len);
    history[0][len] = '\0';
    history_len[0] = len;
    nhistory++;
}

static struct undoTransaction *topUndo(void) {
    return CB->undo.count ? CB->undo.items[CB->undo.count - 1] : NULL;
}

/* Ctrl-V: paste the clipboard as one undo step, remembering it for Alt-V. */
void editorPasteTracked(void) {
    int sy1, sx1, sy2, sx2;
    int had_sel = editorSelectionRange(&sy1, &sx1, &sy2, &sx2);
    struct undoTransaction *before = topUndo();
    editorBeginTransaction(0, 0);
    editorPaste();
    editorEndTransaction();
    last_paste.valid = (topUndo() != before && topUndo() != NULL);
    last_paste.buf = CB;
    last_paste.txn = topUndo();
    last_paste.idx = 0;
    last_paste.had_sel = had_sel;
    last_paste.sy1 = sy1; last_paste.sx1 = sx1;
    last_paste.sy2 = sy2; last_paste.sx2 = sx2;
}

/* Any other key ends the chance to swap the paste. */
void editorPasteForget(void) {
    last_paste.valid = 0;
}

/* Alt-V: replace what was just pasted with the copy before it. */
void editorPastePrevious(void) {
    if (!last_paste.valid || last_paste.buf != CB || topUndo() != last_paste.txn) {
        editorSetStatusMessage("Alt-V swaps in earlier copies right after a paste (Ctrl-V)");
        return;
    }
    if (nhistory < 2) {
        editorSetStatusMessage("Only one thing has been copied so far");
        return;
    }
    int idx = (last_paste.idx + 1) % nhistory;

    editorUndo();                   /* take the last paste back out ... */
    editorBeginTransaction(0, 0);   /* ... and put the earlier copy in */
    if (last_paste.had_sel) {
        CB->sy = last_paste.sy1;
        CB->sx = last_paste.sx1;
        CB->cy = last_paste.sy2;
        CB->cx = last_paste.sx2;
        CB->selecting = 1;
        editorDeleteSelection();
    } else {
        editorClearSelection();
    }
    editorInsertText(history[idx], history_len[idx]);
    editorEndTransaction();

    last_paste.txn = topUndo();
    last_paste.idx = idx;
    editorSetStatusMessage("Earlier copy %d of %d (Alt-V again for the one before)",
                           idx + 1, nhistory);
}
