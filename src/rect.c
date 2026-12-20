/* rect.c -- Column (rectangle) editing */

#include "kilo.h"

/* Alt-Shift-arrows (or Alt-drag with the mouse) select a block of screen
   columns across several lines; it may reach past the end of short lines.
   Typing then goes onto every line of the block at once, Backspace/Delete
   work on every line, and Ctrl-C / Ctrl-X / Ctrl-V copy, cut and paste the
   block as a block. Esc, or any ordinary key, goes back to normal editing.

   Columns are screen columns (a tab or a wide character counts for what it
   takes on screen), so the block lines up with what you see. */

#define RECT_MAX_COL 10000

/* Where screen column `col` falls in a row: the byte offset of the first
   character starting at or after it (row->size past the end), and in
   *at_col that character's column (or the row's width). */
static int colToCx(erow *row, int col, int *at_col) {
    int c = 0, cx = 0;
    while (cx < row->size && c < col) {
        if (row->chars[cx] == '\t') {
            c += E.tab_stop - (c % E.tab_stop);
            cx++;
        } else {
            int cp;
            int l = utf8_decode(&row->chars[cx], row->size - cx, &cp);
            c += utf8_width(cp);
            cx += l;
        }
    }
    if (at_col) *at_col = c;
    return cx;
}

/* Screen width of text that starts at screen column `col` (tabs depend on
   where they are). */
static int editorStrWidthTabs(const char *s, int len, int col) {
    int c = col;
    for (int i = 0; i < len;) {
        if (s[i] == '\t') {
            c += E.tab_stop - (c % E.tab_stop);
            i++;
        } else {
            int cp;
            i += utf8_decode(&s[i], len - i, &cp);
            c += utf8_width(cp);
        }
    }
    return c - col;
}

static int charLen(erow *row, int cx) {
    if (row->chars[cx] == '\t') return 1;
    int cp;
    return utf8_decode(&row->chars[cx], row->size - cx, &cp);
}

int editorRectActive(void) {
    return CB->rect;
}

static void bounds(int *y1, int *y2, int *x1, int *x2) {
    *y1 = CB->rect_ay < CB->cy ? CB->rect_ay : CB->cy;
    *y2 = CB->rect_ay < CB->cy ? CB->cy : CB->rect_ay;
    *x1 = CB->rect_acol < CB->rect_ccol ? CB->rect_acol : CB->rect_ccol;
    *x2 = CB->rect_acol < CB->rect_ccol ? CB->rect_ccol : CB->rect_acol;
    if (*y2 >= CB->numrows) *y2 = CB->numrows - 1;
}

/* For drawing: the render range of the block on this row. */
int editorRectRxRange(erow *row, int filerow, int *rx1, int *rx2) {
    if (!CB->rect) return 0;
    int y1, y2, x1, x2;
    bounds(&y1, &y2, &x1, &x2);
    if (filerow < y1 || filerow > y2) return 0;
    if (x1 == x2) x2 = x1 + 1;          /* a thin block: show the column */
    int a = colToCx(row, x1, NULL), b = colToCx(row, x2, NULL);
    if (a >= b) return 0;
    *rx1 = editorRowCxToRx(row, a);
    *rx2 = editorRowCxToRx(row, b);
    return *rx1 < *rx2;
}

/* The cursor's screen column in block mode (it may be past the line end). */
int editorRectCursorCol(int *col) {
    if (!CB->rect) return 0;
    *col = CB->rect_ccol;
    return 1;
}

static void placeCursor(void) {
    if (CB->cy >= CB->numrows) {
        CB->cx = 0;
        return;
    }
    CB->cx = colToCx(&CB->row[CB->cy], CB->rect_ccol, NULL);
}

void editorRectExit(void) {
    CB->rect = 0;
}

static void begin(void) {
    if (CB->rect) return;
    int col = 0;
    if (CB->cy < CB->numrows) col = editorRowCxToCol(&CB->row[CB->cy], CB->cx);
    editorClearSelection();
    CB->rect = 1;
    CB->rect_ay = CB->cy;
    CB->rect_acol = col;
    CB->rect_ccol = col;
}

/* Start a block at (y1, col1) and stretch it to (y2, col2): Alt-drag. */
void editorRectMouse(int start, int y, int col) {
    if (y >= CB->numrows) y = CB->numrows ? CB->numrows - 1 : 0;
    if (col < 0) col = 0;
    if (col > RECT_MAX_COL) col = RECT_MAX_COL;
    if (start) {
        editorClearSelection();
        CB->rect = 1;
        CB->rect_ay = y;
        CB->rect_acol = col;
    }
    if (!CB->rect) return;
    CB->cy = y;
    CB->rect_ccol = col;
    placeCursor();
}

