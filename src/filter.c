/* filter.c -- Send the selection (or the file) through a shell command */

#include "kilo.h"

#include <poll.h>
#include <sys/wait.h>

/* Alt-|: the selected text -- or the whole file -- goes to a command's
   input, and what it prints takes its place (sort, uniq, fmt, column -t,
   jq ., gofmt, black -q -, tr a-z A-Z ...). If the command fails, nothing
   changes and its error message is shown. One Ctrl-Z undoes it. */

#define FILTER_MAX_OUTPUT (64 * 1024 * 1024)

static char last_command[512];

/* The text between two positions, joined with '\n'. */
static char *rangeText(int y1, int x1, int y2, int x2, int *len) {
    int total = 0;
    for (int r = y1; r <= y2; r++) {
        int c1 = (r == y1) ? x1 : 0;
        int c2 = (r == y2) ? x2 : CB->row[r].size;
        if (c2 > c1) total += c2 - c1;
        if (r < y2) total++;
    }
    char *buf = malloc(total + 2);
    int p = 0;
    for (int r = y1; r <= y2; r++) {
        int c1 = (r == y1) ? x1 : 0;
        int c2 = (r == y2) ? x2 : CB->row[r].size;
        if (c2 > c1) {
            memcpy(&buf[p], &CB->row[r].chars[c1], c2 - c1);
            p += c2 - c1;
        }
        if (r < y2) buf[p++] = '\n';
    }
    buf[p] = '\0';
    *len = p;
    return buf;
}

struct grow {
    char *b;
    int len, cap, max;
};

static void growAdd(struct grow *g, const char *s, int n) {
    if (g->len + n > g->max) n = g->max - g->len;
    if (n <= 0) return;
    if (g->len + n + 1 > g->cap) {
        while (g->len + n + 1 > g->cap) g->cap = g->cap ? g->cap * 2 : 4096;
        g->b = realloc(g->b, g->cap);
    }
    memcpy(g->b + g->len, s, n);
    g->len += n;
    g->b[g->len] = '\0';
}

/* Run cmd with `in` as its input. Returns the exit status (or -1 if it
   could not start, -2 if Esc stopped it); out and err get what it wrote. */
