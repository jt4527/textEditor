/* fileio.c -- Reading and writing files */

#include "kilo.h"

/*** file i/o ***/

char *editorRowsToString(int *buflen) {
    int totlen = 0;
    int j;
    for (j = 0; j < CB->numrows; j++)
        totlen += CB->row[j].size + 1;
    *buflen = totlen;

    char *buf = malloc(totlen + 1);
    char *p = buf;
    for (j = 0; j < CB->numrows; j++) {
        memcpy(p, CB->row[j].chars, CB->row[j].size);
        p += CB->row[j].size;
        *p = '\n';
        p++;
    }

    return buf;
}


/* The buffer's text as it should be written to disk: with the line endings
   and final newline (or lack of one) the file had when it was opened. */
char *editorBufferToFileString(struct editorBuffer *b, int *buflen) {
    const char *eol = b->crlf ? "\r\n" : "\n";
    int eollen = b->crlf ? 2 : 1;
    long totlen = 0;
    for (int j = 0; j < b->numrows; j++) totlen += b->row[j].size + eollen;
    if (b->no_eol && b->numrows > 0) totlen -= eollen;

    char *buf = malloc(totlen + 1);
    char *p = buf;
    for (int j = 0; j < b->numrows; j++) {
        memcpy(p, b->row[j].chars, b->row[j].size);
        p += b->row[j].size;
        if (j < b->numrows - 1 || !b->no_eol) {
            memcpy(p, eol, eollen);
            p += eollen;
        }
    }
    *p = '\0';
    *buflen = (int)totlen;
    return buf;
}

/* Write a whole file so that a crash or full disk can never leave it half
   written: write a temporary file next to it, flush it to disk, then rename
   it over the original in one step. The original's permissions are kept;
   a new file gets `newmode` (minus the umask). A symlink is followed, so
   the file it points at is updated rather than the link being replaced.
   Returns 0, or -1 with errno set. */
int editorWriteFileAtomic(const char *path, const char *buf, int len,
                          mode_t newmode) {
    char target[PATH_MAX];
    if (realpath(path, target) == NULL) {
        if (errno != ENOENT) return -1;
        snprintf(target, sizeof(target), "%s", path); /* new file */
    }

    struct stat st;
    int exists = (stat(target, &st) == 0);

    const char *slash = strrchr(target, '/');
    int dirlen = slash ? (int)(slash - target + 1) : 0;
    char tmp[PATH_MAX + 32];
    snprintf(tmp, sizeof(tmp), "%.*s.%s.kilo-tmp-XXXXXX", dirlen, target,
             slash ? slash + 1 : target);

    int fd = mkstemp(tmp);
    if (fd == -1) {
        if (errno != EACCES && errno != EROFS && errno != EPERM) return -1;
        /* Can't create files in the directory, but the file itself may be
           writable: fall back to overwriting it in place. */
        fd = open(target, O_WRONLY | O_CREAT | O_TRUNC, newmode);
        if (fd == -1) return -1;
        int ok = (write(fd, buf, len) == len) && fsync(fd) == 0;
        int saved = errno;
        if (close(fd) != 0) ok = 0;
        errno = saved;
        return ok ? 0 : -1;
    }

    if (exists) {
        fchmod(fd, st.st_mode & 07777);
        if (fchown(fd, st.st_uid, st.st_gid) != 0) { /* best effort */ }
    } else {
        mode_t mask = umask(0);
        umask(mask);
        fchmod(fd, newmode & ~mask);
    }

    int ok = 1;
    const char *p = buf;
    int left = len;
    while (left > 0) {
        ssize_t w = write(fd, p, left);
        if (w < 0) {
            if (errno == EINTR) continue;
            ok = 0;
            break;
        }
        p += w;
        left -= w;
    }
    if (ok && fsync(fd) != 0) ok = 0;
    int saved = errno;
    if (close(fd) != 0 && ok) { ok = 0; saved = errno; }
    if (ok && rename(tmp, target) != 0) { ok = 0; saved = errno; }
    if (!ok) {
        unlink(tmp);
        errno = saved;
        return -1;
    }
    return 0;
}

/* Remember the file's modification time and size, to notice later if
   something else changes it. */
static void editorRecordDiskState(struct editorBuffer *b) {
    struct stat st;
    b->have_stat = 0;
    if (b->filename && stat(b->filename, &st) == 0) {
        b->disk_mtime = st.st_mtim;
        b->disk_size = st.st_size;
        b->have_stat = 1;
    }
}

/* Has the file on disk changed since we opened or last saved it? */
static int editorDiskChanged(struct editorBuffer *b) {
    struct stat st;
    if (!b->filename || !b->have_stat) return 0;
    if (stat(b->filename, &st) != 0) return 0; /* deleted: saving recreates */
    return st.st_mtim.tv_sec != b->disk_mtime.tv_sec ||
           st.st_mtim.tv_nsec != b->disk_mtime.tv_nsec ||
           st.st_size != b->disk_size;
}

/*** open and save ***/

/* Open a file into the current buffer, which must be empty. A file that does
   not exist yet simply becomes a new unsaved file with that name. */
