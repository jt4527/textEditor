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
void editorOpen(char *filename) {
    struct stat st;
    if (stat(filename, &st) == 0 && S_ISDIR(st.st_mode)) {
        editorSetStatusMessage("%s is a directory", filename);
        return;
    }

    free(CB->filename);
    CB->filename = strdup(filename);

    editorSelectSyntaxHighlight();

    FILE *fp = fopen(filename, "r");
    if (!fp) {
        if (errno == ENOENT)
            editorSetStatusMessage("New file: %s", filename);
        else
            editorSetStatusMessage("Can't open %s: %s", filename, strerror(errno));
        return;
    }

    char *line = NULL;
    size_t linecap = 0;
    ssize_t linelen;
    int nl_lines = 0, crlf_lines = 0, last_had_nl = 1;
    while ((linelen = getline(&line, &linecap, fp)) != -1) {
        last_had_nl = (linelen > 0 && line[linelen - 1] == '\n');
        if (last_had_nl) {
            nl_lines++;
            if (linelen > 1 && line[linelen - 2] == '\r') crlf_lines++;
        }
        while (linelen > 0 && (line[linelen - 1] == '\n' ||
            line[linelen - 1] == '\r'))
            linelen--;
        editorInsertRow(CB->numrows, line, linelen);
    }
    free(line);
    fclose(fp);
    CB->crlf = (crlf_lines > 0 && crlf_lines * 2 >= nl_lines);
    if (CB->syntax == NULL) editorSelectSyntaxHighlight(); /* "#!" line? */
    CB->no_eol = (CB->numrows > 0 && !last_had_nl);
    editorRecordDiskState(CB);

    editorFreeBufferUndo(CB);
    CB->undo_seq = 0;
    CB->save_seq = 0;
    editorLoadHistory(filename);
    editorRecentAdd(filename);
    editorCheckSwap();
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
        if (trimmed)
            editorSetStatusMessage("%d bytes written to disk (trimmed %d line%s)",
                                   len, trimmed, trimmed == 1 ? "" : "s");
        else
            editorSetStatusMessage("%d bytes written to disk", len);
    } else {
        editorSetStatusMessage("Can't save! %s", strerror(err));
    }
}
