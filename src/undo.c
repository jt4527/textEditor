/* undo.c -- Undo/redo journal */

#include "kilo.h"

/*** undo / redo ***/

/* Text changes are journalled as row-level operations grouped into
   transactions. One transaction is one undo step: a run of typing, a paste,
   a selection delete, one modal command. Transactions are undone and redone
   in strict LIFO order, which keeps the recorded row indices valid. */

#define UNDO_MAX_BYTES (16L * 1024 * 1024) /* journal memory cap per buffer */

void editorUndoFreeTransaction(struct undoTransaction *t) {
    for (int i = 0; i < t->nrecords; i++) {
        free(t->records[i].a);
        free(t->records[i].b);
    }
    free(t->records);
    free(t);
}

static long editorUndoTxnBytes(struct undoTransaction *t) {
    long bytes = sizeof(struct undoTransaction) + 64;
    for (int i = 0; i < t->nrecords; i++) {
        bytes += sizeof(struct undoRecord);
        if (t->records[i].a) bytes += strlen(t->records[i].a) + 1;
        if (t->records[i].b) bytes += strlen(t->records[i].b) + 1;
    }
    return bytes;
}

static void editorFreeUndoStack(struct undoStack *st) {
    for (int i = 0; i < st->count; i++) editorUndoFreeTransaction(st->items[i]);
    free(st->items);
    st->items = NULL;
    st->count = 0;
    st->cap = 0;
    st->bytes = 0;
}

void editorFreeBufferUndo(struct editorBuffer *b) {
    editorFreeUndoStack(&b->undo);
    editorFreeUndoStack(&b->redo);
}

void editorUndoStackPush(struct undoStack *st, struct undoTransaction *t) {
    if (st->count == st->cap) {
        st->cap = st->cap ? st->cap * 2 : 16;
        st->items = realloc(st->items, sizeof(struct undoTransaction *) * st->cap);
    }
    st->items[st->count++] = t;
    st->bytes += editorUndoTxnBytes(t);

    /* keep memory bounded by dropping the oldest transactions */
    while (st->bytes > UNDO_MAX_BYTES && st->count > 1) {
        struct undoTransaction *old = st->items[0];
        st->bytes -= editorUndoTxnBytes(old);
        editorUndoFreeTransaction(old);
        memmove(&st->items[0], &st->items[1],
                sizeof(struct undoTransaction *) * (st->count - 1));
        st->count--;
    }
}

static struct undoTransaction *editorUndoStackPop(struct undoStack *st) {
    if (st->count == 0) return NULL;
    struct undoTransaction *t = st->items[--st->count];
    st->bytes -= editorUndoTxnBytes(t);
    return t;
}

/* Returns a copy of the row's text while a transaction is recording, and
   NULL otherwise. Capture before mutating the row, then hand the pointer to
   editorUndoRecordRow() afterwards. */
char *editorUndoSnapRow(erow *row) {
    if (E.txn == NULL || E.in_undo) return NULL;
    char *s = malloc(row->size + 1);
    memcpy(s, row->chars, row->size + 1);
    return s;
}

/* Journal a row-level operation. Takes ownership of a and b (either may be
   NULL). Records are only kept while a transaction is open, never during
   undo/redo application itself. Consecutive changes to the same row
   coalesce into one record, so a run of typing stays cheap. */
