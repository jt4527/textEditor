/* buffers.c -- Multiple buffers */

#include "kilo.h"

/*** multiple buffers ***/

void editorAddBuffer(char *filename) {
    /* already open? just switch to it */
    if (filename) {
        char want[PATH_MAX], have[PATH_MAX];
        int known = realpath(filename, want) != NULL;
        for (int i = 0; i < E.numbuffers; i++) {
            const char *f = E.buf[i].filename;
            if (!f) continue;
            if (!strcmp(f, filename) ||
                (known && realpath(f, have) && !strcmp(want, have))) {
                E.active = i;
                editorSetStatusMessage("Already open as buffer %d", i + 1);
                return;
            }
        }
        /* the current buffer is empty and unnamed (e.g. kilo was started
           without a file): use it rather than leaving it lying around */
        if (CB->filename == NULL && CB->numrows == 0 && !editorBufferDirty(CB) &&
            CB->undo.count == 0) {
            editorOpen(filename);
            return;
        }
    }
    E.buf = realloc(E.buf, sizeof(struct editorBuffer) * (E.numbuffers + 1));
    E.numbuffers++;
    E.active = E.numbuffers - 1;
    memset(&E.buf[E.active], 0, sizeof(struct editorBuffer));
    E.buf[E.active].wrap_cols = editor_wrap_cols; /* rows get wrapped for this */

    if (filename) editorOpen(filename);
}

void editorCloseBuffer(void) {
    if (editorBufferDirty(CB)) {
        editorSetStatusMessage("Buffer has unsaved changes -- save it first (Ctrl-S)");
        return;
    }

    editorSwapRemove(CB);
    editorPlaceRemember(CB);
    for (int i = 0; i < CB->numrows; i++) editorFreeRow(&CB->row[i]);
    free(CB->row);
    free(CB->filename);
    editorFreeBufferUndo(CB);

    if (E.numbuffers == 1) {
        memset(CB, 0, sizeof(struct editorBuffer));
        editorSetStatusMessage("Buffer cleared");
        return;
    }

    int idx = E.active;
    memmove(&E.buf[idx], &E.buf[idx + 1],
            sizeof(struct editorBuffer) * (E.numbuffers - idx - 1));
    E.numbuffers--;
    if (E.active >= E.numbuffers) E.active = E.numbuffers - 1;
    editorSplitBufferClosed(idx);
    editorSetStatusMessage("Closed buffer %d", idx + 1);
}
