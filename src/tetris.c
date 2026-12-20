/* tetris.c -- Alt-X Tetris, because Emacs has one */

#include "kilo.h"

#include <sys/time.h>

/* A 10 x 20 well; each cell is two screen columns wide so it looks square.
   Pieces come from a shuffled bag of all seven, rotate with wall kicks,
   and a ghost shows where the piece will land. Esc goes back to the
   editor with the game paused; Alt-X Tetris picks it up again. */

#define W 10
#define H 20

static const char *piece_names = "IOTSZJL";

/* each piece: 4 rotations x 4 cells (x, y) in a 4x4 box */
static const signed char shapes[7][4][4][2] = {
    /* I */ {{{0,1},{1,1},{2,1},{3,1}}, {{2,0},{2,1},{2,2},{2,3}},
             {{0,2},{1,2},{2,2},{3,2}}, {{1,0},{1,1},{1,2},{1,3}}},
    /* O */ {{{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}},
             {{1,0},{2,0},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{2,1}}},
    /* T */ {{{1,0},{0,1},{1,1},{2,1}}, {{1,0},{1,1},{2,1},{1,2}},
             {{0,1},{1,1},{2,1},{1,2}}, {{1,0},{0,1},{1,1},{1,2}}},
    /* S */ {{{1,0},{2,0},{0,1},{1,1}}, {{1,0},{1,1},{2,1},{2,2}},
             {{1,1},{2,1},{0,2},{1,2}}, {{0,0},{0,1},{1,1},{1,2}}},
    /* Z */ {{{0,0},{1,0},{1,1},{2,1}}, {{2,0},{1,1},{2,1},{1,2}},
             {{0,1},{1,1},{1,2},{2,2}}, {{1,0},{0,1},{1,1},{0,2}}},
    /* J */ {{{0,0},{0,1},{1,1},{2,1}}, {{1,0},{2,0},{1,1},{1,2}},
             {{0,1},{1,1},{2,1},{2,2}}, {{1,0},{1,1},{0,2},{1,2}}},
    /* L */ {{{2,0},{0,1},{1,1},{2,1}}, {{1,0},{1,1},{1,2},{2,2}},
             {{0,1},{1,1},{2,1},{0,2}}, {{0,0},{1,0},{1,1},{1,2}}},
};

/* background colours: bright cyan, yellow, magenta, green, red, blue, orange */
static const char *colours[7] = {
    "\x1b[106m", "\x1b[103m", "\x1b[105m", "\x1b[102m",
    "\x1b[101m", "\x1b[104m", "\x1b[48;5;208m",
};

static unsigned char well[H][W];        /* 0 empty, else piece + 1 */
static int piece, rot, px, py;          /* the falling piece */
static int next_piece;
static int bag[7], bagn = 0;
static long score, high;
static int lines, level;
static int started = 0, over = 0, paused = 0, high_loaded = 0;
static int new_high = 0;
static long long last_fall;             /* ms */
static int flash = 0;                   /* rows just cleared, for a moment */

static const char *forced;              /* KILO_TETRIS_PIECES, for the tests */
static int forced_pos;

static long long nowMs(void) {
    struct timeval tv;
    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
}

/*** high score ***/

static char *highPath(int create) {
    return editorStatePath("tetris-high", create);
}

static void loadHigh(void) {
    if (high_loaded) return;
    high_loaded = 1;
    char *p = highPath(0);
    if (!p) return;
    FILE *f = fopen(p, "r");
    if (f) {
        if (fscanf(f, "%ld", &high) != 1) high = 0;
        fclose(f);
    }
    free(p);
}

static void saveHigh(void) {
    char *p = highPath(1);
    if (!p) return;
    FILE *f = fopen(p, "w");
    if (f) {
        fprintf(f, "%ld\n", high);
        fclose(f);
    }
    free(p);
}

/*** the rules ***/

static int nextFromBag(void) {
    if (forced && forced[forced_pos]) {
        const char *s = strchr(piece_names, forced[forced_pos++]);
        if (s) return (int)(s - piece_names);
    }
    if (bagn == 0) {
        for (int i = 0; i < 7; i++) bag[i] = i;
        for (int i = 6; i > 0; i--) {
            int j = rand() % (i + 1);
            int t = bag[i];
            bag[i] = bag[j];
            bag[j] = t;
        }
        bagn = 7;
    }
    return bag[--bagn];
}

static int fits(int p, int r, int x, int y) {
    for (int i = 0; i < 4; i++) {
        int cx = x + shapes[p][r][i][0], cy = y + shapes[p][r][i][1];
        if (cx < 0 || cx >= W || cy >= H) return 0;
        if (cy >= 0 && well[cy][cx]) return 0;
    }
    return 1;
}

static int fallMs(void) {
    int ms = 800 - (level - 1) * 70;
    return ms < 100 ? 100 : ms;
}

