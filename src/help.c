/* help.c -- The F1 help screen: every key on one scrollable page */

#include "kilo.h"

static const char *help_text[] = {
    "FILES",
    "  Alt-X             every command in a list: type to find one",
    "  Ctrl-S            save (asks for a name if the buffer has none)",
    "  Ctrl-Q            quit (press again to discard unsaved changes)",
    "  F5                reload the file from disk (Ctrl-Z undoes)",
    "  Ctrl-O            open a file: recent files and folders; type to filter,",
    "                    Enter opens, Tab completes, a / moves into a folder",
    "  Ctrl-N            new empty buffer",
    "  Ctrl-W            close this buffer",
    "  Alt-1 .. Alt-9    switch to buffer 1..9",
    "  Alt-\\             split the screen / unsplit",
    "  Alt-Left / Right  go to the left / right pane (F6 swaps panes)",
    "",
    "MOVING",
    "  Arrows            move; Up/Down remember the column",
    "  Ctrl-Left/Right   previous / next word (also Alt-b / Alt-f)",
    "  Home / End        start / end of the line",
    "  Ctrl-Home / End   start / end of the file",
    "  PgUp / PgDn       a screen up / down",
    "  Ctrl-G            go to a line number",
    "  Alt-, / Alt-.     jump back / forward (after searches, Ctrl-G, opening)",
    "  mouse             click to move, wheel to scroll",
    "",
    "EDITING",
    "  Backspace / Del   delete a character",
    "  Ctrl-Backspace    delete the word before the cursor (also Alt-Backspace)",
    "  Ctrl-Delete       delete the word after the cursor",
    "  Ctrl-K            delete the line",
    "  Ctrl-/            comment / uncomment the line or selection (also Alt-/)",
    "  Ctrl-D            duplicate the line",
    "  Alt-Up / Down     move the line up / down",
    "  Tab / Shift-Tab   indent / dedent (all selected lines)",
    "  Ctrl-Z / Ctrl-R   undo / redo",
    "  Ctrl-P            complete the word (again: the next suggestion)",
    "  Alt-Q             rewrap the paragraph or comment to the wrap column",
    "  Alt-U / L / C     upper / lower / capitalise the word or selection",
    "  Ctrl-T            swap the two characters around the cursor",
    "  Alt-|             send the selection (or the file) through a command",
    "                    (sort, uniq, jq ., gofmt...): the output replaces it",
    "",
    "KEYBOARD MACROS",
    "  F3                start / stop recording (REC in the status bar)",
    "  F4                play it (on each selected line, if several)",
    "  Shift-F4          play it a number of times",
    "",
    "SELECTING AND CLIPBOARD",
    "  Shift-arrows      select",
    "  Ctrl-Shift-L/R    select a word at a time",
    "  Ctrl-Space        set a mark; plain arrows then extend the selection",
    "  mouse drag        select (Shift-click extends)",
    "  Ctrl-C / X / V    copy / cut / paste",
    "  Alt-V             after a paste: swap in the copy before it",
    "  Shift-Home / End  select to the start / end of the line",
    "  Esc               clear the selection",
    "  Alt-Shift-arrows  select a block of columns (or Alt-drag): typing,",
    "                    Backspace, Delete go on every line; Ctrl-C/X/V",
    "                    copy / cut / paste it as a block",
    "",
    "SEARCHING",
    "  Ctrl-F            search (regex); arrows go to the next / previous match",
    "  Alt-Shift-F       search all files under this folder (or Ctrl-F twice);",
    "                    Enter opens a result, Alt-Shift-F again comes back",
    "  Ctrl-\\ or Alt-R   find and replace: y / n / a(ll) / q for each match;",
    "                    \\1..\\9 in the replacement insert regex groups",
    "",
    "COMPILING",
    "  F7                save all and run the build (make); Enter on an",
    "                    error opens the file there; Esc stops / goes back",
    "  F8 / Shift-F8     next / previous error from the last build",
    "",
    "MODAL EDITING (modal = yes in .kilorc)",
    "  i a A I o O       insert mode       Esc     back to normal mode",
    "  h j k l           move              w b     next / previous word",
    "  0 $               line start / end  gg G    top / bottom of the file",
    "  x                 delete a char     dd      delete the line",
    "  u                 undo              /       search",
    "",
    "OPTIONS",
    "  Settings live in ~/.kilorc and ./.kilorc -- see kilorc.example.",
    "  Colours: theme = default / night / paper / mono, and color-<part>",
    "  to change one colour, e.g. color-comment = italic gray.",
    "  Unsaved changes are kept in .<name>.kilo-swap until you save, so",
    "  they can be recovered if kilo or the terminal is closed.",
};

