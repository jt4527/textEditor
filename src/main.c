/* main.c -- Start-up and the main loop */

#include "kilo.h"

struct editorConfig E;

/*** init ***/

static void initEditor(void) {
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

    /* files open one per buffer (the first in the initial empty one); a
       folder opens the file picker there once the screen is up */
    const char *folder = NULL;
    for (int i = 1; i < argc; i++) {
        struct stat st;
        if (stat(argv[i], &st) == 0 && S_ISDIR(st.st_mode)) {
            if (!folder) folder = argv[i];
            continue;
        }
        editorAddBuffer(argv[i]);
    }
    E.active = 0;

    if (E.statusmsg[0]) {
        /* keep a message from opening the files (e.g. a restore) */
    } else if (E.modal) {
        editorSetStatusMessage(
            "HELP: F1 = all keys | i/Esc = modes | Ctrl-S = save | Ctrl-Q = quit");
    } else {
        editorSetStatusMessage(
            "HELP: F1 = all keys | Ctrl-S = save | Ctrl-Q = quit | Ctrl-F = find");
    }

    if (folder) {
        char start[PATH_MAX];
        size_t len = strlen(folder);
        snprintf(start, sizeof(start), "%s%s", folder,
                 (len && folder[len - 1] == '/') ? "" : "/");
        char *f = editorPickFile(start);
        if (f) {
            editorAddBuffer(f);
            free(f);
        }
    }

    while (1) {
        editorRefreshScreen();
        editorProcessKeypress();
    }

    return 0;
}
