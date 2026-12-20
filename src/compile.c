/* compile.c -- Run a build command and jump to the errors it reports */

#include "kilo.h"

#include <poll.h>
#include <sys/wait.h>

/* F7 runs a command (make, by default) with its output on a screen of its
   own, streamed as it comes. Lines that name a file and a line -- "src/a.c:
   12:5: error: ...", Python's 'File "x.py", line 3' -- are picked out;
   Enter on one opens the file there, and F8 / Shift-F8 in the editor go to
   the next / previous one without opening the screen. */

#define COMPILE_MAX_LINES 20000
#define COMPILE_MAX_LINE 4096

enum { K_NONE = 0, K_ERROR, K_WARNING, K_NOTE };

struct cline {
    char *text;
    char *path;          /* NULL: no location on this line */
    int line, col;       /* col 0: none given */
    int kind;
    int loc_start, loc_end;   /* where the location is in text */
};

static struct cline *lines;
static int nlines, caplines, cut;
static int nerrors, nwarnings;
static int sel = -1, top = 0;
static int follow = 1;           /* keep the end of the output in view */
static int cur = -1;             /* the location F8 went to last */

static char command[512];
static int cmdlen, cmd_edited, have_command, ever_run;

static pid_t child = 0;
static int child_fd = -1;
static int exit_status = -1;     /* -1 running / never run, else the code */
static int stopped = 0;
static time_t started;
static double took;

static char partial[COMPILE_MAX_LINE];
static int partlen;

/* "make: Entering directory '...'" changes where relative paths point */
#define MAX_DIRS 16
static char *dirs[MAX_DIRS];
static int ndirs;

static void clearOutput(void) {
    for (int i = 0; i < nlines; i++) {
        free(lines[i].text);
        free(lines[i].path);
    }
    nlines = 0;
    cut = 0;
    nerrors = nwarnings = 0;
    sel = -1;
    top = 0;
    cur = -1;
    follow = 1;
    partlen = 0;
    for (int i = 0; i < ndirs; i++) free(dirs[i]);
    ndirs = 0;
}

