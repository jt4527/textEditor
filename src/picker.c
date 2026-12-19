/* picker.c -- The Ctrl-O file picker: recent files, folders, filtering */

#include "kilo.h"

#include <dirent.h>

/* The picker fills the screen like the help page. The top line shows the
   folder being listed, the second line the text typed so far, then a list
   of matches: recent files (when no folder is typed), then the folder's
   sub-folders and files. Typing filters the list; typing a "/" moves into
   a folder, so "src/ma" lists src/ filtered by "ma", "../" goes up and
   "~/" starts at the home folder. */

enum { PK_HEADER, PK_NEW, PK_RECENT, PK_PARENT, PK_DIR, PK_FILE };

struct pickItem {
    int kind;
    int score;
    char *label;   /* what is shown */
    char *path;    /* what is opened (files) */
    char *nav;     /* the text to put in the input line (folders, Tab) */
};

static struct pickItem *items;
static int nitems, capitems;
static int sel = -1;     /* selected item, or -1 */
static int top = 0;      /* first item shown */

static char input[PATH_MAX];
static int inputlen;

/* a folder's entries, cached while the same folder is listed */
struct dirEntry { char *name; int is_dir; };
static struct dirEntry *dents;
static int ndents;
static char cached_dir[PATH_MAX];
static int have_cache = 0;

#define MAX_DIR_ENTRIES 5000
#define RECENT_SHOWN 8   /* recent files shown while nothing is typed */

/*** helpers ***/

static void addItem(int kind, int score, const char *label, const char *path,
                    const char *nav) {
    if (nitems == capitems) {
        capitems = capitems ? capitems * 2 : 64;
        items = realloc(items, sizeof(struct pickItem) * capitems);
    }
    struct pickItem *it = &items[nitems++];
    it->kind = kind;
    it->score = score;
    it->label = strdup(label);
    it->path = path ? strdup(path) : NULL;
    it->nav = nav ? strdup(nav) : NULL;
}

static void clearItems(void) {
    for (int i = 0; i < nitems; i++) {
        free(items[i].label);
        free(items[i].path);
        free(items[i].nav);
    }
    nitems = 0;
}

static void clearDirCache(void) {
    for (int i = 0; i < ndents; i++) free(dents[i].name);
    free(dents);
    dents = NULL;
    ndents = 0;
    have_cache = 0;
}

/* How well `pat` matches `s`, ignoring case: 4 = starts with it, 3 = has
   it at the start of a word, 2 = has it somewhere, 1 = has its letters in
   order (e.g. "kc" in "keys.c"), 0 = no match. An empty pattern matches. */
static int matchScore(const char *s, const char *pat) {
    int pl = strlen(pat);
    if (pl == 0) return 1;
    int sl = strlen(s);
    if (sl < pl) return 0;
    if (!strncasecmp(s, pat, pl)) return 4;
    int best = 0;
    for (int i = 1; i + pl <= sl; i++) {
        if (!strncasecmp(s + i, pat, pl)) {
            int boundary = !isalnum((unsigned char)s[i - 1]);
            if (boundary) return 3;
            best = 2;
        }
    }
    if (best) return best;
    int j = 0;
    for (int i = 0; i < sl && j < pl; i++)
        if (tolower((unsigned char)s[i]) == tolower((unsigned char)pat[j])) j++;
    return j == pl ? 1 : 0;
}

/* "~/x" -> "$HOME/x". Result in out. */
static void expandHome(const char *in, char *out, size_t size) {
    const char *home = getenv("HOME");
    if (home && in[0] == '~' && (in[1] == '/' || in[1] == '\0'))
        snprintf(out, size, "%s%s", home, in + 1);
    else
        snprintf(out, size, "%s", in);
}

/* A full path made short for showing: relative if it is inside the current
   folder, "~/..." if inside the home folder. */