void editorUndoPushRecord(int op, int idx, char *a, char *b) {
    if (E.txn == NULL || E.in_undo) {
        free(a);
        free(b);
        return;
    }
    struct undoTransaction *t = E.txn;

    if (op == UNDO_REPLACE_ROW && t->nrecords > 0) {
        struct undoRecord *last = &t->records[t->nrecords - 1];
        if (last->op == UNDO_REPLACE_ROW && last->idx == idx) {
            free(last->b);
            last->b = b;
            free(a);
            return;
        }
    }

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

/* Record oldtext -> current text of the row. */
void editorUndoRecordRow(erow *row, char *oldtext) {
    if (oldtext == NULL) return;
    if (E.txn == NULL || E.in_undo) {
        free(oldtext);
        return;
    }
    char *newtext = malloc(row->size + 1);
    memcpy(newtext, row->chars, row->size + 1);
    editorUndoPushRecord(UNDO_REPLACE_ROW, row->idx, oldtext, newtext);
}

/* Open a transaction. typing: this key inserts text (1) or is some other
   change (0). may_reuse: continue the previous typing run when the cursor
   picked up exactly where it left off, so Ctrl-Z undoes a run of typing
   rather than a single character. */
void editorBeginTransaction(int typing, int may_reuse) {
    if (E.txn != NULL || E.in_undo) return; /* transactions never nest */

    if (may_reuse && typing && CB->undo.count > 0) {
        struct undoTransaction *t = CB->undo.items[CB->undo.count - 1];
        if (t->typing && t->ncy == CB->cy && t->ncx == CB->cx) {
            editorUndoStackPop(&CB->undo);
            E.txn = t;
            return;
        }
    }

    struct undoTransaction *t = malloc(sizeof(struct undoTransaction));
    t->records = NULL;
    t->nrecords = 0;
    t->cap = 0;
    t->cx = CB->cx;
    t->cy = CB->cy;
    t->ncx = 0;
    t->ncy = 0;
    t->typing = typing;
    t->committed = 0;
    E.txn = t;
}

void editorEndTransaction(void) {
    if (E.txn == NULL || E.in_undo) return;
    struct undoTransaction *t = E.txn;
    E.txn = NULL;

    if (t->nrecords == 0) {
        /* the key turned out not to change anything */
        editorUndoFreeTransaction(t);
        return;
    }

    t->ncx = CB->cx;
    t->ncy = CB->cy;
    CB->change_count++;
    editorUndoStackPush(&CB->undo, t);
    editorFreeUndoStack(&CB->redo); /* a new edit invalidates redo */
    if (!t->committed) {
        t->committed = 1;
        CB->undo_seq++;
    }
}

static void editorUndoSetRowText(int idx, char *text) {
    erow *row = &CB->row[idx];
    int len = strlen(text);
    free(row->chars);
    row->chars = malloc(len + 1);
    memcpy(row->chars, text, len + 1);
    row->size = len;
    editorUpdateRow(row);
}

/* Bring comment highlighting back in sync after applying a transaction
   (cheap: once per undo/redo, not per keystroke). */
void editorRecomputeSyntaxAll(void) {
    for (int i = 0; i < CB->numrows; i++) editorUpdateSyntax(&CB->row[i]);
}

static void editorApplyTransaction(struct undoTransaction *t, int undoing) {
    /* Undo/redo changes row lengths and the cursor, so any active selection
       anchor is no longer meaningful; clear it before touching the document. */
    editorClearSelection();
    int i;
    if (undoing) {
        for (i = t->nrecords - 1; i >= 0; i--) {
            struct undoRecord *r = &t->records[i];
            if (r->op == UNDO_REPLACE_ROW) {
                editorUndoSetRowText(r->idx, r->a);
            } else if (r->op == UNDO_INSERT_ROW) {
                editorDelRow(r->idx);
            } else {
                editorInsertRow(r->idx, r->a, strlen(r->a));
            }
        }
        CB->cx = t->cx;
        CB->cy = t->cy;
    } else {
        for (i = 0; i < t->nrecords; i++) {
            struct undoRecord *r = &t->records[i];
            if (r->op == UNDO_REPLACE_ROW) {
                editorUndoSetRowText(r->idx, r->b);
            } else if (r->op == UNDO_INSERT_ROW) {
                editorInsertRow(r->idx, r->b, strlen(r->b));
            } else {
                editorDelRow(r->idx);
            }
        }
        CB->cx = t->ncx;
        CB->cy = t->ncy;
    }

    if (CB->cy > CB->numrows) CB->cy = CB->numrows;
    if (CB->cy == CB->numrows) {
        CB->cx = 0;
    } else if (CB->cx > CB->row[CB->cy].size) {
        CB->cx = CB->row[CB->cy].size;
    }

    editorRecomputeSyntaxAll();
}

void editorUndo(void) {
    struct undoTransaction *t = editorUndoStackPop(&CB->undo);
    if (t == NULL) {
        editorSetStatusMessage("Nothing to undo");
        return;
    }
    E.in_undo = 1;
    editorApplyTransaction(t, 1);
    E.in_undo = 0;
    editorUndoStackPush(&CB->redo, t);
    CB->undo_seq--;
    CB->change_count++;
    editorSetStatusMessage("Undid %d change%s",
                           t->nrecords, t->nrecords == 1 ? "" : "s");
}

void editorRedo(void) {
    struct undoTransaction *t = editorUndoStackPop(&CB->redo);
    if (t == NULL) {
        editorSetStatusMessage("Nothing to redo");
        return;
    }
    E.in_undo = 1;
    editorApplyTransaction(t, 0);
    E.in_undo = 0;
    editorUndoStackPush(&CB->undo, t);
    CB->undo_seq++;
    CB->change_count++;
    editorSetStatusMessage("Redid %d change%s",
                           t->nrecords, t->nrecords == 1 ? "" : "s");
}

/* "Modified" means: the journal position differs from the last save, so
   undoing back to the saved state clears the (modified) flag. */
int editorBufferDirty(struct editorBuffer *b) {
    return b->undo_seq != b->save_seq;
}
