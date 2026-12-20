/* history.c -- Persistent undo history (.<file>.kilo-history) */

#include "kilo.h"

/*** persistent undo (sibling .<file>.kilo-history) ***/

/* Hidden sibling file that remembers the undo/redo journal for `filename`. */
static char *editorHistoryPath(const char *filename) {
    const char *slash = strrchr(filename, '/');
    const char *base = slash ? slash + 1 : filename;
    int dirlen = slash ? (int)(slash - filename + 1) : 0;
    char *path = malloc(dirlen + 1 + strlen(base) + strlen(".kilo-history") + 1);
    if (dirlen) memcpy(path, filename, dirlen);
    path[dirlen] = '.';
    strcpy(path + dirlen + 1, base);
    strcat(path, ".kilo-history");
    return path;
}

/* FNV-1a 64-bit; a content fingerprint to detect external edits between
   sessions. If the file changed out from under us, the history is discarded. */
static unsigned long long editorFnv1a(const char *p, int len) {
    unsigned long long h = 1469598103934665603ULL;
    for (int i = 0; i < len; i++) {
        h ^= (unsigned char)p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

/* Row text never contains newlines or NUL, so it fits on one line. */
static char *editorHistoryReadText(FILE *fp, int len) {
    char *buf = malloc(len + 1);
    if (!buf) return NULL;
    if (fread(buf, 1, len, fp) != (size_t)len) { free(buf); return NULL; }
    buf[len] = '\0';
    (void)fgetc(fp); /* trailing '\n' */
    return buf;
}

static void editorHistoryWriteStack(FILE *fp, struct undoStack *st) {
    fprintf(fp, "STACK %d\n", st->count);
    for (int i = 0; i < st->count; i++) {
        struct undoTransaction *t = st->items[i];
        fprintf(fp, "TX %d %d %d %d %d %d %d\n",
                t->nrecords, t->typing, t->committed,
                t->cx, t->cy, t->ncx, t->ncy);
        for (int j = 0; j < t->nrecords; j++) {
            struct undoRecord *r = &t->records[j];
            fprintf(fp, "R %d %d %d %d\n", r->op, r->idx,
                    r->a ? (int)strlen(r->a) : -1,
                    r->b ? (int)strlen(r->b) : -1);
            if (r->a) fprintf(fp, "%s\n", r->a);
            if (r->b) fprintf(fp, "%s\n", r->b);
        }
    }
}

/* Append a reconstructed record, bypassing the live recording journal. */
static void editorHistoryAddRecord(struct undoTransaction *t, int op, int idx,
                                   char *a, char *b) {
    if (t->nrecords == t->cap) {
        t->cap = t->cap ? t->cap * 2 : 8;
        t->records = realloc(t->records, sizeof(struct undoRecord) * t->cap);
    }
    t->records[t->nrecords].op = op;
    t->records[t->nrecords].idx = idx;
    t->records[t->nrecords].a = a;
    t->records[t->nrecords].b = b;
    t->nrecords++;
}

static int editorHistoryReadStack(FILE *fp, struct undoStack *st) {
    int count = 0;
    if (fscanf(fp, "STACK %d\n", &count) != 1) return 0;
    for (int i = 0; i < count; i++) {
        int nrec, typing, committed, cx, cy, ncx, ncy;
        if (fscanf(fp, "TX %d %d %d %d %d %d %d\n",
                   &nrec, &typing, &committed, &cx, &cy, &ncx, &ncy) != 7)
            return 0;

        struct undoTransaction *t = malloc(sizeof(struct undoTransaction));
        t->records = NULL;
        t->nrecords = 0;
        t->cap = 0;
        t->cx = cx; t->cy = cy;
        t->ncx = ncx; t->ncy = ncy;
        t->typing = typing;
        t->committed = committed;
        t->group = 0;     /* macro groups are not kept between sessions */

        for (int j = 0; j < nrec; j++) {
            int op, idx, alen, blen;
            if (fscanf(fp, "R %d %d %d %d\n", &op, &idx, &alen, &blen) != 4) {
                editorUndoFreeTransaction(t);
                return 0;
            }
            char *a = NULL, *b = NULL;
            if (alen >= 0) {
                a = editorHistoryReadText(fp, alen);
                if (!a) { editorUndoFreeTransaction(t); return 0; }
            }
            if (blen >= 0) {
                b = editorHistoryReadText(fp, blen);
                if (!b) { free(a); editorUndoFreeTransaction(t); return 0; }
            }
            editorHistoryAddRecord(t, op, idx, a, b);
        }
        editorUndoStackPush(st, t);
    }
    return 1;
}

void editorSaveHistory(void) {
    if (CB->filename == NULL) return;
    char *path = editorHistoryPath(CB->filename);

    if (CB->undo.count == 0 && CB->redo.count == 0) {
        unlink(path); /* nothing to remember */
        free(path);
        return;
    }

    char tmp[1024];
    snprintf(tmp, sizeof(tmp), "%s.tmp", path);
    FILE *fp = fopen(tmp, "w");
    if (!fp) { free(path); return; }

    int len;
    char *all = editorRowsToString(&len);
    fprintf(fp, "KILOHIST 1\n");
    fprintf(fp, "FP %llu\n", editorFnv1a(all, len));
    free(all);
    fprintf(fp, "SEQ %d %d\n", CB->undo_seq, CB->save_seq);
    editorHistoryWriteStack(fp, &CB->undo);
    editorHistoryWriteStack(fp, &CB->redo);
    fclose(fp);
    rename(tmp, path);
    free(path);
}

void editorLoadHistory(const char *filename) {
    char *path = editorHistoryPath(filename);
    FILE *fp = fopen(path, "r");
    if (!fp) { free(path); return; }

    int version = 0;
    unsigned long long saved_fp = 0;
    int useq = 0, sseq = 0;
    int ok = 0;

    if (fscanf(fp, "KILOHIST %d\n", &version) != 1) goto out;
    if (version != 1) goto out;
    if (fscanf(fp, "FP %llu\n", &saved_fp) != 1) goto out;
    if (fscanf(fp, "SEQ %d %d\n", &useq, &sseq) != 2) goto out;
    {
        int len;
        char *all = editorRowsToString(&len);
        unsigned long long cur = editorFnv1a(all, len);
        free(all);
        if (cur != saved_fp) goto out; /* file changed externally: discard */
    }
    if (!editorHistoryReadStack(fp, &CB->undo)) goto out;
    if (!editorHistoryReadStack(fp, &CB->redo)) goto out;

    CB->undo_seq = useq;
    CB->save_seq = sseq;
    ok = 1;

out:
    if (!ok) {
        editorFreeBufferUndo(CB);
        CB->undo_seq = 0;
        CB->save_seq = 0;
    }
    fclose(fp);
    free(path);
}
