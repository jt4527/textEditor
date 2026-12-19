/* split.c -- Two panes side by side */

#include "kilo.h"

/* With the screen split, each pane shows a buffer: two different files, or
   the same file twice with separate cursors and scroll positions. The
   active pane works exactly like the unsplit editor: its view lives in its
   buffer (CB->cx, CB->rowoff, ...). The other pane's view is parked in a
   paneView and swapped in only while that pane is drawn. */

struct paneView {
    int cx, cy, rowoff, coloff, segoff;
    int want_col, want_valid;
    int sx, sy, selecting, sel_explicit;
};

struct pane {
    int buf;               /* index into E.buf */
    struct paneView v;
};

static struct pane panes[2];
static int split_on = 0;
static int active_pane = 0;

int editorSplitOn(void) { return split_on; }
int editorSplitActive(void) { return active_pane; }

/* Width of each pane; the column between them holds the divider. */
int editorSplitPaneWidth(void) {
    int w = (E.screencols - 1) / 2;
    return w < 1 ? 1 : w;
}

int editorSplitPaneX(int p) {
    return p == 0 ? 0 : editorSplitPaneWidth() + 1;
}

/* Which pane is screen column x in: 0, 1, or -1 for the divider. */
int editorSplitPaneAt(int x) {
    if (!split_on) return 0;
    int w = editorSplitPaneWidth();
    if (x < w) return 0;
    if (x == w) return -1;
    return 1;
}

static void viewSave(struct editorBuffer *b, struct paneView *v) {
    v->cx = b->cx; v->cy = b->cy;
    v->rowoff = b->rowoff; v->coloff = b->coloff; v->segoff = b->segoff;
    v->want_col = b->want_col; v->want_valid = b->want_valid;
    v->sx = b->sx; v->sy = b->sy;
    v->selecting = b->selecting; v->sel_explicit = b->sel_explicit;
}

/* Load a parked view into its buffer, clamped in case the other pane has
   since edited the same buffer and shortened it. */
static void viewLoad(struct editorBuffer *b, const struct paneView *v) {
    b->cx = v->cx; b->cy = v->cy;
    b->rowoff = v->rowoff; b->coloff = v->coloff; b->segoff = v->segoff;
    b->want_col = v->want_col; b->want_valid = v->want_valid;
    b->sx = v->sx; b->sy = v->sy;
    b->selecting = v->selecting; b->sel_explicit = v->sel_explicit;

    if (b->cy > b->numrows) b->cy = b->numrows;
    if (b->cy < b->numrows && b->cx > b->row[b->cy].size) b->cx = b->row[b->cy].size;
    if (b->cy == b->numrows) b->cx = 0;
    if (b->sy >= b->numrows) b->selecting = 0;
    if (b->rowoff > b->numrows) { b->rowoff = b->numrows; b->segoff = 0; }
}

/* Swap the views: park the active one, bring in pane p's. */
static void enterPane(int p) {
    panes[active_pane].buf = E.active;
    viewSave(CB, &panes[active_pane].v);
    E.active = panes[p].buf;
    viewLoad(CB, &panes[p].v);
}

/* Lay out the active pane (gutter, wrap width) for its width, so input
   handling between redraws sees the right numbers. */
void editorLayoutActive(void) {
    int full = E.screencols;
    if (split_on) E.screencols = editorSplitPaneWidth();
    editorPrepareLayout();
    E.screencols = full;
}

void editorSplitToggle(void) {
    if (!split_on) {
        panes[0].buf = E.active;
        viewSave(CB, &panes[0].v);
        panes[1] = panes[0];
        split_on = 1;
        active_pane = 1;
        editorSetStatusMessage("Split: Alt-Left/Right or F6 switch panes, "
                               "Ctrl-O opens a file here, Alt-\\ unsplits");
    } else {
        split_on = 0;
        active_pane = 0;
        editorSetStatusMessage("Unsplit");
    }
    editorLayoutActive();
}

/* Make pane p (0 left, 1 right) the active one. */
void editorSplitFocus(int p) {
    if (!split_on || p == active_pane || p < 0 || p > 1) return;
    int old = active_pane;
    panes[old].buf = E.active;
    viewSave(CB, &panes[old].v);
    active_pane = p;
    E.active = panes[p].buf;
    viewLoad(CB, &panes[p].v);
    editorLayoutActive();
}

/* After buffer `idx` was closed (and E.active moved): keep the other pane
   pointing at the right buffer. */
void editorSplitBufferClosed(int idx) {
    if (!split_on) return;
    int other = 1 - active_pane;
    if (panes[other].buf == idx) {
        panes[other].buf = E.active;
        viewSave(CB, &panes[other].v);
    } else if (panes[other].buf > idx) {
        panes[other].buf--;
    }
    if (panes[other].buf >= E.numbuffers) panes[other].buf = E.numbuffers - 1;
}

/* Draw the inactive pane's lines into `lines` (screenrows + 1 of them,
   the last being its status bar). Called by editorRefreshScreen with
   E.screencols already set to the pane width. */
void editorSplitDrawOther(struct abuf *lines) {
    int other = 1 - active_pane;
    enterPane(other);
    editorDrawPane(lines, 0, NULL, NULL);
    viewSave(CB, &panes[other].v);       /* keep its scroll position */
    /* back to the active pane */
    panes[other].buf = E.active;
    E.active = panes[active_pane].buf;
    viewLoad(CB, &panes[active_pane].v);
}