static void spawn(void) {
    piece = next_piece;
    next_piece = nextFromBag();
    rot = 0;
    px = 3;
    py = (piece == 0) ? -1 : 0;
    last_fall = nowMs();
    if (!fits(piece, rot, px, py)) {
        over = 1;
        if (score > high) {
            high = score;
            new_high = 1;
            saveHigh();
        }
    }
}

static void newGame(void) {
    memset(well, 0, sizeof(well));
    score = 0;
    lines = 0;
    level = 1;
    over = 0;
    paused = 0;
    new_high = 0;
    bagn = 0;
    forced = getenv("KILO_TETRIS_PIECES");
    forced_pos = 0;
    const char *seed = getenv("KILO_TETRIS_SEED");
    srand(seed ? (unsigned)atoi(seed) : (unsigned)nowMs());
    next_piece = nextFromBag();
    spawn();
    started = 1;
}

static void lockPiece(void) {
    for (int i = 0; i < 4; i++) {
        int cx = px + shapes[piece][rot][i][0], cy = py + shapes[piece][rot][i][1];
        if (cy >= 0) well[cy][cx] = piece + 1;
    }
    int cleared = 0;
    for (int y = H - 1; y >= 0; y--) {
        int full = 1;
        for (int x = 0; x < W; x++)
            if (!well[y][x]) { full = 0; break; }
        if (!full) continue;
        memmove(&well[1], &well[0], sizeof(well[0]) * y);
        memset(&well[0], 0, sizeof(well[0]));
        cleared++;
        y++;                     /* look at this row again: it moved down */
    }
    static const int points[5] = {0, 100, 300, 500, 800};
    score += points[cleared] * level;
    lines += cleared;
    level = lines / 10 + 1;
    flash = cleared;
    spawn();
}

static int move(int dx, int dy) {
    if (!fits(piece, rot, px + dx, py + dy)) return 0;
    px += dx;
    py += dy;
    return 1;
}

/* rotate, nudging the piece sideways or up if it's against something */
static void rotate(int dir) {
    int r = (rot + dir + 4) % 4;
    static const int kicks[][2] = {{0, 0}, {-1, 0}, {1, 0}, {-2, 0}, {2, 0}, {0, -1}};
    for (int k = 0; k < 6; k++) {
        if (fits(piece, r, px + kicks[k][0], py + kicks[k][1])) {
            rot = r;
            px += kicks[k][0];
            py += kicks[k][1];
            return;
        }
    }
}

static void fall(void) {
    if (!move(0, 1)) lockPiece();
    last_fall = nowMs();
}

static void hardDrop(void) {
    int n = 0;
    while (move(0, 1)) n++;
    score += 2 * n;
    lockPiece();
}

static int ghostY(void) {
    int y = py;
    while (fits(piece, rot, px, y + 1)) y++;
    return y;
}

/*** drawing ***/

static int cellOf(int x, int y, int gy, int *ghost) {
    *ghost = 0;
    if (well[y][x]) return well[y][x];
    if (over) return 0;
    for (int i = 0; i < 4; i++) {
        int cx = px + shapes[piece][rot][i][0];
        if (cx != x) continue;
        if (py + shapes[piece][rot][i][1] == y) return piece + 1;
        if (gy + shapes[piece][rot][i][1] == y) *ghost = 1;
    }
    return 0;
}

static void moveTo(struct abuf *ab, int row, int col) {
    char b[24];
    int n = snprintf(b, sizeof(b), "\x1b[%d;%dH", row + 1, col + 1);
    abAppend(ab, b, n);
}

static void text(struct abuf *ab, int row, int col, const char *fmt, ...) {
    char b[120];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(b, sizeof(b), fmt, ap);
    va_end(ap);
    if (n > (int)sizeof(b) - 1) n = sizeof(b) - 1;
    if (col >= E.screencols) return;
    if (col + n > E.screencols) n = E.screencols - col;
    moveTo(ab, row, col);
    abAppend(ab, b, n);
}

