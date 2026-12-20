/* menu.c -- Alt-X: every command in a list you can search */

#include "kilo.h"

/* Each command is either a key -- choosing it gives that key back to the
   editor, exactly as if it had been pressed, so the menu can never do
   something different from the key it shows -- or a setting to switch. */

static void toggleWrap(void);
static void toggleLineNumbers(void);
static void toggleWhitespace(void);
static void toggleTrim(void);
static void togglePairs(void);
static void toggleIndent(void);
static void toggleSoftTabs(void);
static void toggleMouse(void);
static void themeDefault(void);
static void themeNight(void);
static void themePaper(void);
static void themeMono(void);

struct command {
    const char *name;
    const char *key;       /* as shown */
    const char *bytes;     /* what the key sends (NULL: run fn) */
    int len;
    void (*fn)(void);
    int *setting;          /* shown as on/off */
};

#define K(name, key, bytes) {name, key, bytes, sizeof(bytes) - 1, NULL, NULL}
#define T(name, fn, setting) {name, "", NULL, 0, fn, setting}

static int wrap_on;        /* filled in before the menu is shown */

static struct command commands[] = {
    K("Save", "Ctrl-S", "\x13"),
    K("Open a file", "Ctrl-O", "\x0f"),
    K("New buffer", "Ctrl-N", "\x0e"),
    K("Close this buffer", "Ctrl-W", "\x17"),
    K("Reload the file from disk", "F5", "\x1b[15~"),
    K("Quit", "Ctrl-Q", "\x11"),
    K("Split the screen / unsplit", "Alt-\\", "\x1b\\"),
    K("Go to the other pane", "Alt-Right", "\x1b[1;3C"),
    K("Swap the panes", "F6", "\x1b[17~"),
    K("Go to a line number", "Ctrl-G", "\x07"),
    K("Start of the file", "Ctrl-Home", "\x1b[1;5H"),
    K("End of the file", "Ctrl-End", "\x1b[1;5F"),
    K("Jump back", "Alt-,", "\x1b,"),
    K("Jump forward", "Alt-.", "\x1b."),
    K("Undo", "Ctrl-Z", "\x1a"),
    K("Redo", "Ctrl-R", "\x12"),
    K("Delete the line", "Ctrl-K", "\x0b"),
    K("Duplicate the line", "Ctrl-D", "\x04"),
    K("Comment / uncomment", "Ctrl-/", "\x1f"),
    K("Move the line up", "Alt-Up", "\x1b[1;3A"),
    K("Move the line down", "Alt-Down", "\x1b[1;3B"),
    K("Dedent", "Shift-Tab", "\x1b[Z"),
    K("Complete the word", "Ctrl-P", "\x10"),
    K("Rewrap the paragraph or comment", "Alt-Q", "\x1bq"),
    K("Upper case", "Alt-U", "\x1bu"),
    K("Lower case", "Alt-L", "\x1bl"),
    K("Capitalise", "Alt-C", "\x1b" "c"),
    K("Swap two characters (transpose)", "Ctrl-T", "\x14"),
    K("Filter through a command (sort, jq ...)", "Alt-|", "\x1b|"),
    K("Copy", "Ctrl-C", "\x03"),
    K("Cut", "Ctrl-X", "\x18"),
    K("Paste", "Ctrl-V", "\x16"),
    K("Paste the copy before (after a paste)", "Alt-V", "\x1bv"),
    K("Set the mark (select with arrows)", "Ctrl-Space", "\x00"),
    K("Select a block of columns", "Alt-Shift-arrows", "\x1b[1;4B"),
    K("Search", "Ctrl-F", "\x06"),
    K("Search in all files", "Alt-Shift-F", "\x1b" "F"),
    K("Find and replace", "Alt-R", "\x1br"),
    K("Record a macro / stop recording", "F3", "\x1bOR"),
    K("Play the macro", "F4", "\x1bOS"),
    K("Play the macro a number of times", "Shift-F4", "\x1b[1;2S"),
    K("Compile / build", "F7", "\x1b[18~"),
    K("Next error", "F8", "\x1b[19~"),
    K("Previous error", "Shift-F8", "\x1b[19;2~"),
    K("Help: all the keys", "F1", "\x1bOP"),
    T("Soft wrap", toggleWrap, &wrap_on),
    T("Line numbers", toggleLineNumbers, &E.line_numbers),
    T("Show whitespace", toggleWhitespace, &E.show_ws),
    T("Trim trailing whitespace on save", toggleTrim, &E.trim_ws),
    T("Auto-pairs: close ( [ { \" as you type", togglePairs, &E.auto_pairs),
    T("Auto-indent", toggleIndent, &E.auto_indent),
    T("Tab inserts spaces", toggleSoftTabs, &E.soft_tabs),
    T("Mouse", toggleMouse, &E.mouse),
    T("Theme: default", themeDefault, NULL),
    T("Theme: night", themeNight, NULL),
    T("Theme: paper", themePaper, NULL),
    T("Theme: mono", themeMono, NULL),
    T("Tetris", editorTetris, NULL),
};

