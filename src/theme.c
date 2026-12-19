/* theme.c -- Colour themes: built-in palettes and colour values from .kilorc */

#include "kilo.h"

/* Every highlight style is stored as the parameters of an SGR escape
   sequence ("1;38;5;204" etc.); an empty string means the terminal's own
   default colours. */

/* Config name of each style, indexed by style (HL_* or STYLE_*). */
static const char *style_names[STYLE_COUNT] = {
    [HL_NORMAL] = "text",
    [HL_COMMENT] = "comment",
    [HL_MLCOMMENT] = "comment",
    [HL_KEYWORD1] = "keyword",
    [HL_KEYWORD2] = "type",
    [HL_STRING] = "string",
    [HL_NUMBER] = "number",
    [HL_MATCH] = "match",
    [HL_MATCHALL] = "search",
    [STYLE_LINENO] = "line-number",
    [STYLE_WHITESPACE] = "whitespace",
};

struct theme {
    const char *name;
    const char *style[STYLE_COUNT];
};

#define THEME(nm, text, comment, keyword, type, string, number, match, search, lineno, ws) \
    { nm, { [HL_NORMAL] = text, [HL_COMMENT] = comment, [HL_MLCOMMENT] = comment,       \
            [HL_KEYWORD1] = keyword, [HL_KEYWORD2] = type, [HL_STRING] = string,          \
            [HL_NUMBER] = number, [HL_MATCH] = match, [HL_MATCHALL] = search,             \
            [STYLE_LINENO] = lineno, [STYLE_WHITESPACE] = ws } }

static const struct theme themes[] = {
    /* the original kilo colours: the 16 basic ones, work everywhere */
    THEME("default", "", "36", "33", "32", "35", "31", "34", "90", "90", "90"),
    /* 256 colours, for dark backgrounds */
    THEME("night", "", "3;38;5;245", "38;5;204", "38;5;81", "38;5;186", "38;5;141",
          "1;38;5;16;48;5;214", "48;5;238", "38;5;240", "38;5;238"),
    /* 256 colours, for light backgrounds */
    THEME("paper", "", "3;38;5;244", "38;5;125", "38;5;25", "38;5;28", "38;5;130",
          "1;48;5;223", "48;5;254", "38;5;248", "38;5;250"),
    /* no colours at all: bold, dim, italic and underline only */
    THEME("mono", "", "2", "1", "1", "3", "", "1;4", "4", "2", "2"),
};

#define THEME_COUNT ((int)(sizeof(themes) / sizeof(themes[0])))

/* Pending "color-<name> = <value>" settings, applied on top of the theme. */
static char override_style[STYLE_COUNT][STYLE_LEN];
static int overridden[STYLE_COUNT];
static int theme_index = 0;

static const char *color_names[] = {
    "black", "red", "green", "yellow", "blue", "magenta", "cyan", "white", NULL
};

/* Append ";part" (or just "part" at the start) to out. */
static int addPart(char *out, const char *part) {
    size_t len = strlen(out);
    size_t need = strlen(part) + (len ? 1 : 0);
    if (len + need >= STYLE_LEN) return -1;
    if (len) out[len++] = ';';
    strcpy(out + len, part);
    return 0;
}

/* One colour word -> SGR parameters, for the foreground or background. */
static int parseColor(const char *w, int bg, char *part) {
    int bright = 0;
    if (!strncasecmp(w, "bright-", 7)) { bright = 1; w += 7; }
    else if (!strncasecmp(w, "bright", 6) && w[6]) { bright = 1; w += 6; }

    if (!strcasecmp(w, "gray") || !strcasecmp(w, "grey")) {
        sprintf(part, "%d", bg ? 100 : 90);
        return 0;
    }
    for (int i = 0; color_names[i]; i++) {
        if (!strcasecmp(w, color_names[i])) {
            sprintf(part, "%d", (bg ? 40 : 30) + (bright ? 60 : 0) + i);
            return 0;
        }
    }
    if (bright) return -1;

    if (w[0] == '#' && strlen(w) == 7) {
        unsigned int r, g, b;
        for (int i = 1; i < 7; i++)
            if (!isxdigit((unsigned char)w[i])) return -1;
        sscanf(w + 1, "%2x%2x%2x", &r, &g, &b);
        sprintf(part, "%d;2;%u;%u;%u", bg ? 48 : 38, r, g, b);
        return 0;
    }

    char *end;
    long n = strtol(w, &end, 10);
    if (*w && *end == '\0' && n >= 0 && n <= 255) {
        sprintf(part, "%d;5;%ld", bg ? 48 : 38, n);
        return 0;
    }
    return -1;
}

/* Parse a style such as "bold #ff8800", "italic 244", "black on yellow"
   or "default". Returns 0 and fills out (STYLE_LEN bytes), or -1. */
int editorParseStyle(const char *value, char *out) {
    char buf[128];
    snprintf(buf, sizeof(buf), "%s", value);
    out[0] = '\0';
    int bg = 0;
    for (char *w = strtok(buf, " \t,"); w; w = strtok(NULL, " \t,")) {
        char part[32];
        if (!strcasecmp(w, "default") || !strcasecmp(w, "none")) continue;
        if (!strcasecmp(w, "on")) { bg = 1; continue; }
        if (!strcasecmp(w, "bold")) strcpy(part, "1");
        else if (!strcasecmp(w, "dim")) strcpy(part, "2");
        else if (!strcasecmp(w, "italic")) strcpy(part, "3");
        else if (!strcasecmp(w, "underline")) strcpy(part, "4");
        else if (!strcasecmp(w, "reverse")) strcpy(part, "7");
        else if (parseColor(w, bg, part) != 0) return -1;
        if (addPart(out, part) != 0) return -1;
    }
    return 0;
}

/* "theme = <name>" from the config. Returns -1 for an unknown theme. */
int editorSetTheme(const char *name) {
    for (int i = 0; i < THEME_COUNT; i++) {
        if (!strcasecmp(name, themes[i].name)) {
            theme_index = i;
            return 0;
        }
    }
    return -1;
}

/* "color-<style> = <value>" from the config. Returns -1 if the style name
   or the value is not understood. */
int editorSetStyleOverride(const char *style, const char *value) {
    char parsed[STYLE_LEN];
    if (editorParseStyle(value, parsed) != 0) return -1;
    int found = 0;
    for (int i = 0; i < STYLE_COUNT; i++) {
        if (style_names[i] && !strcasecmp(style, style_names[i])) {
            strcpy(override_style[i], parsed);
            overridden[i] = 1;
            found = 1;
        }
    }
    return found ? 0 : -1;
}

/* Fill E.style from the chosen theme plus any overrides. Called once the
   config files have been read. */
void editorApplyTheme(void) {
    for (int i = 0; i < STYLE_COUNT; i++) {
        const char *s = overridden[i] ? override_style[i] : themes[theme_index].style[i];
        snprintf(E.style[i], STYLE_LEN, "%.*s", STYLE_LEN - 1, s ? s : "");
    }
}

/* Escape sequence that switches to a style (resetting everything else
   first), optionally in reverse video. Returns its length. */
int editorStyleSeq(int style, int reverse, char *buf, int size) {
    const char *s = (style >= 0 && style < STYLE_COUNT) ? E.style[style] : "";
    return snprintf(buf, size, "\x1b[0%s%s%sm", s[0] ? ";" : "", s, reverse ? ";7" : "");
}
