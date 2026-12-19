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

#define KILO_VERSION "0.1.0"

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
    MOUSE_EVENT      /* SGR mouse report; details in mouse_* below */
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

#define HL_HIGHLIGHT_NUMBERS (1<<0)
#define HL_HIGHLIGHT_STRINGS (1<<1)
#define HL_CHAR_LITERALS     (1<<2) /* ' = char literal ('x') or lifetime ('a) */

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
    int hl_open_comment;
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
    int sel_explicit; /* set with Ctrl-Space: plain arrows extend the selection */
    /* how the file looked on disk, so saving writes it back the same way */
    int crlf;          /* lines ended in \r\n */
    int no_eol;        /* the last line had no trailing newline */
    int have_stat;     /* disk_mtime/disk_size are valid */
    struct timespec disk_mtime;
    off_t disk_size;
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
    char statusmsg[256];
    time_t statusmsg_time;
    int in_prompt;                /* a prompt is reading keys: keep its text */
};

struct editorConfig E;

/* Pointer to the buffer being edited. */
#define CB (&E.buf[E.active])

/* Display layout, recomputed on every screen refresh. */
static int editor_gw;        /* width of the line-number gutter (0 if off) */
static int editor_textcols;  /* text columns available (screencols - gutter) */
static int editor_wrap_cols; /* wrap width baked into erow.wrap data (0 = off) */

/* Matching-bracket highlight, recomputed every refresh. */
static int match_valid;
static int match_row1, match_cx1;
static int match_row2, match_cx2;

/*** filetypes ***/

char *C_HL_extensions[] = { ".c", ".h", ".cpp", ".cc", ".cxx", ".hpp", ".hh", NULL };
char *C_HL_keywords[] = {
    "switch", "if", "while", "for", "break", "continue", "return", "else",
    "struct", "union", "typedef", "static", "enum", "class", "case",

    "int|", "long|", "double|", "float|", "char|", "unsigned|", "signed|",
    "void|", NULL
};

char *PY_HL_extensions[] = { ".py", ".pyw", NULL };
char *PY_HL_keywords[] = {
    "def", "class", "if", "elif", "else", "for", "while", "break", "continue",
    "return", "import", "from", "as", "with", "try", "except", "finally",
    "raise", "pass", "lambda", "global", "nonlocal", "assert", "del", "in",
    "is", "not", "and", "or", "yield", "async", "await", "match", "case",
    "True", "False", "None",

    "int|", "float|", "str|", "bool|", "list|", "dict|", "set|", "tuple|",
    "bytes|", "object|", NULL
};

char *JS_HL_extensions[] = { ".js", ".jsx", ".mjs", ".cjs", NULL };
char *JS_HL_keywords[] = {
    "function", "return", "if", "else", "for", "while", "do", "break",
    "continue", "switch", "case", "default", "var", "let", "const", "class",
    "extends", "super", "new", "this", "typeof", "instanceof", "delete",
    "in", "of", "try", "catch", "finally", "throw", "async", "await",
    "yield", "import", "export", "from", "static", "null", "undefined",
    "true", "false",

    "number|", "string|", "boolean|", "object|", "symbol|", "bigint|",
    "any|", "unknown|", "never|", "void|", "enum|", "interface|", "type|",
    "namespace|", "declare|", "abstract|", "implements|", "readonly|",
    "public|", "private|", "protected|", NULL
};

char *TS_HL_extensions[] = { ".ts", ".tsx", NULL };

char *RS_HL_extensions[] = { ".rs", NULL };
char *RS_HL_keywords[] = {
    "fn", "let", "mut", "const", "static", "if", "else", "match", "while",
    "loop", "for", "in", "break", "continue", "return", "struct", "enum",
    "trait", "impl", "pub", "crate", "mod", "use", "as", "where", "unsafe",
    "async", "await", "move", "ref", "dyn", "true", "false", "self", "Self",
    "super", "extern",

    "i8|", "i16|", "i32|", "i64|", "i128|", "isize|", "u8|", "u16|", "u32|",
    "u64|", "u128|", "usize|", "f32|", "f64|", "bool|", "char|", "str|",
    "String|", "Vec|", "Option|", "Result|", "Box|", "Rc|", "Arc|",
    "RefCell|", "HashMap|", "HashSet|", NULL
};

char *GO_HL_extensions[] = { ".go", NULL };
char *GO_HL_keywords[] = {
    "package", "import", "func", "return", "if", "else", "for", "range",
    "switch", "case", "default", "break", "continue", "go", "defer",
    "select", "chan", "var", "const", "type", "struct", "interface", "map",
    "fallthrough", "goto", "nil", "true", "false",

    "int|", "int8|", "int16|", "int32|", "int64|", "uint|", "uint8|",
    "uint16|", "uint32|", "uint64|", "uintptr|", "float32|", "float64|",
    "complex64|", "complex128|", "byte|", "rune|", "string|", "bool|",
    "error|", "any|", NULL
};

char *SH_HL_extensions[] = { ".sh", ".bash", ".zsh", ".bashrc", ".profile", NULL };
char *SH_HL_keywords[] = {
    "if", "then", "else", "elif", "fi", "for", "while", "until", "do",
    "done", "case", "esac", "function", "return", "exit", "export", "local",
    "readonly", "declare", "unset", "shift", "source", "alias", "eval",
    "exec", "trap", "set",

    "echo|", "printf|", "read|", "cd|", "pushd|", "popd|", "jobs|", "fg|",
    "bg|", "wait|", "test|", "type|", "pwd|", "kill|", NULL
};

char *JSON_HL_extensions[] = { ".json", NULL };
char *JSON_HL_keywords[] = { "true", "false", "null", NULL };

char *MD_HL_extensions[] = { ".md", ".markdown", NULL };
char *MD_HL_keywords[] = { NULL };

char *HTML_HL_extensions[] = { ".html", ".htm", NULL };
char *HTML_HL_keywords[] = {
    "html", "head", "body", "title", "meta", "link", "script", "style",
    "div", "span", "p", "a", "img", "ul", "ol", "li", "table", "tr", "td",
    "th", "form", "input", "button", "select", "option", "textarea", "label",
    "h1", "h2", "h3", "h4", "h5", "h6", "header", "footer", "nav", "main",
    "section", "article", "aside", "br", "hr", "strong", "em", "small", NULL
};

char *CSS_HL_extensions[] = { ".css", NULL };
char *CSS_HL_keywords[] = {
    "color", "background-color", "border", "margin", "padding", "font-family",
    "font-size", "font-weight", "text-align", "display", "position", "top",
    "left", "right", "bottom", "width", "height", "float", "clear", "z-index",
    "overflow", "cursor", "opacity", "transition", "transform", NULL
};

char *LUA_HL_extensions[] = { ".lua", NULL };
char *LUA_HL_keywords[] = {
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
    "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return",
    "then", "true", "until", "while",
    "print|", "pairs|", "ipairs|", "type|", "tonumber|", "tostring|",
    "require|", "assert|", "error|", "select|", "next|", "string|",
    "table|", "math|", "io|", "os|", "setmetatable|", "getmetatable|", NULL
};

char *RB_HL_extensions[] = { ".rb", NULL };
char *RB_HL_keywords[] = {
    "def", "end", "if", "elsif", "else", "unless", "while", "until", "for",
    "do", "class", "module", "begin", "rescue", "ensure", "return", "yield",
    "true", "false", "nil", "self", "super", "and", "or", "not", "in", "then",
    "case", "when", "require", "require_relative", "include", "extend",
    "puts|", "print|", "p|", "gets|", "raise|", "lambda|", "proc|",
    "attr_accessor|", "attr_reader|", "attr_writer|", NULL
};

char *MK_HL_extensions[] = { ".mk", ".mak", "Makefile", "makefile", "GNUmakefile", NULL };
char *MK_HL_keywords[] = {
    "ifeq", "ifneq", "ifdef", "ifndef", "else", "endif", "include",
    "define", "endef", "export", "unexport", "override", "vpath", NULL
};

char *F_HL_extensions[] = {
    ".f", ".for", ".f77", ".f90", ".f95", ".f03", ".f08",
    ".F", ".FOR", ".F77", ".F90", ".F95", ".F03", ".F08", NULL
};
char *F_HL_keywords[] = {
    "program", "module", "end", "use", "only", "implicit", "none",
    "subroutine", "function", "contains", "interface", "procedure", "entry",
    "if", "then", "else", "elseif", "do", "while", "select", "case",
    "default", "where", "elsewhere", "forall",
    "return", "stop", "exit", "cycle", "call", "continue",
    "intrinsic", "external", "public", "private", "parameter", "allocatable",
    "pointer", "target", "optional", "intent", "inout", "dimension", "save",
    "data", "common", "equivalence", "namelist", "bind", "type", "class",
    "sequence", "result", "pure", "elemental", "recursive", "value",
    "volatile", "protected", "block", "abstract", "extends", "final",
    "generic", "operator", "assignment", "true", "false",
    /* intrinsic types (green) */
    "integer|", "real|", "complex|", "logical|", "character|", "double|",
    /* common intrinsics and I/O (green) */
    "print|", "write|", "read|", "open|", "close|", "format|", "allocate|",
    "deallocate|", "abs|", "sin|", "cos|", "tan|", "sqrt|", "exp|", "log|",
    "max|", "min|", "mod|", "int|", "dble|", "char|", "len|", "size|",
    "shape|", "sum|", "product|", "count|", "maxval|", "minval|",
    "dot_product|", "matmul|", "transpose|", "trim|", "adjustl|", "adjustr|",
    "len_trim|", "index|", "scan|", "verify|", "null|", "new_line|", NULL
};

struct editorSyntax HLDB[] = {
    {"c", C_HL_extensions, C_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"python", PY_HL_extensions, PY_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"javascript", JS_HL_extensions, JS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"typescript", TS_HL_extensions, JS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"rust", RS_HL_extensions, RS_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS | HL_CHAR_LITERALS},
    {"go", GO_HL_extensions, GO_HL_keywords, "//", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"shell", SH_HL_extensions, SH_HL_keywords, "#", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"json", JSON_HL_extensions, JSON_HL_keywords, "", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"markdown", MD_HL_extensions, MD_HL_keywords, "", "<!--", "-->", 0},
    {"html", HTML_HL_extensions, HTML_HL_keywords, "", "<!--", "-->", 0},
    {"css", CSS_HL_extensions, CSS_HL_keywords, "", "/*", "*/",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"lua", LUA_HL_extensions, LUA_HL_keywords, "--", "--[[", "]]",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"ruby", RB_HL_extensions, RB_HL_keywords, "#", "=begin", "=end",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS},
    {"make", MK_HL_extensions, MK_HL_keywords, "#", "", "", 0},
    {"fortran", F_HL_extensions, F_HL_keywords, "!", "", "",
     HL_HIGHLIGHT_NUMBERS | HL_HIGHLIGHT_STRINGS}
};

#define HLDB_ENTRIES (sizeof(HLDB) / sizeof(HLDB[0]))

/*** prototypes ***/

void editorSetStatusMessage(const char *fmt, ...);
void editorRefreshScreen(void);
char *editorPrompt(char *prompt, void (*callback)(char *, int));
char *editorPromptEx(char *prompt, void (*callback)(char *, int), int allow_empty);
int editorReadKey(void);
void editorSetDefaults(void);
void editorLoadConfig(void);
void editorUpdateSyntax(erow *row);
int editorSyntaxToColor(int hl);
void editorSelectSyntaxHighlight(void);
int editorRowCxToRx(erow *row, int cx);
int editorRowRxToCx(erow *row, int rx);
void editorRowComputeWrap(erow *row);
void editorUpdateRow(erow *row);
void editorInsertRow(int at, char *s, size_t len);
void editorFreeRow(erow *row);
void editorDelRow(int at);
void editorRowInsertChar(erow *row, int at, int c);
void editorRowAppendString(erow *row, char *s, size_t len);
void editorRowDelChar(erow *row, int at);
void editorSplitRowAt(int at, int col);
int editorWrapLimit(void);
void editorInsertCharRaw(int c);
void editorInsertChar(int c);
void editorInsertTab(void);
void editorInsertNewlineRaw(void);
void editorInsertNewline(void);
void editorDelChar(void);
int editorVLine(int rowidx);
int editorRowSegAt(erow *row, int rx);
int editorCharAt(int cy, int cx);
void editorCursorAdvance(void);
void editorCursorRetreat(void);
void editorWordForward(void);
void editorWordBack(void);
int editorSelectionRange(int *sy1, int *sx1, int *sy2, int *sx2);
int editorSelectionRxRange(erow *row, int filerow, int *rx1, int *rx2);
void editorSetMark(void);
void editorClearSelection(void);
void editorDeleteSelection(void);
void editorOsc52Copy(const char *data, int len);
void editorCopySelection(void);
void editorPaste(void);
void editorInsertText(const char *text, int len);
void editorCutSelection(void);
void editorRowSetText(erow *row, const char *s, int len);
int editorStrWidth(const char *s, int len);
int editorStrFit(const char *s, int len, int maxcols);
int editorRenderCol(erow *row, int rx);
int editorRowCxToCol(erow *row, int cx);
int editorRowColToCx(erow *row, int col);
int editorReadUtf8Rest(int lead, char *buf);
char *editorReadPaste(int *len);
int editorConfirm(const char *msg, const char *choices);
void editorReplace(void);
void editorHandleMouse(void);
void editorSwapRemove(struct editorBuffer *b);
char *editorRowsToString(int *buflen);
void editorOpen(char *filename);
void editorSave(void);
void editorSaveHistory(void);
void editorLoadHistory(const char *filename);
void editorFindCallback(char *query, int key);
void editorFind(void);
struct abuf;
void abAppend(struct abuf *ab, const char *s, int len);
void abFree(struct abuf *ab);
void editorPrepareLayout(void);
void editorScroll(void);
void editorDrawRowSegment(struct abuf *ab, erow *row, int seg, int filerow);
void editorDrawRows(struct abuf *ab);
void editorDrawStatusBar(struct abuf *ab);
void editorDrawMessageBar(struct abuf *ab);
void editorMoveCursor(int key);
void editorNormalCommand(int c);
void editorProcessKeypress(void);
void editorAddBuffer(char *filename);
void editorCloseBuffer(void);
char *editorUndoSnapRow(erow *row);
void editorUndoRecordRow(erow *row, char *oldtext);
void editorUndoPushRecord(int op, int idx, char *a, char *b);
void editorBeginTransaction(int typing, int may_reuse);
void editorEndTransaction(void);
void editorApplyTransaction(struct undoTransaction *t, int undoing);
void editorUndoSetRowText(int idx, char *text);
void editorRecomputeSyntaxAll(void);
void editorUndo(void);
void editorRedo(void);
int editorBufferDirty(struct editorBuffer *b);
void editorFreeBufferUndo(struct editorBuffer *b);
void editorGoToLine(void);
void editorDuplicateLine(void);
void editorDeleteWholeLine(void);
int editorIndentLine(erow *row, int dedent);
void editorIndentSelection(int dedent);
void editorMoveLine(int dir);
void editorUpdateMatchingBrackets(void);
void initSignalHandlers(void);
void initEditor(void);

/*** terminal ***/

/* Mouse report decoded by editorReadKey() when it returns MOUSE_EVENT. */
static int mouse_button;   /* SGR button code (0 left, 32+ motion, 64/65 wheel) */
static int mouse_x, mouse_y; /* 0-based screen cell */
static int mouse_release;  /* 1 for a button release ('m') */

static int term_raw = 0;   /* raw mode (and the extra screen modes) is on */

/* Leave the alternate screen, switch off paste/mouse reporting and restore
   the original terminal settings. Safe to call more than once and from a
   signal context (it only uses write() and tcsetattr()). */
static void terminalRestore(void) {
    if (!term_raw) return;
    term_raw = 0;
    const char *seq = "\x1b[?1006l\x1b[?1002l\x1b[?1000l"  /* mouse off */
                      "\x1b[?2004l"                          /* paste off */
                      "\x1b[?1049l";                         /* main screen */
    if (write(STDOUT_FILENO, seq, strlen(seq)) < 0) { /* nothing to do */ }
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &E.orig_termios);
}