#define NCOMMANDS ((int)(sizeof(commands) / sizeof(commands[0])))
#define MAX_ITEMS (NCOMMANDS + 9)

/* the menu's items: commands, then "go to buffer N" for open buffers */
struct item {
    char name[160];
    char key[24];
    int cmd;               /* index into commands, or -1 - buffer */
};

static struct item items[MAX_ITEMS];
static int nitems;
static int shown[MAX_ITEMS];
static int nshown;
static int sel = 0, top = 0;
static char query[128];
static int querylen;

/* recently used commands come first */
#define MRU 6
static int mru[MRU] = {-1, -1, -1, -1, -1, -1};

/*** settings ***/

static void say(const char *what, int on) {
    editorSetStatusMessage("%s: %s", what, on ? "on" : "off");
}

static void toggleWrap(void) {
    static int last = WRAP_SOFT;
    if (E.wrap_mode == WRAP_NONE) E.wrap_mode = last;
    else {
        last = E.wrap_mode;
        E.wrap_mode = WRAP_NONE;
    }
    say(E.wrap_mode == WRAP_HARD ? "Wrap (hard)" : "Soft wrap", E.wrap_mode != WRAP_NONE);
}

static void toggleLineNumbers(void) { say("Line numbers", E.line_numbers = !E.line_numbers); }
static void toggleWhitespace(void) { say("Show whitespace", E.show_ws = !E.show_ws); }
static void toggleTrim(void) { say("Trim trailing whitespace on save", E.trim_ws = !E.trim_ws); }
static void togglePairs(void) { say("Auto-pairs", E.auto_pairs = !E.auto_pairs); }
static void toggleIndent(void) { say("Auto-indent", E.auto_indent = !E.auto_indent); }
static void toggleSoftTabs(void) { say("Tab inserts spaces", E.soft_tabs = !E.soft_tabs); }

static void toggleMouse(void) {
    E.mouse = !E.mouse;
    const char *seq = E.mouse ? "\x1b[?1000h\x1b[?1002h\x1b[?1006h"
                              : "\x1b[?1006l\x1b[?1002l\x1b[?1000l";
    if (write(STDOUT_FILENO, seq, strlen(seq)) < 0) { /* terminal gone */ }
    say(E.mouse ? "Mouse" : "Mouse (the terminal's own selection works again)", E.mouse);
}

static void theme(const char *name) {
    editorSetTheme(name);
    editorApplyTheme();
    editorSetStatusMessage("Theme: %s (theme = %s in .kilorc keeps it)", name, name);
}

static void themeDefault(void) { theme("default"); }
static void themeNight(void) { theme("night"); }
static void themePaper(void) { theme("paper"); }
static void themeMono(void) { theme("mono"); }

/*** the list ***/

