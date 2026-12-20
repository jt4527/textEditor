/* grep.c -- Search in all files under the current folder */

#include "kilo.h"

#include <dirent.h>

/* Alt-Shift-F (or Ctrl-F twice) shows a full-screen list of every line, in
   every file under the current folder, that matches a pattern -- grep
   inside the editor. Results are grouped by file; Enter opens one. The
   search and the place in the list are kept, so coming back steps on
   through the results. Files open in kilo are searched as they are in the
   editor, unsaved changes included. */

#define GREP_MAX_RESULTS 2000
#define GREP_MAX_FILES 20000
#define GREP_MAX_FILE_SIZE (4 * 1024 * 1024)
#define GREP_MAX_DEPTH 24

struct grepResult {
    int file;        /* index into files[], or -1 for a file heading */
    int line;        /* 1-based */
    int col, len;    /* byte offset and length of the match in the line */
    char *text;      /* the line (headings: the file name) */
};

static char query[512];
static int querylen;
static int searched = 0;           /* results match the current query */

static char **files;               /* files with results, as shown */
static int nfiles;
static struct grepResult *res;     /* headings and matches, in order */
static int nres, capres;
static int nmatches, truncated, files_scanned;
static int sel = -1, top = 0;

/* folders never searched (besides hidden ones) */
static const char *skip_dirs[] = {
    "node_modules", "build", "target", "dist", "__pycache__", "venv", "vendor",
    NULL
};

/*** collecting files ***/

static char **paths;
static int npaths, cappaths;