void editorEmergencySave(void);
void editorEmergencyReport(void);

void die(const char *s) {
    int saved = errno;
    editorEmergencySave();
    terminalRestore();
    errno = saved;
    perror(s);
    editorEmergencyReport();
    exit(1);
}

void disableRawMode(void) {
    terminalRestore();
}

void enableRawMode(void) {
    if (tcgetattr(STDIN_FILENO, &E.orig_termios) == -1) die("tcgetattr");
    atexit(disableRawMode);

    struct termios raw = E.orig_termios;
    raw.c_iflag &= ~(BRKINT | ICRNL | INPCK | ISTRIP | IXON);
    raw.c_oflag &= ~(OPOST);
    raw.c_cflag |= (CS8);
    raw.c_lflag &= ~(ECHO | ICANON | IEXTEN | ISIG);
    raw.c_cc[VMIN] = 0;
    raw.c_cc[VTIME] = 1;

    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) == -1) die("tcsetattr");
    term_raw = 1;

    /* Alternate screen, so quitting gives back what was on the terminal;
       bracketed paste, so pasted text arrives marked instead of as typing;
       and (optionally) mouse reports in SGR format. */
    const char *seq = "\x1b[?1049h\x1b[?2004h";
    if (write(STDOUT_FILENO, seq, strlen(seq)) < 0) die("write");
    if (E.mouse) {
        seq = "\x1b[?1000h\x1b[?1002h\x1b[?1006h";
        if (write(STDOUT_FILENO, seq, strlen(seq)) < 0) die("write");
    }
}

/* Read one byte. While no key is pressed, keep the screen fresh (resizes,
   expiring status messages), write recovery files, and act on termination
   signals. Returns 0 if `idle` is 0 and nothing arrived within ~0.1s. */
void editorIdle(void);
static int readByte(char *c, int idle) {
    for (;;) {
        int nread = read(STDIN_FILENO, c, 1);
        if (nread == 1) return 1;
        if (nread == -1 && errno != EAGAIN && errno != EINTR) die("read");
        if (!idle) return 0;
        editorIdle();
    }
}

/* Parse an SGR mouse report: \x1b[<b;x;y(M|m), the "\x1b[<" already read. */
static int editorReadMouse(void) {
    int vals[3] = {0, 0, 0};
    int n = 0;
    char ch;
    while (readByte(&ch, 0)) {
        if (isdigit((unsigned char)ch)) {
            vals[n] = vals[n] * 10 + (ch - '0');
        } else if (ch == ';') {
            if (++n > 2) return '\x1b';
        } else if (ch == 'M' || ch == 'm') {
            if (n != 2) return '\x1b';
            mouse_button = vals[0];
            mouse_x = vals[1] - 1;
            mouse_y = vals[2] - 1;
            mouse_release = (ch == 'm');
            return MOUSE_EVENT;
        } else {
            return '\x1b';
        }
    }
    return '\x1b';
}

int editorReadKey(void) {
    char c;
    readByte(&c, 1);

    if (c == '\x1b') {
        char seq[4];

        if (!readByte(&seq[0], 0)) return '\x1b';

        if (seq[0] == '[') {
            if (!readByte(&seq[1], 0)) return '\x1b';

            if (seq[1] == '<') return editorReadMouse();

            if (seq[1] >= '0' && seq[1] <= '9') {
                /* Extended CSI parsing: \x1b[<params><final>. Lets us
                   understand sequences like \x1b[1;2D (Shift-Left). */
                char params[16];
                int pl = 0;
                char final_byte = 0;

                params[pl++] = seq[1];
                params[pl] = '\0';

                while (pl < 15) {
                    if (!readByte(&final_byte, 0)) return '\x1b';
                    if (isdigit((unsigned char)final_byte) || final_byte == ';') {
                        params[pl++] = final_byte;
                        params[pl] = '\0';
                        continue;
                    }
                    break; /* final byte of the sequence */
                }

                int p1 = atoi(params);
                int p2 = 0;
                char *semi = strchr(params, ';');
                if (semi) p2 = atoi(semi + 1);

                if (final_byte == '~') {
                    switch (p1) {
                        case 1: case 7: return HOME_KEY;
                        case 3: return DEL_KEY;
                        case 4: case 8: return END_KEY;
                        case 5: return PAGE_UP;
                        case 6: return PAGE_DOWN;
                        case 200: return PASTE_START;
                    }
                } else if (final_byte == 'A' || final_byte == 'B' ||
                           final_byte == 'C' || final_byte == 'D') {
                    int base = ARROW_LEFT;
                    if (final_byte == 'A') base = ARROW_UP;
                    else if (final_byte == 'B') base = ARROW_DOWN;
                    else if (final_byte == 'C') base = ARROW_RIGHT;
                    if (p2 == 2) return base + 10; /* shifted arrow */
                    if (p2 == 3) {
                        if (base == ARROW_UP) return ALT_ARROW_UP;
                        if (base == ARROW_DOWN) return ALT_ARROW_DOWN;
                    }
                    return base;
                } else if (final_byte == 'H') {
                    return HOME_KEY;
                } else if (final_byte == 'F') {
                    return END_KEY;
                }
                return '\x1b';
            } else {
                switch (seq[1]) {
                    case 'A': return ARROW_UP;
                    case 'B': return ARROW_DOWN;
                    case 'C': return ARROW_RIGHT;
                    case 'D': return ARROW_LEFT;
                    case 'H': return HOME_KEY;
                    case 'F': return END_KEY;
                    case 'Z': return SHIFT_TAB;
                }
            }
        } else if (seq[0] == 'O') {
            if (!readByte(&seq[1], 0)) return '\x1b';
            switch (seq[1]) {
                case 'H': return HOME_KEY;
                case 'F': return END_KEY;
            }
        } else {
            /* Escape followed by another byte: treat it as Alt-<byte>. */
            return META_KEY((unsigned char)seq[0]);
        }

        return '\x1b';
    } else {
        return (unsigned char)c;
    }
}

/* After a UTF-8 lead byte, read the rest of the character into buf (which
   gets the lead byte too). Returns the number of bytes in buf. */
int editorReadUtf8Rest(int lead, char *buf) {
    int need = 0;
    if (lead >= 0xF0 && lead < 0xF8) need = 3;
    else if (lead >= 0xE0) need = 2;
    else if (lead >= 0xC0) need = 1;
    buf[0] = (char)lead;
    int n = 1;
    while (need-- > 0) {
        char ch;
        if (!readByte(&ch, 0)) break;
        buf[n++] = ch;
        if (((unsigned char)ch & 0xC0) != 0x80) break; /* malformed: stop */
    }
    return n;
}

/* Read the body of a bracketed paste, up to the closing \x1b[201~. Line
   breaks (\r, \r\n or \n) become \n; NUL bytes are dropped. Returns a
   malloc'd buffer and its length in *len. */
char *editorReadPaste(int *len) {
    static const char endmark[] = "\x1b[201~";
    int cap = 256, n = 0;
    char *buf = malloc(cap);
    int idle = 0;

    while (1) {
        char ch;
        if (!readByte(&ch, 0)) {
            if (++idle > 20) break; /* ~2s without the end marker: give up */
            continue;
        }
        idle = 0;
        if (n + 1 >= cap) {
            cap *= 2;
            buf = realloc(buf, cap);
        }
        buf[n++] = ch;
        if (n >= 6 && memcmp(&buf[n - 6], endmark, 6) == 0) {
            n -= 6;
            break;
        }
    }

    /* normalise line endings and drop NULs, in place */
    int out = 0;
    for (int i = 0; i < n; i++) {
        char ch = buf[i];
        if (ch == '\0') continue;
        if (ch == '\r') {
            if (i + 1 < n && buf[i + 1] == '\n') i++;
            ch = '\n';
        }
        buf[out++] = ch;
    }
    buf[out] = '\0';
    *len = out;
    return buf;
}

int getCursorPosition(int *rows, int *cols) {
    char buf[32];
    unsigned int i = 0;

    if (write(STDOUT_FILENO, "\x1b[6n", 4) != 4) return -1;

    while (i < sizeof(buf) - 1) {
        if (read(STDIN_FILENO, &buf[i], 1) != 1) break;
        if (buf[i] == 'R') break;
        i++;
    }
    buf[i] = '\0';

    if (buf[0] != '\x1b' || buf[1] != '[') return -1;
    if (sscanf(&buf[2], "%d;%d", rows, cols) != 2) return -1;

    return 0;
}

int getWindowSize(int *rows, int *cols) {
    struct winsize ws;

    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == -1 || ws.ws_col == 0) {
        if (write(STDOUT_FILENO, "\x1b[999C\x1b[999B", 12) != 12) return -1;
        return getCursorPosition(rows, cols);
    } else {
        *cols = ws.ws_col;
        *rows = ws.ws_row;
        return 0;
    }
}

/*** signals ***/

static volatile sig_atomic_t sigwinch_pending = 0;
static volatile sig_atomic_t fatal_signal = 0;

static void handleSigwinch(int sig) {
    (void)sig;
    sigwinch_pending = 1;
}

/* SIGHUP (terminal closed), SIGTERM and friends: just note it. The main
   loop notices within ~0.1s, writes recovery files for unsaved buffers and
   exits; doing file I/O inside a signal handler is not safe. */
static void handleSigTerm(int sig) {
    fatal_signal = sig;
}

void initSignalHandlers(void) {
    struct sigaction sa;
    memset(&sa, 0, sizeof(sa));

    sa.sa_handler = handleSigwinch;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART; /* don't interrupt editorReadKey's read() */
    sigaction(SIGWINCH, &sa, NULL);

    sa.sa_handler = handleSigTerm;
    sa.sa_flags = 0;
    sigaction(SIGHUP, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGQUIT, &sa, NULL);

    /* writing to a closed terminal must not kill us before we have saved */
    sa.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &sa, NULL);
}

static void editorHandleFatalSignal(void) {
    int sig = fatal_signal;
    editorEmergencySave();
    terminalRestore();
    editorEmergencyReport();
    signal(sig, SIG_DFL);
    raise(sig);
    _exit(128 + sig);
}

/*** config file (~/.kilorc and ./.kilorc) ***/

void editorSetDefaults(void) {
    E.tab_stop = 8;
    E.quit_times = 3;
    E.soft_tabs = 1;
    E.auto_indent = 1;
    E.line_numbers = 1;
    E.wrap_mode = WRAP_SOFT;
    E.wrap_column = 0;
    E.modal = 0;
    E.osc52 = 1;
    E.auto_pairs = 1;
    E.mouse = 1;

    E.mode = MODE_NORMAL;
    E.buf = NULL;
    E.numbuffers = 0;
    E.active = 0;
    E.txn = NULL;
    E.in_undo = 0;
    E.last_char = 0;
    E.clipboard = NULL;
    E.clipboard_len = 0;
    E.statusmsg[0] = '\0';
    E.statusmsg_time = 0;
}

static char *editorConfigTrim(char *s) {
    while (*s == ' ' || *s == '\t') s++;
    char *end = s + strlen(s);
    while (end > s && (end[-1] == ' ' || end[-1] == '\t' ||
                       end[-1] == '\n' || end[-1] == '\r')) end--;
    *end = '\0';
    return s;
}

/* "yes"/"no"/"true"/"false"/"on"/"off"/"1"/"0" -> 1/0, else -1 */
static int editorConfigBool(const char *v) {
    if (!strcasecmp(v, "yes") || !strcasecmp(v, "true") ||
        !strcasecmp(v, "on") || !strcmp(v, "1")) return 1;
    if (!strcasecmp(v, "no") || !strcasecmp(v, "false") ||
        !strcasecmp(v, "off") || !strcmp(v, "0")) return 0;
    return -1;
}

static void editorConfigApply(char *line) {
    char *s = editorConfigTrim(line);
    if (*s == '\0' || *s == '#') return;

    char *p = s;
    while (*p && *p != '=' && *p != ' ' && *p != '\t') p++;
    if (*p == '\0') return;

    char *key = s;
    int sepc = *p;
    *p = '\0';
    p++;
    if (sepc == ' ' || sepc == '\t') {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '=') p++;
    }
    char *val = editorConfigTrim(p);

    for (char *k = key; *k; k++) *k = (char)tolower((unsigned char)*k);

    int b;
    if (!strcmp(key, "tab-stop") || !strcmp(key, "tabstop")) {
        int n = atoi(val);
        if (n >= 1 && n <= 64) E.tab_stop = n;
    } else if (!strcmp(key, "quit-times")) {
        int n = atoi(val);
        if (n >= 1 && n <= 100) E.quit_times = n;
    } else if (!strcmp(key, "soft-tabs") || !strcmp(key, "expandtab")) {
        b = editorConfigBool(val);
        if (b != -1) E.soft_tabs = b;
    } else if (!strcmp(key, "auto-indent")) {
        b = editorConfigBool(val);
        if (b != -1) E.auto_indent = b;
    } else if (!strcmp(key, "line-numbers")) {
        b = editorConfigBool(val);
        if (b != -1) E.line_numbers = b;
    } else if (!strcmp(key, "wrap")) {
        if (!strcasecmp(val, "none") || !strcasecmp(val, "off") ||
            !strcasecmp(val, "no")) E.wrap_mode = WRAP_NONE;
        else if (!strcasecmp(val, "soft")) E.wrap_mode = WRAP_SOFT;
        else if (!strcasecmp(val, "hard")) E.wrap_mode = WRAP_HARD;
    } else if (!strcmp(key, "wrap-column")) {
        int n = atoi(val);
        if (n >= 0 && n <= 1000) E.wrap_column = n;
    } else if (!strcmp(key, "modal")) {
        b = editorConfigBool(val);
        if (b != -1) E.modal = b;
    } else if (!strcmp(key, "system-clipboard") || !strcmp(key, "osc52")) {
        b = editorConfigBool(val);
        if (b != -1) E.osc52 = b;
    } else if (!strcmp(key, "auto-pairs")) {
        b = editorConfigBool(val);
        if (b != -1) E.auto_pairs = b;
    } else if (!strcmp(key, "mouse")) {
        b = editorConfigBool(val);
        if (b != -1) E.mouse = b;
    }
    /* unknown options are silently ignored */
}

void editorLoadConfigFile(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char *line = NULL;
    size_t linecap = 0;
    while (getline(&line, &linecap, fp) != -1) {
        editorConfigApply(line);
    }
    free(line);
    fclose(fp);
}

void editorLoadConfig(void) {
    const char *home = getenv("HOME");
    if (home && *home) {
        char path[512];
        snprintf(path, sizeof(path), "%s/.kilorc", home);
        editorLoadConfigFile(path);
    }
    /* a .kilorc in the current directory overrides the global one */
    editorLoadConfigFile(".kilorc");
}

/*** syntax highlighting ***/

int is_separator(int c) {
    c = (unsigned char)c;
    if (c >= 0x80) return 0; /* part of a UTF-8 character */
    return isspace(c) || c == '\0' || strchr(",.()+-/*=~%<>[];", c) != NULL;
}

