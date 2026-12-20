/* terminal.c -- Raw mode, key and mouse decoding, bracketed paste, signals */

#include "kilo.h"

/*** terminal ***/

/* Mouse report decoded by editorReadKey() when it returns MOUSE_EVENT. */
int mouse_button;   /* SGR button code (0 left, 32+ motion, 64/65 wheel) */
int mouse_x; /* 0-based screen cell */
int mouse_y;
int mouse_release;  /* 1 for a button release ('m') */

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


void die(const char *s) {
    int saved = errno;
    editorEmergencySave();
    terminalRestore();
    errno = saved;
    perror(s);
    editorEmergencyReport();
    exit(1);
}

static void disableRawMode(void) {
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
static int sync_pending = 0;   /* the test harness's "done yet?" is waiting */
/* Keys read early (while a command ran) and given back. */
static char unread[256];
static int unread_len = 0, unread_pos = 0;
static int unread_record = 0;   /* part of a macro being recorded? */

/* record: 1 for keys the user typed (a macro being recorded keeps them),
   0 for keys kilo makes up itself (the Alt-X menu's) */
void editorUnreadBytes(const char *s, int n, int record) {
    if (unread_pos == unread_len) unread_pos = unread_len = 0;
    unread_record = record;
    if (n > (int)sizeof(unread) - unread_len) n = sizeof(unread) - unread_len;
    memcpy(unread + unread_len, s, n);
    unread_len += n;
}

static int readByte(char *c, int idle) {
    /* keys given back come first, then a keyboard macro being played */
    if (unread_pos < unread_len) {
        *c = unread[unread_pos++];
        if (unread_record) editorMacroRecordByte(*c);
        else if (idle) editorMacroDropKey();   /* a made-up key: not recorded */
        return 1;
    }
    int fed = editorMacroFeed(c, idle);
    if (fed >= 0) return fed;
    for (;;) {
        int nread = read(STDIN_FILENO, c, 1);
        if (nread == 1) {
            editorMacroRecordByte(*c);
            return 1;
        }
        if (nread == -1 && errno != EAGAIN && errno != EINTR) die("read");
        if (!idle) return 0;
        editorIdle();
        if (sync_pending) {
            sync_pending = 0;
            if (write(STDOUT_FILENO, "\x1b[0n", 4) < 0) { /* terminal gone */ }
        }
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

/* Is the test harness's "done yet?" hook enabled? */
static int testSync(void) {
    static int on = -1;
    if (on < 0) on = getenv("KILO_TEST_SYNC") != NULL;
    return on;
}

int editorReadKey(void) {
    char c;
    editorMacroKeyStart();    /* a new key, for a macro being recorded */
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
                        case 3: return (p2 == 5) ? CTRL_DEL : DEL_KEY;
                        case 11: return F1_KEY;
                        case 13: return F3_KEY;
                        case 14: return F4_KEY;
                        case 26: return SHIFT_F4_KEY;   /* rxvt */
                        case 18: return F7_KEY;
                        case 19: return (p2 == 2) ? SHIFT_F8_KEY : F8_KEY;
                        case 34: return SHIFT_F8_KEY;   /* rxvt */
                        case 15: return F5_KEY;
                        case 17: return F6_KEY;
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
                    /* Ctrl (5) or Ctrl+Shift (6) with left/right: by word */
                    if ((p2 == 5 || p2 == 6) && (base == ARROW_LEFT || base == ARROW_RIGHT)) {
                        if (p2 == 5)
                            return base == ARROW_LEFT ? CTRL_ARROW_LEFT : CTRL_ARROW_RIGHT;
                        return base == ARROW_LEFT ? CTRL_SHIFT_ARROW_LEFT
                                                  : CTRL_SHIFT_ARROW_RIGHT;
                    }
                    if (p2 == 4) {         /* Alt-Shift */
                        if (base == ARROW_UP) return ALT_SHIFT_ARROW_UP;
                        if (base == ARROW_DOWN) return ALT_SHIFT_ARROW_DOWN;
                        if (base == ARROW_LEFT) return ALT_SHIFT_ARROW_LEFT;
                        return ALT_SHIFT_ARROW_RIGHT;
                    }
                    if (p2 == 3) {
                        if (base == ARROW_UP) return ALT_ARROW_UP;
                        if (base == ARROW_DOWN) return ALT_ARROW_DOWN;
                        if (base == ARROW_LEFT) return ALT_ARROW_LEFT;
                        if (base == ARROW_RIGHT) return ALT_ARROW_RIGHT;
                    }
                    return base;
                } else if (final_byte == 'H') {
                    return (p2 == 5) ? CTRL_HOME : (p2 == 2) ? SHIFT_HOME : HOME_KEY;
                } else if (final_byte == 'F') {
                    return (p2 == 5) ? CTRL_END : (p2 == 2) ? SHIFT_END : END_KEY;
                } else if (final_byte == 'P' && p1 == 1) {
                    return F1_KEY; /* \x1b[1;<mods>P */
                } else if (final_byte == 'R' && p1 == 1) {
                    return F3_KEY;
                } else if (final_byte == 'S' && p1 == 1) {
                    return (p2 == 2) ? SHIFT_F4_KEY : F4_KEY; /* \x1b[1;2S */
                } else if (final_byte == 'n' && p1 == 5 && testSync()) {
                    /* Test hook (only with KILO_TEST_SYNC set): the test
                       harness asks "done yet?" after sending keys. It is
                       answered once kilo is idle, waiting for input, so
                       every earlier key and any work left over (like a
                       postponed search) has been done and drawn. */
                    sync_pending = 1;
                    editorMacroDropKey();   /* never part of a macro */
                    return editorReadKey();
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
                case 'P': return F1_KEY;
                case 'R': return F3_KEY;
                case 'S': return F4_KEY;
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

static int getCursorPosition(int *rows, int *cols) {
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

volatile sig_atomic_t sigwinch_pending = 0;
volatile sig_atomic_t fatal_signal = 0;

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

void editorHandleFatalSignal(void) {
    int sig = fatal_signal;
    editorEmergencySave();
    terminalRestore();
    editorEmergencyReport();
    signal(sig, SIG_DFL);
    raise(sig);
    _exit(128 + sig);
}
