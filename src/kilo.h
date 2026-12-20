/* kilo.h -- types, globals and functions shared between the source files.
   Every source file includes this header and nothing else. */

#ifndef KILO_H
#define KILO_H

/*** includes ***/

#define _DEFAULT_SOURCE
#define _BSD_SOURCE
#define _GNU_SOURCE

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <locale.h>
#include <stdio.h>
#include <stdarg.h>
#include <signal.h>
#include <regex.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <wchar.h>

#ifdef __APPLE__
#define st_mtim st_mtimespec
#endif

/*** defines ***/

#define KILO_VERSION "1.0.0"

#define CTRL_KEY(k) ((k) & 0x1f)
#define META_KEY(k) ((k) + 0x2000)
#define META_BASE 0x2000

enum editorKey {
    BACKSPACE = 127,
    ARROW_LEFT = 1000,
    ARROW_RIGHT,
    ARROW_UP,
    ARROW_DOWN,
    DEL_KEY,
    HOME_KEY,
    END_KEY,
    PAGE_UP,
    PAGE_DOWN,
    SHIFT_ARROW_LEFT = 1010,   /* ARROW_LEFT + 10 */
    SHIFT_ARROW_RIGHT,
    SHIFT_ARROW_UP,
    SHIFT_ARROW_DOWN,
    SHIFT_TAB,
    ALT_ARROW_UP,
    ALT_ARROW_DOWN,
    PASTE_START,     /* bracketed paste: \x1b[200~ ... \x1b[201~ */
    MOUSE_EVENT,     /* SGR mouse report; details in mouse_* below */
    CTRL_ARROW_LEFT, /* word left / right */
    CTRL_ARROW_RIGHT,
    CTRL_SHIFT_ARROW_LEFT,  /* select a word left / right */
    CTRL_SHIFT_ARROW_RIGHT,
    CTRL_HOME,       /* start / end of the file */
    CTRL_END,
    CTRL_DEL,        /* delete the word after the cursor */
    F1_KEY,          /* help */
    ALT_SHIFT_ARROW_UP,    /* block (column) selection */
    ALT_SHIFT_ARROW_DOWN,
    ALT_SHIFT_ARROW_LEFT,
    ALT_SHIFT_ARROW_RIGHT,
    F3_KEY,          /* start / stop recording a macro */
    F4_KEY,          /* play the macro */
    SHIFT_F4_KEY,    /* play it a number of times */
    F7_KEY,          /* compile */
    F8_KEY,          /* next / previous compile error */
    SHIFT_F8_KEY,
    F5_KEY,          /* reload the file from disk */
    SHIFT_HOME,      /* select to the start / end of the line */
    SHIFT_END,
    F6_KEY,          /* switch pane */
    ALT_ARROW_LEFT,  /* switch to the left / right pane */
    ALT_ARROW_RIGHT
};

enum editorHighlight {
    HL_NORMAL = 0,
    HL_COMMENT,
    HL_MLCOMMENT,
    HL_KEYWORD1,
    HL_KEYWORD2,
    HL_STRING,
    HL_NUMBER,
    HL_MATCH,
    HL_MATCHALL
};

/* Styles that are not syntax highlights, numbered after them so one table
   (E.style, filled from the theme) covers everything that gets a colour. */
enum editorStyleExtra {
    STYLE_LINENO = HL_MATCHALL + 1,
    STYLE_WHITESPACE,
    STYLE_COUNT
};
#define STYLE_LEN 48  /* longest SGR parameter string for one style */

#define HL_HIGHLIGHT_NUMBERS (1<<0)
#define HL_HIGHLIGHT_STRINGS (1<<1)
#define HL_CHAR_LITERALS     (1<<2) /* ' = char literal ('x') or lifetime ('a) */
#define HL_TRIPLE_QUOTES     (1<<3) /* """...""" and '''...''' span lines (Python) */
#define HL_BACKTICK_STRINGS  (1<<4) /* `...` spans lines, with escapes (JS) */
#define HL_BACKTICK_RAW      (1<<5) /* `...` spans lines, no escapes (Go) */
#define HL_KEYWORDS_NOCASE   (1<<6) /* keywords match in any case (SQL) */
#define HL_HYPHEN_WORDS      (1<<7) /* "-" is part of words (COBOL's END-IF) */
#define HL_FIXED_FORM_COMMENTS (1<<8) /* "*" or "/" in column 7 makes the line a
                                         comment (fixed-format COBOL) */