void editorUpdateSyntax(erow *row) {
    /* Re-highlight a row and, if its open-block-comment state changed, cascade
       to the following rows. Written iteratively (not recursively) so a block
       comment spanning tens of thousands of lines cannot overflow the stack. */
    erow *r = row;
    while (r != NULL) {
        r->hl = realloc(r->hl, r->rsize + 1); /* +1: never realloc(p, 0) */
        memset(r->hl, HL_NORMAL, r->rsize);

        if (CB->syntax == NULL) return;

        char **keywords = CB->syntax->keywords;

        char *scs = CB->syntax->singleline_comment_start;
        char *mcs = CB->syntax->multiline_comment_start;
        char *mce = CB->syntax->multiline_comment_end;

        int scs_len = scs ? strlen(scs) : 0;
        int mcs_len = mcs ? strlen(mcs) : 0;
        int mce_len = mce ? strlen(mce) : 0;

        int prev_sep = 1;
        int in_string = (r->idx > 0) ? CB->row[r->idx - 1].hl_open_string : 0;
        int in_comment = (r->idx > 0 && CB->row[r->idx - 1].hl_open_comment);

        int i = 0;
        while (i < r->rsize) {
            char c = r->render[i];
            unsigned char prev_hl = (i > 0) ? r->hl[i - 1] : HL_NORMAL;

            if (scs_len && !in_string && !in_comment) {
                if (!strncmp(&r->render[i], scs, scs_len)) {
                    memset(&r->hl[i], HL_COMMENT, r->rsize - i);
                    break;
                }
            }

            if (mcs_len && mce_len && !in_string) {
                if (in_comment) {
                    r->hl[i] = HL_MLCOMMENT;
                    if (!strncmp(&r->render[i], mce, mce_len)) {
                        memset(&r->hl[i], HL_MLCOMMENT, mce_len);
                        i += mce_len;
                        in_comment = 0;
                        prev_sep = 1;
                        continue;
                    } else {
                        i++;
                        continue;
                    }
                } else if (!strncmp(&r->render[i], mcs, mcs_len)) {
                    memset(&r->hl[i], HL_MLCOMMENT, mcs_len);
                    i += mcs_len;
                    in_comment = 1;
                    continue;
                }
            }

            if (CB->syntax->flags & HL_HIGHLIGHT_STRINGS) {
                if (in_string) {
                    r->hl[i] = HL_STRING;
                    if (c == '\\' && i + 1 < r->rsize) {
                        r->hl[i + 1] = HL_STRING;
                        i += 2;
                        continue;
                    }
                    if (c == in_string) in_string = 0;
                    i++;
                    prev_sep = 1;
                    continue;
                } else if (c == '"') {
                    in_string = '"';
                    r->hl[i] = HL_STRING;
                    i++;
                    continue;
                } else if (c == '\'') {
                    if (CB->syntax->flags & HL_CHAR_LITERALS) {
                        /* ' is a char literal ('x' or '\x') or a lifetime
                           like 'a; only the char literal is a string. */
                        int clen = 0;
                        if (i + 2 < r->rsize && r->render[i + 1] != '\\' &&
                            r->render[i + 2] == '\'')
                            clen = 3;
                        else if (i + 3 < r->rsize && r->render[i + 1] == '\\' &&
                                 r->render[i + 3] == '\'')
                            clen = 4;
                        if (clen) {
                            memset(&r->hl[i], HL_STRING, clen);
                            i += clen;
                            prev_sep = 1;
                            continue;
                        }
                        /* a lifetime marker: leave it unhighlighted */
                    } else {
                        in_string = '\'';
                        r->hl[i] = HL_STRING;
                        i++;
                        continue;
                    }
                }
            }

            if (CB->syntax->flags & HL_HIGHLIGHT_NUMBERS) {
                if ((isdigit((unsigned char)c) && (prev_sep || prev_hl == HL_NUMBER)) ||
                    (c == '.' && prev_hl == HL_NUMBER)) {
                    r->hl[i] = HL_NUMBER;
                    i++;
                    prev_sep = 0;
                    continue;
                }
            }

            if (prev_sep) {
                int j;
                for (j = 0; keywords[j]; j++) {
                    int klen = strlen(keywords[j]);
                    int kw2 = keywords[j][klen - 1] == '|';
                    if (kw2) klen--;

                    if (!strncmp(&r->render[i], keywords[j], klen) &&
                        is_separator(r->render[i + klen])) {
                        memset(&r->hl[i], kw2 ? HL_KEYWORD2 : HL_KEYWORD1, klen);
                        i += klen;
                        break;
                    }
                }
                if (keywords[j] != NULL) {
                    prev_sep = 0;
                    continue;
                }
            }

            prev_sep = is_separator(c);
            i++;
        }

        int changed = (r->hl_open_comment != in_comment) ||
                      (r->hl_open_string != in_string);
        r->hl_open_comment = in_comment;
        r->hl_open_string = in_string;
        r = (changed && r->idx + 1 < CB->numrows) ? &CB->row[r->idx + 1] : NULL;
    }
}

int editorSyntaxToColor(int hl) {
    switch (hl) {
        case HL_COMMENT:
        case HL_MLCOMMENT: return 36;
        case HL_KEYWORD1: return 33;
        case HL_KEYWORD2: return 32;
        case HL_STRING: return 35;
        case HL_NUMBER: return 31;
        case HL_MATCH: return 34;
        case HL_MATCHALL: return 90;
        default: return 37;
    }
}

void editorSelectSyntaxHighlight(void) {
    CB->syntax = NULL;
    if (CB->filename == NULL) return;

    for (unsigned int j = 0; j < HLDB_ENTRIES; j++) {
        struct editorSyntax *s = &HLDB[j];
        unsigned int i = 0;
        while (s->filematch[i]) {
            char *p = strstr(CB->filename, s->filematch[i]);
            if (p != NULL) {
                int patlen = strlen(s->filematch[i]);
                if (s->filematch[i][0] != '.' || p[patlen] == '\0') {
                    CB->syntax = s;

                    int filerow;
                    for (filerow = 0; filerow < CB->numrows; filerow++) {
                        editorUpdateSyntax(&CB->row[filerow]);
                    }

                    return;
                }
            }
            i++;
        }
    }
}

/*** UTF-8 ***/

/* Text is kept as raw bytes. The cursor (cx) is a byte offset that always
   sits on the first byte of a character; rx is a byte offset into the
   rendered row (tabs expanded); a "column" is a position on screen, which
   is what wide characters (CJK, emoji) and tabs make differ from both. */

static int utf8_is_cont(int c) {
    return ((unsigned char)c & 0xC0) == 0x80;
}

/* Decode the character at s (n bytes available). Returns its length in
   bytes (at least 1) and stores the code point in *cp, or -1 for bytes that
   are not valid UTF-8 (they are then treated as one-byte characters). */
static int utf8_decode(const char *s, int n, int *cp) {
    const unsigned char *u = (const unsigned char *)s;
    if (n <= 0) { *cp = -1; return 1; }
    if (u[0] < 0x80) { *cp = u[0]; return 1; }
    int len, min;
    int c;
    if ((u[0] & 0xE0) == 0xC0) { len = 2; c = u[0] & 0x1F; min = 0x80; }
    else if ((u[0] & 0xF0) == 0xE0) { len = 3; c = u[0] & 0x0F; min = 0x800; }
    else if ((u[0] & 0xF8) == 0xF0) { len = 4; c = u[0] & 0x07; min = 0x10000; }
    else { *cp = -1; return 1; }
    if (len > n) { *cp = -1; return 1; }
    for (int i = 1; i < len; i++) {
        if ((u[i] & 0xC0) != 0x80) { *cp = -1; return 1; }
        c = (c << 6) | (u[i] & 0x3F);
    }
    if (c < min || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) {
        *cp = -1;
        return 1;
    }
    *cp = c;
    return len;
}

/* Rough East Asian Wide/Fullwidth test, used when the C library cannot
   tell us (for instance when the locale is not UTF-8). */
static int utf8_is_wide(int cp) {
    return (cp >= 0x1100 && cp <= 0x115F) || (cp >= 0x2E80 && cp <= 0x303E) ||
           (cp >= 0x3041 && cp <= 0x33FF) || (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0x4E00 && cp <= 0x9FFF) || (cp >= 0xA000 && cp <= 0xA4CF) ||
           (cp >= 0xAC00 && cp <= 0xD7A3) || (cp >= 0xF900 && cp <= 0xFAFF) ||
           (cp >= 0xFE30 && cp <= 0xFE4F) || (cp >= 0xFF00 && cp <= 0xFF60) ||
           (cp >= 0xFFE0 && cp <= 0xFFE6) || (cp >= 0x1F300 && cp <= 0x1F64F) ||
           (cp >= 0x1F900 && cp <= 0x1F9FF) || (cp >= 0x20000 && cp <= 0x3FFFD);
}

/* Is this something we must not send to the terminal as-is? */
static int utf8_is_control(int cp) {
    return cp < 0 || cp < 0x20 || cp == 0x7F || (cp >= 0x80 && cp < 0xA0);
}

/* Screen columns taken by a code point. Control characters and invalid
   bytes are drawn as a single inverse-video symbol. */
static int utf8_width(int cp) {
    if (utf8_is_control(cp)) return 1;
    if (cp < 0x80) return 1;
    int w = wcwidth((wchar_t)cp);
    if (w >= 0) return w;
    return utf8_is_wide(cp) ? 2 : 1;
}

/* Length of the character starting at chars[at], in bytes. */
static int editorCharLen(erow *row, int at) {
    if (at >= row->size) return 1;
    int cp;
    return utf8_decode(&row->chars[at], row->size - at, &cp);
}

/* Start of the character before byte offset `at`. */
static int editorPrevCharStart(erow *row, int at) {
    if (at <= 0) return 0;
    int p = at - 1;
    while (p > 0 && utf8_is_cont(row->chars[p]) && at - p < 4) p--;
    /* if what we found does not decode to exactly [p, at), step one byte */
    int cp;
    if (utf8_decode(&row->chars[p], row->size - p, &cp) != at - p) return at - 1;
    return p;
}

/* Move a byte offset back to the start of the character it is inside. */
static int editorSnapCx(erow *row, int cx) {
    if (cx > row->size) cx = row->size;
    if (cx <= 0 || cx == row->size) return cx < 0 ? 0 : cx;
    if (!utf8_is_cont(row->chars[cx])) return cx;
    int p = editorPrevCharStart(row, cx);
    int cp;
    int len = utf8_decode(&row->chars[p], row->size - p, &cp);
    return (p + len > cx) ? p : cx;
}

/* Display width of a string, and how many of its bytes fit in maxcols. */
int editorStrWidth(const char *s, int len) {
    int w = 0;
    for (int i = 0; i < len;) {
        int cp;
        int l = utf8_decode(&s[i], len - i, &cp);
        w += utf8_width(cp);
        i += l;
    }
    return w;
}

int editorStrFit(const char *s, int len, int maxcols) {
    int w = 0, i = 0;
    while (i < len) {
        int cp;
        int l = utf8_decode(&s[i], len - i, &cp);
        int cw = utf8_width(cp);
        if (w + cw > maxcols) break;
        w += cw;
        i += l;
    }
    return i;
}

/*** row operations ***/

/* chars offset -> render offset */
int editorRowCxToRx(erow *row, int cx) {
    int rx = 0, col = 0;
    int j = 0;
    if (cx > row->size) cx = row->size;
    while (j < cx) {
        if (row->chars[j] == '\t') {
            int n = E.tab_stop - (col % E.tab_stop);
            rx += n;
            col += n;
            j++;
        } else {
            int cp;
            int l = utf8_decode(&row->chars[j], row->size - j, &cp);
            rx += l;
            col += utf8_width(cp);
            j += l;
        }
    }
    return rx;
}

/* render offset -> chars offset (start of the character containing it) */
int editorRowRxToCx(erow *row, int rx) {
    int cur_rx = 0, col = 0;
    int cx = 0;
    while (cx < row->size) {
        int l, adv;
        if (row->chars[cx] == '\t') {
            adv = E.tab_stop - (col % E.tab_stop);
            l = 1;
            col += adv;
        } else {
            int cp;
            l = utf8_decode(&row->chars[cx], row->size - cx, &cp);
            adv = l;
            col += utf8_width(cp);
        }
        if (cur_rx + adv > rx) return cx;
        cur_rx += adv;
        cx += l;
    }
    return cx;
}

/* Screen column (from the start of the row) of render offset rx. */
int editorRenderCol(erow *row, int rx) {
    if (rx > row->rsize) rx = row->rsize;
    return editorStrWidth(row->render, rx);
}

int editorRowCxToCol(erow *row, int cx) {
    return editorRenderCol(row, editorRowCxToRx(row, cx));
}

/* chars offset of the character drawn at screen column col (or the end of
   the row if it is shorter). */
int editorRowColToCx(erow *row, int col) {
    int c = 0, cx = 0;
    while (cx < row->size) {
        int l, w;
        if (row->chars[cx] == '\t') {
            w = E.tab_stop - (c % E.tab_stop);
            l = 1;
        } else {
            int cp;
            l = utf8_decode(&row->chars[cx], row->size - cx, &cp);
            w = utf8_width(cp);
        }
        if (c + w > col) return cx;
        c += w;
        cx += l;
    }
    return cx;
}

/* Split the render of a long row into display segments for soft wrapping.
   Segments never split a character. editor_wrap_cols is the width baked
   into the stored data; it is kept in sync with the actual screen width by
   editorPrepareLayout(). */
void editorRowComputeWrap(erow *row) {
    free(row->wrap);
    row->wrap = NULL;
    row->nwrap = 1;
    if (editor_wrap_cols <= 0) return;

    int max = editor_wrap_cols;
    int cap = 8;
    int *starts = malloc(sizeof(int) * cap);
    int n = 1;
    starts[0] = 0;
    int col = 0;

    for (int rx = 0; rx < row->rsize;) {
        int cp;
        int l = utf8_decode(&row->render[rx], row->rsize - rx, &cp);
        int w = utf8_width(cp);
        if (col > 0 && col + w > max) {
            if (n == cap) {
                cap *= 2;
                starts = realloc(starts, sizeof(int) * cap);
            }
            starts[n++] = rx;
            col = 0;
        }
        col += w;
        rx += l;
    }

    row->wrap = starts;
    row->nwrap = n;
}

void editorUpdateRow(erow *row) {
    int tabs = 0;
    int j;
    for (j = 0; j < row->size; j++)
        if (row->chars[j] == '\t') tabs++;

    free(row->render);
    row->render = malloc(row->size + tabs * (E.tab_stop - 1) + 1);

    int idx = 0, col = 0;
    for (j = 0; j < row->size;) {
        if (row->chars[j] == '\t') {
            int n = E.tab_stop - (col % E.tab_stop);
            for (int k = 0; k < n; k++) row->render[idx++] = ' ';
            col += n;
            j++;
        } else {
            int cp;
            int l = utf8_decode(&row->chars[j], row->size - j, &cp);
            memcpy(&row->render[idx], &row->chars[j], l);
            idx += l;
            col += utf8_width(cp);
            j += l;
        }
    }
    row->render[idx] = '\0';
    row->rsize = idx;

    editorUpdateSyntax(row);
    editorRowComputeWrap(row);
}

void editorInsertRow(int at, char *s, size_t len) {
    if (at < 0 || at > CB->numrows) return;

    CB->row = realloc(CB->row, sizeof(erow) * (CB->numrows + 1));
    memmove(&CB->row[at + 1], &CB->row[at], sizeof(erow) * (CB->numrows - at));
    for (int j = at + 1; j <= CB->numrows; j++) CB->row[j].idx++;

    CB->row[at].idx = at;
    CB->row[at].size = len;
    CB->row[at].chars = malloc(len + 1);
    memcpy(CB->row[at].chars, s, len);
    CB->row[at].chars[len] = '\0';

    CB->row[at].rsize = 0;
    CB->row[at].render = NULL;
    CB->row[at].hl = NULL;
    CB->row[at].hl_open_comment = 0;
    CB->row[at].hl_open_string = 0;
    CB->row[at].nwrap = 1;
    CB->row[at].wrap = NULL;
    editorUpdateRow(&CB->row[at]);

    if (E.txn != NULL && !E.in_undo) {
        char *text = malloc(len + 1);
        memcpy(text, s, len);
        text[len] = '\0';
        editorUndoPushRecord(UNDO_INSERT_ROW, at, NULL, text);
    }

    CB->numrows++;
}

void editorFreeRow(erow *row) {
    free(row->render);
    free(row->chars);
    free(row->hl);
    free(row->wrap);
}

void editorDelRow(int at) {
    if (at < 0 || at >= CB->numrows) return;

    char *text = NULL;
    if (E.txn != NULL && !E.in_undo) {
        text = malloc(CB->row[at].size + 1);
        memcpy(text, CB->row[at].chars, CB->row[at].size + 1);
    }

    editorFreeRow(&CB->row[at]);
    memmove(&CB->row[at], &CB->row[at + 1], sizeof(erow) * (CB->numrows - at - 1));
    for (int j = at; j < CB->numrows - 1; j++) CB->row[j].idx--;
    CB->numrows--;

    if (text != NULL) editorUndoPushRecord(UNDO_DELETE_ROW, at, text, NULL);
}