static int isFile(const char *path) {
    struct stat st;
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

/* path as written, made relative to the directory make said it entered */
static char *resolve(const char *p, int len) {
    char buf[PATH_MAX];
    if (len <= 0 || len >= PATH_MAX - 1) return NULL;
    if (p[0] != '/' && ndirs > 0) {
        int n = snprintf(buf, sizeof(buf), "%s/%.*s", dirs[ndirs - 1], len, p);
        if (n <= 0 || n >= (int)sizeof(buf)) return NULL;
    } else {
        memcpy(buf, p, len);
        buf[len] = '\0';
    }
    if (!isFile(buf)) return NULL;
    /* show paths under the current directory relative to it */
    char *r = buf;
    char cwd[PATH_MAX];
    if (r[0] == '/' && getcwd(cwd, sizeof(cwd))) {
        size_t n = strlen(cwd);
        if (n > 1 && !strncmp(r, cwd, n) && r[n] == '/') r += n + 1;
    }
    while (r[0] == '.' && r[1] == '/') r += 2;
    return strdup(r);
}

static int readNumber(const char *s, int *i) {
    int n = 0, any = 0;
    while (isdigit((unsigned char)s[*i]) && n < 100000000) {
        n = n * 10 + (s[*i] - '0');
        (*i)++;
        any = 1;
    }
    return any ? n : -1;
}

/* Find "path:line[:col]" (gcc, clang, rustc's "--> ", grep -n, most tools)
   or 'File "path", line N' (Python) in a line of output. */
static void parseLocation(struct cline *l) {
    const char *t = l->text;
    const char *py = strstr(t, "File \"");
    if (py) {
        const char *p = py + 6;
        const char *q = strchr(p, '"');
        if (q && !strncmp(q, "\", line ", 8)) {
            int i = (int)(q - t) + 8;
            int n = readNumber(t, &i);
            char *path = n > 0 ? resolve(p, (int)(q - p)) : NULL;
            if (path) {
                l->path = path;
                l->line = n;
                l->loc_start = (int)(py - t);
                l->loc_end = i;
                return;
            }
        }
    }
    for (int s = 0; t[s]; s++) {
        if (s > 0 && !strchr(" \t'\"(<[", t[s - 1])) continue;
        int e = s;
        while (t[e] && t[e] != ':' && !strchr(" \t'\"()<>[]", t[e])) e++;
        if (t[e] != ':' || e == s) continue;
        int i = e + 1;
        int n = readNumber(t, &i);
        if (n <= 0) continue;
        int col = 0;
        if (t[i] == ':' && isdigit((unsigned char)t[i + 1])) {
            i++;
            col = readNumber(t, &i);
        }
        char *path = resolve(t + s, e - s);
        if (!path) continue;
        l->path = path;
        l->line = n;
        l->col = col > 0 ? col : 0;
        l->loc_start = s;
        l->loc_end = i;
        return;
    }
}

static int kindOf(const char *t) {
    char low[256];
    int i;
    for (i = 0; t[i] && i < (int)sizeof(low) - 1; i++) low[i] = tolower((unsigned char)t[i]);
    low[i] = '\0';
    if (strstr(low, "error")) return K_ERROR;
    if (strstr(low, "warning")) return K_WARNING;
    if (strstr(low, "note:") || strstr(low, "info:")) return K_NOTE;
    return K_ERROR;
}

static void trackDirectory(const char *t) {
    const char *p;
    if ((p = strstr(t, "Entering directory '")) || (p = strstr(t, "Entering directory `"))) {
        p += 20;
        const char *q = strchr(p, '\'');
        if (q && ndirs < MAX_DIRS) dirs[ndirs++] = strndup(p, q - p);
    } else if (strstr(t, "Leaving directory") && ndirs > 0) {
        free(dirs[--ndirs]);
    }
}

static void addLine(const char *s, int len) {
    if (nlines >= COMPILE_MAX_LINES) {
        cut = 1;
        return;
    }
    if (nlines == caplines) {
        caplines = caplines ? caplines * 2 : 256;
        lines = realloc(lines, sizeof(struct cline) * caplines);
    }
    struct cline *l = &lines[nlines++];
    l->text = strndup(s, len);
    l->path = NULL;
    l->line = l->col = 0;
    l->loc_start = l->loc_end = 0;
    l->kind = K_NONE;
    trackDirectory(l->text);
    parseLocation(l);
    if (l->path) {
        l->kind = kindOf(l->text);
        /* make's own "make: *** [Makefile:2: all] Error 1" just repeats
           that something failed */
        if (strstr(l->text, "***") && !strncmp(l->text, "make", 4)) l->kind = K_NOTE;
        if (l->kind == K_ERROR) nerrors++;
        else if (l->kind == K_WARNING) nwarnings++;
    }
}

/* Take output bytes: split into lines, drop colour codes, keep what comes
   after the last \r (progress counters). */
static void takeOutput(const char *buf, int n) {
    for (int i = 0; i < n; i++) {
        unsigned char c = buf[i];
        if (c == '\n') {
            addLine(partial, partlen);
            partlen = 0;
        } else if (c == '\r') {
            partlen = 0;
        } else if (c == '\x1b') {
            /* skip an escape sequence: ESC [ ... final */
            if (i + 1 < n && buf[i + 1] == '[') {
                i += 2;
                while (i < n && !((unsigned char)buf[i] >= 0x40 && (unsigned char)buf[i] <= 0x7e)) i++;
            }
        } else if (partlen < COMPILE_MAX_LINE - 1) {
            partial[partlen++] = (c == '\t' || c >= 32) ? (char)c : '?';
        }
    }
}

static void finish(int status) {
    if (partlen) {
        addLine(partial, partlen);
        partlen = 0;
    }
    if (child_fd >= 0) close(child_fd);
    child_fd = -1;
    child = 0;
    if (WIFEXITED(status)) exit_status = WEXITSTATUS(status);
    else exit_status = 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
    took = difftime(time(NULL), started);
    /* point at the first error (or warning) */
    sel = -1;
    for (int k = K_ERROR; k <= K_WARNING && sel < 0; k++)
        for (int i = 0; i < nlines; i++)
            if (lines[i].path && lines[i].kind == k) { sel = i; break; }
    if (sel >= 0) follow = 0;
    cur = -1;
}

/* Read whatever the command has written; returns 1 if anything changed. */
static int pump(int wait_ms) {
    if (!child) return 0;
    if (wait_ms > 0) {
        struct pollfd pfd = {child_fd, POLLIN, 0};
        poll(&pfd, 1, wait_ms);
    }
    int changed = 0;
    char buf[65536];
    for (int rounds = 0; rounds < 16; rounds++) {
        ssize_t n = read(child_fd, buf, sizeof(buf));
        if (n > 0) {
            takeOutput(buf, (int)n);
            changed = 1;
            continue;
        }
        if (n == 0) {           /* the end of its output: collect it */
            int status = 0;
            if (waitpid(child, &status, 0) < 0) status = 0;
            finish(status);
            return 1;
        }
        break;                  /* EAGAIN: nothing more just now */
    }
    return changed;
}

static void stop(void) {
    if (!child) return;
    kill(-child, SIGTERM);
    int status = 0;
    for (int i = 0; i < 100; i++) {
        if (waitpid(child, &status, WNOHANG) == child) {
            stopped = 1;
            finish(status);
            return;
        }
        usleep(10000);
    }
    kill(-child, SIGKILL);
    waitpid(child, &status, 0);
    stopped = 1;
    finish(status);
}

/* Save every modified buffer that has a file name. */
static int saveAll(void) {
    int saved = 0, active = E.active;
    for (int i = 0; i < E.numbuffers; i++) {
        if (!E.buf[i].filename || !editorBufferDirty(&E.buf[i])) continue;
        E.active = i;
        editorSave();
        if (!editorBufferDirty(&E.buf[i])) saved++;
    }
    E.active = active;
    return saved;
}

static void run(void) {
    if (child) stop();
    if (cmdlen == 0) return;
    int was_open = E.compile_open;
    E.compile_open = 0;            /* a save may need to ask something */
    saveAll();
    E.compile_open = was_open;

    clearOutput();
    stopped = 0;
    exit_status = -1;
    ever_run = 1;
    cmd_edited = 0;
    started = time(NULL);

    int fds[2];
    if (pipe(fds) < 0) {
        addLine("(could not start it: no pipe)", 29);
        exit_status = 127;
        return;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(fds[0]);
        close(fds[1]);
        addLine("(could not start it: fork failed)", 33);
        exit_status = 127;
        return;
    }
    if (pid == 0) {
        setpgid(0, 0);           /* its own group: Esc stops all of it */
        signal(SIGINT, SIG_DFL);
        signal(SIGTERM, SIG_DFL);
        signal(SIGHUP, SIG_DFL);
        signal(SIGPIPE, SIG_DFL);
        int null = open("/dev/null", O_RDONLY);
        if (null >= 0) dup2(null, STDIN_FILENO);
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[0]);
        close(fds[1]);
        execl("/bin/sh", "sh", "-c", command, (char *)NULL);
        _exit(127);
    }
    setpgid(pid, pid);
    close(fds[1]);
    child = pid;
    child_fd = fds[0];
    fcntl(child_fd, F_SETFL, fcntl(child_fd, F_GETFL) | O_NONBLOCK);
    fcntl(child_fd, F_SETFD, FD_CLOEXEC);
}