#define HL_NO_SQ_STRINGS     (1<<9)  /* ' doesn't start a string (Lisp: 'x) */
#define HL_NO_DQ_STRINGS     (1<<10) /* " doesn't start a string (Pascal) */
#define HL_NO_ESCAPES        (1<<11) /* backslash is an ordinary character in
                                        strings (Pascal 'C:\', Ada, BASIC) */
#define HL_SPACE_WORDS       (1<<12) /* only spaces separate words, so
                                        punctuation can be a keyword (Forth) */

/* erow.hl_open_string values for triple-quoted strings (plain strings use
   the quote character itself) */
#define OPEN_TRIPLE_DQ (0x100 | '"')
#define OPEN_TRIPLE_SQ (0x100 | '\'')

enum editorWrap { WRAP_NONE = 0, WRAP_SOFT = 1, WRAP_HARD = 2 };
enum editorMode { MODE_NORMAL = 0, MODE_INSERT = 1 };

/*** data ***/

struct editorSyntax {
    char *filetype;
    char **filematch;
    char **keywords;
    char *singleline_comment_start;
    char *multiline_comment_start;
    char *multiline_comment_end;
    int flags;
    /* optional second markers (left out = none): BASIC has ' and REM,
       Pascal has { } and (* *) */
    char *singleline_comment_start2;
    char *multiline_comment_start2;
    char *multiline_comment_end2;
};

/* Undo/redo: text changes are journalled as row-level operations, grouped
   into transactions. One transaction is one undo step. */
enum undoOp {
    UNDO_REPLACE_ROW = 0,  /* row idx: text a became text b */
    UNDO_INSERT_ROW,       /* row idx inserted, holding text b */
    UNDO_DELETE_ROW        /* row idx deleted, it held text a */
};

struct undoRecord {
    int op;
    int idx;
    char *a;
    char *b;
};

struct undoTransaction {
    struct undoRecord *records;
    int nrecords, cap;
    int cx, cy;    /* cursor before the change */
    int ncx, ncy;  /* cursor after the change */
    int typing;    /* plain typing run: later typing may continue it */
    int committed; /* has already counted towards undo_seq once */
    long group;    /* nonzero: made by one macro playback, undone together */
};

struct undoStack {
    struct undoTransaction **items;
    int count, cap;
    long bytes;
};

typedef struct erow {
    int idx;
    int size;
    int rsize;
    char *chars;
    char *render;
    unsigned char *hl;
    int hl_open_comment; /* block comment carried to the next row: 0 none,
                            1 the first kind, 2 the second kind */
    int hl_open_string; /* quote char of a string carried to the next row (0 = none) */
    int nwrap;   /* number of display segments this row is split into */
    int *wrap;   /* render offset at which each segment starts (NULL if wrap off) */
} erow;

/* Everything that is per-file lives here; the editor keeps a list of them. */
struct editorBuffer {
    char *filename;
    int cx, cy, rx;
    int rowoff, coloff, segoff; /* segoff: first visible segment of rowoff row */
    int numrows;
    erow *row;
    struct editorSyntax *syntax;
    struct undoStack undo;   /* committed transactions, newest last */
    struct undoStack redo;   /* undone transactions, ready to redo */
    int undo_seq;            /* number of committed transactions */
    int save_seq;            /* undo_seq as of the last save/open */
    int sx, sy;      /* selection anchor, in char coordinates */
    int selecting;   /* a selection is active */
    int rect;                    /* a block (column) selection is active */
    int rect_ay, rect_acol;      /* its anchor: row and screen column */
    int rect_ccol;               /* the cursor's screen column (may be past
                                    the end of the line) */
    int sel_explicit; /* set with Ctrl-Space: plain arrows extend the selection */
    /* Up/Down aim for this screen column (within a wrapped segment), so
       passing through a short line doesn't lose the cursor's column */
    int want_col;
    int want_valid;
    int wrap_cols;     /* the width this buffer's rows are wrapped for */
    /* how the file looked on disk, so saving writes it back the same way */
    int crlf;          /* lines ended in \r\n */
    int no_eol;        /* the last line had no trailing newline */
    int have_stat;     /* disk_mtime/disk_size are valid */
    struct timespec disk_mtime;
    off_t disk_size;
    int disk_warned;   /* told the user it changed (1) or was deleted (2) */
    struct timespec warned_mtime;
    /* recovery (swap) file bookkeeping */
    long change_count; /* bumped on every edit, undo and redo */
    long swap_count;   /* change_count when the swap file was last written */
    time_t swap_time;
};

struct editorConfig {
    int screencols, screenrows;
    struct termios orig_termios;
    /* options (settable from .kilorc) */
    int tab_stop;
    int quit_times;
    int soft_tabs;
    int auto_indent;
    int line_numbers;
    int wrap_mode;
    int wrap_column;
    int modal;
    int osc52;
    int auto_pairs;
    int mouse;
    int trim_ws;      /* trim trailing whitespace when saving */
    int show_ws;      /* draw tabs and trailing spaces visibly */
    char style[STYLE_COUNT][STYLE_LEN]; /* SGR parameters per style */
    /* editor state */
    int mode;
    struct editorBuffer *buf;
    int numbuffers;
    int active;
    struct undoTransaction *txn;  /* transaction currently recording */
    int in_undo;                  /* applying undo/redo: do not record */
    int last_char;                /* previous key was a plain character */
    char *clipboard;
    int clipboard_len;
    int clipboard_rect;           /* the clipboard holds a copied block */
    char statusmsg[256];
    time_t statusmsg_time;
    int in_prompt;                /* a prompt is reading keys: keep its text */
    int scroll_center;            /* next scroll: centre the cursor if off screen */
    int help_open;                /* the F1 help screen is showing */
    int help_off;                 /* its scroll position */
    int picker_open;              /* the Ctrl-O file picker is showing */
    int grep_open;                /* the search-in-files screen is showing */
    int prompt_alt_key;           /* a key that ends a prompt early ... */
    int prompt_switched;          /* ... and whether it was pressed */
    void (*idle_hook)(void);      /* run when no key has come for ~0.1s */
    int recent_files;             /* remember recently opened files */
    int auto_reload;              /* reload unmodified files changed on disk */
    int save_place;               /* reopen files where the cursor was */
    int compile_open;             /* the compile screen (F7) is showing */
    int menu_open;                /* the command menu (Alt-X) is showing */
    int tetris_open;              /* ... and so is Tetris */
    char *compile_command;        /* compile-command from the config */
    int prev_key;                 /* the key before the one being handled */
    long undo_group;              /* nonzero while a macro plays: tags its
                                     changes so Ctrl-Z undoes them together */
};

extern struct editorConfig E;

/* Pointer to the buffer being edited. */
#define CB (&E.buf[E.active])



/* A growable output buffer: a whole screen is built up in one and written
   with a single write(), so the terminal never shows a half-drawn frame. */
struct abuf {
    char *b;
    int len;
};

#define ABUF_INIT {NULL, 0}

/*** globals defined in the .c files ***/

extern struct editorSyntax HLDB[];
extern const unsigned int HLDB_ENTRIES;
/* terminal.c */
extern int mouse_button;
extern int mouse_x;
extern int mouse_y;
extern int mouse_release;
extern volatile sig_atomic_t sigwinch_pending;
extern volatile sig_atomic_t fatal_signal;
/* render.c */
extern int editor_gw;
extern int editor_textcols;
extern int editor_wrap_cols;

/*** functions, by source file ***/

/* terminal.c -- Raw mode, key and mouse decoding, bracketed paste, signals */
void die(const char *s);
void enableRawMode(void);
int editorReadKey(void);
int editorReadUtf8Rest(int lead, char *buf);
char *editorReadPaste(int *len);
int getWindowSize(int *rows, int *cols);
void initSignalHandlers(void);
void editorHandleFatalSignal(void);

/* config.c -- Defaults and ~/.kilorc / ./.kilorc parsing */
void editorSetDefaults(void);
void editorLoadConfig(void);

/* syntax.c -- Syntax highlighting of rows */
void editorUpdateSyntax(erow *row);
void editorSelectSyntaxHighlight(void);

/* utf8.c -- UTF-8 decoding and display widths */
int utf8_is_cont(int c);
int utf8_decode(const char *s, int n, int *cp);
int utf8_encode(int cp, char *buf);
int utf8_is_control(int cp);
int utf8_width(int cp);
int editorCharLen(erow *row, int at);
int editorPrevCharStart(erow *row, int at);
int editorSnapCx(erow *row, int cx);
int editorStrWidth(const char *s, int len);
int editorStrFit(const char *s, int len, int maxcols);

/* row.c -- Rows: byte/render/column conversions, wrapping, row edits */
int editorRowCxToRx(erow *row, int cx);
int editorRowRxToCx(erow *row, int rx);
int editorRenderCol(erow *row, int rx);
int editorRowCxToCol(erow *row, int cx);
int editorRowColToCx(erow *row, int col);
void editorRowComputeWrap(erow *row);
void editorUpdateRow(erow *row);
void editorInsertRow(int at, char *s, size_t len);
void editorFreeRow(erow *row);
void editorDelRow(int at);
void editorRowInsertChar(erow *row, int at, int c);
void editorRowAppendString(erow *row, char *s, size_t len);
void editorRowDelChar(erow *row, int at);
void editorRowSetText(erow *row, const char *s, int len);
void editorSplitRowAt(int at, int col);

/* undo.c -- Undo/redo journal */
void editorUndoFreeTransaction(struct undoTransaction *t);
void editorFreeBufferUndo(struct editorBuffer *b);
void editorUndoStackPush(struct undoStack *st, struct undoTransaction *t);
char *editorUndoSnapRow(erow *row);
void editorUndoPushRecord(int op, int idx, char *a, char *b);
void editorUndoRecordRow(erow *row, char *oldtext);
void editorBeginTransaction(int typing, int may_reuse);
void editorEndTransaction(void);
void editorRecomputeSyntaxAll(void);
void editorUndo(void);
void editorRedo(void);
int editorBufferDirty(struct editorBuffer *b);

/* history.c -- Persistent undo history (.<file>.kilo-history) */
void editorSaveHistory(void);
void editorLoadHistory(const char *filename);

/* edit.c -- Editing operations: typing, newlines, indentation, line commands, word motions */
void editorInsertCharRaw(int c);
void editorInsertChar(int c);
void editorInsertTab(void);
void editorInsertNewline(void);
void editorDelChar(void);
void editorGoToLine(void);
void editorDuplicateLine(void);
void editorDeleteWholeLine(void);
void editorIndentSelection(int dedent);
void editorMoveLine(int dir);
void editorWordForward(void);
void editorWordBack(void);
void editorDeleteWordBack(void);
void editorDeleteWordForward(void);
int editorTrimTrailingWhitespace(void);
void editorToggleComment(void);
int editorWrapLimit(void);

/* clipboard.c -- Selection, copy, cut and paste */
int editorSelectionRange(int *sy1, int *sx1, int *sy2, int *sx2);
int editorSelectionRxRange(erow *row, int filerow, int *rx1, int *rx2);
void editorSetMark(void);
void editorClearSelection(void);
void editorDeleteSelection(void);
void editorCopySelection(void);
void editorInsertText(const char *text, int len);
void editorCutSelection(void);
void editorPaste(void);
void editorClipboardRemember(const char *text, int len);
void editorPasteTracked(void);
void editorPasteForget(void);
void editorPastePrevious(void);

/* fileio.c -- Reading and writing files */
char *editorRowsToString(int *buflen);
char *editorBufferToFileString(struct editorBuffer *b, int *buflen);
int editorWriteFileAtomic(const char *path, const char *buf, int len, mode_t newmode);
void editorOpen(char *filename);
int editorReloadBuffer(int idx);
void editorReloadCurrent(void);
int editorCheckDiskChanges(void);
void editorSave(void);

/* recovery.c -- Recovery (swap) files for unsaved changes */
void editorSwapRemove(struct editorBuffer *b);
void editorSwapTick(void);
void editorEmergencySave(void);
void editorEmergencyReport(void);
void editorCheckSwap(void);

/* search.c -- Incremental search, and find & replace */
void editorFind(void);
void editorReplace(void);

/* render.c -- Screen layout and drawing */
void editorPrepareLayout(void);
int editorVLine(int rowidx);
int editorRowSegAt(erow *row, int rx);
void editorScroll(void);
void editorRefreshScreen(void);
void editorDrawPane(struct abuf *lines, int focused, int *cur_y, int *cur_x);
void editorSetStatusMessage(const char *fmt, ...);
void abAppend(struct abuf *ab, const char *s, int len);
void abFree(struct abuf *ab);

/* theme.c -- Colour themes: built-in palettes and colour values from .kilorc */
int editorParseStyle(const char *value, char *out);
int editorSetTheme(const char *name);
int editorSetStyleOverride(const char *style, const char *value);
void editorApplyTheme(void);
int editorStyleSeq(int style, int reverse, char *buf, int size);

/* recent.c -- The list of recently opened files, kept between sessions */
void editorRecentAdd(const char *filename);
int editorRecentFiles(char ***list);
void editorPlaceRemember(struct editorBuffer *b);
void editorPlaceRestore(void);

/* picker.c -- The Ctrl-O file picker: recent files, folders, filtering */
void editorDrawPicker(void);
char *editorPickFile(const char *start_text);

/* grep.c -- Search in all files under the current folder */
void editorDrawGrep(void);
void editorSearchFiles(const char *start);
void editorListBar(struct abuf *ab, const char *text);
int editorListText(struct abuf *ab, const char *s, int len, int maxcols);

/* rect.c -- Column (rectangle) editing */
int editorRectActive(void);
int editorRectRxRange(erow *row, int filerow, int *rx1, int *rx2);
int editorRectCursorCol(int *col);
void editorRectExit(void);
void editorRectMouse(int start, int y, int col);
void editorRectPaste(void);
int editorRectKey(int c);
void editorOsc52Copy(const char *data, int len);

/* filter.c -- Send the selection (or the file) through a shell command */
void editorFilter(void);
void editorUnreadBytes(const char *s, int n, int record);

/* tetris.c -- Alt-X Tetris, because Emacs has one */
void editorDrawTetris(void);
void editorTetris(void);
char *editorStatePath(const char *name, int create);

/* menu.c -- Alt-X: every command in a list you can search */
void editorDrawMenu(void);
void editorCommandMenu(void);

/* compile.c -- Run a build command and jump to the errors it reports */
void editorDrawCompile(void);
void editorCompile(void);
void editorCompileNext(int dir);

/* split.c -- Two panes side by side */
int editorSplitOn(void);
int editorSplitActive(void);
int editorSplitPaneWidth(void);
int editorSplitPaneX(int p);
int editorSplitPaneAt(int x);
void editorLayoutActive(void);
void editorSplitToggle(void);
void editorSplitFocus(int p);
void editorSplitBufferClosed(int idx);
void editorSplitDrawOther(struct abuf *lines);

/* text.c -- Word completion, rewrapping paragraphs, case changes, transpose */
void editorComplete(void);
void editorChangeCase(int key);
void editorTranspose(void);
void editorRewrap(void);

/* jumps.c -- Jump back (Alt-,) and forward (Alt-.) between places */
void editorJumpRecord(void);
void editorJumpRecordAt(int cy, int cx);
void editorJumpBack(void);
void editorJumpForward(void);

/* macro.c -- Keyboard macros: record keys (F3), play them back (F4) */
int editorMacroRecording(void);
int editorMacroPlaying(void);
void editorMacroKeyStart(void);
void editorMacroRecordByte(char c);
void editorMacroDropKey(void);
int editorMacroFeed(char *c, int key_start);
void editorMacroStartStop(void);
void editorMacroPlay(void);
void editorMacroRepeat(void);

/* help.c -- The F1 help screen: every key on one scrollable page */
void editorDrawHelp(void);
void editorShowHelp(void);

/* input.c -- Prompts, cursor movement and mouse handling */
void editorIdle(void);
int editorConfirm(const char *msg, const char *choices);
char *editorPromptEx(char *prompt, void (*callback)(char *, int), int allow_empty);
char *editorPrompt(char *prompt, void (*callback)(char *, int));
void editorMoveCursor(int key);
void editorPageMove(int dir);
void editorHandleMouse(void);

/* modal.c -- Modal (vi-style) normal-mode commands */
void editorNormalCommand(int c);

/* buffers.c -- Multiple buffers */
void editorAddBuffer(char *filename);
void editorCloseBuffer(void);

/* keys.c -- Key dispatch: what each key does */
void editorProcessKeypress(void);

#endif /* KILO_H */