void editorRowInsertChar(erow *row, int at, int c) {
    if (at < 0 || at > row->size) at = row->size;
    char *oldtext = editorUndoSnapRow(row);
    row->chars = realloc(row->chars, row->size + 2);
    memmove(&row->chars[at + 1], &row->chars[at], row->size - at + 1);
    row->size++;
    row->chars[at] = c;
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

void editorRowAppendString(erow *row, char *s, size_t len) {
    char *oldtext = editorUndoSnapRow(row);
    row->chars = realloc(row->chars, row->size + len + 1);
    memcpy(&row->chars[row->size], s, len);
    row->size += len;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

/* Delete the whole (possibly multi-byte) character starting at `at`. */
void editorRowDelChar(erow *row, int at) {
    if (at < 0 || at >= row->size) return;
    int n = editorCharLen(row, at);
    char *oldtext = editorUndoSnapRow(row);
    memmove(&row->chars[at], &row->chars[at + n], row->size - at - n + 1);
    row->size -= n;
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

/* Replace a row's whole text, journalled for undo. */
void editorRowSetText(erow *row, const char *s, int len) {
    char *oldtext = editorUndoSnapRow(row);
    char *text = malloc(len + 1);
    memcpy(text, s, len);
    text[len] = '\0';
    free(row->chars);
    row->chars = text;
    row->size = len;
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
}

/* Move chars[col..) of row `at` onto a new row inserted below it. Used both
   by Enter and by hard-wrapping. */
void editorSplitRowAt(int at, int col) {
    if (at < 0 || at >= CB->numrows) return;
    erow *row = &CB->row[at];
    if (col < 0) col = 0;
    if (col > row->size) col = row->size;

    char *oldtext = editorUndoSnapRow(row);

    int taillen = row->size - col;
    char *tail = malloc(taillen + 1);
    memcpy(tail, &row->chars[col], taillen);
    tail[taillen] = '\0';

    editorInsertRow(at + 1, tail, taillen);
    free(tail);

    row = &CB->row[at]; /* refetch: editorInsertRow may have moved the array */
    row->size = col;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);

    editorUndoRecordRow(&CB->row[at], oldtext);
}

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

long editorUndoTxnBytes(struct undoTransaction *t) {
    long bytes = sizeof(struct undoTransaction) + 64;
    for (int i = 0; i < t->nrecords; i++) {
        bytes += sizeof(struct undoRecord);
        if (t->records[i].a) bytes += strlen(t->records[i].a) + 1;
        if (t->records[i].b) bytes += strlen(t->records[i].b) + 1;
    }
    return bytes;
}

void editorFreeUndoStack(struct undoStack *st) {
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

struct undoTransaction *editorUndoStackPop(struct undoStack *st) {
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

void editorUndoSetRowText(int idx, char *text) {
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

void editorApplyTransaction(struct undoTransaction *t, int undoing) {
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

/*** editor operations ***/

int editorWrapLimit(void) {
    int limit = editor_textcols;
    if (limit < 1) limit = 1;
    if (E.wrap_column > 0 && E.wrap_column < limit) limit = E.wrap_column;
    return limit;
}

void editorInsertCharRaw(int c) {
    if (CB->cy == CB->numrows) {
        editorInsertRow(CB->numrows, "", 0);
    }
    editorRowInsertChar(&CB->row[CB->cy], CB->cx, c);
    CB->cx++;
}

/* Auto-pair support: which closing char an opener introduces (0 = none). */
static int editorPairCloser(int c) {
    switch (c) {
        case '(': return ')';
        case '[': return ']';
        case '{': return '}';
        case '"': return '"';
        default: return 0;
    }
}
static int editorIsCloser(int c) {
    return c == ')' || c == ']' || c == '}' || c == '"';
}

/* Insert a printable character; in hard-wrap mode, first move the current
   word onto a new line if the cursor is about to pass the wrap column. With
   auto-pairs on, typing an opener also inserts its partner, and typing a
   closer over an identical existing closer just skips past it. */
void editorInsertChar(int c) {
    if (CB->selecting) {
        editorDeleteSelection();
        editorInsertCharRaw(c);
        return;
    }

    if (E.auto_pairs) {
        int close = editorPairCloser(c);
        if (close) {
            editorInsertCharRaw(c);
            editorInsertCharRaw(close);
            CB->cx--; /* leave the cursor between the pair */
            return;
        }
        if (editorIsCloser(c) && CB->cy < CB->numrows &&
            CB->cx < CB->row[CB->cy].size &&
            (unsigned char)CB->row[CB->cy].chars[CB->cx] == c) {
            CB->cx++; /* skip over the existing closer */
            return;
        }
    }

    if (E.wrap_mode == WRAP_HARD && CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        int col = editorRowCxToCol(row, CB->cx);
        if (col + 1 > editorWrapLimit()) {
            /* scan back to the last space: that is where we break */
            int i = CB->cx;
            while (i > 0 && row->chars[i - 1] != ' ' && row->chars[i - 1] != '\t') i--;
            if (i > 0) {
                int old_cx = CB->cx;
                editorSplitRowAt(CB->cy, i - 1); /* tail keeps the separator */
                erow *cont = &CB->row[CB->cy + 1];
                /* drop the separator from the start of the continuation */
                if (cont->size > 0 &&
                    (cont->chars[0] == ' ' || cont->chars[0] == '\t')) {
                    editorRowDelChar(cont, 0);
                }
                CB->cy++;
                CB->cx = old_cx - i; /* where the cursor landed after the move */
            }
        }
        /* if no space was found, let the long word overflow instead of
           splitting it */
    }

    editorInsertCharRaw(c);
}

/* Soft indent: the Tab key inserts spaces up to the next tab stop. */
void editorInsertTab(void) {
    if (CB->selecting) editorDeleteSelection();

    if (CB->cy == CB->numrows) {
        editorInsertRow(CB->numrows, "", 0);
    }
    erow *row = &CB->row[CB->cy];
    int col = editorRowCxToCol(row, CB->cx);
    int n = E.tab_stop - (col % E.tab_stop);
    char spaces[65];
    memset(spaces, ' ', n);
    char *head = malloc(row->size + n + 1);
    memcpy(head, row->chars, CB->cx);
    memcpy(head + CB->cx, spaces, n);
    memcpy(head + CB->cx + n, row->chars + CB->cx, row->size - CB->cx);
    editorRowSetText(row, head, row->size + n);
    free(head);
    CB->cx += n;
}

/* Split the current row at the cursor without any auto-indentation. Used by
   pasting, and by editorInsertNewline() when indentation is not wanted. */
void editorInsertNewlineRaw(void) {
    if (CB->cy == CB->numrows) {
        editorInsertRow(CB->numrows, "", 0);
        CB->cx = 0;
    } else if (CB->cx == 0) {
        editorInsertRow(CB->cy, "", 0);
    } else {
        editorSplitRowAt(CB->cy, CB->cx);
    }
    CB->cy++;
    CB->cx = 0;
}

/* Enter: split the row, giving the new line the same indentation as the
   current one, plus one extra level if the current line opens a block. */
void editorInsertNewline(void) {
    if (!E.auto_indent || CB->cy >= CB->numrows) {
        editorInsertNewlineRaw();
        return;
    }

    if (CB->cx == 0) {
        /* Blank line above; the text below keeps its own indentation. */
        editorInsertNewlineRaw();
        return;
    }

    erow *row = &CB->row[CB->cy];
    char *oldtext = editorUndoSnapRow(row);

    int indent = 0;
    while (indent < row->size &&
           (row->chars[indent] == ' ' || row->chars[indent] == '\t')) indent++;

    /* one extra indent level if the text before the cursor opens a block */
    int extra = 0;
    for (int j = CB->cx - 1; j >= 0; j--) {
        if (!isspace((unsigned char)row->chars[j])) {
            if (row->chars[j] == '{' || row->chars[j] == '(' || row->chars[j] == '[')
                extra = 1;
            break;
        }
    }

    int extra_len = extra ? (E.soft_tabs ? E.tab_stop : 1) : 0;
    int indlen = indent + extra_len;

    char *prefix = malloc(indlen + 1);
    memcpy(prefix, row->chars, indent);
    memset(&prefix[indent], E.soft_tabs ? ' ' : '\t', extra_len);
    prefix[indlen] = '\0';

    int taillen = row->size - CB->cx;
    char *tail = malloc(indlen + taillen + 1);
    memcpy(tail, prefix, indlen);
    memcpy(&tail[indlen], &row->chars[CB->cx], taillen);
    tail[indlen + taillen] = '\0';

    editorInsertRow(CB->cy + 1, tail, indlen + taillen);
    free(tail);
    free(prefix);

    row = &CB->row[CB->cy]; /* refetch: the array may have moved */
    row->size = CB->cx;
    row->chars[row->size] = '\0';
    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);

    CB->cy++;
    CB->cx = indlen;
}

void editorDelChar(void) {
    if (CB->cy == CB->numrows) return;
    if (CB->cx == 0 && CB->cy == 0) return;

    erow *row = &CB->row[CB->cy];
    if (CB->cx > 0) {
        int deleted = 0;

        /* soft indent: Backspace removes a Tab key's worth of spaces */
        if (E.soft_tabs) {
            int col = editorRowCxToCol(row, CB->cx);
            int n = ((col - 1) % E.tab_stop) + 1;
            if (n > CB->cx) n = CB->cx;
            if (n > 1) {
                int all_spaces = 1;
                for (int j = CB->cx - n; j < CB->cx; j++) {
                    if (row->chars[j] != ' ') {
                        all_spaces = 0;
                        break;
                    }
                }
                if (all_spaces) {
                    char *oldtext = editorUndoSnapRow(row);
                    memmove(&row->chars[CB->cx - n], &row->chars[CB->cx],
                            row->size - CB->cx + 1);
                    row->size -= n;
                    editorUpdateRow(row);
                    editorUndoRecordRow(row, oldtext);
                    CB->cx -= n;
                    deleted = 1;
                }
            }
        }

        if (!deleted) {
            int p = editorPrevCharStart(row, CB->cx);
            editorRowDelChar(row, p);
            CB->cx = p;
        }
    } else {
        CB->cx = CB->row[CB->cy - 1].size;
        editorRowAppendString(&CB->row[CB->cy - 1], row->chars, row->size);
        editorDelRow(CB->cy);
        CB->cy--;
    }
}

/*** line editing helpers ***/

void editorGoToLine(void) {
    char *input = editorPrompt("Go to line: %s (ESC to cancel)", NULL);
    if (input == NULL) return;
    int n = atoi(input);
    free(input);
    if (n <= 0) {
        editorSetStatusMessage("Line number must be positive");
        return;
    }
    if (n > CB->numrows) n = CB->numrows;
    CB->cy = n - 1;
    CB->cx = 0;
    /* force a scroll so editorScroll() brings the line into view */
    CB->rowoff = CB->numrows;
    CB->segoff = 0;
    editorSetStatusMessage("Line %d", n);
}

void editorDuplicateLine(void) {
    if (CB->cy >= CB->numrows) return;
    erow *row = &CB->row[CB->cy];
    char *copy = malloc(row->size + 1);
    memcpy(copy, row->chars, row->size);
    copy[row->size] = '\0';
    editorBeginTransaction(0, 0);
    editorInsertRow(CB->cy + 1, copy, row->size);
    editorEndTransaction();
    free(copy);
    /* cursor stays on the original line, at the same column */
}

void editorDeleteWholeLine(void) {
    if (CB->numrows == 0) return;
    editorBeginTransaction(0, 0);
    if (CB->numrows == 1) {
        /* keep a single empty line rather than an empty buffer */
        erow *row = &CB->row[0];
        char *oldtext = editorUndoSnapRow(row);
        row->size = 0;
        row->chars[0] = '\0';
        editorUpdateRow(row);
        editorUndoRecordRow(row, oldtext);
    } else {
        editorDelRow(CB->cy);
        if (CB->cy >= CB->numrows) CB->cy = CB->numrows - 1;
    }
    editorEndTransaction();
    CB->cx = 0;
    editorClearSelection();
}

/* Indent (dedent == 0) or dedent one row by a single level. Returns the
   number of columns added (positive) or removed (negative). */
int editorIndentLine(erow *row, int dedent) {
    if (row->size == 0) return 0; /* never add or remove on empty lines */

    char *oldtext = editorUndoSnapRow(row);
    int delta;

    if (!dedent) {
        int n = E.soft_tabs ? E.tab_stop : 1;
        char lead = E.soft_tabs ? ' ' : '\t';
        char *newtext = malloc(row->size + n + 1);
        for (int i = 0; i < n; i++) newtext[i] = lead;
        memcpy(newtext + n, row->chars, row->size);
        newtext[row->size + n] = '\0';
        free(row->chars);
        row->chars = newtext;
        row->size += n;
        delta = n;
    } else {
        int removed = 0;
        if (row->chars[0] == '\t') {
            removed = 1;
        } else {
            while (removed < row->size && removed < E.tab_stop &&
                   row->chars[removed] == ' ')
                removed++;
        }
        if (removed == 0) {
            free(oldtext);
            return 0;
        }
        memmove(&row->chars[0], &row->chars[removed], row->size - removed);
        row->size -= removed;
        row->chars[row->size] = '\0';
        delta = -removed;
    }

    editorUpdateRow(row);
    editorUndoRecordRow(row, oldtext);
    return delta;
}

/* Indent or dedent the current line, or every line of a multi-line selection.
   A multi-line selection is kept (and its endpoints adjusted) so Tab/Shift-Tab
   can be repeated. */
void editorIndentSelection(int dedent) {
    if (CB->cy >= CB->numrows) return;

    int sy1, sx1, sy2, sx2;
    int multi = CB->selecting &&
                editorSelectionRange(&sy1, &sx1, &sy2, &sx2) && (sy1 != sy2);

    editorBeginTransaction(0, 0);

    int anchor_row = CB->sy, cursor_row = CB->cy;
    int delta_s = 0, delta_c = 0;

    if (multi) {
        for (int r = sy1; r <= sy2; r++) {
            int d = editorIndentLine(&CB->row[r], dedent);
            if (r == anchor_row) delta_s = d;
            if (r == cursor_row) delta_c = d;
        }
        editorEndTransaction();

        int mx = CB->sx + delta_s;
        if (mx < 0) mx = 0;
        CB->sx = mx;
        if (CB->sy < CB->numrows && CB->sx > CB->row[CB->sy].size)
            CB->sx = CB->row[CB->sy].size;
    } else {
        delta_c = editorIndentLine(&CB->row[CB->cy], dedent);
        editorEndTransaction();
        editorClearSelection();
    }

    int cc = CB->cx + delta_c;
    if (cc < 0) cc = 0;
    CB->cx = cc;
    if (CB->cx > CB->row[CB->cy].size) CB->cx = CB->row[CB->cy].size;
}

/* Move the current line up (dir < 0) or down (dir > 0) by swapping it with
   its neighbour. The cursor follows the moved line. */
void editorMoveLine(int dir) {
    if (CB->cy < 0 || CB->cy >= CB->numrows) return;
    int a = CB->cy;
    int b = a + dir;
    if (b < 0 || b >= CB->numrows) return;

    editorClearSelection();
    editorBeginTransaction(0, 0);

    char *old_a = editorUndoSnapRow(&CB->row[a]);
    char *old_b = editorUndoSnapRow(&CB->row[b]);

    erow tmp = CB->row[a];
    CB->row[a] = CB->row[b];
    CB->row[b] = tmp;
    CB->row[a].idx = a;
    CB->row[b].idx = b;

    char *new_a = malloc(CB->row[a].size + 1);
    memcpy(new_a, CB->row[a].chars, CB->row[a].size + 1);
    char *new_b = malloc(CB->row[b].size + 1);
    memcpy(new_b, CB->row[b].chars, CB->row[b].size + 1);
    editorUndoPushRecord(UNDO_REPLACE_ROW, a, old_a, new_a);
    editorUndoPushRecord(UNDO_REPLACE_ROW, b, old_b, new_b);

    editorEndTransaction();

    CB->cy = b;
    if (CB->cx > CB->row[CB->cy].size) CB->cx = CB->row[CB->cy].size;

    editorRecomputeSyntaxAll();
}

/*** word motions (used by modal editing) ***/

static int is_word_char(int c) {
    return isalnum(c) || c == '_' || c >= 0x80; /* UTF-8 letters count */
}

int editorCharAt(int cy, int cx) {
    if (cy < 0 || cy >= CB->numrows) return 0;
    erow *row = &CB->row[cy];
    if (cx < 0 || cx >= row->size) return 0;
    return (unsigned char)row->chars[cx];
}

void editorCursorAdvance(void) {
    if (CB->cy >= CB->numrows) return;
    erow *row = &CB->row[CB->cy];
    if (CB->cx < row->size) {
        CB->cx += editorCharLen(row, CB->cx);
    } else if (CB->cy + 1 < CB->numrows) {
        CB->cy++;
        CB->cx = 0;
    }
}

void editorCursorRetreat(void) {
    if (CB->cx > 0) {
        CB->cx = (CB->cy < CB->numrows)
                     ? editorPrevCharStart(&CB->row[CB->cy], CB->cx)
                     : CB->cx - 1;
    } else if (CB->cy > 0) {
        CB->cy--;
        CB->cx = CB->row[CB->cy].size;
    }
}

void editorWordForward(void) {
    if (CB->cy >= CB->numrows) return;

    /* skip the rest of the current word, if any */
    while (is_word_char(editorCharAt(CB->cy, CB->cx))) editorCursorAdvance();

    /* skip spaces/punctuation until the start of the next word */
    while (CB->cy < CB->numrows) {
        int ch = editorCharAt(CB->cy, CB->cx);
        if (ch && is_word_char(ch)) break;
        if (CB->cy == CB->numrows - 1 && CB->cx >= CB->row[CB->cy].size) {
            CB->cx = CB->row[CB->cy].size;
            break;
        }
        editorCursorAdvance();
    }
}

void editorWordBack(void) {
    if (CB->cy == 0 && CB->cx == 0) return;

    editorCursorRetreat();

    /* skip spaces/punctuation backwards */
    while (!(CB->cy == 0 && CB->cx == 0)) {
        int ch = editorCharAt(CB->cy, CB->cx);
        if (ch && is_word_char(ch)) break;
        editorCursorRetreat();
    }

    /* land on the first character of the word */
    if (is_word_char(editorCharAt(CB->cy, CB->cx))) {
        while (!(CB->cy == 0 && CB->cx == 0)) {
            int py = CB->cy, px = CB->cx;
            editorCursorRetreat();
            if (!is_word_char(editorCharAt(CB->cy, CB->cx))) {
                CB->cy = py;
                CB->cx = px;
                break;
            }
        }
    }
}

/*** selection, copy and paste ***/

/* Normalized (top-left first) selection bounds, or 0 if there is none. */
int editorSelectionRange(int *sy1, int *sx1, int *sy2, int *sx2) {
    if (!CB->selecting) return 0;

    int ay = CB->sy, ax = CB->sx;
    int by = CB->cy, bx = CB->cx;
    if (ay > by || (ay == by && ax > bx)) {
        int ty = ay, tx = ax;
        ay = by; ax = bx;
        by = ty; bx = tx;
    }

    if (ay >= CB->numrows) return 0;
    if (by >= CB->numrows) {
        by = CB->numrows - 1;
        bx = CB->row[by].size;
    }
    /* Defensive clamp: undo/redo can leave a stale selection anchor past the
       end of a row whose length has since changed. */
    if (ax > CB->row[ay].size) ax = CB->row[ay].size;
    if (bx > CB->row[by].size) bx = CB->row[by].size;
    if (ay == by && ax >= bx) return 0;

    *sy1 = ay; *sx1 = ax;
    *sy2 = by; *sx2 = bx;
    return 1;
}

/* Render-column range of the selection on one row, for highlighting. */
int editorSelectionRxRange(erow *row, int filerow, int *rx1, int *rx2) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) return 0;
    if (filerow < sy1 || filerow > sy2) return 0;

    int c1 = (filerow == sy1) ? sx1 : 0;
    int c2 = (filerow == sy2) ? sx2 : row->size;
    if (c1 > row->size) c1 = row->size;
    if (c2 > row->size) c2 = row->size;
    if (c1 >= c2) return 0;

    *rx1 = editorRowCxToRx(row, c1);
    *rx2 = editorRowCxToRx(row, c2);
    return *rx1 < *rx2;
}

void editorSetMark(void) {
    CB->sx = CB->cx;
    CB->sy = CB->cy;
    CB->selecting = 1;
}

void editorClearSelection(void) {
    CB->selecting = 0;
    CB->sel_explicit = 0;
}

void editorDeleteSelection(void) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        CB->selecting = 0;
        return;
    }

    if (sy1 == sy2) {
        erow *row = &CB->row[sy1];
        char *oldtext = editorUndoSnapRow(row);
        int n = sx2 - sx1;
        memmove(&row->chars[sx1], &row->chars[sx2], row->size - sx2 + 1);
        row->size -= n;
        editorUpdateRow(row);
        editorUndoRecordRow(row, oldtext);
    } else {
        erow *first = &CB->row[sy1];
        erow *last = &CB->row[sy2];
        char *oldtext = editorUndoSnapRow(first);
        int headlen = sx1;
        int taillen = last->size - sx2;

        char *merged = malloc(headlen + taillen + 1);
        memcpy(merged, first->chars, headlen);
        memcpy(&merged[headlen], &last->chars[sx2], taillen);
        merged[headlen + taillen] = '\0';

        free(first->chars);
        first->chars = merged;
        first->size = headlen + taillen;
        editorUpdateRow(first);
        editorUndoRecordRow(&CB->row[sy1], oldtext);

        for (int r = sy2; r > sy1; r--) editorDelRow(r);
    }

    CB->cy = sy1;
    CB->cx = sx1;
    editorClearSelection();
}

/* Ask supporting terminals (kitty, alacritty, wezterm, ...) to put the
   copied text on the system clipboard. Other terminals ignore it. */
void editorOsc52Copy(const char *data, int len) {
    if (len <= 0 || len > 60000) return;

    static const char tbl[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    int outlen = ((len + 2) / 3) * 4;
    char *out = malloc(outlen + 1);
    int o = 0;

    for (int i = 0; i < len; i += 3) {
        int n = len - i;
        unsigned int b0 = (unsigned char)data[i];
        unsigned int b1 = (n > 1) ? (unsigned char)data[i + 1] : 0;
        unsigned int b2 = (n > 2) ? (unsigned char)data[i + 2] : 0;
        unsigned int v = (b0 << 16) | (b1 << 8) | b2;
        out[o++] = tbl[(v >> 18) & 63];
        out[o++] = tbl[(v >> 12) & 63];
        out[o++] = (n > 1) ? tbl[(v >> 6) & 63] : '=';
        out[o++] = (n > 2) ? tbl[v & 63] : '=';
    }

    if (write(STDOUT_FILENO, "\x1b]52;c;", 7) == 7 &&
        write(STDOUT_FILENO, out, o) == o) {
        if (write(STDOUT_FILENO, "\x07", 1) != 1) { /* terminal gone */ }
    }
    free(out);
}

void editorCopySelection(void) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        editorSetStatusMessage("No selection");
        return;
    }

    int total = 0;
    for (int r = sy1; r <= sy2; r++) {
        erow *row = &CB->row[r];
        int c1 = (r == sy1) ? sx1 : 0;
        int c2 = (r == sy2) ? sx2 : row->size;
        if (c2 > row->size) c2 = row->size;
        if (c2 > c1) total += c2 - c1;
        if (r < sy2) total++;
    }

    char *buf = malloc(total + 1);
    int p = 0;
    for (int r = sy1; r <= sy2; r++) {
        erow *row = &CB->row[r];
        int c1 = (r == sy1) ? sx1 : 0;
        int c2 = (r == sy2) ? sx2 : row->size;
        if (c2 > row->size) c2 = row->size;
        if (c2 > c1) {
            memcpy(&buf[p], &row->chars[c1], c2 - c1);
            p += c2 - c1;
        }
        if (r < sy2) buf[p++] = '\n';
    }
    buf[total] = '\0';

    free(E.clipboard);
    E.clipboard = buf;
    E.clipboard_len = total;

    editorClearSelection();
    if (E.osc52) editorOsc52Copy(buf, total);
    editorSetStatusMessage("Copied %d character%s", total, total == 1 ? "" : "s");
}