static void defaultCommand(void) {
    if (have_command) return;
    have_command = 1;
    const char *c = E.compile_command;
    if (!c && (isFile("Makefile") || isFile("makefile") || isFile("GNUmakefile"))) c = "make";
    snprintf(command, sizeof(command), "%s", c ? c : "");
    cmdlen = strlen(command);
}

/*** drawing ***/

static int listRows(void) {
    int rows = E.screenrows + 2 - 3;
    return rows < 1 ? 1 : rows;
}

static void drawLine(struct abuf *ab, struct cline *l, int selected) {
    int width = E.screencols;
    if (selected) abAppend(ab, "\x1b[0;7m", 6);
    else if (l->kind == K_ERROR) abAppend(ab, "\x1b[0;1;31m", 9);
    else if (l->kind == K_WARNING) abAppend(ab, "\x1b[0;33m", 7);
    else if (l->kind == K_NOTE) abAppend(ab, "\x1b[0;36m", 7);
    int used = editorListText(ab, l->text, strlen(l->text), width);
    if (selected)
        for (; used < width; used++) abAppend(ab, " ", 1);
    abAppend(ab, "\x1b[0m", 4);
}

void editorDrawCompile(void) {
    int rows = listRows();
    if (follow) top = nlines - rows;
    else if (sel >= 0) {
        if (sel < top) top = sel;
        if (sel >= top + rows) top = sel - rows / 3;
    }
    if (top > nlines - rows) top = nlines - rows;
    if (top < 0) top = 0;

    struct abuf ab = ABUF_INIT;
    abAppend(&ab, "\x1b[?2026h\x1b[?25l\x1b[H", 17);

    char title[200];
    char counts[80];
    snprintf(counts, sizeof(counts), "%d error%s, %d warning%s", nerrors,
             nerrors == 1 ? "" : "s", nwarnings, nwarnings == 1 ? "" : "s");
    if (child)
        snprintf(title, sizeof(title), " Compile: running (%.0fs) -- %s so far",
                 difftime(time(NULL), started), counts);
    else if (!ever_run)
        snprintf(title, sizeof(title), " Compile: type a command, Enter runs it");
    else if (stopped)
        snprintf(title, sizeof(title), " Compile: stopped -- %s", counts);
    else if (exit_status == 0)
        snprintf(title, sizeof(title), " Compile: finished OK in %.0fs -- %s", took, counts);
    else
        snprintf(title, sizeof(title), " Compile: failed (exit %d) in %.0fs -- %s",
                 exit_status, took, counts);
    editorListBar(&ab, title);
    abAppend(&ab, "\r\n", 2);

    abAppend(&ab, "\x1b[1m $ \x1b[0m", 11);
    int fit = editorStrFit(command, cmdlen, E.screencols - 4);
    abAppend(&ab, command, fit);
    abAppend(&ab, "\x1b[K\r\n", 5);

    for (int y = 0; y < rows; y++) {
        int i = top + y;
        if (i < nlines) drawLine(&ab, &lines[i], i == sel);
        else if (i == nlines && cut) abAppend(&ab, " (the rest of the output was cut)", 33);
        abAppend(&ab, "\x1b[K\r\n", 5);
    }

    editorListBar(&ab, child ? " Esc stops it | Up/Down choose | Enter open"
                             : " Enter run (or open the chosen line) | F7 run again | "
                               "Up/Down choose | F8 next error | Esc back");

    char pos[32];
    int col = 4 + editorStrWidth(command, fit);
    if (col > E.screencols) col = E.screencols;
    int n = snprintf(pos, sizeof(pos), "\x1b[2;%dH\x1b[?25h\x1b[?2026l", col);
    abAppend(&ab, pos, n);

    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

/*** going to a location ***/

static int nextLocation(int from, int dir) {
    for (int i = from + dir; i >= 0 && i < nlines; i += dir)
        if (lines[i].path && lines[i].kind != K_NOTE) return i;
    return -1;
}

static void moveSel(int delta) {
    int dir = delta > 0 ? 1 : -1, moves = delta > 0 ? delta : -delta;
    int start = sel >= 0 ? sel : (dir > 0 ? top - 1 : top + listRows());
    int i = start, found = -1;
    while (moves-- > 0) {
        int j = i + dir;
        while (j >= 0 && j < nlines && !lines[j].path) j += dir;
        if (j < 0 || j >= nlines) break;
        i = found = j;
    }
    if (found >= 0) {
        sel = found;
        follow = 0;
    } else if (sel < 0) {
        top += delta;           /* no locations that way: just scroll */
        follow = 0;
    }
}

static void openLocation(int i) {
    struct cline *l = &lines[i];
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s", l->path);
    editorJumpRecord();
    editorAddBuffer(path);
    if (!CB->filename) return;
    int y = l->line - 1;
    if (y >= CB->numrows) y = CB->numrows ? CB->numrows - 1 : 0;
    if (y < 0) y = 0;
    CB->cy = y;
    CB->cx = 0;
    if (y < CB->numrows) {
        erow *row = &CB->row[y];
        if (l->col > 0) CB->cx = editorRowRxToCx(row, l->col - 1);
        else
            while (CB->cx < row->size && isspace((unsigned char)row->chars[CB->cx])) CB->cx++;
        if (CB->cx > row->size) CB->cx = row->size;
    }
    editorClearSelection();
    E.scroll_center = 1;
    cur = i;
    int n = 0, at = 0;
    for (int j = 0; j < nlines; j++)
        if (lines[j].path && lines[j].kind != K_NOTE) {
            n++;
            if (j <= i) at = n;
        }
    /* the message without the location in front, if it starts with it */
    const char *msg = l->text;
    if (l->loc_start < 8) {
        msg = l->text + l->loc_end;
        while (*msg == ':' || *msg == ',' || *msg == ' ') msg++;
    }
    if (l->kind == K_NOTE || at == 0)
        editorSetStatusMessage("%s:%d: %s", l->path, l->line, msg);
    else
        editorSetStatusMessage("%d/%d %s:%d: %s", at, n, l->path, l->line, msg);
}

/* F8 / Shift-F8 */
void editorCompileNext(int dir) {
    if (!ever_run) {
        editorSetStatusMessage("Nothing compiled yet: F7 runs a build");
        return;
    }
    int from = cur >= 0 ? cur : (dir > 0 ? -1 : nlines);
    if (cur < 0 && sel >= 0) from = sel - dir;   /* start at the one shown */
    int i = nextLocation(from, dir);
    if (i < 0) i = nextLocation(dir > 0 ? -1 : nlines, dir);   /* wrap round */
    if (i < 0) {
        editorSetStatusMessage(exit_status == 0 ? "The build found no errors"
                                                : "No errors with a file and line in the output");
        return;
    }
    sel = i;
    openLocation(i);
}

/*** the compile screen ***/

static void compileIdle(void) {
    if (pump(0)) editorRefreshScreen();
    else if (child) editorRefreshScreen();   /* the running time */
}

/* F7: open the compile screen; run the command (again) once there is one. */
void editorCompile(void) {
    defaultCommand();
    E.compile_open = 1;
    E.in_prompt = 1;
    E.idle_hook = compileIdle;
    if (ever_run && cmdlen) run();

    while (1) {
        /* a macro being played waits for the build, so it's repeatable */
        while (child && editorMacroPlaying()) pump(100);
        editorRefreshScreen();
        int c = editorReadKey();
        pump(0);

        if (c == '\x1b' || c == CTRL_KEY('q') || c == CTRL_KEY('c')) {
            if (child) {
                stop();
                continue;
            }
            break;
        } else if (c == '\r') {
            if (child) {
                if (sel >= 0) {
                    stop();
                    E.compile_open = 0;
                    E.in_prompt = 0;
                    E.idle_hook = NULL;
                    openLocation(sel);
                    return;
                }
            } else if (cmd_edited || !ever_run || sel < 0) {
                run();
            } else {
                E.compile_open = 0;
                E.in_prompt = 0;
                E.idle_hook = NULL;
                openLocation(sel);
                return;
            }
        } else if (c == F7_KEY) {
            run();
        } else if (c == ARROW_UP) {
            moveSel(-1);
        } else if (c == ARROW_DOWN) {
            moveSel(1);
        } else if (c == PAGE_UP) {
            moveSel(-listRows());
        } else if (c == PAGE_DOWN) {
            moveSel(listRows());
        } else if (c == HOME_KEY || c == CTRL_HOME) {
            sel = -1;
            top = 0;
            follow = 0;
        } else if (c == END_KEY || c == CTRL_END) {
            sel = -1;
            follow = 1;
        } else if (c == BACKSPACE || c == CTRL_KEY('h') || c == DEL_KEY) {
            while (cmdlen > 0 && utf8_is_cont(command[cmdlen - 1])) cmdlen--;
            if (cmdlen > 0) cmdlen--;
            command[cmdlen] = '\0';
            cmd_edited = 1;
        } else if (c == CTRL_KEY('u')) {
            cmdlen = 0;
            command[0] = '\0';
            cmd_edited = 1;
        } else if (c == PASTE_START) {
            int plen;
            char *p = editorReadPaste(&plen);
            for (int i = 0; i < plen && p[i] != '\n' && cmdlen < (int)sizeof(command) - 1; i++)
                if ((unsigned char)p[i] >= 32) command[cmdlen++] = p[i];
            command[cmdlen] = '\0';
            free(p);
            cmd_edited = 1;
        } else if (c == MOUSE_EVENT) {
            if (mouse_button & 64) {
                if (!mouse_release) {
                    top += (mouse_button & 1) ? 3 : -3;
                    follow = 0;
                    if (top < 0) top = 0;
                }
            } else if (!mouse_release && (mouse_button & 3) == 0 && !(mouse_button & 32)) {
                int i = top + (mouse_y - 2);
                if (mouse_y >= 2 && i < nlines && lines[i].path) {
                    if (child) stop();
                    E.compile_open = 0;
                    E.in_prompt = 0;
                    E.idle_hook = NULL;
                    sel = i;
                    openLocation(i);
                    return;
                }
            }
        } else if (c >= 32 && c < 256 && c != 127 && cmdlen < (int)sizeof(command) - 1) {
            command[cmdlen++] = (char)c;
            command[cmdlen] = '\0';
            cmd_edited = 1;
        }
    }

    E.compile_open = 0;
    E.in_prompt = 0;
    E.idle_hook = NULL;
}
