/* config.c -- Defaults and ~/.kilorc / ./.kilorc parsing */

#include "kilo.h"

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
    E.trim_ws = 0;
    E.recent_files = 1;
    E.auto_reload = 1;
    E.save_place = 1;
    E.compile_open = 0;
    E.compile_command = NULL;
    E.show_ws = 0;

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
    } else if (!strcmp(key, "trim-trailing-whitespace")) {
        b = editorConfigBool(val);
        if (b != -1) E.trim_ws = b;
    } else if (!strcmp(key, "show-whitespace")) {
        b = editorConfigBool(val);
        if (b != -1) E.show_ws = b;
    } else if (!strcmp(key, "compile-command")) {
        free(E.compile_command);
        E.compile_command = *val ? strdup(val) : NULL;
    } else if (!strcmp(key, "save-place")) {
        b = editorConfigBool(val);
        if (b != -1) E.save_place = b;
    } else if (!strcmp(key, "auto-reload")) {
        b = editorConfigBool(val);
        if (b != -1) E.auto_reload = b;
    } else if (!strcmp(key, "recent-files")) {
        b = editorConfigBool(val);
        if (b != -1) E.recent_files = b;
    } else if (!strcmp(key, "theme")) {
        if (editorSetTheme(val) != 0)
            editorSetStatusMessage(".kilorc: unknown theme \"%s\" "
                                   "(themes: default, night, paper, mono)", val);
    } else if (!strncmp(key, "color-", 6) || !strncmp(key, "colour-", 7)) {
        const char *style = key + (key[5] == '-' ? 6 : 7);
        if (editorSetStyleOverride(style, val) != 0)
            editorSetStatusMessage(".kilorc: can't use %s = %s", key, val);
    }
    /* unknown options are silently ignored */
}

static void editorLoadConfigFile(const char *path) {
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
    editorApplyTheme();
}