/* Insert a block of text at the cursor exactly as given (no auto-indent or
   auto-pairs), replacing any selection. '\n' starts a new line. Works a line
   at a time, so pasting a large block stays fast. */
void editorInsertText(const char *text, int len) {
    if (CB->selecting) editorDeleteSelection();
    if (len <= 0) return;
    if (CB->cy == CB->numrows) editorInsertRow(CB->numrows, "", 0);

    erow *row = &CB->row[CB->cy];
    int cx = CB->cx;
    if (cx > row->size) cx = row->size;

    /* the text after the cursor moves to the end of the inserted block */
    int taillen = row->size - cx;
    char *tail = malloc(taillen + 1);
    memcpy(tail, &row->chars[cx], taillen);
    tail[taillen] = '\0';

    const char *nl = memchr(text, '\n', len);
    int firstlen = nl ? (int)(nl - text) : len;

    if (!nl) {
        /* single line: head + text + tail */
        char *s = malloc(cx + len + taillen + 1);
        memcpy(s, row->chars, cx);
        memcpy(s + cx, text, len);
        memcpy(s + cx + len, tail, taillen);
        editorRowSetText(row, s, cx + len + taillen);
        free(s);
        CB->cx = cx + len;
        free(tail);
        return;
    }

    /* first line: head + text up to the first newline */
    char *s = malloc(cx + firstlen + 1);
    memcpy(s, row->chars, cx);
    memcpy(s + cx, text, firstlen);
    editorRowSetText(row, s, cx + firstlen);
    free(s);

    int y = CB->cy;
    const char *p = nl + 1;
    const char *end = text + len;
    while (1) {
        const char *q = memchr(p, '\n', end - p);
        y++;
        if (!q) {
            /* last line: rest of the text + tail */
            int l = (int)(end - p);
            char *last = malloc(l + taillen + 1);
            memcpy(last, p, l);
            memcpy(last + l, tail, taillen);
            editorInsertRow(y, last, l + taillen);
            free(last);
            CB->cy = y;
            CB->cx = l;
            break;
        }
        editorInsertRow(y, (char *)p, q - p);
        p = q + 1;
    }
    free(tail);
}

/* Copy the selection, then delete it. */
void editorCutSelection(void) {
    int sy1, sx1, sy2, sx2;
    if (!editorSelectionRange(&sy1, &sx1, &sy2, &sx2)) {
        editorSetStatusMessage("No selection");
        return;
    }
    int sx = CB->sx, sy = CB->sy, explicit = CB->sel_explicit;
    editorCopySelection(); /* clears the selection */
    CB->sx = sx;
    CB->sy = sy;
    CB->selecting = 1;
    CB->sel_explicit = explicit;
    int n = E.clipboard_len;
    editorBeginTransaction(0, 0);
    editorDeleteSelection();
    editorEndTransaction();
    editorSetStatusMessage("Cut %d character%s", n, n == 1 ? "" : "s");
}

void editorPaste(void) {
    if (E.clipboard == NULL || E.clipboard_len == 0) {
        editorSetStatusMessage("Clipboard is empty");
        return;
    }

    editorInsertText(E.clipboard, E.clipboard_len);

    editorSetStatusMessage("Pasted %d character%s",
                           E.clipboard_len, E.clipboard_len == 1 ? "" : "s");
}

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
void editorRecordDiskState(struct editorBuffer *b) {
    struct stat st;
    b->have_stat = 0;
    if (b->filename && stat(b->filename, &st) == 0) {
        b->disk_mtime = st.st_mtim;
        b->disk_size = st.st_size;
        b->have_stat = 1;
    }
}

/* Has the file on disk changed since we opened or last saved it? */
int editorDiskChanged(struct editorBuffer *b) {
    struct stat st;
    if (!b->filename || !b->have_stat) return 0;
    if (stat(b->filename, &st) != 0) return 0; /* deleted: saving recreates */
    return st.st_mtim.tv_sec != b->disk_mtime.tv_sec ||
           st.st_mtim.tv_nsec != b->disk_mtime.tv_nsec ||
           st.st_size != b->disk_size;
}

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
static void editorSwapTick(void) {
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
static void editorCheckSwap(void) {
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
    CB->no_eol = (CB->numrows > 0 && !last_had_nl);
    editorRecordDiskState(CB);

    editorFreeBufferUndo(CB);
    CB->undo_seq = 0;
    CB->save_seq = 0;
    editorLoadHistory(filename);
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
        editorSetStatusMessage("%d bytes written to disk", len);
    } else {
        editorSetStatusMessage("Can't save! %s", strerror(err));
    }
}

/*** find ***/

/* Search overlay state (live while the search prompt is open). */
static int *find_rows;
static int *find_rx0;
static int *find_rx1;
static int find_n, find_cap;
static int *find_hl_rows;   /* rows whose hl[] we overlaid, to restore */
static int find_hl_n, find_hl_cap;
static int find_last_tracked;

static void findAddMatch(int row, int rx0, int rx1) {
    if (find_n == find_cap) {
        find_cap = find_cap ? find_cap * 2 : 16;
        find_rows = realloc(find_rows, sizeof(int) * find_cap);
        find_rx0 = realloc(find_rx0, sizeof(int) * find_cap);
        find_rx1 = realloc(find_rx1, sizeof(int) * find_cap);
    }
    find_rows[find_n] = row;
    find_rx0[find_n] = rx0;
    find_rx1[find_n] = rx1;
    find_n++;
}

/* Overlay a match and remember the row (once) so it can be restored later. */
static void findOverlayRow(int row, int rx0, int rx1, int hl) {
    erow *r = &CB->row[row];
    if (rx0 < 0) rx0 = 0;
    if (rx1 > r->rsize) rx1 = r->rsize;
    if (rx0 < rx1 && row != find_last_tracked) {
        if (find_hl_n == find_hl_cap) {
            find_hl_cap = find_hl_cap ? find_hl_cap * 2 : 16;
            find_hl_rows = realloc(find_hl_rows, sizeof(int) * find_hl_cap);
        }
        find_hl_rows[find_hl_n++] = row;
        find_last_tracked = row;
    }
    for (int x = rx0; x < rx1; x++) r->hl[x] = hl;
}

static void findClearOverlays(void) {
    for (int i = 0; i < find_hl_n; i++) {
        int row = find_hl_rows[i];
        if (row >= 0 && row < CB->numrows) editorUpdateSyntax(&CB->row[row]);
    }
    find_hl_n = 0;
    find_last_tracked = -1;
}

static void findFreeState(void) {
    free(find_rows);   find_rows = NULL;
    free(find_rx0);    find_rx0 = NULL;
    free(find_rx1);    find_rx1 = NULL;
    find_n = find_cap = 0;
    free(find_hl_rows); find_hl_rows = NULL;
    find_hl_n = find_hl_cap = 0;
    find_last_tracked = -1;
}