static int pathCompare(const void *a, const void *b) {
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static void walk(const char *dir, int depth) {
    if (depth > GREP_MAX_DEPTH || npaths >= GREP_MAX_FILES) return;
    DIR *dp = opendir(dir);
    if (!dp) return;
    struct dirent *de;
    while ((de = readdir(dp)) != NULL && npaths < GREP_MAX_FILES) {
        if (de->d_name[0] == '.') continue;   /* hidden, ".", ".." */
        char path[PATH_MAX];
        if (!strcmp(dir, ".")) snprintf(path, sizeof(path), "%s", de->d_name);
        else snprintf(path, sizeof(path), "%s/%s", dir, de->d_name);
        struct stat st;
        if (lstat(path, &st) != 0) continue;  /* lstat: don't follow links into loops */
        if (S_ISDIR(st.st_mode)) {
            int skip = 0;
            for (int i = 0; skip_dirs[i]; i++)
                if (!strcmp(de->d_name, skip_dirs[i])) skip = 1;
            if (!skip) walk(path, depth + 1);
        } else if (S_ISREG(st.st_mode) || S_ISLNK(st.st_mode)) {
            if (S_ISLNK(st.st_mode) && (stat(path, &st) != 0 || !S_ISREG(st.st_mode)))
                continue;
            if (st.st_size > GREP_MAX_FILE_SIZE) continue;
            if (npaths == cappaths) {
                cappaths = cappaths ? cappaths * 2 : 256;
                paths = realloc(paths, sizeof(char *) * cappaths);
            }
            paths[npaths++] = strdup(path);
        }
    }
    closedir(dp);
}

/*** matching ***/

struct matcher {
    int use_re;
    regex_t re;
    int icase;
    const char *lit;
};

/* First match in a NUL-terminated line: returns 1 and its position. */
static int matchLine(struct matcher *m, const char *line, int *col, int *len) {
    if (m->use_re) {
        regmatch_t pm;
        int off = 0;
        while (regexec(&m->re, line + off, 1, &pm, off ? REG_NOTBOL : 0) == 0) {
            if (pm.rm_eo > pm.rm_so) {
                *col = off + pm.rm_so;
                *len = pm.rm_eo - pm.rm_so;
                return 1;
            }
            if (line[off + pm.rm_so] == '\0') return 0;
            off += pm.rm_so + 1; /* skip an empty match */
        }
        return 0;
    }
    int ll = strlen(m->lit);
    for (const char *p = line; *p; p++) {
        if (m->icase ? !strncasecmp(p, m->lit, ll) : !strncmp(p, m->lit, ll)) {
            *col = p - line;
            *len = ll;
            return 1;
        }
    }
    return 0;
}

static void addResult(int file, int line, int col, int len, const char *text, int tlen) {
    if (nres == capres) {
        capres = capres ? capres * 2 : 256;
        res = realloc(res, sizeof(struct grepResult) * capres);
    }
    struct grepResult *r = &res[nres++];
    r->file = file;
    r->line = line;
    r->col = col;
    r->len = len;
    r->text = malloc(tlen + 1);
    memcpy(r->text, text, tlen);
    r->text[tlen] = '\0';
}

static void clearResults(void) {
    for (int i = 0; i < nres; i++) free(res[i].text);
    nres = 0;
    for (int i = 0; i < nfiles; i++) free(files[i]);
    free(files);
    files = NULL;
    nfiles = 0;
    nmatches = truncated = files_scanned = 0;
}

/* Note a file with at least one result: add a heading the first time. */
static int fileIndex(const char *path, int *current) {
    if (*current >= 0) return *current;
    files = realloc(files, sizeof(char *) * (nfiles + 1));
    files[nfiles] = strdup(path);
    addResult(-1, 0, 0, 0, path, strlen(path));
    *current = nfiles++;
    return *current;
}

/* The open buffer holding this file, if any. */
static struct editorBuffer *openBuffer(const char *path) {
    char want[PATH_MAX], have[PATH_MAX];
    if (!realpath(path, want)) return NULL;
    for (int i = 0; i < E.numbuffers; i++) {
        const char *f = E.buf[i].filename;
        if (f && realpath(f, have) && !strcmp(want, have)) return &E.buf[i];
    }
    return NULL;
}

static void searchFile(struct matcher *m, const char *path) {
    int current = -1;
    struct editorBuffer *b = openBuffer(path);
    if (b) {
        /* as it is in the editor, unsaved changes included */
        for (int y = 0; y < b->numrows && nmatches < GREP_MAX_RESULTS; y++) {
            int col, len;
            if (matchLine(m, b->row[y].chars, &col, &len)) {
                int f = fileIndex(path, &current);
                addResult(f, y + 1, col, len, b->row[y].chars, b->row[y].size);
                nmatches++;
            }
        }
        if (nmatches >= GREP_MAX_RESULTS) truncated = 1;
        return;
    }

    FILE *fp = fopen(path, "r");
    if (!fp) return;
    /* skip binary files: a NUL byte near the start */
    char head[8192];
    size_t n = fread(head, 1, sizeof(head), fp);
    if (memchr(head, '\0', n)) {
        fclose(fp);
        return;
    }
    rewind(fp);

    char *line = NULL;
    size_t cap = 0;
    ssize_t len;
    int lineno = 0;
    while ((len = getline(&line, &cap, fp)) != -1) {
        lineno++;
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        int col, mlen;
        if (matchLine(m, line, &col, &mlen)) {
            if (nmatches >= GREP_MAX_RESULTS) {
                truncated = 1;
                break;
            }
            int f = fileIndex(path, &current);
            addResult(f, lineno, col, mlen, line, len);
            nmatches++;
        }
    }
    free(line);
    fclose(fp);
}

static void runSearch(void) {
    /* keep the place: remember which result was chosen */
    char keep_file[PATH_MAX] = "";
    int keep_line = 0;
    if (sel >= 0 && sel < nres && res[sel].file >= 0) {
        snprintf(keep_file, sizeof(keep_file), "%s", files[res[sel].file]);
        keep_line = res[sel].line;
    }

    clearResults();
    searched = 1;
    sel = -1;
    top = 0;
    if (querylen == 0) return;

    struct matcher m = {0};
    int upper = 0;
    for (int i = 0; i < querylen; i++)
        if (isupper((unsigned char)query[i])) upper = 1;
    m.icase = !upper; /* "smart case": capitals make it case-sensitive */
    m.use_re = (regcomp(&m.re, query, REG_EXTENDED | (m.icase ? REG_ICASE : 0)) == 0);
    m.lit = query;

    npaths = 0;
    walk(".", 0);
    qsort(paths, npaths, sizeof(char *), pathCompare);
    for (int i = 0; i < npaths; i++) {
        if (!truncated) searchFile(&m, paths[i]);
        free(paths[i]);
    }
    files_scanned = npaths;
    if (m.use_re) regfree(&m.re);

    /* back to the same result if it is still there, else the first one */
    for (int i = 0; i < nres; i++) {
        if (res[i].file < 0) continue;
        if (sel < 0) sel = i;
        if (keep_line && res[i].line >= keep_line &&
            !strcmp(files[res[i].file], keep_file)) {
            sel = i;
            break;
        }
    }
}

/*** drawing ***/

static int listRows(void) {
    int rows = E.screenrows + 2 - 3;
    return rows < 1 ? 1 : rows;
}

void editorListBar(struct abuf *ab, const char *text) {
    int len = strlen(text);
    int fit = editorStrFit(text, len, E.screencols);
    abAppend(ab, "\x1b[0;7m", 6);
    abAppend(ab, text, fit);
    for (int w = editorStrWidth(text, fit); w < E.screencols; w++) abAppend(ab, " ", 1);
    abAppend(ab, "\x1b[0m", 4);
}

/* Append text (tabs and control characters made safe) of at most maxcols
   columns; returns the columns used. */
int editorListText(struct abuf *ab, const char *s, int len, int maxcols) {
    int used = 0;
    for (int i = 0; i < len;) {
        int cp;
        int l = utf8_decode(&s[i], len - i, &cp);
        int w = (s[i] == '\t') ? 1 : utf8_width(cp);
        if (used + w > maxcols) break;
        if (s[i] == '\t') abAppend(ab, " ", 1);
        else if (utf8_is_control(cp)) abAppend(ab, "?", 1);
        else abAppend(ab, &s[i], l);
        used += w;
        i += l;
    }
    return used;
}

static void drawResultLine(struct abuf *ab, struct grepResult *r, int selected) {
    char seq[STYLE_LEN + 16];
    char num[24];
    int n = snprintf(num, sizeof(num), "%6d  ", r->line);
    int width = E.screencols;

    if (selected) abAppend(ab, "\x1b[0;7m", 6);
    else abAppend(ab, seq, editorStyleSeq(STYLE_LINENO, 0, seq, sizeof(seq)));
    abAppend(ab, num, n);
    if (!selected) abAppend(ab, "\x1b[0m", 4);
    int avail = width - n;

    /* skip leading blanks; if the match is far along, start near it */
    const char *t = r->text;
    int start = 0;
    while (t[start] == ' ' || t[start] == '\t') start++;
    if (start > r->col) start = r->col;
    if (editorStrWidth(t + start, r->col - start) > avail / 2) {
        start = r->col;
        int back = 0;
        while (start > 0 && back < avail / 4) {
            start--;
            while (start > 0 && utf8_is_cont(t[start])) start--;
            back++;
        }
        abAppend(ab, "...", 3);
        avail -= 3;
    }

    int used = editorListText(ab, t + start, r->col - start, avail);
    if (!selected) abAppend(ab, seq, editorStyleSeq(HL_MATCH, 0, seq, sizeof(seq)));
    else abAppend(ab, "\x1b[1m", 4);
    used += editorListText(ab, t + r->col, r->len, avail - used);
    abAppend(ab, selected ? "\x1b[0;7m" : "\x1b[0m", selected ? 6 : 4);
    used += editorListText(ab, t + r->col + r->len, strlen(t + r->col + r->len), avail - used);
    if (selected)
        for (; used < avail; used++) abAppend(ab, " ", 1);
    abAppend(ab, "\x1b[0m", 4);
}

void editorDrawGrep(void) {
    int rows = listRows();
    if (sel >= 0) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows + 1;
        if (top > 0 && top == sel && res[sel - 1].file < 0) top--; /* show heading */
    }
    if (top > nres - rows) top = nres - rows;
    if (top < 0) top = 0;

    struct abuf ab = ABUF_INIT;
    abAppend(&ab, "\x1b[?2026h\x1b[?25l\x1b[H", 17);

    char title[160];
    if (!querylen)
        snprintf(title, sizeof(title), " Search in files: type a pattern (regex)");
    else if (!searched)
        snprintf(title, sizeof(title), " Search in files: ...");
    else
        snprintf(title, sizeof(title), " Search in files: %d match%s in %d file%s%s",
                 nmatches, nmatches == 1 ? "" : "es", nfiles, nfiles == 1 ? "" : "s",
                 truncated ? " (stopped there)" : "");
    editorListBar(&ab, title);
    abAppend(&ab, "\r\n", 2);

    abAppend(&ab, "\x1b[1m > \x1b[0m", 11);
    int fit = editorStrFit(query, querylen, E.screencols - 4);
    abAppend(&ab, query, fit);
    abAppend(&ab, "\x1b[K\r\n", 5);

    for (int y = 0; y < rows; y++) {
        int i = top + y;
        if (i < nres) {
            if (res[i].file < 0) {
                char seq[STYLE_LEN + 16];
                abAppend(&ab, seq, editorStyleSeq(HL_KEYWORD2, 0, seq, sizeof(seq)));
                abAppend(&ab, "\x1b[1m ", 5);
                editorListText(&ab, res[i].text, strlen(res[i].text), E.screencols - 1);
                abAppend(&ab, "\x1b[0m", 4);
            } else {
                drawResultLine(&ab, &res[i], i == sel);
            }
        } else if (i == 0 && searched && querylen) {
            abAppend(&ab, "   (no matches)", 15);
        }
        abAppend(&ab, "\x1b[K\r\n", 5);
    }

    editorListBar(&ab, " Enter open | Up/Down choose | Ctrl-U clear | Esc back (the search is kept)");

    char pos[32];
    int col = 4 + editorStrWidth(query, fit);
    if (col > E.screencols) col = E.screencols;
    int n = snprintf(pos, sizeof(pos), "\x1b[2;%dH\x1b[?25h\x1b[?2026l", col);
    abAppend(&ab, pos, n);

    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

/*** the search screen ***/

static void moveSel(int delta) {
    if (sel < 0) return;
    int step = delta > 0 ? 1 : -1, moves = delta > 0 ? delta : -delta;
    int i = sel;
    while (moves-- > 0) {
        int j = i + step;
        while (j >= 0 && j < nres && res[j].file < 0) j += step;
        if (j < 0 || j >= nres) break;
        i = j;
    }
    sel = i;
}

/* Runs whenever no key has come for ~0.1s: do a search postponed while
   the query was being typed. */
static void grepIdle(void) {
    if (!searched && querylen) {
        runSearch();
        editorRefreshScreen();
    }
}

static void openResult(int i) {
    struct grepResult *r = &res[i];
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", files[r->file]);
    editorJumpRecord();
    editorAddBuffer(path);
    if (!CB->filename) return;
    int y = r->line - 1;
    if (y >= CB->numrows) y = CB->numrows ? CB->numrows - 1 : 0;
    CB->cy = y;
    CB->cx = (y < CB->numrows && r->col <= CB->row[y].size) ? r->col : 0;
    editorClearSelection();
    E.scroll_center = 1;
    editorSetStatusMessage("%s:%d -- Alt-Shift-F goes back to the results",
                           path, r->line);
}

/* Show the search screen. `start` replaces the query if given (from the
   Ctrl-F prompt); otherwise the last search is shown again, refreshed. */
void editorSearchFiles(const char *start) {
    if (start && *start) {
        snprintf(query, sizeof(query), "%s", start);
        querylen = strlen(query);
        sel = -1;
    }
    E.grep_open = 1;
    E.in_prompt = 1;
    E.idle_hook = grepIdle;
    searched = 0;
    editorRefreshScreen();   /* show "..." while searching */
    runSearch();

    while (1) {
        editorRefreshScreen();
        int c = editorReadKey();
        int changed = 0;

        if (c == '\x1b' || c == CTRL_KEY('q') || c == CTRL_KEY('c')) {
            break;
        } else if (c == '\r') {
            if (!searched) runSearch();
            else if (sel >= 0) {
                E.grep_open = 0;
                E.in_prompt = 0;
                E.idle_hook = NULL;
                openResult(sel);
                return;
            }
        } else if (c == ARROW_UP) {
            moveSel(-1);
        } else if (c == ARROW_DOWN) {
            moveSel(1);
        } else if (c == PAGE_UP) {
            moveSel(-listRows());
        } else if (c == PAGE_DOWN) {
            moveSel(listRows());
        } else if (c == BACKSPACE || c == CTRL_KEY('h') || c == DEL_KEY) {
            while (querylen > 0 && utf8_is_cont(query[querylen - 1])) querylen--;
            if (querylen > 0) querylen--;
            query[querylen] = '\0';
            changed = 1;
        } else if (c == CTRL_KEY('u')) {
            querylen = 0;
            query[0] = '\0';
            changed = 1;
        } else if (c == PASTE_START) {
            int plen;
            char *p = editorReadPaste(&plen);
            for (int i = 0; i < plen && p[i] != '\n' && querylen < (int)sizeof(query) - 1; i++)
                if ((unsigned char)p[i] >= 32) query[querylen++] = p[i];
            query[querylen] = '\0';
            free(p);
            changed = 1;
        } else if (c == MOUSE_EVENT) {
            if (mouse_button & 64) {
                if (!mouse_release) moveSel((mouse_button & 1) ? 3 : -3);
            } else if (!mouse_release && (mouse_button & 3) == 0 && !(mouse_button & 32)) {
                int i = top + (mouse_y - 2);
                if (mouse_y >= 2 && i < nres && res[i].file >= 0) {
                    E.grep_open = 0;
                    E.in_prompt = 0;
                    E.idle_hook = NULL;
                    openResult(i);
                    return;
                }
            }
        } else if (c >= 32 && c < 256 && c != 127 && querylen < (int)sizeof(query) - 1) {
            query[querylen++] = (char)c;
            query[querylen] = '\0';
            changed = 1;
        }

        if (changed) {
            /* search once typing pauses (grepIdle), not on every key */
            searched = 0;
            sel = -1;
        }
    }

    E.grep_open = 0;
    E.in_prompt = 0;
    E.idle_hook = NULL;
}