/* Alt-Shift-arrows */
static void extend(int key) {
    if (CB->numrows == 0) return;
    begin();
    if (key == ALT_SHIFT_ARROW_UP && CB->cy > 0) CB->cy--;
    else if (key == ALT_SHIFT_ARROW_DOWN && CB->cy < CB->numrows - 1) CB->cy++;
    else if (key == ALT_SHIFT_ARROW_LEFT && CB->rect_ccol > 0) CB->rect_ccol--;
    else if (key == ALT_SHIFT_ARROW_RIGHT && CB->rect_ccol < RECT_MAX_COL) CB->rect_ccol++;
    placeCursor();
}

/* Remove the characters starting in columns [x1, x2) of a row. */
static void deleteCols(erow *row, int x1, int x2) {
    int a = colToCx(row, x1, NULL), b = colToCx(row, x2, NULL);
    if (a >= b) return;
    char *s = malloc(row->size - (b - a) + 1);
    memcpy(s, row->chars, a);
    memcpy(s + a, row->chars + b, row->size - b);
    editorRowSetText(row, s, row->size - (b - a));
    free(s);
}

/* Put text at column x of a row, padding a short row with spaces. */
static void insertAt(erow *row, int x, const char *text, int len) {
    int at;
    int cx = colToCx(row, x, &at);
    int pad = (cx == row->size && at < x) ? x - at : 0;
    char *s = malloc(row->size + pad + len + 1);
    memcpy(s, row->chars, cx);
    memset(s + cx, ' ', pad);
    memcpy(s + cx + pad, text, len);
    memcpy(s + cx + pad + len, row->chars + cx, row->size - cx);
    editorRowSetText(row, s, row->size + pad + len);
    free(s);
}

static void collapseTo(int col) {
    CB->rect_acol = CB->rect_ccol = col;
    placeCursor();
}

static void typeText(const char *text, int len, int width) {
    int y1, y2, x1, x2;
    bounds(&y1, &y2, &x1, &x2);
    editorBeginTransaction(0, 0);
    for (int y = y1; y <= y2; y++) {
        deleteCols(&CB->row[y], x1, x2);
        insertAt(&CB->row[y], x1, text, len);
    }
    editorEndTransaction();
    collapseTo(x1 + width);
}

static void deleteBlock(void) {
    int y1, y2, x1, x2;
    bounds(&y1, &y2, &x1, &x2);
    editorBeginTransaction(0, 0);
    for (int y = y1; y <= y2; y++) deleteCols(&CB->row[y], x1, x2);
    editorEndTransaction();
    collapseTo(x1);
}

/* Backspace (back = 1) or Delete with a zero-width block: one column on
   every line that reaches it. */
static void deleteColumn(int back) {
    int y1, y2, x1, x2;
    bounds(&y1, &y2, &x1, &x2);
    if (back && x1 == 0) return;
    editorBeginTransaction(0, 0);
    for (int y = y1; y <= y2; y++) {
        erow *row = &CB->row[y];
        int at;
        int cx = colToCx(row, x1, &at);
        if (back) {
            if (at > x1 || cx == 0) cx = colToCx(row, x1 - 1, NULL);  /* inside a wide char */
            else if (cx == row->size && at < x1) continue;             /* short line */
            else {
                cx--;
                while (cx > 0 && utf8_is_cont(row->chars[cx])) cx--;
            }
            if (cx >= row->size) continue;
            int l = charLen(row, cx);
            char *s = malloc(row->size);
            memcpy(s, row->chars, cx);
            memcpy(s + cx, row->chars + cx + l, row->size - cx - l);
            editorRowSetText(row, s, row->size - l);
            free(s);
        } else {
            if (cx >= row->size) continue;
            int l = charLen(row, cx);
            char *s = malloc(row->size);
            memcpy(s, row->chars, cx);
            memcpy(s + cx, row->chars + cx + l, row->size - cx - l);
            editorRowSetText(row, s, row->size - l);
            free(s);
        }
    }
    editorEndTransaction();
    collapseTo(back ? x1 - 1 : x1);
}

/* The block as lines, each padded to the block's width. */
static void copyBlock(void) {
    int y1, y2, x1, x2;
    bounds(&y1, &y2, &x1, &x2);
    struct abuf ab = ABUF_INIT;
    for (int y = y1; y <= y2; y++) {
        erow *row = &CB->row[y];
        int ac, bc;
        int a = colToCx(row, x1, &ac), b = colToCx(row, x2, &bc);
        if (a < b) abAppend(&ab, row->chars + a, b - a);
        int w = (a < b) ? editorStrWidthTabs(row->chars + a, b - a, ac) : 0;
        for (; w < x2 - x1; w++) abAppend(&ab, " ", 1);
        if (y < y2) abAppend(&ab, "\n", 1);
    }
    abAppend(&ab, "", 1);                /* NUL-terminate */
    free(E.clipboard);
    E.clipboard = ab.b;                  /* the buffer becomes the clipboard */
    E.clipboard_len = ab.len - 1;
    E.clipboard_rect = 1;
    editorClipboardRemember(E.clipboard, E.clipboard_len);
    if (E.osc52) editorOsc52Copy(E.clipboard, E.clipboard_len);
}