static void buildItems(void) {
    wrap_on = E.wrap_mode != WRAP_NONE;
    nitems = 0;
    for (int i = 0; i < NCOMMANDS; i++) {
        struct item *it = &items[nitems++];
        struct command *c = &commands[i];
        if (c->setting)
            snprintf(it->name, sizeof(it->name), "%s: %s -> turn %s", c->name,
                     *c->setting ? "on" : "off", *c->setting ? "off" : "on");
        else
            snprintf(it->name, sizeof(it->name), "%s", c->name);
        snprintf(it->key, sizeof(it->key), "%s", c->key);
        it->cmd = i;
    }
    for (int b = 0; b < E.numbuffers && b < 9; b++) {
        if (b == E.active) continue;
        struct item *it = &items[nitems++];
        const char *f = E.buf[b].filename ? E.buf[b].filename : "[No Name]";
        snprintf(it->name, sizeof(it->name), "Go to buffer %d: %s", b + 1, f);
        snprintf(it->key, sizeof(it->key), "Alt-%d", b + 1);
        it->cmd = -1 - b;
    }
}

static int icontains(const char *hay, const char *needle, int n) {
    int hl = strlen(hay);
    for (int i = 0; i + n <= hl; i++)
        if (!strncasecmp(hay + i, needle, n)) return i;
    return -1;
}

/* every word of the query must be in the name or the key */
static int score(struct item *it) {
    int best = 0;
    const char *q = query;
    while (*q) {
        while (*q == ' ') q++;
        if (!*q) break;
        int n = 0;
        while (q[n] && q[n] != ' ') n++;
        int at = icontains(it->name, q, n);
        if (at < 0) {
            if (icontains(it->key, q, n) < 0) return -1;
            at = 50;
        }
        /* a word that starts the name, or a word in it, ranks higher */
        int s = at == 0 ? 0 : (it->name[at - 1] == ' ' ? 1 : 2);
        if (s > best) best = s;
        q += n;
    }
    return best;
}

static int mruRank(int cmd) {
    for (int i = 0; i < MRU; i++)
        if (mru[i] == cmd) return i;
    return MRU;
}

static void filter(void) {
    int sc[MAX_ITEMS];
    nshown = 0;
    for (int i = 0; i < nitems; i++) {
        int s = score(&items[i]);
        if (s < 0) continue;
        sc[nshown] = s * (MRU + 1) + (items[i].cmd >= 0 ? mruRank(items[i].cmd) : MRU);
        shown[nshown++] = i;
    }
    /* stable insertion sort by score */
    for (int i = 1; i < nshown; i++) {
        int s = sc[i], v = shown[i], j = i - 1;
        while (j >= 0 && sc[j] > s) {
            sc[j + 1] = sc[j];
            shown[j + 1] = shown[j];
            j--;
        }
        sc[j + 1] = s;
        shown[j + 1] = v;
    }
    sel = 0;
    top = 0;
}

static int listRows(void) {
    int rows = E.screenrows + 2 - 3;
    return rows < 1 ? 1 : rows;
}

