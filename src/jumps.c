/* jumps.c -- Jump back (Alt-,) and forward (Alt-.) between places */

#include "kilo.h"

/* Before a jump -- a search, Ctrl-G, opening a file or a search result,
   switching buffer, Ctrl-Home/End -- the place being left is recorded.
   Alt-, goes back through those places (across files), Alt-. forward
   again, like a web browser's back and forward. */

#define MAX_JUMPS 64

struct jump {
    char *file;
    int cy, cx;
};

static struct jump jumps[MAX_JUMPS];
static int njumps = 0;
static int pos = 0;      /* where "back" goes next is pos - 1 */

static int samePlace(struct jump *j, const char *file, int cy) {
    return j->file && !strcmp(j->file, file) && j->cy == cy;
}

static void push(const char *file, int cy, int cx) {
    if (njumps > 0 && samePlace(&jumps[njumps - 1], file, cy)) {
        jumps[njumps - 1].cx = cx;
        return;
    }
    if (njumps == MAX_JUMPS) {             /* forget the oldest */
        free(jumps[0].file);
        memmove(&jumps[0], &jumps[1], sizeof(struct jump) * (MAX_JUMPS - 1));
        njumps--;
    }
    jumps[njumps].file = strdup(file);
    jumps[njumps].cy = cy;
    jumps[njumps].cx = cx;
    njumps++;
}

/* Record the current place, about to be left by a jump. */
void editorJumpRecord(void) {
    if (!CB->filename) return;
    while (njumps > pos) free(jumps[--njumps].file);   /* no more "forward" */
    push(CB->filename, CB->cy, CB->cx);
    pos = njumps;
}

/* Record a given place in the current buffer (e.g. where a search began). */
void editorJumpRecordAt(int cy, int cx) {
    int y = CB->cy, x = CB->cx;
    CB->cy = cy;
    CB->cx = cx;
    editorJumpRecord();
    CB->cy = y;
    CB->cx = x;
}

static void go(struct jump *j) {
    if (!CB->filename || strcmp(CB->filename, j->file) != 0) editorAddBuffer(j->file);
    if (!CB->filename || strcmp(CB->filename, j->file) != 0) return;  /* couldn't */
    CB->cy = j->cy > CB->numrows ? CB->numrows : j->cy;
    CB->cx = (CB->cy < CB->numrows && j->cx > CB->row[CB->cy].size)
                 ? CB->row[CB->cy].size : j->cx;
    if (CB->cy >= CB->numrows) CB->cx = 0;
    editorClearSelection();
    E.scroll_center = 1;
}

void editorJumpBack(void) {
    if (pos == njumps && CB->filename) {
        /* leaving the newest place: keep it, so forward comes back here */
        push(CB->filename, CB->cy, CB->cx);
        pos = njumps - 1;
    }
    if (pos <= 0) {
        editorSetStatusMessage("No earlier place to go back to");
        return;
    }
    pos--;
    go(&jumps[pos]);
    editorSetStatusMessage("Back to %s:%d (Alt-. goes forward again)",
                           jumps[pos].file, jumps[pos].cy + 1);
}

void editorJumpForward(void) {
    if (pos + 1 >= njumps) {
        editorSetStatusMessage("No later place to go forward to");
        return;
    }
    pos++;
    go(&jumps[pos]);
    editorSetStatusMessage("Forward to %s:%d", jumps[pos].file, jumps[pos].cy + 1);
}