void editorFindCallback(char *query, int key) {
    static int last_match = -1;
    static int direction = 1;

    findClearOverlays();
    find_n = 0;

    if (key == '\r' || key == '\x1b') {
        last_match = -1;
        direction = 1;
        findFreeState();
        return;
    } else if (key == ARROW_RIGHT || key == ARROW_DOWN) {
        direction = 1;
    } else if (key == ARROW_LEFT || key == ARROW_UP) {
        direction = -1;
    } else {
        last_match = -1;
        direction = 1;
    }

    if (last_match == -1) direction = 1;
    if (*query == '\0') return;

    /* Treat the query as a POSIX extended regex; if it doesn't compile yet
       (e.g. while the user is still typing), fall back to a literal search. */
    regex_t re;
    int re_ok = (regcomp(&re, query, REG_EXTENDED) == 0);

    for (int row = 0; row < CB->numrows; row++) {
        erow *er = &CB->row[row];
        char *text = er->render;
        int len = er->rsize;

        if (re_ok) {
            int off = 0;
            while (off <= len) {
                regmatch_t pm[1];
                int eflags = (off > 0) ? REG_NOTBOL : 0;
                if (regexec(&re, text + off, 1, pm, eflags) != 0) break;
                int s = pm[0].rm_so, e = pm[0].rm_eo;
                if (s < 0 || e < 0 || e < s) break;
                if (e <= s) { off++; continue; } /* skip zero-width matches */
                int rx0 = off + s, rx1 = off + e;
                findAddMatch(row, rx0, rx1);
                findOverlayRow(row, rx0, rx1, HL_MATCHALL);
                off = rx1;
            }
        } else {
            int qlen = (int)strlen(query);
            char *p = text;
            for (;;) {
                char *m = strstr(p, query);
                if (!m) break;
                int rx0 = (int)(m - text), rx1 = rx0 + qlen;
                findAddMatch(row, rx0, rx1);
                findOverlayRow(row, rx0, rx1, HL_MATCHALL);
                p = m + qlen;
            }
        }
    }

    if (re_ok) regfree(&re);

    if (find_n > 0) {
        int cur = last_match + direction;
        if (cur < 0) cur = find_n - 1;
        else if (cur >= find_n) cur = 0;

        int mrow = find_rows[cur];
        int rx0 = find_rx0[cur];
        int rx1 = find_rx1[cur];
        findOverlayRow(mrow, rx0, rx1, HL_MATCH); /* current match, bright */
        last_match = cur;

        erow *er = &CB->row[mrow];
        CB->cy = mrow;
        CB->cx = editorRowRxToCx(er, rx0);
        CB->rowoff = CB->numrows;
        CB->segoff = 0;
    }
}

void editorFind(void) {
    int saved_cx = CB->cx;
    int saved_cy = CB->cy;
    int saved_coloff = CB->coloff;
    int saved_rowoff = CB->rowoff;
    int saved_segoff = CB->segoff;

    char *query = editorPrompt("Search: %s (Use ESC/Arrows/Enter)",
                               editorFindCallback);

    if (query) {
        free(query);
    } else {
        CB->cx = saved_cx;
        CB->cy = saved_cy;
        CB->coloff = saved_coloff;
        CB->rowoff = saved_rowoff;
        CB->segoff = saved_segoff;
    }
}

/*** find and replace ***/

/* Find the next match in `text` (len bytes) at or after byte `from`.
   Uses the regex if `re` is non-NULL, otherwise a literal string. Empty
   matches are skipped. Returns 1 and the match bounds (plus sub-matches for
   the regex case) or 0. */
static int replaceNextMatch(regex_t *re, const char *lit, const char *text,
                            int len, int from, regmatch_t *pm, int npm) {
    while (from <= len) {
        if (re) {
            int eflags = (from > 0) ? REG_NOTBOL : 0;
            if (regexec(re, text + from, npm, pm, eflags) != 0) return 0;
            if (pm[0].rm_eo <= pm[0].rm_so) { /* empty match: step past it */
                from += pm[0].rm_so + 1;
                continue;
            }
            for (int i = 0; i < npm; i++) {
                if (pm[i].rm_so >= 0) {
                    pm[i].rm_so += from;
                    pm[i].rm_eo += from;
                }
            }
            return 1;
        } else {
            int ll = strlen(lit);
            if (ll == 0) return 0;
            char *m = strstr(text + from, lit);
            if (!m) return 0;
            pm[0].rm_so = m - text;
            pm[0].rm_eo = pm[0].rm_so + ll;
            for (int i = 1; i < npm; i++) pm[i].rm_so = pm[i].rm_eo = -1;
            return 1;
        }
    }
    return 0;
}

/* Build the replacement text: \0..\9 insert (sub)matches of a regex,
   \\ is a backslash, anything else is literal. */
static char *replaceExpand(const char *rep, const char *text, regmatch_t *pm,
                           int npm, int use_groups, int *outlen) {
    int cap = strlen(rep) + 16, n = 0;
    char *out = malloc(cap);
    for (const char *p = rep; *p; p++) {
        const char *add = p;
        int addlen = 1;
        if (*p == '\\' && p[1]) {
            if (use_groups && p[1] >= '0' && p[1] <= '9' && p[1] - '0' < npm) {
                regmatch_t *g = &pm[p[1] - '0'];
                add = (g->rm_so >= 0) ? text + g->rm_so : "";
                addlen = (g->rm_so >= 0) ? (int)(g->rm_eo - g->rm_so) : 0;
                p++;
            } else if (p[1] == '\\') {
                p++;
            }
        }
        if (n + addlen + 1 > cap) {
            cap = (n + addlen + 1) * 2;
            out = realloc(out, cap);
        }
        memcpy(out + n, add, addlen);
        n += addlen;
    }
    out[n] = '\0';
    *outlen = n;
    return out;
}

/* Find & replace (Ctrl-\ or Alt-R). Asks for a pattern (regex, or literal
   text if it isn't a valid regex) and a replacement, then visits matches
   from the cursor to the end and round from the top: y replaces one, n
   skips it, a replaces the rest, q / Esc stops. The whole run is one undo
   step. */
void editorReplace(void) {
    char *pattern = editorPrompt("Replace: %s (regex; ESC to cancel)", NULL);
    if (pattern == NULL) return;

    char prompt[300];
    snprintf(prompt, sizeof(prompt), "Replace \"%.60s\" with: %%s (\\1 = group 1)",
             pattern);
    char *rep = editorPromptEx(prompt, NULL, 1);
    if (rep == NULL) {
        free(pattern);
        return;
    }

    regex_t re;
    int use_re = (regcomp(&re, pattern, REG_EXTENDED) == 0);
    regmatch_t pm[10];
    int npm = use_re ? 10 : 1;

    int saved_cx = CB->cx, saved_cy = CB->cy;
    int start_y = CB->cy < CB->numrows ? CB->cy : 0;
    int start_x = CB->cy < CB->numrows ? CB->cx : 0;
    int replaced = 0, all = 0, quit = 0;
    int last_y = -1, last_x = 0;

    editorClearSelection();
    editorBeginTransaction(0, 0);

    /* pass 0: cursor .. end of file; pass 1: top .. cursor */
    for (int pass = 0; pass < 2 && !quit; pass++) {
        int y0 = pass == 0 ? start_y : 0;
        int y1 = pass == 0 ? CB->numrows - 1 : start_y;
        int stop_x = start_x; /* in pass 1, matches on start_y end here */
        for (int y = y0; y <= y1 && y < CB->numrows && !quit; y++) {
            int from = (pass == 0 && y == start_y) ? start_x : 0;
            while (!quit) {
                erow *row = &CB->row[y];
                if (!replaceNextMatch(use_re ? &re : NULL, pattern, row->chars,
                                      row->size, from, pm, npm))
                    break;
                int s = pm[0].rm_so, e = pm[0].rm_eo;
                if (pass == 1 && y == start_y && s >= stop_x) break;

                int c = 'y';
                if (!all) {
                    /* show the match as a selection and ask */
                    CB->sy = y; CB->sx = s;
                    CB->cy = y; CB->cx = e;
                    CB->selecting = 1;
                    CB->sel_explicit = 0;
                    c = editorConfirm("Replace this? (y)es (n)o (a)ll (q)uit", "ynaq");
                    editorClearSelection();
                    if (c == 0 || c == 'q') { quit = 1; break; }
                    if (c == 'a') { all = 1; c = 'y'; }
                }
                if (c == 'n') {
                    from = e;
                    continue;
                }

                int rlen;
                char *r = replaceExpand(rep, row->chars, pm, npm, use_re, &rlen);
                int newlen = row->size - (e - s) + rlen;
                char *t = malloc(newlen + 1);
                memcpy(t, row->chars, s);
                memcpy(t + s, r, rlen);
                memcpy(t + s + rlen, row->chars + e, row->size - e);
                editorRowSetText(row, t, newlen);
                free(t);
                free(r);
                replaced++;
                last_y = y;
                last_x = s + rlen;
                if (pass == 1 && y == start_y) stop_x += rlen - (e - s);
                from = s + rlen;
            }
        }
    }

    if (last_y >= 0) {
        CB->cy = last_y;
        CB->cx = last_x;
    } else {
        CB->cy = saved_cy;
        CB->cx = saved_cx;
    }
    editorEndTransaction();
    if (use_re) regfree(&re);

    if (replaced)
        editorSetStatusMessage("Replaced %d occurrence%s", replaced,
                               replaced == 1 ? "" : "s");
    else if (!quit)
        editorSetStatusMessage("No matches for \"%s\"", pattern);
    else
        editorSetStatusMessage("Replace stopped");
    free(pattern);
    free(rep);
}

/*** append buffer ***/

struct abuf {
    char *b;
    int len;
};

#define ABUF_INIT {NULL, 0}

void abAppend(struct abuf *ab, const char *s, int len) {
    char *newbuf = realloc(ab->b, ab->len + len);

    if (newbuf == NULL) return;
    memcpy(&newbuf[ab->len], s, len);
    ab->b = newbuf;
    ab->len += len;
}

void abFree(struct abuf *ab) {
    free(ab->b);
}

/*** output ***/

/* Compute the gutter width and the wrap width. If the wrap width changed
   (screen resize, gutter growth, config), recompute the wrap segments of
   every row in every buffer. */
void editorPrepareLayout(void) {
    int digits = 1;
    for (int n = CB->numrows; n >= 10; n /= 10) digits++;
    editor_gw = E.line_numbers ? digits + 1 : 0;

    int textcols = E.screencols - editor_gw;
    if (textcols < 1) textcols = 1;
    editor_textcols = textcols;

    int target = 0;
    if (E.wrap_mode != WRAP_NONE) {
        target = textcols;
        if (E.wrap_column > 0 && E.wrap_column < textcols) {
            target = E.wrap_column;
        }
    }

    if (target != editor_wrap_cols) {
        editor_wrap_cols = target;
        for (int b = 0; b < E.numbuffers; b++) {
            struct editorBuffer *bfr = &E.buf[b];
            for (int i = 0; i < bfr->numrows; i++) {
                editorRowComputeWrap(&bfr->row[i]);
            }
        }
    }
}

/* Number of display lines above the given file row. */
int editorVLine(int rowidx) {
    int y = 0;
    int n = (rowidx < CB->numrows) ? rowidx : CB->numrows;
    for (int i = 0; i < n; i++) y += CB->row[i].nwrap;
    return y;
}

/* Which display segment of a row contains render column rx. */
int editorRowSegAt(erow *row, int rx) {
    if (editor_wrap_cols <= 0 || row->wrap == NULL) return 0;
    int seg = 0;
    for (int i = 0; i < row->nwrap; i++) {
        if (row->wrap[i] <= rx) seg = i;
        else break;
    }
    return seg;
}

void editorScroll(void) {
    CB->rx = 0;
    int ccol = 0, cw = 1;
    if (CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        /* never leave the cursor inside a multi-byte character */
        CB->cx = editorSnapCx(row, CB->cx);
        CB->rx = editorRowCxToRx(row, CB->cx);
        ccol = editorRenderCol(row, CB->rx);
        if (CB->rx < row->rsize) {
            int cp;
            utf8_decode(&row->render[CB->rx], row->rsize - CB->rx, &cp);
            cw = utf8_width(cp);
            if (cw < 1) cw = 1;
        }
    }

    if (editor_wrap_cols <= 0) {
        /* horizontal scrolling (original kilo behaviour); coloff counts
           screen columns */
        if (ccol < CB->coloff) CB->coloff = ccol;
        if (ccol + cw > CB->coloff + editor_textcols)
            CB->coloff = ccol + cw - editor_textcols;
    } else {
        /* with soft wrap, long rows flow down the screen instead */
        CB->coloff = 0;
    }

    int cdy = editorVLine(CB->cy);
    if (CB->cy < CB->numrows) cdy += editorRowSegAt(&CB->row[CB->cy], CB->rx);

    /* sanity-clamp the stored scroll position */
    if (CB->rowoff > CB->numrows) { CB->rowoff = CB->numrows; CB->segoff = 0; }
    if (CB->rowoff < 0) { CB->rowoff = 0; CB->segoff = 0; }
    if (CB->rowoff < CB->numrows && CB->segoff >= CB->row[CB->rowoff].nwrap)
        CB->segoff = CB->row[CB->rowoff].nwrap - 1;
    if (CB->segoff < 0) CB->segoff = 0;

    int top = editorVLine(CB->rowoff) +
              ((CB->rowoff < CB->numrows) ? CB->segoff : 0);

    if (cdy < top || cdy >= top + E.screenrows) {
        int desired = cdy;
        if (cdy >= top + E.screenrows) desired = cdy - E.screenrows + 1;
        if (desired < 0) desired = 0;

        int acc = 0, r = 0;
        while (r < CB->numrows && desired >= acc + CB->row[r].nwrap) {
            acc += CB->row[r].nwrap;
            r++;
        }
        CB->rowoff = r;
        CB->segoff = (r < CB->numrows) ? desired - acc : 0;
    }
}

/*** matching bracket highlight ***/

static int editorIsBracket(int c) {
    return c == '(' || c == ')' || c == '[' || c == ']' || c == '{' || c == '}';
}
static int editorIsOpenBracket(int c) {
    return c == '(' || c == '[' || c == '{';
}
static int editorBracketMatch(int a, int b) {
    return (a == '(' && b == ')') || (a == '[' && b == ']') || (a == '{' && b == '}');
}

/* Move to the next non-empty cell; return 0 at end of file. */
static int editorBracketNext(int *cy, int *cx) {
    erow *r = &CB->row[*cy];
    if (*cx + 1 < r->size) { (*cx)++; return 1; }
    for (int y = *cy + 1; y < CB->numrows; y++) {
        if (CB->row[y].size > 0) { *cy = y; *cx = 0; return 1; }
    }
    return 0;
}
static int editorBracketPrev(int *cy, int *cx) {
    if (*cx > 0) { (*cx)--; return 1; }
    for (int y = *cy - 1; y >= 0; y--) {
        if (CB->row[y].size > 0) { *cy = y; *cx = CB->row[y].size - 1; return 1; }
    }
    return 0;
}

/* If the character at or just before the cursor is a bracket, find its partner
   and record both positions so the next draw can highlight them. */
void editorUpdateMatchingBrackets(void) {
    match_valid = 0;
    if (CB->cy >= CB->numrows) return;

    int c = 0, bx = 0;
    erow *row = &CB->row[CB->cy];
    if (CB->cx < row->size) { c = (unsigned char)row->chars[CB->cx]; bx = CB->cx; }
    if (!editorIsBracket(c)) {
        if (CB->cx > 0) { c = (unsigned char)row->chars[CB->cx - 1]; bx = CB->cx - 1; }
    }
    if (!editorIsBracket(c)) return;

    int forward = editorIsOpenBracket(c);
    int y = CB->cy, x = bx;

    char stack[256];
    int sp = 0;
    stack[sp++] = (char)c;

    int fy = -1, fx = -1;
    while (sp > 0) {
        if (forward ? !editorBracketNext(&y, &x) : !editorBracketPrev(&y, &x))
            break;
        if (sp >= 256) break;
        int ch = (unsigned char)CB->row[y].chars[x];
        if (!editorIsBracket(ch)) continue;
        if (forward) {
            if (editorIsOpenBracket(ch)) {
                stack[sp++] = (char)ch;
            } else if (editorBracketMatch((unsigned char)stack[sp - 1], ch)) {
                if (--sp == 0) { fy = y; fx = x; break; }
            }
        } else {
            if (!editorIsOpenBracket(ch)) {
                stack[sp++] = (char)ch;
            } else if (editorBracketMatch(ch, (unsigned char)stack[sp - 1])) {
                if (--sp == 0) { fy = y; fx = x; break; }
            }
        }
    }

    if (fy == -1) return;

    match_valid = 1;
    match_row1 = CB->cy; match_cx1 = bx;
    match_row2 = fy;     match_cx2 = fx;
}

