/* macro.c -- Keyboard macros: record keys (F3), play them back (F4) */

#include "kilo.h"

/* A macro is the bytes the terminal sent while recording, cut into one
   chunk per key (a key is everything read while handling it: an arrow's
   escape sequence, a pasted block...). Playing it feeds the chunks back
   through the same input path, so everything -- prompts, searches, the
   file picker -- behaves exactly as it did. Keeping the chunks apart
   matters: a lone Esc followed by "j" must not turn into Alt-J. */

#define MACRO_MAX (1 << 20)

struct keys {
    char *bytes;
    int len, cap;
    int *start;          /* where each key's bytes begin */
    int nkeys, capkeys;
};

static struct keys rec;      /* being recorded */
static struct keys macro;    /* the last finished recording */
static struct keys play;     /* being played */
static int recording = 0;
static int playing = 0;
static int play_key = 0;     /* next key to play */
static int play_pos = 0, play_end = 0;

int editorMacroRecording(void) { return recording; }
int editorMacroPlaying(void) { return playing; }

static void keysClear(struct keys *k) {
    k->len = 0;
    k->nkeys = 0;
}

static void keysCopy(struct keys *dst, const struct keys *src) {
    keysClear(dst);
    if (src->len > dst->cap) {
        dst->cap = src->len;
        dst->bytes = realloc(dst->bytes, dst->cap);
    }
    if (src->nkeys > dst->capkeys) {
        dst->capkeys = src->nkeys;
        dst->start = realloc(dst->start, sizeof(int) * dst->capkeys);
    }
    if (src->len) memcpy(dst->bytes, src->bytes, src->len);
    if (src->nkeys) memcpy(dst->start, src->start, sizeof(int) * src->nkeys);
    dst->len = src->len;
    dst->nkeys = src->nkeys;
}

/* Called as each key starts being read. */
void editorMacroKeyStart(void) {
    if (!recording) return;
    if (rec.nkeys == rec.capkeys) {
        rec.capkeys = rec.capkeys ? rec.capkeys * 2 : 64;
        rec.start = realloc(rec.start, sizeof(int) * rec.capkeys);
    }
    rec.start[rec.nkeys++] = rec.len;
}

/* Called for every byte read from the terminal. */
void editorMacroRecordByte(char c) {
    if (!recording || rec.len >= MACRO_MAX) return;
    if (rec.len == rec.cap) {
        rec.cap = rec.cap ? rec.cap * 2 : 256;
        rec.bytes = realloc(rec.bytes, rec.cap);
    }
    rec.bytes[rec.len++] = c;
}

/* Forget the key being read (the key that stops recording, or the test
   harness's "done yet?" question). */
void editorMacroDropKey(void) {
    if (!recording || rec.nkeys == 0) return;
    rec.len = rec.start[--rec.nkeys];
}

/* Give the terminal-reading code the next byte of a macro being played:
   1 with a byte, 0 at the end of the current key (as if the terminal had
   paused), -1 when not playing (read the terminal). key_start is set when
   a new key begins. */
int editorMacroFeed(char *c, int key_start) {
    if (!playing) return -1;
    if (key_start) {
        do {                    /* (skipping any empty key) */
            if (play_key >= play.nkeys) {
                playing = 0;
                return -1;
            }
            play_pos = play.start[play_key];
            play_end = (play_key + 1 < play.nkeys) ? play.start[play_key + 1] : play.len;
            play_key++;
        } while (play_pos >= play_end);
    }
    if (play_pos < play_end) {
        *c = play.bytes[play_pos++];
        return 1;
    }
    return 0;
}

static int moreToPlay(void) {
    return playing && play_key < play.nkeys;
}

void editorMacroStartStop(void) {
    if (playing) return;
    if (recording) {
        editorMacroDropKey();          /* not the F3 that stops it */
        recording = 0;
        keysCopy(&macro, &rec);
        editorSetStatusMessage("Macro recorded: %d key%s -- F4 plays it", macro.nkeys,
                               macro.nkeys == 1 ? "" : "s");
        return;
    }
    keysClear(&rec);
    recording = 1;
    editorSetStatusMessage("Recording a macro: F3 or F4 stops, F4 then plays it");
}

static void runOnce(void) {
    play_key = 0;
    playing = 1;
    while (moreToPlay()) editorProcessKeypress();
    playing = 0;
}

/* Play the macro `times` times; with y1 >= 0, once for each line y1..y2
   instead, starting each time at the beginning of the line (lines the
   macro adds or removes are allowed for). */
static void macroRun(int times, int y1, int y2) {
    if (macro.nkeys == 0) {
        editorSetStatusMessage("No macro yet: F3 starts recording one");
        return;
    }
    keysCopy(&play, &macro);
    static long groups = 0;
    E.undo_group = ++groups;   /* everything it changes is one undo step */
    int runs = 0;
    if (y1 >= 0) {
        int delta = 0;
        for (int y = y1; y <= y2; y++) {
            int line = y + delta;
            if (line >= CB->numrows) break;
            editorClearSelection();
            CB->cy = line;
            CB->cx = 0;
            int before = CB->numrows;
            runOnce();
            runs++;
            delta += CB->numrows - before;
        }
    } else {
        for (int i = 0; i < times; i++) {
            runOnce();
            runs++;
        }
    }
    E.undo_group = 0;
    if (y1 >= 0)
        editorSetStatusMessage("Macro played on %d line%s (Ctrl-Z undoes)", runs,
                               runs == 1 ? "" : "s");
    else
        editorSetStatusMessage("Macro played %d time%s (Ctrl-Z undoes)", runs,
                               runs == 1 ? "" : "s");
}

/* F4: stop recording, or play the macro -- once, or on each selected
   line if several lines are selected. */
void editorMacroPlay(void) {
    if (playing) return;
    if (recording) {
        editorMacroStartStop();
        return;
    }
    int sy1, sx1, sy2, sx2;
    if (editorSelectionRange(&sy1, &sx1, &sy2, &sx2) && sy2 > sy1) {
        if (sx2 == 0) sy2--;           /* ends at the start of a line */
        macroRun(0, sy1, sy2);
    } else {
        macroRun(1, -1, -1);
    }
}

/* Shift-F4: play the macro a number of times. */
void editorMacroRepeat(void) {
    if (playing) return;
    if (recording) editorMacroStartStop();
    if (macro.nkeys == 0) {
        editorSetStatusMessage("No macro yet: F3 starts recording one");
        return;
    }
    char *n = editorPrompt("Play the macro how many times? %s", NULL);
    if (!n) return;
    int times = atoi(n);
    free(n);
    if (times <= 0) {
        editorSetStatusMessage("That needs a number above 0");
        return;
    }
    macroRun(times, -1, -1);
}
