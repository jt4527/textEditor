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

    for (int i = 1; i < argc; i++) {
        if (i > 1) editorAddBuffer(argv[i]);
        else editorOpen(argv[i]);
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

    while (1) {
        editorRefreshScreen();
        editorProcessKeypress();
    }

    return 0;
}