static int runFilter(const char *cmd, const char *in, int inlen, struct grow *out,
                     struct grow *err) {
    int pin[2], pout[2], perr[2];
    if (pipe(pin) < 0) return -1;
    if (pipe(pout) < 0) {
        close(pin[0]); close(pin[1]);
        return -1;
    }
    if (pipe(perr) < 0) {
        close(pin[0]); close(pin[1]); close(pout[0]); close(pout[1]);
        return -1;
    }
    pid_t pid = fork();
    if (pid < 0) {
        close(pin[0]); close(pin[1]); close(pout[0]); close(pout[1]);
        close(perr[0]); close(perr[1]);
        return -1;
    }
    if (pid == 0) {
        setpgid(0, 0);
        signal(SIGPIPE, SIG_DFL);
        dup2(pin[0], STDIN_FILENO);
        dup2(pout[1], STDOUT_FILENO);
        dup2(perr[1], STDERR_FILENO);
        close(pin[0]); close(pin[1]); close(pout[0]); close(pout[1]);
        close(perr[0]); close(perr[1]);
        execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
        _exit(127);
    }
    setpgid(pid, pid);
    close(pin[0]);
    close(pout[1]);
    close(perr[1]);
    int fin = pin[1], fout = pout[0], ferr = perr[0];
    fcntl(fin, F_SETFL, fcntl(fin, F_GETFL) | O_NONBLOCK);
    if (inlen == 0) {
        close(fin);
        fin = -1;
    }

    int written = 0, killed = 0;
    time_t start = time(NULL), shown = start;
    while (fout >= 0 || ferr >= 0) {
        struct pollfd pfd[4];
        int n = 0, iin = -1, iout = -1, ierr = -1, itty = -1;
        if (fin >= 0) { pfd[n] = (struct pollfd){fin, POLLOUT, 0}; iin = n++; }
        if (fout >= 0) { pfd[n] = (struct pollfd){fout, POLLIN, 0}; iout = n++; }
        if (ferr >= 0) { pfd[n] = (struct pollfd){ferr, POLLIN, 0}; ierr = n++; }
        if (!editorMacroPlaying()) { pfd[n] = (struct pollfd){STDIN_FILENO, POLLIN, 0}; itty = n++; }
        if (poll(pfd, n, 200) < 0 && errno != EINTR) break;

        if (iin >= 0 && (pfd[iin].revents & (POLLOUT | POLLERR | POLLHUP))) {
            ssize_t w = write(fin, in + written, inlen - written);
            if (w > 0) written += w;
            if ((w < 0 && errno != EAGAIN && errno != EINTR) || written >= inlen) {
                close(fin);           /* all sent (or it stopped reading) */
                fin = -1;
            }
        }
        char buf[65536];
        if (iout >= 0 && (pfd[iout].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t r = read(fout, buf, sizeof(buf));
            if (r > 0) growAdd(out, buf, (int)r);
            else if (r == 0 || (errno != EAGAIN && errno != EINTR)) { close(fout); fout = -1; }
        }
        if (ierr >= 0 && (pfd[ierr].revents & (POLLIN | POLLHUP | POLLERR))) {
            ssize_t r = read(ferr, buf, sizeof(buf));
            if (r > 0) growAdd(err, buf, (int)r);
            else if (r == 0 || (errno != EAGAIN && errno != EINTR)) { close(ferr); ferr = -1; }
        }
        if (itty >= 0 && (pfd[itty].revents & POLLIN)) {
            /* a lone Esc or Ctrl-C stops it; other keys are kept for later */
            char keys[64];
            ssize_t r = read(STDIN_FILENO, keys, sizeof(keys));
            if (r > 0) {
                if ((r == 1 && keys[0] == '\x1b') || memchr(keys, CTRL_KEY('c'), r)) {
                    kill(-pid, SIGKILL);
                    killed = 1;
                } else {
                    editorUnreadBytes(keys, (int)r, 1);
                }
            }
        }
        if (time(NULL) != shown) {
            shown = time(NULL);
            editorSetStatusMessage("Running %s (%lds) -- Esc stops it", cmd, (long)(shown - start));
            editorRefreshScreen();
        }
    }
    if (fin >= 0) close(fin);
    if (fout >= 0) close(fout);
    if (ferr >= 0) close(ferr);
    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    if (killed) return -2;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}

/* the first line of what the command wrote to stderr */
static void firstLine(struct grow *g, char *dst, int size) {
    int i = 0;
    const char *s = g->b ? g->b : "";
    while (*s == '\n') s++;
    while (s[i] && s[i] != '\n' && i < size - 1) {
        dst[i] = (s[i] == '\t' || (unsigned char)s[i] >= 32) ? s[i] : '?';
        i++;
    }
    dst[i] = '\0';
}

void editorFilter(void) {
    int y1, x1, y2, x2;
    int whole = !editorSelectionRange(&y1, &x1, &y2, &x2);
    if (whole) {
        if (CB->numrows == 0) {
            editorSetStatusMessage("The file is empty: nothing to filter");
            return;
        }
        y1 = 0;
        x1 = 0;
        y2 = CB->numrows - 1;
        x2 = CB->row[y2].size;
    }

    char prompt[700];
    snprintf(prompt, sizeof(prompt), "%s through command%s%s%s: %%s",
             whole ? "Filter the whole file" : "Filter the selection",
             last_command[0] ? " (Enter: " : "", last_command,
             last_command[0] ? ")" : "");
    /* % in the last command must not upset the prompt's format */
    char safe[1400];
    int j = 0;
    for (int i = 0; prompt[i] && j < (int)sizeof(safe) - 2; i++) {
        if (prompt[i] == '%' && strncmp(&prompt[i], "%s", 2) != 0) safe[j++] = '%';
        safe[j++] = prompt[i];
    }
    safe[j] = '\0';
    char *cmd = editorPromptEx(safe, NULL, last_command[0] != '\0');
    if (!cmd) {
        editorSetStatusMessage("");
        return;
    }
    if (!cmd[0]) {
        free(cmd);
        cmd = strdup(last_command);
    }
    snprintf(last_command, sizeof(last_command), "%s", cmd);

    int inlen;
    char *in = rangeText(y1, x1, y2, x2, &inlen);
    /* a whole file, or text that doesn't end a line, goes in as complete
       lines; one newline the command adds at the end is taken off again */
    int addnl = whole || (inlen > 0 && in[inlen - 1] != '\n');
    if (whole) in[inlen++] = '\n';

    struct grow out = {NULL, 0, 0, FILTER_MAX_OUTPUT};
    struct grow err = {NULL, 0, 0, 4096};
    int status = runFilter(cmd, in, inlen, &out, &err);
    if (whole) inlen--;

    char msg[200];
    firstLine(&err, msg, sizeof(msg));
    if (status == -1) {
        editorSetStatusMessage("Couldn't run %s", cmd);
    } else if (status == -2) {
        editorSetStatusMessage("Stopped -- nothing changed");
    } else if (status != 0) {
        if (msg[0])
            editorSetStatusMessage("%s (exit %d) -- nothing changed", msg, status);
        else
            editorSetStatusMessage("%s failed (exit %d) -- nothing changed", cmd, status);
    } else if (out.len >= FILTER_MAX_OUTPUT) {
        editorSetStatusMessage("The output is too big (over 64 MB) -- nothing changed");
    } else {
        int olen = out.len;
        const char *o = out.b ? out.b : "";
        if (addnl && olen > 0 && o[olen - 1] == '\n') olen--;
        if (olen == inlen && !memcmp(o, in, olen)) {
            editorSetStatusMessage("No change%s%s", msg[0] ? ": " : "", msg);
        } else {
            int cy = CB->cy, cx = CB->cx;
            editorBeginTransaction(0, 0);
            CB->selecting = 1;
            CB->sy = y1;
            CB->sx = x1;
            CB->cy = y2;
            CB->cx = x2;
            editorDeleteSelection();
            editorInsertText(o, olen);
            if (whole && olen == 0 && CB->numrows == 1 && CB->row[0].size == 0)
                editorDelRow(0);
            editorEndTransaction();
            int lines = (olen > 0 && o[olen - 1] != '\n');
            for (int i = 0; i < olen; i++) if (o[i] == '\n') lines++;
            if (whole) {
                /* stay on the same line, as near as the new text allows */
                CB->cy = cy < CB->numrows ? cy : (CB->numrows ? CB->numrows - 1 : 0);
                CB->cx = (CB->cy < CB->numrows && cx <= CB->row[CB->cy].size)
                             ? cx : (CB->cy < CB->numrows ? CB->row[CB->cy].size : 0);
                while (CB->cx > 0 && utf8_is_cont(CB->row[CB->cy].chars[CB->cx])) CB->cx--;
                editorSetStatusMessage("Filtered the file through %s%s%s", cmd,
                                       msg[0] ? ": " : "", msg);
            } else {
                /* select what came out, ready for the next filter */
                CB->selecting = 1;
                CB->sel_explicit = 0;
                CB->sy = y1;
                CB->sx = x1;
                editorSetStatusMessage("Filtered through %s (%d line%s out)%s%s", cmd,
                                       lines, lines == 1 ? "" : "s",
                                       msg[0] ? ": " : "", msg);
            }
            CB->want_valid = 0;
        }
    }
    free(in);
    free(out.b);
    free(err.b);
    free(cmd);
}