/* Paste a copied block with its top-left corner at the cursor; lines are
   added at the end of the file if needed. */
void editorRectPaste(void) {
    int col = 0;
    if (CB->rect) {
        int y1, y2, x1, x2;
        bounds(&y1, &y2, &x1, &x2);
        if (x1 < x2) deleteBlock();
        CB->cy = y1;
        col = x1;
        CB->rect = 0;
    } else if (CB->cy < CB->numrows) {
        if (CB->selecting) editorDeleteSelection();
        col = editorRowCxToCol(&CB->row[CB->cy], CB->cx);
    }
    editorBeginTransaction(0, 0);
    const char *p = E.clipboard, *end = E.clipboard + E.clipboard_len;
    int y = CB->cy, lastw = 0;
    while (p <= end) {
        const char *q = memchr(p, '\n', end - p);
        if (!q) q = end;
        if (y >= CB->numrows) editorInsertRow(CB->numrows, "", 0);
        insertAt(&CB->row[y], col, p, (int)(q - p));
        lastw = editorStrWidthTabs(p, (int)(q - p), col);
        p = q + 1;
        y++;
    }
    editorEndTransaction();
    int n = y - CB->cy;
    CB->cy = y - 1;
    CB->cx = colToCx(&CB->row[CB->cy], col + lastw, NULL);
    editorSetStatusMessage("Pasted a block of %d line%s", n, n == 1 ? "" : "s");
}

/* Called first for every key while a block is selected. Returns 1 if the
   key was handled; otherwise the block is dropped and the key does what it
   normally does. */
int editorRectKey(int c) {
    switch (c) {
        case ALT_SHIFT_ARROW_UP:
        case ALT_SHIFT_ARROW_DOWN:
        case ALT_SHIFT_ARROW_LEFT:
        case ALT_SHIFT_ARROW_RIGHT:
            extend(c);
            return 1;
    }
    if (!CB->rect) return 0;

    int y1, y2, x1, x2;
    bounds(&y1, &y2, &x1, &x2);
    if (c == '\x1b') {
        CB->rect = 0;
        return 1;
    } else if (c == BACKSPACE || c == CTRL_KEY('h')) {
        if (x1 < x2) deleteBlock();
        else deleteColumn(1);
        return 1;
    } else if (c == DEL_KEY) {
        if (x1 < x2) deleteBlock();
        else deleteColumn(0);
        return 1;
    } else if (c == CTRL_KEY('c') || c == CTRL_KEY('x')) {
        copyBlock();
        if (c == CTRL_KEY('x')) deleteBlock();
        /* back to normal editing at the block's top-left corner */
        CB->cy = y1;
        CB->rect_ccol = x1;
        placeCursor();
        CB->rect = 0;
        editorSetStatusMessage("%s a block of %d x %d", c == CTRL_KEY('x') ? "Cut" : "Copied",
                               y2 - y1 + 1, x2 - x1);
        return 1;
    } else if (c == CTRL_KEY('v')) {
        if (E.clipboard_rect && E.clipboard) {
            editorRectPaste();
        } else if (E.clipboard) {
            /* ordinary text: the same text on every line of the block */
            const char *nl = memchr(E.clipboard, '\n', E.clipboard_len);
            int len = nl ? (int)(nl - E.clipboard) : E.clipboard_len;
            typeText(E.clipboard, len, editorStrWidthTabs(E.clipboard, len, x1));
        }
        return 1;
    } else if (c == '\t') {
        int n = E.tab_stop - (x1 % E.tab_stop);
        char sp[64];
        if (n > (int)sizeof(sp)) n = sizeof(sp);
        memset(sp, ' ', n);
        typeText(sp, n, n);
        return 1;
    } else if (c >= 0xC0 && c < 0xF8) {
        char u[4];
        int n = editorReadUtf8Rest(c, u);
        int cp;
        utf8_decode(u, n, &cp);
        int w = utf8_width(cp);
        typeText(u, n, w);
        return 1;
    } else if (c >= 32 && c < 127) {
        char ch = (char)c;
        typeText(&ch, 1, 1);
        return 1;
    } else if (c == MOUSE_EVENT) {
        return 0;               /* editorHandleMouse decides */
    }
    CB->rect = 0;               /* any other key: back to normal editing */
    return 0;
}