/* A file's lines, read into memory. */
struct fileLines {
    char **line;
    int *len;
    int n;
    int crlf;      /* lines ended in \r\n */
    int no_eol;    /* the last line had no newline */
};

static void freeFileLines(struct fileLines *fl) {
    for (int i = 0; i < fl->n; i++) free(fl->line[i]);
    free(fl->line);
    free(fl->len);
    memset(fl, 0, sizeof(*fl));
}

/* Read a text file line by line, noting its line endings. Returns 0, or
   -1 with errno set if it can't be opened. */
static int readFileLines(const char *path, struct fileLines *fl) {
    memset(fl, 0, sizeof(*fl));
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;

    char *line = NULL;
    size_t linecap = 0;
    ssize_t linelen;
    int cap = 0, nl_lines = 0, crlf_lines = 0, last_had_nl = 1;
    while ((linelen = getline(&line, &linecap, fp)) != -1) {
        last_had_nl = (linelen > 0 && line[linelen - 1] == '\n');
        if (last_had_nl) {
            nl_lines++;
            if (linelen > 1 && line[linelen - 2] == '\r') crlf_lines++;
        }
        while (linelen > 0 && (line[linelen - 1] == '\n' || line[linelen - 1] == '\r'))
            linelen--;
        if (fl->n == cap) {
            cap = cap ? cap * 2 : 256;
            fl->line = realloc(fl->line, sizeof(char *) * cap);
            fl->len = realloc(fl->len, sizeof(int) * cap);
        }
        fl->line[fl->n] = malloc(linelen + 1);
        memcpy(fl->line[fl->n], line, linelen);
        fl->line[fl->n][linelen] = '\0';
        fl->len[fl->n] = (int)linelen;
        fl->n++;
    }
    free(line);
    fclose(fp);
    fl->crlf = (crlf_lines > 0 && crlf_lines * 2 >= nl_lines);
    fl->no_eol = (fl->n > 0 && !last_had_nl);
    return 0;
}

/* Open a file into the current buffer, which must be empty. A file that does
   not exist yet simply becomes a new unsaved file with that name. */
void editorOpen(char *filename) {
    struct stat st;
    if (stat(filename, &st) == 0 && S_ISDIR(st.st_mode)) {
        editorSetStatusMessage("%s is a directory", filename);
        return;
    }

    free(CB->filename);
    CB->filename = strdup(filename);

    editorSelectSyntaxHighlight();

    struct fileLines fl;
    if (readFileLines(filename, &fl) != 0) {
        if (errno == ENOENT)
            editorSetStatusMessage("New file: %s", filename);
        else
            editorSetStatusMessage("Can't open %s: %s", filename, strerror(errno));
        return;
    }
    for (int i = 0; i < fl.n; i++) editorInsertRow(CB->numrows, fl.line[i], fl.len[i]);
    CB->crlf = fl.crlf;
    CB->no_eol = fl.no_eol;
    freeFileLines(&fl);
    if (CB->syntax == NULL) editorSelectSyntaxHighlight(); /* "#!" line? */
    editorRecordDiskState(CB);

    editorFreeBufferUndo(CB);
    CB->undo_seq = 0;
    CB->save_seq = 0;
    editorLoadHistory(filename);
    editorRecentAdd(filename);
    editorCheckSwap();
    editorPlaceRestore();
}

/*** reloading files changed on disk ***/

/* Replace a buffer's text with what is on disk now, as one undo step (so
   Ctrl-Z brings back what was there), leaving the buffer counted as saved.
   Only the lines that differ are replaced, and the cursor stays on the
   same line. Returns 1 if the text changed, 0 if not, -1 on error. */
int editorReloadBuffer(int idx) {
    struct editorBuffer *b = &E.buf[idx];
    if (!b->filename) return -1;
    struct fileLines fl;
    if (readFileLines(b->filename, &fl) != 0) return -1;

    int saved_active = E.active;
    E.active = idx;   /* the row functions work on CB */

    /* lines that are the same at the start and at the end */
    int pre = 0;
    while (pre < CB->numrows && pre < fl.n && CB->row[pre].size == fl.len[pre] &&
           !memcmp(CB->row[pre].chars, fl.line[pre], fl.len[pre]))
        pre++;
    int suf = 0;
    while (suf < CB->numrows - pre && suf < fl.n - pre) {
        erow *r = &CB->row[CB->numrows - 1 - suf];
        int k = fl.n - 1 - suf;
        if (r->size != fl.len[k] || memcmp(r->chars, fl.line[k], fl.len[k])) break;
        suf++;
    }

    int changed = (pre < CB->numrows - suf) || (pre < fl.n - suf);
    if (changed) {
        int cy = CB->cy, cx = CB->cx;
        editorClearSelection();
        editorBeginTransaction(0, 0);
        for (int y = CB->numrows - suf - 1; y >= pre; y--) editorDelRow(y);
        for (int k = pre; k < fl.n - suf; k++) editorInsertRow(k, fl.line[k], fl.len[k]);
        /* the cursor stays on the same line, as far as it still exists */
        CB->cy = cy > CB->numrows ? CB->numrows : cy;
        CB->cx = (CB->cy < CB->numrows && cx > CB->row[CB->cy].size)
                     ? CB->row[CB->cy].size : cx;
        if (CB->cy >= CB->numrows) CB->cx = 0;
        editorEndTransaction();
    }
    CB->save_seq = CB->undo_seq;   /* the buffer now matches the file */
    CB->crlf = fl.crlf;
    CB->no_eol = fl.no_eol;
    editorRecordDiskState(CB);
    editorSwapRemove(CB);
    CB->disk_warned = 0;
    freeFileLines(&fl);
    /* new rows were wrapped for the active pane's width; if this buffer is
       elsewhere (the other split pane), have its wrapping redone when drawn */
    if (idx != saved_active) CB->wrap_cols = -1;

    E.active = saved_active;
    return changed;
}