static void shortPath(const char *full, char *out, size_t size) {
    char cwd[PATH_MAX];
    const char *home = getenv("HOME");
    if (getcwd(cwd, sizeof(cwd))) {
        size_t cl = strlen(cwd);
        if (!strncmp(full, cwd, cl) && full[cl] == '/') {
            snprintf(out, size, "%s", full + cl + 1);
            return;
        }
    }
    if (home && *home) {
        size_t hl = strlen(home);
        if (!strncmp(full, home, hl) && (full[hl] == '/' || full[hl] == '\0')) {
            snprintf(out, size, "~%s", full + hl);
            return;
        }
    }
    snprintf(out, size, "%s", full);
}

static int direntCompare(const void *a, const void *b) {
    const struct dirEntry *x = a, *y = b;
    if (x->is_dir != y->is_dir) return y->is_dir - x->is_dir; /* folders first */
    return strcasecmp(x->name, y->name);
}

static void readDir(const char *dir) {
    if (have_cache && !strcmp(dir, cached_dir)) return;
    clearDirCache();
    snprintf(cached_dir, sizeof(cached_dir), "%s", dir);
    have_cache = 1;

    DIR *dp = opendir(dir);
    if (!dp) return;
    struct dirent *de;
    int cap = 0;
    while ((de = readdir(dp)) != NULL && ndents < MAX_DIR_ENTRIES) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, "..")) continue;
        char full[PATH_MAX * 2];
        snprintf(full, sizeof(full), "%s/%s", dir, de->d_name);
        struct stat st;
        int is_dir = (stat(full, &st) == 0 && S_ISDIR(st.st_mode));
        if (ndents == cap) {
            cap = cap ? cap * 2 : 64;
            dents = realloc(dents, sizeof(struct dirEntry) * cap);
        }
        dents[ndents].name = strdup(de->d_name);
        dents[ndents].is_dir = is_dir;
        ndents++;
    }
    closedir(dp);
    qsort(dents, ndents, sizeof(struct dirEntry), direntCompare);
}

static int selectable(int i) {
    return i >= 0 && i < nitems && items[i].kind != PK_HEADER;
}

/* Sort helper for matches within a section: better score first, then the
   order they came in (recency, or folders-first alphabetical). */
struct ranked { int index; int score; };
static int rankedCompare(const void *a, const void *b) {
    const struct ranked *x = a, *y = b;
    if (x->score != y->score) return y->score - x->score;
    return x->index - y->index;
}

/*** building the list ***/