#define HELP_LINES ((int)(sizeof(help_text) / sizeof(help_text[0])))

/* Lines available for the text: the whole screen minus a title and a
   footer line. */
static int helpRows(void) {
    int rows = E.screenrows + 2 - 2;
    return rows < 1 ? 1 : rows;
}

static void helpClamp(void) {
    int max = HELP_LINES - helpRows();
    if (max < 0) max = 0;
    if (E.help_off > max) E.help_off = max;
    if (E.help_off < 0) E.help_off = 0;
}

static void helpBar(struct abuf *ab, const char *text) {
    int len = strlen(text);
    int fit = editorStrFit(text, len, E.screencols);
    abAppend(ab, "\x1b[7m", 4);
    abAppend(ab, text, fit);
    for (int w = editorStrWidth(text, fit); w < E.screencols; w++)
        abAppend(ab, " ", 1);
    abAppend(ab, "\x1b[m", 3);
}

/* Draw the help page over the whole screen (called by editorRefreshScreen
   while it is open, so resizing redraws it too). */
void editorDrawHelp(void) {
    helpClamp();
    struct abuf ab = ABUF_INIT;
    abAppend(&ab, "\x1b[?2026h\x1b[?25l\x1b[H", 17);

    char title[96];
    snprintf(title, sizeof(title), " kilo %s -- keys", KILO_VERSION);
    helpBar(&ab, title);
    abAppend(&ab, "\r\n", 2);

    int rows = helpRows();
    for (int y = 0; y < rows; y++) {
        int i = E.help_off + y;
        if (i < HELP_LINES) {
            const char *s = help_text[i];
            int len = strlen(s);
            int bold = len > 0 && s[0] != ' ';
            if (bold) abAppend(&ab, "\x1b[1m", 4);
            abAppend(&ab, s, editorStrFit(s, len, E.screencols));
            if (bold) abAppend(&ab, "\x1b[m", 3);
        }
        abAppend(&ab, "\x1b[K\r\n", 5);
    }

    char foot[128];
    int last = E.help_off + rows;
    if (last > HELP_LINES) last = HELP_LINES;
    snprintf(foot, sizeof(foot),
             " %d-%d of %d  |  Up/Down/PgUp/PgDn or wheel to scroll, any other key to close",
             E.help_off + 1, last, HELP_LINES);
    helpBar(&ab, foot);
    abAppend(&ab, "\x1b[?2026l", 8);

    if (write(STDOUT_FILENO, ab.b, ab.len) < 0) { /* terminal gone */ }
    abFree(&ab);
}

/* Show the help page until a key other than a scrolling key is pressed. */
void editorShowHelp(void) {
    E.help_open = 1;
    E.help_off = 0;
    E.in_prompt = 1; /* keep idle redraws from clearing messages under us */

    while (1) {
        editorRefreshScreen();
        int c = editorReadKey();
        int page = helpRows() - 1;
        if (page < 1) page = 1;

        if (c == ARROW_UP || c == 'k') E.help_off--;
        else if (c == ARROW_DOWN || c == 'j') E.help_off++;
        else if (c == PAGE_UP) E.help_off -= page;
        else if (c == PAGE_DOWN || c == ' ') E.help_off += page;
        else if (c == HOME_KEY) E.help_off = 0;
        else if (c == END_KEY) E.help_off = HELP_LINES;
        else if (c == MOUSE_EVENT) {
            if (mouse_button & 64) E.help_off += (mouse_button & 1) ? 3 : -3;
            else if (!mouse_release && (mouse_button & 3) == 0 && !(mouse_button & 32))
                break; /* a click closes it */
        } else if (c == PASTE_START) {
            int len;
            free(editorReadPaste(&len)); /* swallow a paste */
        } else {
            break;
        }
        helpClamp();
    }

    E.help_open = 0;
    E.in_prompt = 0;
    editorSetStatusMessage("F1 shows this help again");
}