/* F5: reload the current file from disk. */
void editorReloadCurrent(void) {
    if (!CB->filename) {
        editorSetStatusMessage("Nothing to reload: this buffer has no file");
        return;
    }
    int dirty = editorBufferDirty(CB);
    int r = editorReloadBuffer(E.active);
    if (r < 0)
        editorSetStatusMessage("Can't reload %s: %s", CB->filename, strerror(errno));
    else if (r == 0 && !dirty)
        editorSetStatusMessage("%s is already the same as on disk", CB->filename);
    else
        editorSetStatusMessage("Reloaded %s from disk (Ctrl-Z brings back what you had)",
                               CB->filename);
}

/* Called while idle, about once a second: notice files changed by other
   programs. A file with no unsaved changes is reloaded (unless
   auto-reload = no); otherwise kilo says so once and leaves it alone.
   Returns 1 if the screen needs redrawing. */
int editorCheckDiskChanges(void) {
    static time_t last = 0;
    time_t now = time(NULL);
    if (now == last || E.in_prompt) return 0;
    last = now;

    int redraw = 0;
    for (int i = 0; i < E.numbuffers; i++) {
        struct editorBuffer *b = &E.buf[i];
        if (!b->filename || !b->have_stat) continue;
        struct stat st;
        if (stat(b->filename, &st) != 0) {
            if (errno == ENOENT && b->disk_warned != 2) {
                b->disk_warned = 2;
                editorSetStatusMessage("%s was deleted on disk -- Ctrl-S saves it again",
                                       b->filename);
                redraw = 1;
            }
            continue;
        }
        if (b->disk_warned == 2) b->disk_warned = 0; /* it's back */
        if (st.st_mtim.tv_sec == b->disk_mtime.tv_sec &&
            st.st_mtim.tv_nsec == b->disk_mtime.tv_nsec && st.st_size == b->disk_size)
            continue;
        if (S_ISDIR(st.st_mode)) continue;

        if (!editorBufferDirty(b) && E.auto_reload) {
            if (editorReloadBuffer(i) > 0) {
                editorSetStatusMessage("Reloaded %s: it changed on disk (Ctrl-Z undoes)",
                                       b->filename);
                redraw = 1;
            }
        } else if (b->disk_warned != 1 ||
                   st.st_mtim.tv_sec != b->warned_mtime.tv_sec ||
                   st.st_mtim.tv_nsec != b->warned_mtime.tv_nsec) {
            b->disk_warned = 1;
            b->warned_mtime = st.st_mtim;
            editorSetStatusMessage("%s changed on disk -- F5 reloads it (your edits "
                                   "stay a Ctrl-Z away)", b->filename);
            redraw = 1;
        }
    }
    return redraw;
}

void editorSave(void) {
    if (CB->filename == NULL) {
        CB->filename = editorPrompt("Save as: %s (ESC to cancel)", NULL);
        if (CB->filename == NULL) {
            editorSetStatusMessage("Save aborted");
            return;
        }
        editorSelectSyntaxHighlight();
    } else if (editorDiskChanged(CB)) {
        int c = editorConfirm("File changed on disk since it was opened. "
                              "Overwrite? (y/n)", "yn");
        if (c != 'y') {
            editorSetStatusMessage("Save cancelled");
            return;
        }
    }

    /* trim-trailing-whitespace: done as an edit, so Ctrl-Z brings it back */
    int trimmed = E.trim_ws ? editorTrimTrailingWhitespace() : 0;

    int len;
    char *buf = editorBufferToFileString(CB, &len);
    int r = editorWriteFileAtomic(CB->filename, buf, len, 0666);
    int err = errno;
    free(buf);

    if (r == 0) {
        CB->save_seq = CB->undo_seq;
        editorRecordDiskState(CB);
        editorSaveHistory();
        editorSwapRemove(CB);
        editorRecentAdd(CB->filename);
        editorPlaceRemember(CB);
        if (trimmed)
            editorSetStatusMessage("%d bytes written to disk (trimmed %d line%s)",
                                   len, trimmed, trimmed == 1 ? "" : "s");
        else
            editorSetStatusMessage("%d bytes written to disk", len);
    } else {
        editorSetStatusMessage("Can't save! %s", strerror(err));
    }
}