static void buildItems(void) {
    clearItems();

    /* split the input into the folder part ("src/") and the pattern */
    char *slash = strrchr(input, '/');
    char prefix[PATH_MAX];
    const char *pat;
    if (slash) {
        int pl = (int)(slash - input) + 1;
        memcpy(prefix, input, pl);
        prefix[pl] = '\0';
        pat = slash + 1;
    } else {
        prefix[0] = '\0';
        pat = input;
    }
    char dir[PATH_MAX];
    expandHome(prefix[0] ? prefix : ".", dir, sizeof(dir));
    if (prefix[0] && strlen(dir) > 1 && dir[strlen(dir) - 1] == '/')
        dir[strlen(dir) - 1] = '\0';   /* "src/" -> "src", but keep "/" */
    readDir(dir);

    int show_hidden = (pat[0] == '.');
    int exact = 0;
    for (int i = 0; i < ndents; i++)
        if (!strcmp(dents[i].name, pat)) exact = 1;

    /* a new file with exactly the typed name */
    if (pat[0] && !exact) {
        char path[PATH_MAX], label[PATH_MAX + 16];
        expandHome(input, path, sizeof(path));
        snprintf(label, sizeof(label), "+ new file: %s", input);
        addItem(PK_NEW, 0, label, path, NULL);
    }

    /* recent files, when no folder has been typed */
    char **rec;
    int nrec = prefix[0] ? 0 : editorRecentFiles(&rec);
    int recent_header = -1, shown = 0;
    struct ranked *rk = malloc(sizeof(struct ranked) * (nrec + 1));
    int nrk = 0;
    for (int i = 0; i < nrec; i++) {
        struct stat st;
        if (stat(rec[i], &st) != 0 || S_ISDIR(st.st_mode)) continue;
        char shown_path[PATH_MAX];
        shortPath(rec[i], shown_path, sizeof(shown_path));
        const char *base = strrchr(shown_path, '/');
        base = base ? base + 1 : shown_path;
        int s = matchScore(base, pat);
        if (!s && matchScore(shown_path, pat)) s = 1;
        if (!s) continue;
        rk[nrk].index = i;
        rk[nrk].score = s;
        nrk++;
    }
    qsort(rk, nrk, sizeof(struct ranked), rankedCompare);
    for (int k = 0; k < nrk; k++) {
        if (!pat[0] && shown >= RECENT_SHOWN) break;
        char shown_path[PATH_MAX];
        shortPath(rec[rk[k].index], shown_path, sizeof(shown_path));
        if (recent_header < 0) {
            recent_header = nitems;
            addItem(PK_HEADER, 0, "Recent files", NULL, NULL);
        }
        addItem(PK_RECENT, rk[k].score, shown_path, shown_path, shown_path);
        shown++;
    }
    free(rk);

    /* the folder: header, "..", then matching entries */
    char abs[PATH_MAX], header[PATH_MAX + 32];
    if (realpath(dir, abs)) {
        /* the current folder itself comes out as "~/..." or a full path */
        char sp[PATH_MAX];
        shortPath(abs, sp, sizeof(sp));
        snprintf(header, sizeof(header), "%s%s", sp, strcmp(sp, "/") ? "/" : "");
    } else {
        snprintf(header, sizeof(header), "%s (can't be read)", dir);
    }
    addItem(PK_HEADER, 0, header, NULL, NULL);

    if (!pat[0] && strcmp(dir, "/") != 0) {
        char nav[PATH_MAX + 4];
        snprintf(nav, sizeof(nav), "%s../", prefix);
        addItem(PK_PARENT, 0, "../", NULL, nav);
    }

    rk = malloc(sizeof(struct ranked) * (ndents + 1));
    nrk = 0;
    for (int i = 0; i < ndents; i++) {
        if (dents[i].name[0] == '.' && !show_hidden) continue;
        int s = matchScore(dents[i].name, pat);
        if (!s) continue;
        rk[nrk].index = i;
        rk[nrk].score = s;
        nrk++;
    }
    qsort(rk, nrk, sizeof(struct ranked), rankedCompare);
    int nrecent_items = nitems;
    for (int k = 0; k < nrk; k++) {
        struct dirEntry *de = &dents[rk[k].index];
        if (!prefix[0] && !de->is_dir) {
            /* already listed under "Recent files"? */
            int dup = 0;
            for (int r = 0; r < nrecent_items; r++)
                if (items[r].kind == PK_RECENT && !strcmp(items[r].label, de->name)) dup = 1;
            if (dup) continue;
        }
        char label[PATH_MAX], nav[PATH_MAX * 2], path[PATH_MAX * 2];
        if (de->is_dir) {
            snprintf(label, sizeof(label), "%s/", de->name);
            snprintf(nav, sizeof(nav), "%s%s/", prefix, de->name);
            addItem(PK_DIR, rk[k].score, label, NULL, nav);
        } else {
            char ep[PATH_MAX];
            expandHome(prefix, ep, sizeof(ep));
            snprintf(path, sizeof(path), "%s%s", ep, de->name);
            snprintf(nav, sizeof(nav), "%s%s", prefix, de->name);
            addItem(PK_FILE, rk[k].score, de->name, path, nav);
        }
    }
    free(rk);

    /* default selection: the best real match, else "new file" */
    sel = -1;
    for (int i = 0; i < nitems; i++) {
        int k = items[i].kind;
        if (k == PK_RECENT || k == PK_DIR || k == PK_FILE) {
            if (sel < 0 || items[i].score > items[sel].score) sel = i;
            if (!pat[0]) break; /* nothing typed: just the first one */
        }
    }
    if (sel < 0) {
        for (int i = 0; i < nitems; i++)
            if (selectable(i)) { sel = i; break; }
    }
    top = 0;
}