void editorDrawRowSegment(struct abuf *ab, erow *row, int seg, int filerow) {
    int rx0, rxend, maxcols, pad = 0;
    if (editor_wrap_cols > 0) {
        rx0 = (row->wrap && seg < row->nwrap) ? row->wrap[seg] : 0;
        rxend = (row->wrap && seg + 1 < row->nwrap) ? row->wrap[seg + 1] : row->rsize;
        maxcols = editor_wrap_cols;
    } else {
        /* skip characters scrolled off the left edge; coloff is a column */
        int col = 0;
        rx0 = 0;
        while (rx0 < row->rsize && col < CB->coloff) {
            int cp;
            int l = utf8_decode(&row->render[rx0], row->rsize - rx0, &cp);
            col += utf8_width(cp);
            rx0 += l;
        }
        pad = col - CB->coloff; /* half of a wide char hangs off the edge */
        rxend = row->rsize;
        maxcols = editor_textcols;
    }
    if (maxcols > editor_textcols) maxcols = editor_textcols;

    /* line-number gutter */
    if (editor_gw > 0) {
        char buf[40];
        int n;
        if (seg == 0) {
            n = snprintf(buf, sizeof(buf), "\x1b[90m%*d\x1b[39m ",
                         editor_gw - 1, filerow + 1);
        } else {
            n = snprintf(buf, sizeof(buf), "%*s", editor_gw, "");
        }
        abAppend(ab, buf, n);
    }

    int used = 0;
    while (pad-- > 0 && used < maxcols) {
        abAppend(ab, " ", 1);
        used++;
    }

    int sel1 = 0, sel2 = 0;
    int has_sel = editorSelectionRxRange(row, filerow, &sel1, &sel2);

    int m_rx1 = -1, m_rx2 = -1;
    if (match_valid) {
        if (match_row1 == filerow) m_rx1 = editorRowCxToRx(row, match_cx1);
        if (match_row2 == filerow) m_rx2 = editorRowCxToRx(row, match_cx2);
    }

    int current_color = -1;
    int j = rx0;
    while (j < rxend) {
        int cp;
        int l = utf8_decode(&row->render[j], rxend - j, &cp);
        int w = utf8_width(cp);
        if (used + w > maxcols) break;
        used += w;

        int selected = has_sel && j >= sel1 && j < sel2;
        int match = j == m_rx1 || j == m_rx2;

        if (utf8_is_control(cp)) {
            /* control characters and invalid bytes: inverse ^X or ? */
            unsigned char ch = (unsigned char)row->render[j];
            char sym = (cp >= 0 && ch <= 26) ? '@' + ch : '?';
            abAppend(ab, "\x1b[7m", 4);
            abAppend(ab, &sym, 1);
            abAppend(ab, "\x1b[m", 3);
            if (current_color != -1) {
                char buf[16];
                int clen = snprintf(buf, sizeof(buf), "\x1b[%dm", current_color);
                abAppend(ab, buf, clen);
            }
        } else if (selected) {
            abAppend(ab, "\x1b[7m", 4);
            abAppend(ab, &row->render[j], l);
            abAppend(ab, "\x1b[m", 3);
            if (current_color != -1) {
                char buf[16];
                int clen = snprintf(buf, sizeof(buf), "\x1b[%dm", current_color);
                abAppend(ab, buf, clen);
            }
        } else {
            int hl = row->hl[j];
            int color = match ? editorSyntaxToColor(HL_MATCH)
                              : (hl == HL_NORMAL ? -1 : editorSyntaxToColor(hl));
            if (color != current_color) {
                if (color == -1) {
                    abAppend(ab, "\x1b[39m", 5);
                } else {
                    char buf[16];
                    int clen = snprintf(buf, sizeof(buf), "\x1b[%dm", color);
                    abAppend(ab, buf, clen);
                }
                current_color = color;
            }
            abAppend(ab, &row->render[j], l);
        }
        j += l;
    }
    abAppend(ab, "\x1b[39m", 5);
}

void editorDrawRows(struct abuf *ab) {
    int r = CB->rowoff, s = CB->segoff;
    if (r > CB->numrows) { r = CB->numrows; s = 0; }

    for (int y = 0; y < E.screenrows; y++) {
        if (r >= CB->numrows) {
            if (editor_gw > 0) {
                char pad[40];
                int n = snprintf(pad, sizeof(pad), "%*s", editor_gw, "");
                abAppend(ab, pad, n);
            }
            if (CB->numrows == 0 && y == E.screenrows / 3) {
                char welcome[80];
                int welcomelen = snprintf(welcome, sizeof(welcome),
                                          "Kilo editor -- version %s", KILO_VERSION);
                if (welcomelen > editor_textcols) welcomelen = editor_textcols;
                int padding = (editor_textcols - welcomelen) / 2;
                if (padding) {
                    abAppend(ab, "~", 1);
                    padding--;
                }
                while (padding--) abAppend(ab, " ", 1);
                abAppend(ab, welcome, welcomelen);
            } else {
                abAppend(ab, "~", 1);
            }
        } else {
            editorDrawRowSegment(ab, &CB->row[r], s, r);
            if (s + 1 < CB->row[r].nwrap) {
                s++;
            } else {
                r++;
                s = 0;
            }
        }

        abAppend(ab, "\x1b[K", 3);
        abAppend(ab, "\r\n", 2);
    }
}

void editorDrawStatusBar(struct abuf *ab) {
    abAppend(ab, "\x1b[7m", 4);
    int cols = E.screencols;

    char pre[64];
    pre[0] = '\0';
    if (E.modal) {
        strcat(pre, (E.mode == MODE_INSERT) ? "-- INSERT -- " : "-- NORMAL -- ");
    }
    if (E.numbuffers > 1) {
        char bp[32];
        snprintf(bp, sizeof(bp), "[%d/%d] ", E.active + 1, E.numbuffers);
        strcat(pre, bp);
    }

    const char *name = CB->filename ? CB->filename : "[No Name]";
    char post[64];
    snprintf(post, sizeof(post), " - %d lines%s", CB->numrows,
             editorBufferDirty(CB) ? " (modified)" : "");

    int ccol = (CB->cy < CB->numrows) ? editorRowCxToCol(&CB->row[CB->cy], CB->cx) : 0;
    char rstatus[96];
    int rlen = snprintf(rstatus, sizeof(rstatus), "%s%s | %d/%d | col %d",
                        CB->syntax ? CB->syntax->filetype : "no ft",
                        CB->crlf ? " | crlf" : "",
                        CB->cy + 1, CB->numrows, ccol + 1);

    /* Shorten the file name from the left ("...ong/path/name.c") so the left
       part fits beside the right part; drop the right part if even that is
       not enough room. */
    int prew = editorStrWidth(pre, strlen(pre));
    int postw = strlen(post);
    int namelen = strlen(name);
    int namew = editorStrWidth(name, namelen);
    int room = cols - rlen - 1 - prew - postw;
    int show_right = 1;
    if (room < 12) {
        show_right = 0;
        room = cols - prew - postw;
    }
    const char *shown = name;
    int dots = 0;
    if (namew > room) {
        dots = 1;
        int want = room - 3;
        if (want < 0) want = 0;
        /* skip characters from the front until the rest fits */
        while (*shown && editorStrWidth(shown, strlen(shown)) > want) {
            int cp;
            shown += utf8_decode(shown, strlen(shown), &cp);
        }
    }

    char left[PATH_MAX + 200];
    int len = snprintf(left, sizeof(left), "%s%s%s%s", pre, dots ? "..." : "",
                       shown, post);
    if (len >= (int)sizeof(left)) len = sizeof(left) - 1;
    int fit = editorStrFit(left, len, cols);
    abAppend(ab, left, fit);
    int used = editorStrWidth(left, fit);

    if (show_right && used + 1 + rlen <= cols) {
        while (used < cols - rlen) {
            abAppend(ab, " ", 1);
            used++;
        }
        abAppend(ab, rstatus, rlen);
        used += rlen;
    }
    while (used < cols) {
        abAppend(ab, " ", 1);
        used++;
    }
    abAppend(ab, "\x1b[m", 3);
    abAppend(ab, "\r\n", 2);
}

void editorDrawMessageBar(struct abuf *ab) {
    abAppend(ab, "\x1b[K", 3);
    int msglen = strlen(E.statusmsg);
    if (msglen && (E.in_prompt || time(NULL) - E.statusmsg_time < 5)) {
        msglen = editorStrFit(E.statusmsg, msglen, E.screencols);
        abAppend(ab, E.statusmsg, msglen);
    }
}

void editorRefreshScreen(void) {
    if (sigwinch_pending) {
        sigwinch_pending = 0;
        if (getWindowSize(&E.screenrows, &E.screencols) == 0) {
            E.screenrows -= 2;
            if (E.screenrows < 0) E.screenrows = 0;
        }
    }
    editorPrepareLayout();
    editorScroll();
    editorUpdateMatchingBrackets();

    struct abuf ab = ABUF_INIT;

    /* begin synchronized update (terminals that don't know it ignore it) */
    abAppend(&ab, "\x1b[?2026h", 8);
    abAppend(&ab, "\x1b[?25l", 6);
    abAppend(&ab, "\x1b[H", 3);

    editorDrawRows(&ab);
    editorDrawStatusBar(&ab);
    editorDrawMessageBar(&ab);

    int cdy = editorVLine(CB->cy);
    if (CB->cy < CB->numrows) cdy += editorRowSegAt(&CB->row[CB->cy], CB->rx);
    int top = editorVLine(CB->rowoff) +
              ((CB->rowoff < CB->numrows) ? CB->segoff : 0);
    int scr_y = cdy - top;
    if (scr_y < 0) scr_y = 0;
    if (scr_y >= E.screenrows) scr_y = E.screenrows - 1;

    int ccol = 0, segcol = 0;
    if (CB->cy < CB->numrows) {
        erow *row = &CB->row[CB->cy];
        ccol = editorRenderCol(row, CB->rx);
        if (editor_wrap_cols > 0) {
            int seg = editorRowSegAt(row, CB->rx);
            int segstart = (row->wrap && seg < row->nwrap) ? row->wrap[seg] : 0;
            segcol = editorRenderCol(row, segstart);
        }
    }

    int scr_x = editor_gw + (ccol - segcol) - CB->coloff + 1;
    if (scr_x < 1) scr_x = 1;

    char buf[32];
    snprintf(buf, sizeof(buf), "\x1b[%d;%dH", scr_y + 1, scr_x);
    abAppend(&ab, buf, strlen(buf));

    abAppend(&ab, "\x1b[?25h", 6);
    abAppend(&ab, "\x1b[?2026l", 8);

    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

void editorSetStatusMessage(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(E.statusmsg, sizeof(E.statusmsg), fmt, ap);
    va_end(ap);
    E.statusmsg_time = time(NULL);
}

/*** input ***/

/* Called about ten times a second while waiting for a key. */
void editorIdle(void) {
    if (fatal_signal) editorHandleFatalSignal();
    int redraw = sigwinch_pending;
    if (!E.in_prompt && E.statusmsg[0] && time(NULL) - E.statusmsg_time >= 5) {
        E.statusmsg[0] = '\0';
        redraw = 1;
    }
    editorSwapTick();
    if (redraw && E.screencols > 0) editorRefreshScreen();
}

/* Ask a one-key question. Returns the (lower-case) key pressed, which is
   one of `choices`, or 0 if Esc was pressed. */
int editorConfirm(const char *msg, const char *choices) {
    E.in_prompt = 1;
    int answer = 0;
    while (1) {
        editorSetStatusMessage("%s", msg);
        editorRefreshScreen();
        int c = editorReadKey();
        if (c == '\x1b' || c == CTRL_KEY('c') || c == CTRL_KEY('q')) break;
        if (c > 0 && c < 128) {
            int lc = tolower(c);
            if (strchr(choices, lc)) { answer = lc; break; }
        }
    }
    E.in_prompt = 0;
    editorSetStatusMessage("");
    return answer;
}

/* Read a line of input in the message bar. `prompt` contains a %s where the
   text typed so far goes. Returns the text (caller frees) or NULL on Esc.
   An empty answer is only accepted if allow_empty is set. */
char *editorPromptEx(char *prompt, void (*callback)(char *, int), int allow_empty) {
    size_t bufsize = 128;
    char *buf = malloc(bufsize);

    size_t buflen = 0;
    buf[0] = '\0';
    E.in_prompt = 1;

    while (1) {
        editorSetStatusMessage(prompt, buf);
        editorRefreshScreen();

        int c = editorReadKey();
        if (c == MOUSE_EVENT) continue;

        if (c == PASTE_START) {
            /* paste the first line of the pasted text into the prompt */
            int plen;
            char *p = editorReadPaste(&plen);
            for (int i = 0; i < plen && p[i] != '\n'; i++) {
                if ((unsigned char)p[i] < 32 && p[i] != '\t') continue;
                if (buflen + 2 >= bufsize) {
                    bufsize *= 2;
                    buf = realloc(buf, bufsize);
                }
                buf[buflen++] = p[i];
            }
            buf[buflen] = '\0';
            free(p);
            c = 0;
        } else if (c == DEL_KEY || c == CTRL_KEY('h') || c == BACKSPACE) {
            /* remove one whole (possibly multi-byte) character */
            while (buflen > 0 && utf8_is_cont(buf[buflen - 1])) buflen--;
            if (buflen != 0) buflen--;
            buf[buflen] = '\0';
        } else if (c == '\x1b') {
            editorSetStatusMessage("");
            if (callback) callback(buf, c);
            free(buf);
            E.in_prompt = 0;
            return NULL;
        } else if (c == '\r') {
            if (buflen != 0 || allow_empty) {
                editorSetStatusMessage("");
                if (callback) callback(buf, c);
                E.in_prompt = 0;
                return buf;
            }
        } else if (c >= 32 && c < 256 && c != 127) {
            if (buflen + 2 >= bufsize) {
                bufsize *= 2;
                buf = realloc(buf, bufsize);
            }
            buf[buflen++] = c;
            buf[buflen] = '\0';
        }

        if (callback) callback(buf, c);
    }
}

char *editorPrompt(char *prompt, void (*callback)(char *, int)) {
    return editorPromptEx(prompt, callback, 0);
}

void editorMoveCursor(int key) {
    erow *row = (CB->cy >= CB->numrows) ? NULL : &CB->row[CB->cy];

    switch (key) {
        case ARROW_LEFT:
            if (CB->cx != 0) {
                CB->cx = row ? editorPrevCharStart(row, CB->cx) : 0;
            } else if (CB->cy > 0) {
                CB->cy--;
                CB->cx = CB->row[CB->cy].size;
            }
            break;
        case ARROW_RIGHT:
            if (row && CB->cx < row->size) {
                CB->cx += editorCharLen(row, CB->cx);
            } else if (row && CB->cx == row->size) {
                CB->cy++;
                CB->cx = 0;
            }
            break;
        case ARROW_UP:
        case ARROW_DOWN: {
            /* keep the same screen column, not the same byte offset */
            int col = row ? editorRowCxToCol(row, CB->cx) : 0;
            if (key == ARROW_UP && CB->cy != 0) CB->cy--;
            else if (key == ARROW_DOWN && CB->cy < CB->numrows) CB->cy++;
            else break;
            row = (CB->cy >= CB->numrows) ? NULL : &CB->row[CB->cy];
            CB->cx = row ? editorRowColToCx(row, col) : 0;
            break;
        }
    }

    row = (CB->cy >= CB->numrows) ? NULL : &CB->row[CB->cy];
    int rowlen = row ? row->size : 0;
    if (CB->cx > rowlen) {
        CB->cx = rowlen;
    }
}

/*** mouse ***/

/* Map a cell of the text area to a position in the buffer. */
static void editorScreenToPos(int sy, int sx, int *py, int *px) {
    if (CB->numrows == 0) { *py = 0; *px = 0; return; }
    int r = CB->rowoff, s = CB->segoff;
    if (r >= CB->numrows) { r = CB->numrows - 1; s = 0; }
    for (int i = 0; i < sy; i++) {
        if (s + 1 < CB->row[r].nwrap) {
            s++;
        } else if (r + 1 < CB->numrows) {
            r++;
            s = 0;
        } else {
            /* below the last line: end of the file */
            *py = r;
            *px = CB->row[r].size;
            return;
        }
    }
    erow *row = &CB->row[r];
    int col = sx - editor_gw;
    if (col < 0) col = 0;
    if (editor_wrap_cols > 0) {
        int segstart = (row->wrap && s < row->nwrap) ? row->wrap[s] : 0;
        int cx = editorRowColToCx(row, editorRenderCol(row, segstart) + col);
        if (row->wrap && s + 1 < row->nwrap) {
            /* clicked past the end of a wrapped segment: stay on it */
            int segend = editorRowRxToCx(row, row->wrap[s + 1]);
            if (cx >= segend) cx = editorPrevCharStart(row, segend);
        }
        *px = cx;
    } else {
        *px = editorRowColToCx(row, CB->coloff + col);
    }
    *py = r;
}

/* Scroll the view by `delta` display lines without moving past either end,
   then pull the cursor back into view if it went off screen. */
static void editorScrollView(int delta) {
    if (CB->numrows == 0) return;
    int top = editorVLine(CB->rowoff) +
              ((CB->rowoff < CB->numrows) ? CB->segoff : 0);
    int total = editorVLine(CB->numrows);
    int maxtop = total - E.screenrows / 2;
    if (maxtop < 0) maxtop = 0;
    int want = top + delta;
    if (want > maxtop) want = maxtop;
    if (want < 0) want = 0;

    int acc = 0, r = 0;
    while (r < CB->numrows && want >= acc + CB->row[r].nwrap) {
        acc += CB->row[r].nwrap;
        r++;
    }
    CB->rowoff = r;
    CB->segoff = (r < CB->numrows) ? want - acc : 0;

    int cx = (CB->cy < CB->numrows) ? CB->cx : 0;
    int crx = (CB->cy < CB->numrows) ? editorRowCxToRx(&CB->row[CB->cy], cx) : 0;
    int cdy = editorVLine(CB->cy) +
              ((CB->cy < CB->numrows) ? editorRowSegAt(&CB->row[CB->cy], crx) : 0);
    if (cdy < want) {
        editorScreenToPos(0, editor_gw, &CB->cy, &CB->cx);
    } else if (cdy >= want + E.screenrows) {
        editorScreenToPos(E.screenrows - 1, editor_gw, &CB->cy, &CB->cx);
    }
}

void editorHandleMouse(void) {
    static int dragging = 0;
    static int anchor_y, anchor_x;

    int b = mouse_button;

    if (b & 64) { /* wheel: 64 up, 65 down */
        if (!mouse_release) editorScrollView((b & 1) ? 3 : -3);
        return;
    }
    if (mouse_y >= E.screenrows) { /* status or message bar */
        if (mouse_release) dragging = 0;
        return;
    }

    int y, x;
    editorScreenToPos(mouse_y, mouse_x, &y, &x);
    int button = b & 3;
    int motion = b & 32;
    int shift = b & 4;

    if (mouse_release) {
        dragging = 0;
        return;
    }
    if (button != 0) return; /* only the left button does anything */

    if (!motion) {
        if (shift) {
            /* shift-click extends the selection */
            if (!CB->selecting) editorSetMark();
        } else {
            editorClearSelection();
            dragging = 1;
            anchor_y = y;
            anchor_x = x;
        }
        CB->cy = y;
        CB->cx = x;
    } else if (dragging) {
        if (!CB->selecting && (y != anchor_y || x != anchor_x)) {
            CB->sy = anchor_y;
            CB->sx = anchor_x;
            CB->selecting = 1;
            CB->sel_explicit = 0;
        }
        CB->cy = y;
        CB->cx = x;
    }
}

/*** modal editing: normal-mode commands ***/

void editorNormalCommand(int c) {
    static int pending = 0; /* remembers the 'd' of dd and the 'g' of gg */
    erow *row = (CB->cy < CB->numrows) ? &CB->row[CB->cy] : NULL;

    if (pending) {
        int p = pending;
        pending = 0;
        if (p == 'd' && c == 'd') {
            if (row) {
                editorDelRow(CB->cy);
                editorClearSelection();
                if (CB->numrows == 0) {
                    CB->cx = 0;
                } else {
                    if (CB->cy >= CB->numrows) CB->cy = CB->numrows - 1;
                    erow *r2 = &CB->row[CB->cy];
                    if (CB->cx > r2->size) CB->cx = r2->size;
                }
            }
        } else if (p == 'g' && c == 'g') {
            CB->cy = 0;
            CB->cx = 0;
        }
        /* any other follow-up key simply cancels the pending command */
        return;
    }

    switch (c) {
        case 'h': editorMoveCursor(ARROW_LEFT); break;
        case 'j': editorMoveCursor(ARROW_DOWN); break;
        case 'k': editorMoveCursor(ARROW_UP); break;
        case 'l': editorMoveCursor(ARROW_RIGHT); break;
        case '0': CB->cx = 0; break;
        case '$':
            if (row) CB->cx = row->size ? row->size - 1 : 0;
            break;
        case 'w': editorWordForward(); break;
        case 'b': editorWordBack(); break;
        case 'u': editorUndo(); break;
        case 'x':
            if (row && CB->cx < row->size) {
                editorRowDelChar(row, CB->cx);
                if (CB->cx > row->size) CB->cx = row->size;
            }
            break;
        case 'i': E.mode = MODE_INSERT; break;
        case 'I': E.mode = MODE_INSERT; CB->cx = 0; break;
        case 'a':
            E.mode = MODE_INSERT;
            if (row && CB->cx < row->size) CB->cx += editorCharLen(row, CB->cx);
            break;
        case 'A':
            E.mode = MODE_INSERT;
            if (row) CB->cx = row->size;
            break;
        case 'o':
            E.mode = MODE_INSERT;
            if (CB->cy >= CB->numrows) {
                editorInsertRow(CB->numrows, "", 0);
                CB->cy = CB->numrows - 1;
                CB->cx = 0;
            } else {
                CB->cx = CB->row[CB->cy].size;
                editorInsertNewline();
            }
            break;
        case 'O': {
            E.mode = MODE_INSERT;
            int ind = 0;
            if (row) {
                while (ind < row->size &&
                       (row->chars[ind] == ' ' || row->chars[ind] == '\t')) ind++;
            }
            char *pad = malloc(ind + 1);
            if (ind) memcpy(pad, row->chars, ind);
            pad[ind] = '\0';
            editorInsertRow(CB->cy, pad, ind);
            free(pad);
            CB->cx = ind; /* cursor stays on the inserted row */
            break;
        }
        case 'd': pending = 'd'; break;
        case 'g': pending = 'g'; break;
        case 'G':
            CB->cy = CB->numrows ? CB->numrows - 1 : 0;
            CB->cx = 0;
            break;
        case '/': editorFind(); break;
        default: break; /* unknown normal-mode commands are ignored */
    }
}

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
    }
    E.buf = realloc(E.buf, sizeof(struct editorBuffer) * (E.numbuffers + 1));
    E.numbuffers++;
    E.active = E.numbuffers - 1;
    memset(&E.buf[E.active], 0, sizeof(struct editorBuffer));

    if (filename) editorOpen(filename);
}