void editorDrawMenu(void) {
    int rows = listRows();
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;

    struct abuf ab = ABUF_INIT;
    abAppend(&ab, "\x1b[?2026h\x1b[?25l\x1b[H", 17);
    char title[80];
    snprintf(title, sizeof(title), " Commands: type to find one (%d)", nshown);
    editorListBar(&ab, title);
    abAppend(&ab, "\r\n", 2);
    abAppend(&ab, "\x1b[1m > \x1b[0m", 11);
    int fit = editorStrFit(query, querylen, E.screencols - 4);
    abAppend(&ab, query, fit);
    abAppend(&ab, "\x1b[K\r\n", 5);

    for (int y = 0; y < rows; y++) {
        int i = top + y;
        if (i < nshown) {
            struct item *it = &items[shown[i]];
            int keyw = editorStrWidth(it->key, strlen(it->key));
            int namew = E.screencols - keyw - 3;
            if (namew < 1) namew = 1;
            abAppend(&ab, i == sel ? "\x1b[0;7m " : " ", i == sel ? 7 : 1);
            int used = 1 + editorListText(&ab, it->name, strlen(it->name), namew);
            for (; used < E.screencols - keyw - 1; used++) abAppend(&ab, " ", 1);
            if (i != sel) abAppend(&ab, "\x1b[2m", 4);
            used += editorListText(&ab, it->key, strlen(it->key), E.screencols - used);
            for (; used < E.screencols; used++) abAppend(&ab, " ", 1);
            abAppend(&ab, "\x1b[0m", 4);
        } else if (i == 0) {
            abAppend(&ab, "   (nothing matches)", 20);
        }
        abAppend(&ab, "\x1b[K\r\n", 5);
    }
    editorListBar(&ab, " Enter run | Up/Down choose | Esc back");
    char pos[32];
    int col = 4 + editorStrWidth(query, fit);
    if (col > E.screencols) col = E.screencols;
    int n = snprintf(pos, sizeof(pos), "\x1b[2;%dH\x1b[?25h\x1b[?2026l", col);
    abAppend(&ab, pos, n);
    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

static void runItem(struct item *it) {
    if (it->cmd < 0) {
        char key[2] = {'\x1b', (char)('1' + (-1 - it->cmd))};
        editorUnreadBytes(key, 2, 0);
        return;
    }
    /* move it to the front of the recently used list */
    int i;
    for (i = 0; i < MRU - 1 && mru[i] != it->cmd; i++) {}
    for (; i > 0; i--) mru[i] = mru[i - 1];
    mru[0] = it->cmd;

    struct command *c = &commands[it->cmd];
    if (c->bytes) editorUnreadBytes(c->bytes, c->len, 0);
    else c->fn();
}

/* Alt-X */
void editorCommandMenu(void) {
    buildItems();
    querylen = 0;
    query[0] = '\0';
    filter();
    E.menu_open = 1;
    E.in_prompt = 1;

    while (1) {
        editorRefreshScreen();
        int c = editorReadKey();
        if (c == '\x1b' || c == CTRL_KEY('q') || c == CTRL_KEY('c') || c == META_KEY('x')) {
            break;
        } else if (c == '\r') {
            if (nshown == 0) continue;
            struct item it = items[shown[sel]];
            E.menu_open = 0;
            E.in_prompt = 0;
            editorSetStatusMessage("");
            runItem(&it);
            return;
        } else if (c == ARROW_UP) {
            if (sel > 0) sel--;
        } else if (c == ARROW_DOWN) {
            if (sel < nshown - 1) sel++;
        } else if (c == PAGE_UP) {
            sel -= listRows();
            if (sel < 0) sel = 0;
        } else if (c == PAGE_DOWN) {
            sel += listRows();
            if (sel > nshown - 1) sel = nshown > 0 ? nshown - 1 : 0;
        } else if (c == BACKSPACE || c == CTRL_KEY('h') || c == DEL_KEY) {
            while (querylen > 0 && utf8_is_cont(query[querylen - 1])) querylen--;
            if (querylen > 0) querylen--;
            query[querylen] = '\0';
            filter();
        } else if (c == CTRL_KEY('u')) {
            querylen = 0;
            query[0] = '\0';
            filter();
        } else if (c == MOUSE_EVENT) {
            if (mouse_button & 64) {
                if (!mouse_release) {
                    sel += (mouse_button & 1) ? 3 : -3;
                    if (sel > nshown - 1) sel = nshown - 1;
                    if (sel < 0) sel = 0;
                }
            } else if (!mouse_release && (mouse_button & 3) == 0 && !(mouse_button & 32)) {
                int i = top + (mouse_y - 2);
                if (mouse_y >= 2 && i < nshown) {
                    struct item it = items[shown[i]];
                    E.menu_open = 0;
                    E.in_prompt = 0;
                    runItem(&it);
                    return;
                }
            }
        } else if (c >= 32 && c < 127 && querylen < (int)sizeof(query) - 1) {
            query[querylen++] = (char)c;
            query[querylen] = '\0';
            filter();
        }
    }
    E.menu_open = 0;
    E.in_prompt = 0;
}