/*** drawing ***/

static int listRows(void) {
    int rows = E.screenrows + 2 - 3; /* title, input line, footer */
    return rows < 1 ? 1 : rows;
}

static void keepSelectionVisible(void) {
    int rows = listRows();
    if (sel >= 0) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        /* show the section header above the first item too */
        if (top > 0 && top == sel && items[sel - 1].kind == PK_HEADER) top--;
    }
    if (top > nitems - rows) top = nitems - rows;
    if (top < 0) top = 0;
}

static void bar(struct abuf *ab, const char *text) {
    int len = strlen(text);
    int fit = editorStrFit(text, len, E.screencols);
    abAppend(ab, "\x1b[0;7m", 6);
    abAppend(ab, text, fit);
    for (int w = editorStrWidth(text, fit); w < E.screencols; w++) abAppend(ab, " ", 1);
    abAppend(ab, "\x1b[0m", 4);
}

void editorDrawPicker(void) {
    keepSelectionVisible();
    struct abuf ab = ABUF_INIT;
    abAppend(&ab, "\x1b[?2026h\x1b[?25l\x1b[H", 17);

    bar(&ab, " Open a file");
    abAppend(&ab, "\r\n", 2);

    /* the input line */
    abAppend(&ab, "\x1b[1m > \x1b[0m", 11);
    int fit = editorStrFit(input, inputlen, E.screencols - 4);
    abAppend(&ab, input, fit);
    abAppend(&ab, "\x1b[K\r\n", 5);

    int rows = listRows();
    for (int y = 0; y < rows; y++) {
        int i = top + y;
        if (i < nitems) {
            struct pickItem *it = &items[i];
            char seq[STYLE_LEN + 16];
            int n;
            if (it->kind == PK_HEADER) {
                n = editorStyleSeq(STYLE_LINENO, 0, seq, sizeof(seq));
                abAppend(&ab, seq, n);
                abAppend(&ab, "\x1b[1m", 4);
            } else if (i == sel) {
                abAppend(&ab, "\x1b[0;7m", 6);
            } else if (it->kind == PK_DIR || it->kind == PK_PARENT) {
                n = editorStyleSeq(HL_KEYWORD2, 0, seq, sizeof(seq));
                abAppend(&ab, seq, n);
            } else if (it->kind == PK_NEW) {
                n = editorStyleSeq(HL_STRING, 0, seq, sizeof(seq));
                abAppend(&ab, seq, n);
            }
            const char *indent = (it->kind == PK_HEADER) ? " " : "   ";
            char line[PATH_MAX + 64];
            int len = snprintf(line, sizeof(line), "%s%s ", indent, it->label);
            if (len >= (int)sizeof(line)) len = sizeof(line) - 1;
            int f = editorStrFit(line, len, E.screencols);
            abAppend(&ab, line, f);
            abAppend(&ab, "\x1b[0m", 4);
        } else if (i == nitems && nitems > 0 && sel < 0) {
            abAppend(&ab, "   (nothing matches)", 20);
        }
        abAppend(&ab, "\x1b[K\r\n", 5);
    }

    bar(&ab, " Enter open | Tab complete | Up/Down choose | Ctrl-U clear | Esc cancel");

    /* the cursor sits at the end of the input */
    char pos[32];
    int col = 4 + editorStrWidth(input, fit);
    if (col > E.screencols) col = E.screencols;
    int n = snprintf(pos, sizeof(pos), "\x1b[2;%dH\x1b[?25h\x1b[?2026l", col);
    abAppend(&ab, pos, n);

    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

/*** the picker loop ***/

static void setInput(const char *s) {
    snprintf(input, sizeof(input), "%s", s);
    inputlen = strlen(input);
    buildItems();
}

static void moveSelection(int delta) {
    if (sel < 0) return;
    int step = delta > 0 ? 1 : -1;
    int moves = delta > 0 ? delta : -delta;
    int i = sel;
    while (moves-- > 0) {
        int j = i + step;
        while (j >= 0 && j < nitems && !selectable(j)) j += step;
        if (j < 0 || j >= nitems) break;
        i = j;
    }
    sel = i;
}

/* Enter on the selected item: returns the path to open (malloc'd), or NULL
   after moving into a folder (the picker stays open). */
static char *activate(int i) {
    if (!selectable(i)) return NULL;
    struct pickItem *it = &items[i];
    if (it->kind == PK_DIR || it->kind == PK_PARENT) {
        char nav[PATH_MAX];
        snprintf(nav, sizeof(nav), "%s", it->nav);
        setInput(nav);
        return NULL;
    }
    return strdup(it->path);
}

/* Show the picker; start_text is the initial input (e.g. "src/"), or NULL.
   Returns the path of the file to open (caller frees), or NULL. */
char *editorPickFile(const char *start_text) {
    E.picker_open = 1;
    E.in_prompt = 1;
    clearDirCache();
    setInput(start_text ? start_text : "");
    char *result = NULL;

    while (1) {
        editorRefreshScreen();
        int c = editorReadKey();

        if (c == '\x1b' || c == CTRL_KEY('q') || c == CTRL_KEY('c') ||
            c == CTRL_KEY('o')) {
            break;
        } else if (c == '\r') {
            if (sel >= 0) {
                result = activate(sel);
                if (result) break;
            } else if (inputlen > 0) {
                char path[PATH_MAX];
                expandHome(input, path, sizeof(path));
                result = strdup(path);
                break;
            }
        } else if (c == '\t') {
            if (sel >= 0 && items[sel].nav) {
                char nav[PATH_MAX];
                snprintf(nav, sizeof(nav), "%s", items[sel].nav);
                setInput(nav);
            }
        } else if (c == ARROW_UP) {
            moveSelection(-1);
        } else if (c == ARROW_DOWN) {
            moveSelection(1);
        } else if (c == PAGE_UP) {
            moveSelection(-listRows());
        } else if (c == PAGE_DOWN) {
            moveSelection(listRows());
        } else if (c == BACKSPACE || c == CTRL_KEY('h') || c == DEL_KEY) {
            while (inputlen > 0 && utf8_is_cont(input[inputlen - 1])) inputlen--;
            if (inputlen > 0) inputlen--;
            input[inputlen] = '\0';
            buildItems();
        } else if (c == CTRL_KEY('w') || c == META_KEY(127)) {
            /* delete back to the previous "/" */
            if (inputlen > 0 && input[inputlen - 1] == '/') inputlen--;
            while (inputlen > 0 && input[inputlen - 1] != '/') inputlen--;
            input[inputlen] = '\0';
            buildItems();
        } else if (c == CTRL_KEY('u')) {
            setInput("");
        } else if (c == PASTE_START) {
            int plen;
            char *p = editorReadPaste(&plen);
            for (int i = 0; i < plen && p[i] != '\n' && inputlen < PATH_MAX - 1; i++)
                if ((unsigned char)p[i] >= 32) input[inputlen++] = p[i];
            input[inputlen] = '\0';
            free(p);
            buildItems();
        } else if (c == MOUSE_EVENT) {
            if (mouse_button & 64) {
                if (!mouse_release) moveSelection((mouse_button & 1) ? 3 : -3);
            } else if (!mouse_release && (mouse_button & 3) == 0 && !(mouse_button & 32)) {
                int i = top + (mouse_y - 2); /* list starts on screen row 2 */
                if (mouse_y >= 2 && selectable(i)) {
                    sel = i;
                    result = activate(i);
                    if (result) break;
                }
            }
        } else if (c >= 32 && c < 256 && c != 127 && inputlen < PATH_MAX - 1) {
            input[inputlen++] = (char)c;
            input[inputlen] = '\0';
            buildItems();
        }
    }

    clearItems();
    clearDirCache();
    E.picker_open = 0;
    E.in_prompt = 0;
    return result;
}