void editorCloseBuffer(void) {
    if (editorBufferDirty(CB)) {
        editorSetStatusMessage("Buffer has unsaved changes -- save it first (Ctrl-S)");
        return;
    }

    editorSwapRemove(CB);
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
    editorSetStatusMessage("Closed buffer %d", idx + 1);
}

/*** keypress dispatch ***/

void editorProcessKeypress(void) {
    static int quit_times = -1;
    if (quit_times < 0) quit_times = E.quit_times;

    int c = editorReadKey();
    int normal_mode = E.modal && E.mode == MODE_NORMAL;
    int prev_was_char = E.last_char;
    E.last_char = 0;

    switch (c) {
        case '\r':
            if (normal_mode) break;
            editorBeginTransaction(0, 0);
            if (CB->selecting) editorDeleteSelection();
            editorInsertNewline();
            editorEndTransaction();
            break;

        case CTRL_KEY('q'): {
            int anydirty = 0;
            for (int i = 0; i < E.numbuffers; i++) {
                if (editorBufferDirty(&E.buf[i])) anydirty = 1;
            }
            if (anydirty && quit_times > 0) {
                editorSetStatusMessage("WARNING!!! File has unsaved changes. "
                    "Press Ctrl-Q %d more times to quit.", quit_times);
                quit_times--;
                return;
            }
            /* quitting on purpose discards the changes: drop recovery files */
            for (int i = 0; i < E.numbuffers; i++) editorSwapRemove(&E.buf[i]);
            exit(0);
            break;
        }

        case CTRL_KEY('s'):
            editorSave();
            break;

        case CTRL_KEY('z'):
            editorUndo();
            break;

        case CTRL_KEY('r'):
            editorRedo();
            break;

        case HOME_KEY:
            CB->cx = 0;
            break;

        case END_KEY:
            if (CB->cy < CB->numrows) CB->cx = CB->row[CB->cy].size;
            break;

        case CTRL_KEY('f'):
            editorFind();
            break;

        case CTRL_KEY('g'):
            editorGoToLine();
            break;

        case CTRL_KEY('n'):
            editorAddBuffer(NULL);
            break;

        case CTRL_KEY('o'): {
            char *f = editorPrompt("Open: %s (ESC to cancel)", NULL);
            if (f) {
                editorAddBuffer(f);
                free(f);
            }
            break;
        }

        case CTRL_KEY('w'):
            editorCloseBuffer();
            break;

        case CTRL_KEY('d'):
            editorDuplicateLine();
            break;

        case CTRL_KEY('k'):
            editorDeleteWholeLine();
            break;

        case CTRL_KEY('c'):
            editorCopySelection();
            break;

        case CTRL_KEY('x'):
            editorCutSelection();
            break;

        case CTRL_KEY('\\'):
            editorReplace();
            break;

        case PASTE_START: {
            /* text pasted through the terminal: insert it exactly as it is,
               without auto-indent or auto-pairs, as one undo step */
            int len;
            char *text = editorReadPaste(&len);
            editorBeginTransaction(0, 0);
            editorInsertText(text, len);
            editorEndTransaction();
            free(text);
            break;
        }

        case MOUSE_EVENT:
            editorHandleMouse();
            break;

        case CTRL_KEY('v'):
            editorBeginTransaction(0, 0);
            editorPaste();
            editorEndTransaction();
            break;

        case 0: /* Ctrl-Space */
            editorSetMark();
            CB->sel_explicit = 1;
            editorSetStatusMessage("Mark set - move cursor to select, Ctrl-C to copy");
            break;

        case BACKSPACE:
        case CTRL_KEY('h'):
        case DEL_KEY:
            if (normal_mode) break;
            editorBeginTransaction(0, 0);
            if (CB->selecting) {
                editorDeleteSelection();
            } else {
                if (c == DEL_KEY) editorMoveCursor(ARROW_RIGHT);
                editorDelChar();
            }
            editorEndTransaction();
            break;

        case PAGE_UP:
        case PAGE_DOWN:
            editorClearSelection();
            if (c == PAGE_UP) {
                CB->cy = CB->rowoff;
            } else {
                CB->cy = CB->rowoff + E.screenrows - 1;
                if (CB->cy > CB->numrows) CB->cy = CB->numrows;
            }
            {
                int times = E.screenrows;
                while (times--)
                    editorMoveCursor(c == PAGE_UP ? ARROW_UP : ARROW_DOWN);
            }
            break;

        case SHIFT_ARROW_LEFT:
        case SHIFT_ARROW_RIGHT:
        case SHIFT_ARROW_UP:
        case SHIFT_ARROW_DOWN:
            if (!CB->selecting) editorSetMark();
            editorMoveCursor(c - 10);
            break;

        case ARROW_UP:
        case ARROW_DOWN:
        case ARROW_LEFT:
        case ARROW_RIGHT:
            /* a Shift-started selection collapses on plain movement; one
               started with Ctrl-Space keeps extending instead */
            if (CB->selecting && !CB->sel_explicit) editorClearSelection();
            editorMoveCursor(c);
            break;

        case '\t':
            if (normal_mode) break;
            {
                int sy1, sx1, sy2, sx2;
                if (CB->selecting &&
                    editorSelectionRange(&sy1, &sx1, &sy2, &sx2) && sy1 != sy2) {
                    editorIndentSelection(0);
                    break;
                }
            }
            editorBeginTransaction(1, prev_was_char);
            if (E.soft_tabs) {
                editorInsertTab();
            } else {
                if (CB->selecting) editorDeleteSelection();
                editorInsertChar('\t');
            }
            editorEndTransaction();
            E.last_char = 1;
            break;

        case SHIFT_TAB:
            if (normal_mode) break;
            editorIndentSelection(1);
            break;

        case ALT_ARROW_UP:
            editorMoveLine(-1);
            break;

        case ALT_ARROW_DOWN:
            editorMoveLine(1);
            break;

        case '\x1b':
            editorClearSelection();
            if (E.modal) {
                E.mode = MODE_NORMAL;
                if (CB->cx > 0) CB->cx--;
            }
            break;

        case CTRL_KEY('l'):
            break;

        default:
            if (c >= META_BASE && c < META_BASE + 0x100) {
                int k = c - META_BASE;
                if (k == 'r' || k == 'R') {
                    editorReplace();
                } else if (k >= '1' && k <= '9') {
                    int n = k - '1';
                    if (n < E.numbuffers) {
                        E.active = n;
                        editorSetStatusMessage("Buffer %d: %s", n + 1,
                            CB->filename ? CB->filename : "[No Name]");
                    } else {
                        editorSetStatusMessage("No buffer %d", n + 1);
                    }
                }
            } else if (normal_mode) {
                editorBeginTransaction(0, 0);
                editorNormalCommand(c);
                editorEndTransaction();
            } else if (c >= 0xC0 && c < 0xF8) {
                /* first byte of a UTF-8 character: insert all of it */
                char u[4];
                int n = editorReadUtf8Rest(c, u);
                editorBeginTransaction(1, prev_was_char);
                editorInsertChar((unsigned char)u[0]);
                for (int i = 1; i < n; i++) editorInsertCharRaw((unsigned char)u[i]);
                editorEndTransaction();
                E.last_char = 1;
            } else if (c >= 32 && c < 256 && c != 127) {
                editorBeginTransaction(1, prev_was_char);
                editorInsertChar(c);
                editorEndTransaction();
                E.last_char = 1;
            }
            break;
    }

    quit_times = E.quit_times;
}

/*** init ***/

void initEditor(void) {
    E.screencols = 0;
    E.screenrows = 0;

    if (getWindowSize(&E.screenrows, &E.screencols) == -1) die("getWindowSize");
    E.screenrows -= 2;
}

int main(int argc, char *argv[]) {
    setlocale(LC_CTYPE, ""); /* for character widths (wcwidth) and regexes */
    editorSetDefaults();
    editorLoadConfig();
    enableRawMode();
    initSignalHandlers();
    initEditor();

    E.buf = malloc(sizeof(struct editorBuffer));
    E.numbuffers = 1;
    E.active = 0;
    memset(E.buf, 0, sizeof(struct editorBuffer));

    for (int i = 1; i < argc; i++) {
        if (i > 1) editorAddBuffer(argv[i]);
        else editorOpen(argv[i]);
    }
    E.active = 0;

    if (E.statusmsg[0]) {
        /* keep a message from opening the files (e.g. a restore) */
    } else if (E.modal) {
        editorSetStatusMessage(
            "HELP: i/Esc = modes | / = find | Ctrl-S = save | Ctrl-Q = quit");
    } else {
        editorSetStatusMessage(
            "HELP: Ctrl-S = save | Ctrl-Q = quit | Ctrl-F = find | Ctrl-\\ = replace");
    }

    while (1) {
        editorRefreshScreen();
        editorProcessKeypress();
    }

    return 0;
}