void editorDrawTetris(void) {
    int rows = E.screenrows + 2, cols = E.screencols;
    struct abuf ab = ABUF_INIT;
    const char *start = "\x1b[?2026h\x1b[?25l\x1b[H\x1b[0m\x1b[2J";
    abAppend(&ab, start, strlen(start));

    int bw = W * 2 + 2, bh = H + 2;
    if (rows < bh || cols < bw + 2) {
        text(&ab, 0, 0, "The window is too small for Tetris (it needs %dx%d).", bw + 20, bh);
        text(&ab, 1, 0, "Make it bigger, or Esc to go back.");
        abAppend(&ab, "\x1b[?2026l", 8);
        if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
        abFree(&ab);
        return;
    }
    int side = cols >= bw + 24;
    int left = (cols - bw - (side ? 22 : 0)) / 2;
    int top = (rows - bh) / 2;
    int gy = ghostY();

    /* the well */
    text(&ab, top, left, "+--------------------+");
    for (int y = 0; y < H; y++) {
        moveTo(&ab, top + 1 + y, left);
        abAppend(&ab, "|", 1);
        for (int x = 0; x < W; x++) {
            int ghost;
            int c = cellOf(x, y, gy, &ghost);
            if (c) {
                abAppend(&ab, colours[c - 1], strlen(colours[c - 1]));
                abAppend(&ab, "  \x1b[0m", 6);
            } else if (ghost && !paused) {
                abAppend(&ab, "\x1b[2m[]\x1b[0m", 10);
            } else {
                abAppend(&ab, (x & 1) ? "  " : " .", 2);
            }
        }
        abAppend(&ab, "|", 1);
    }
    text(&ab, top + bh - 1, left, "+--------------------+");

    /* the panel beside it */
    if (side) {
        int sx = left + bw + 3;
        text(&ab, top, sx, "\x1b[1mT E T R I S\x1b[0m");
        text(&ab, top + 2, sx, "Next");
        for (int y = 0; y < 2; y++) {
            moveTo(&ab, top + 3 + y, sx);
            for (int x = 0; x < 4; x++) {
                int on = 0;
                for (int i = 0; i < 4; i++)
                    if (shapes[next_piece][0][i][0] == x && shapes[next_piece][0][i][1] - (next_piece == 0) == y)
                        on = 1;
                if (on) {
                    abAppend(&ab, colours[next_piece], strlen(colours[next_piece]));
                    abAppend(&ab, "  \x1b[0m", 6);
                } else {
                    abAppend(&ab, "  ", 2);
                }
            }
        }
        text(&ab, top + 6, sx, "Score  %ld", score);
        text(&ab, top + 7, sx, "Lines  %d", lines);
        text(&ab, top + 8, sx, "Level  %d", level);
        text(&ab, top + 9, sx, "Best   %ld", high > score ? high : score);
        text(&ab, top + 11, sx, "Left/Right  move");
        text(&ab, top + 12, sx, "Up / x      rotate");
        text(&ab, top + 13, sx, "z           rotate back");
        text(&ab, top + 14, sx, "Down        faster");
        text(&ab, top + 15, sx, "Space       drop");
        text(&ab, top + 16, sx, "p           pause");
        text(&ab, top + 17, sx, "Esc         back to editing");
    }

    /* messages over the well */
    int my = top + bh / 2 - 1, mx = left + 2;
    if (over) {
        text(&ab, my - 1, mx, "\x1b[1;7m     GAME  OVER     \x1b[0m");
        if (new_high) text(&ab, my, mx, "\x1b[7m   A new best: %-5ld\x1b[0m", score);
        text(&ab, my + 1, mx, "\x1b[7m Enter: play again  \x1b[0m");
    } else if (paused) {
        text(&ab, my, mx, "\x1b[1;7m       PAUSED       \x1b[0m");
        text(&ab, my + 1, mx, "\x1b[7m  any key: carry on \x1b[0m");
    } else if (flash >= 2) {
        static const char *words[] = {"", "", "  Double!", "  Triple!", "  TETRIS!"};
        text(&ab, my, mx, "\x1b[1m%s\x1b[0m", words[flash]);
    }

    abAppend(&ab, "\x1b[?2026l", 8);
    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

/*** playing ***/

static void tetrisIdle(void) {
    if (!over && !paused && nowMs() - last_fall >= fallMs()) {
        fall();
        editorRefreshScreen();
    }
}

/* From the Alt-X menu. */
void editorTetris(void) {
    loadHigh();
    if (!started || over) newGame();
    else paused = 1;                 /* coming back to a game left earlier */
    E.tetris_open = 1;
    E.in_prompt = 1;
    E.idle_hook = tetrisIdle;
    last_fall = nowMs();

    while (1) {
        editorRefreshScreen();
        int c = editorReadKey();
        int was_flash = flash;
        if (c == '\x1b' || c == CTRL_KEY('q') || c == CTRL_KEY('c')) {
            if (!over) paused = 1;
            break;
        }
        if (over) {
            if (c == '\r' || c == ' ') newGame();
            continue;
        }
        if (paused) {
            paused = 0;
            last_fall = nowMs();
            continue;
        }
        switch (c) {
            case ARROW_LEFT: case 'h': case 'a': move(-1, 0); break;
            case ARROW_RIGHT: case 'l': case 'd': move(1, 0); break;
            case ARROW_UP: case 'x': case 'k': case 'w': rotate(1); break;
            case 'z': rotate(-1); break;
            case ARROW_DOWN: case 'j': case 's':
                if (move(0, 1)) score += 1;
                else lockPiece();
                last_fall = nowMs();
                break;
            case ' ': hardDrop(); break;
            case 'p': case 'P': paused = 1; break;
        }
        if (was_flash) flash = 0;    /* "Tetris!" shows until the next key */
        /* falling goes on while keys are pressed, too */
        if (!over && !paused && nowMs() - last_fall >= fallMs()) fall();
    }
    E.tetris_open = 0;
    E.in_prompt = 0;
    E.idle_hook = NULL;
    if (score > high) {
        high = score;
        saveHigh();
    }
    editorSetStatusMessage(over ? "Game over: %ld points" : "Tetris is paused (%ld points) -- Alt-X Tetris to carry on",
                           score);
}
