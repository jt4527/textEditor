/* recovery.c -- Recovery (swap) files for unsaved changes */

#include "kilo.h"

/*** recovery (swap) files ***/

/* While a named buffer has unsaved changes, its text is copied every few
   seconds to a hidden sibling file, .<name>.kilo-swap, and also when kilo is
   killed or its terminal goes away. A clean save or quit removes it. When a
   file with a leftover swap file is opened, kilo offers to restore it. */

static char *editorSwapPath(const char *filename) {
    const char *slash = strrchr(filename, '/');
    const char *base = slash ? slash + 1 : filename;
    int dirlen = slash ? (int)(slash - filename + 1) : 0;
    char *path = malloc(dirlen + 1 + strlen(base) + strlen(".kilo-swap") + 1);
    if (dirlen) memcpy(path, filename, dirlen);
    path[dirlen] = '.';
    strcpy(path + dirlen + 1, base);
    strcat(path, ".kilo-swap");
    return path;
}

static int editorSwapWrite(struct editorBuffer *b) {
    if (b->filename == NULL) return -1;
    char *path = editorSwapPath(b->filename);
    int len;
    char *buf = editorBufferToFileString(b, &len);
    int r = editorWriteFileAtomic(path, buf, len, 0600);
    free(buf);
    free(path);
    b->swap_count = b->change_count;
    b->swap_time = time(NULL);
    return r;
}

void editorSwapRemove(struct editorBuffer *b) {
    if (b->filename == NULL) return;
    char *path = editorSwapPath(b->filename);
    unlink(path);
    free(path);
    b->swap_time = 0;
}

/* Called while idle: refresh the swap file of every buffer with unsaved
   changes (at most every 3 seconds), and remove it once a buffer is back to
   its saved state (for example by undoing all changes). */
void editorSwapTick(void) {
    time_t now = time(NULL);
    for (int i = 0; i < E.numbuffers; i++) {
        struct editorBuffer *b = &E.buf[i];
        if (b->filename == NULL) continue;
        if (editorBufferDirty(b)) {
            if (b->change_count != b->swap_count && now - b->swap_time >= 3)
                editorSwapWrite(b);
        } else if (b->swap_time != 0) {
            editorSwapRemove(b);
        }
    }
}

static char emergency_note[1024];

/* Last-chance save, used when kilo is killed or hits a fatal error: every
   buffer with unsaved changes goes to its swap file, or for an unnamed
   buffer to kilo-recovered-<pid>-<n>.txt in the current directory. */
void editorEmergencySave(void) {
    static int done = 0;
    if (done) return;
    done = 1;
    int noted = 0;
    for (int i = 0; i < E.numbuffers; i++) {
        struct editorBuffer *b = &E.buf[i];
        if (!editorBufferDirty(b)) continue;
        if (b->filename) {
            editorSwapWrite(b);
            noted += snprintf(emergency_note + noted, sizeof(emergency_note) - noted,
                              "kilo: unsaved changes to %s kept for recovery\n",
                              b->filename);
        } else if (b->numrows > 0) {
            char path[64];
            snprintf(path, sizeof(path), "kilo-recovered-%d-%d.txt", (int)getpid(), i + 1);
            int len;
            char *buf = editorBufferToFileString(b, &len);
            if (editorWriteFileAtomic(path, buf, len, 0600) == 0)
                noted += snprintf(emergency_note + noted, sizeof(emergency_note) - noted,
                                  "kilo: unsaved [No Name] buffer saved to %s\n", path);
            free(buf);
        }
        if (noted >= (int)sizeof(emergency_note)) noted = sizeof(emergency_note) - 1;
    }
}

void editorEmergencyReport(void) {
    if (emergency_note[0]) fputs(emergency_note, stderr);
}

/* Read a whole file into memory; NULL if it cannot be read. */
static char *editorSlurp(const char *path, int *len) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    int cap = 4096, n = 0;
    char *buf = malloc(cap);
    size_t r;
    while ((r = fread(buf + n, 1, cap - n, fp)) > 0) {
        n += r;
        if (n == cap) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
    }
    fclose(fp);
    *len = n;
    return buf;
}

/* After opening a file, look for a swap file left by a session that did not
   end cleanly, and offer to bring its contents back. */
void editorCheckSwap(void) {
    if (CB->filename == NULL) return;
    char *path = editorSwapPath(CB->filename);
    int slen;
    char *swap = editorSlurp(path, &slen);
    if (swap == NULL) { free(path); return; }

    int dlen;
    char *disk = editorBufferToFileString(CB, &dlen);
    int same = (dlen == slen && memcmp(disk, swap, dlen) == 0);
    free(disk);
    if (same) {
        unlink(path); /* nothing to recover */
        free(swap);
        free(path);
        return;
    }

    char msg[200];
    snprintf(msg, sizeof(msg),
             "Unsaved changes to %.60s were recovered. (r)estore them, (d)iscard, "
             "or (i)gnore for now?", CB->filename);
    int c = editorConfirm(msg, "rdi");

    if (c == 'r') {
        /* one undo step, so Ctrl-Z goes back to the version on disk */
        editorBeginTransaction(0, 0);
        while (CB->numrows > 0) editorDelRow(CB->numrows - 1);
        int start = 0;
        for (int i = 0; i <= slen; i++) {
            if (i == slen || swap[i] == '\n') {
                if (i == slen && i == start) break; /* trailing newline */
                int l = i - start;
                if (l > 0 && swap[start + l - 1] == '\r') l--;
                editorInsertRow(CB->numrows, &swap[start], l);
                start = i + 1;
            }
        }
        CB->cx = 0;
        CB->cy = 0;
        editorEndTransaction();
        editorSetStatusMessage("Restored unsaved changes -- Ctrl-S to keep them, "
                               "Ctrl-Z to see the saved version");
    } else if (c == 'd') {
        unlink(path);
        editorSetStatusMessage("Discarded the recovered changes");
    } else {
        editorSetStatusMessage("Recovery file kept: %s", path);
    }
    free(swap);
    free(path);
}
