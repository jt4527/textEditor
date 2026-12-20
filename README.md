kilo -- an extended text editor
===============================

[![tests](https://github.com/jt4527/textEditor/actions/workflows/test.yml/badge.svg)](https://github.com/jt4527/textEditor/actions/workflows/test.yml)

This started as the editor from the "Build Your Own Text Editor" tutorial
(snaptoken), finished as in the guide, then extended with most of the
features the author suggested at the end of the guide. The original,
unmodified tutorial source is kept as `kilo.c.orig` for diffing.

Build and run
-------------

    make
    ./kilo                # empty buffer
    ./kilo file.c         # open a file (created on first save if missing)
    ./kilo a.c b.c c.h    # open several files, one buffer each
    ./kilo src            # choose a file from a folder (the file picker)

Requires a C11 compiler (any GCC or Clang from the last decade) and a Unix-like terminal. No libraries beyond libc.

Tests
-----

    make test          # end-to-end tests in a pseudo-terminal
    make test-debug    # the same against an AddressSanitizer/UBSan build
    make debug         # just build ./kilo-debug

The tests (`tests/test_kilo.py`) start kilo in a pseudo-terminal, press
keys, and check both what is drawn on screen and the files written to disk.
They need Python 3 and `pyte` (`pip install pyte`). Run one group with e.g.
`python3 tests/test_kilo.py paste`.

The tests don't rely on timing: after sending keys, the harness asks kilo
"done yet?" (an escape sequence kilo only answers when started with
`KILO_TEST_SYNC` set), and kilo answers once it has handled and drawn
everything before it and is waiting for input. Things no key triggers -- a
resize, kilo exiting, a recovery file appearing -- are waited for with a
time limit instead of a fixed pause, so the suite is reliable on slow or
busy machines.

GitHub runs both test targets, built with GCC and with Clang (warnings
count as errors), on every push and pull request; see
`.github/workflows/test.yml` and the badge above.

Source layout
-------------

The editor started as the guide's single `kilo.c` and is now split by
area. `src/kilo.h` holds the shared types (`erow`, `editorBuffer`,
`editorConfig`) and lists every function other files may call, grouped by
the file that defines it; everything else is `static` to its file.

    main.c       start-up and the main loop
    keys.c       what each key does (the big switch)
    input.c      prompts, yes/no questions, cursor movement, mouse
    modal.c      vi-style normal-mode commands
    terminal.c   raw mode, decoding keys / mouse / paste, signals
    render.c     screen layout, scrolling, drawing, status bar
    row.c        a line of text: byte/render/column conversions, wrapping
    utf8.c       UTF-8 decoding and character widths
    edit.c       typing, newlines, indentation, line commands, word motions
    clipboard.c  selection, copy, cut, paste
    undo.c       undo/redo journal
    history.c    undo history saved next to the file
    search.c     incremental search, find and replace
    fileio.c     opening and (crash-safe) saving
    recovery.c   recovery files for unsaved changes
    buffers.c    multiple buffers
    help.c       the F1 help screen
    text.c       word completion, rewrapping, case changes, transpose
    jumps.c      jumping back and forward
    picker.c     the Ctrl-O file picker
    grep.c       search in all files
    split.c      split screen: two panes side by side
    recent.c     the recent-files list
    theme.c      colour themes and colour values from .kilorc
    syntax.c     syntax highlighting
    filetypes.c  the language table
    config.c     .kilorc options

`make` compiles each file to `build/*.o` and only recompiles what changed.

Install
-------

    sudo make install              # copies the binary to /usr/local/bin
    make install PREFIX=~/.local   # user-local install, no root needed
    sudo make uninstall            # remove it again
    make clean                     # delete the built binary

`PREFIX` sets the base directory (default `/usr/local`); `DESTDIR=dir`
stages the file under an alternate root instead, for packaging.


Keys
----

    F1            help: every key on one page

    Ctrl-S        save (prompts for a name for unnamed buffers)
    F5            reload the file from disk (Ctrl-Z undoes)
    Ctrl-Q        quit (press repeatedly when there are unsaved changes)
    Ctrl-F        incremental search from the cursor -- regex-aware (arrows
                  move between matches)
    Ctrl-\ / Alt-R  find and replace (see below)
    Alt-Shift-F   search in all files (or press Ctrl-F twice; see below)
    Ctrl-G        go to a specific line number
    Ctrl-Z        undo (u does the same in modal normal mode)
    Ctrl-R        redo
    Ctrl-/        comment / uncomment the line or selection (also Alt-/)
    Ctrl-D        duplicate the current line
    Ctrl-K        delete the whole current line
    Alt-Up/Down   move the current line up/down one line
    Arrows, Home, End, PgUp/PgDn, Backspace, Del, Enter

Moving and deleting by word

    Ctrl-Left/Right    previous / next word (Alt-b / Alt-f, which macOS
                       terminals send for Option-Left/Right, do the same)
    Ctrl-Backspace     delete the word before the cursor (also Alt-Backspace)
    Ctrl-Delete        delete the word after the cursor
    Ctrl-Home/End      start / end of the file

Up and Down remember the column you started from, so moving through a
short or empty line doesn't pull the cursor to the left for good. With soft
wrap they move one line on screen, so they step through a long wrapped
line instead of jumping over it. PgUp/PgDn move a screenful and keep the
cursor at the same place on the screen. Search and Ctrl-G show their
target in the middle of the screen when it was off screen.

Selection and clipboard

    Ctrl-Space    set the mark; plain arrows then extend the selection
    Shift-arrows  select without the mark (plain arrows collapse this kind)
    Shift-Home/End  select to the start / end of the line
    Ctrl-Shift-Left/Right  select a word at a time
    Ctrl-C        copy the selection (Esc clears a selection)
    Ctrl-X        cut the selection
    Ctrl-V        paste; typing/Enter/Backspace over a selection replaces it

Column (block) editing

    Alt-Shift-arrows  select a block of columns over several lines (or drag
                  with Alt held); it can reach past the end of short lines,
                  and the status bar shows BLOCK lines x columns
    typing        goes onto every line of the block at once (short lines
                  are padded with spaces); a block with no width is a
                  column of cursors
    Backspace / Delete  delete the block, or with no width, one column on
                  every line
    Ctrl-C / Ctrl-X  copy / cut the block; Ctrl-V then pastes it as a block
                  wherever the cursor is
    Esc           back to normal editing (so does any other key)

Columns are screen columns, so a block lines up with what you see even
with tabs or wide characters. Handy for commenting out a few lines, adding
a column to a table, or lining up assignments.

Pasting with the terminal's own paste (e.g. Ctrl-Shift-V or Cmd-V) also
works: kilo turns on "bracketed paste", so pasted text is inserted exactly
as it is -- no auto-indent or auto-pairs mangling it -- and one Ctrl-Z
removes the whole paste.

Copies are also offered to the system clipboard via the OSC-52 terminal
sequence (works in kitty, alacritty, wezterm, ...; other terminals silently
ignore it). Disable with `system-clipboard = no`.

Mouse (`mouse = yes`, the default)

    click         move the cursor
    drag          select text
    Shift-click   extend the selection
    wheel         scroll

While mouse support is on the terminal sends clicks to kilo, so to use the
terminal's own text selection hold Shift (Option on macOS terminals) while
dragging. Set `mouse = no` to turn it off.

Multiple buffers

    Ctrl-N        new empty buffer
    Ctrl-O        open a file with the file picker (below); a file that is
                  already open is switched to, and an empty unnamed buffer
                  is reused
    Ctrl-W        close the current buffer (refuses when modified)
    Alt-1..Alt-9  switch to buffer N

The status bar shows `[i/N]` when more than one buffer is open. Each buffer
keeps its own cursor, scroll position and modified flag.

Split screen

    Alt-\         split the screen into two panes side by side, or unsplit
    Alt-Left/Right go to the left / right pane (F6 swaps between them)

Each pane shows a buffer: open another file in a pane with Ctrl-O or switch
it with Alt-1..9, or show the same file in both, each pane with its own
cursor and scroll position; edits show up in both. Clicking a pane makes it
the active one, and the mouse wheel scrolls the pane it is over. The active
pane's status bar is bold, the other's dim. Unsplitting keeps the active
pane.

Opening files: the file picker

Ctrl-O (or `./kilo some-folder`) shows a full-screen list: your recent
files first, then the current folder's sub-folders and files. Type to
filter -- the letters only have to appear in order, so `kh` finds
`kilo.h` -- and use the arrows to choose:

    Enter         open the file, or go into the folder
    Tab           complete the chosen name into the input line
    Up / Down     choose (also PgUp / PgDn, mouse wheel); click opens
    Backspace     delete a character; Ctrl-W deletes back to the last /
    Ctrl-U        clear the input
    Esc           cancel

Typing a `/` moves into a folder: `src/k` lists `src/` filtered by `k`,
`../` goes up a level and `~/` starts at your home folder. Hidden files
appear once the filter starts with a dot. If no file has exactly the name
you typed, a `+ new file:` entry opens a new file by that name; when other
files also match, it is first in the list, one Up away.

Recent files are the last 50 files opened or saved, stored in
`~/.local/state/kilo/recent-files` (or `$XDG_STATE_HOME/kilo/`). Files that
have gone are hidden but kept in the list, in case they are on a drive that
comes back. Set `recent-files = no` to stop recording them.

Find and replace

`Ctrl-\` (or Alt-R) asks for a pattern and a replacement, then goes through
the matches from the cursor to the end of the file and round from the top,
showing each one selected:

    y   replace this one        n   skip it
    a   replace all the rest    q / Esc   stop

The pattern is a POSIX extended regex (or plain text if it is not a valid
regex). In the replacement, `\1` .. `\9` insert the regex's groups, `\0`
the whole match and `\\` a backslash. An empty replacement deletes the
matches. A whole replace run is undone with one Ctrl-Z.

Search in files

Alt-Shift-F -- or Ctrl-F, then Ctrl-F again to take what you typed with
you -- searches every file under the current folder, like grep, and shows
the matching lines grouped by file. Results update as you type (once you
pause). The pattern is a POSIX extended regex, or plain text if it isn't a
valid one; it ignores case unless it contains a capital letter.

    Enter         open the file at the match
    Up / Down     choose (also PgUp / PgDn, mouse wheel); click opens
    Esc           back to the editor

The search and your place in the results are kept, so after opening one,
Alt-Shift-F brings the list back (searched again, so it is up to date)
ready to go on to the next. Files that are open in kilo are searched as
they are in the editor, unsaved changes included. Hidden files and folders
(such as `.git`), the folders `node_modules`, `build`, `target`, `dist`,
`vendor`, `venv` and `__pycache__`, binary files and files over 4 MB are
skipped; the search stops after 2000 matches.

Undo and redo

    Ctrl-Z        undo
    Ctrl-R        redo
    u             undo (modal normal mode only)

Every change is journalled as row-level operations grouped into
transactions: one Ctrl-Z undoes a whole run of typing, a paste, a selection
delete, one modal command or one hard-wrap break -- not a single character.
Each buffer has its own journal (older transactions are dropped past ~16 MB
so memory stays bounded). The (modified) flag is undo-aware: undoing back to
the state at the last save clears it, and redoing brings it back.

Undo and redo also survive across sessions: when a file is saved, its journal
is written to a hidden sibling `.`<name>`.kilo-history` file, which is reloaded
the next time the file is opened. If the file was edited by anything else in
the meantime (detected by a content checksum), the stale journal is discarded.

Modal editing (optional, `modal = yes` in the config)

    i a A I o O   enter insert mode (a: after cursor, A: end of line,
                  I: start of line, o/O: open a line below/above)
    Esc           back to normal mode (status bar shows the mode)
    h j k l       left/down/up/right
    w b           forward/backward word
    x             delete character under the cursor
    dd            delete the current line
    0 $           start / end of line
    gg G          top / bottom of the file
    /             search (same as Ctrl-F)

Saving and recovery

* Saving is crash-safe: kilo writes a temporary file next to yours, flushes
  it to disk, then renames it into place, so a crash, a full disk or a
  power cut can never leave a half-written file. The file's permissions are
  kept, and a symlink is followed (the file it points to is updated).
* Files are written back the way they were read: Windows (CRLF) line
  endings are kept (the status bar shows `crlf`), and so is a missing
  newline at the end of the file.
* If another program changes a file you have open, kilo notices within a
  second or so. With no unsaved changes, it reloads the file, keeping the
  cursor on the same line; with unsaved changes it leaves your text alone
  and says so, and F5 reloads it on request. Either way a reload is one undo
  step, so Ctrl-Z brings back what you had. `auto-reload = no` turns off
  the automatic reloading. If the file is deleted, kilo tells you; Ctrl-S
  writes it back. And if you save over a file that changed since you
  opened it, Ctrl-S asks before overwriting.
* While a file has unsaved changes, kilo copies them every few seconds to a
  hidden `.`<name>`.kilo-swap` file next to it, and also when it is killed
  or its terminal window is closed. Saving, or quitting on purpose with
  Ctrl-Q, removes it. If kilo finds one when opening a file, it offers to
  (r)estore the changes, (d)iscard them or (i)gnore them for now. A restore
  is one undo step, so Ctrl-Z shows the version on disk. Unnamed buffers
  are saved as `kilo-recovered-<pid>-<n>.txt` in the current directory if
  kilo is killed.

Unicode

Text is handled as UTF-8: the cursor, Backspace and Delete move over whole
characters; wide characters (Chinese, Japanese, Korean, most emoji) take
two columns, and soft wrapping never splits one. Bytes that are not valid
UTF-8 are kept as they are and shown as an inverse `?`; control characters
show as an inverse letter (`^A` as `A`). For correct widths the terminal's
locale should be a UTF-8 one (`LANG=en_GB.UTF-8` or similar), which is the
default on most systems.

Borrowed from Emacs

    Ctrl-P        complete the word before the cursor from words in your
                  open files, nearest first; again for the next one, and
                  round to what you typed (one Ctrl-Z undoes it)
    Alt-V         straight after a paste: swap in the copy before it, and
                  so on back through your last 30 copies (also Alt-Y)
    Alt-Q         rewrap the paragraph (or the selected lines) to the wrap
                  column: plain text and Markdown (list items keep their
                  bullet and indent), and comments in code (each line keeps
                  its "#", "//", " *" ...); code itself is left alone
    Alt-U / Alt-L / Alt-C  upper-case / lower-case / capitalise the
                  selection, or the word from the cursor on (moving past it)
    Ctrl-T        swap the two characters around the cursor ("teh" -> "the")
    Alt-, / Alt-. jump back / forward through the places you jumped from:
                  searches, Ctrl-G, Ctrl-Home/End, opening a file or a
                  search result, switching buffer -- across files

Command menu

    Alt-X         every command in one list, with its key: type a few
                  letters or words ("dup line", "wrap", "alt-2") and press
                  Enter

Besides the commands that have keys, the menu has switches for settings
you might want to flip without editing `.kilorc` -- soft wrap, line
numbers, show whitespace, trim on save, auto-pairs, auto-indent, Tab
inserting spaces, the mouse -- and the colour themes. Commands you used
recently come first. It's also a good way to find out what kilo can do.

And, because Emacs has one: Alt-X `tetris`. Left/Right move, Up or x
rotate (z the other way), Down drops faster, Space drops, p pauses. Esc
goes back to your files with the game paused -- Alt-X Tetris again picks
it up where you left it. Your best score is kept between sessions.

Keyboard macros

    F3            start recording (the status bar shows REC); F3 or F4 stops
    F4            play the macro; with several lines selected, play it once
                  on each of them, starting at the beginning of the line
    Shift-F4      play it a number of times

A macro is the keys you pressed, so anything works in one -- searches,
prompts, the file picker, switching files. Each playback (however many
times it runs) is undone by one Ctrl-Z. A typical use: record "search for
X, change it, move on", then play it 20 times.

Filtering through a command

    Alt-|         send the selection -- or the whole file, if nothing is
                  selected -- through a shell command; what it prints
                  replaces the text

Any program that reads text and writes text works: `sort`, `sort -u`,
`uniq -c`, `column -t`, `fmt -w 60`, `tr a-z A-Z`, `jq .`, `python3 -m
json.tool`, `gofmt`, `black -q -`, `sql-formatter`... The output stays
selected, so you can run another filter on it straight away, and Enter on
an empty answer repeats the last command. If the command fails, nothing
changes and its error message is shown; Esc stops a slow one; one Ctrl-Z
undoes it.

Compiling

    F7            save every modified file and run the build; the output
                  streams onto a screen of its own
    Enter         open the chosen error at its line and column (the first
                  error is chosen when the build finishes)
    F8 / Shift-F8 back in the editor: the next / previous error, with its
                  message in the status bar (F8 skips notes)
    Esc           stop a build that's running, or go back to the editor

The first F7 shows the command so you can change it: `make` if there is a
makefile, or `compile-command` from your config; after that F7 runs it
again straight away (Ctrl-U clears it on the compile screen to type another
one -- tests, a linter, `grep -n`, anything). Kilo understands the
`file:line:column:` form most compilers and tools print (gcc, clang, rustc,
go, grep -n, eslint...) and Python tracebacks, follows make's "Entering
directory" messages, and colours errors, warnings and notes.

Files open where you left them: kilo remembers the cursor position of the
last 300 files (in `~/.local/state/kilo/places`, next to the recent-files
list) when you save, close a buffer or quit. `save-place = no` turns this
off.

Editing behaviour

* Soft indent: with `soft-tabs = yes` (the default) the Tab key inserts
  spaces up to the next tab stop, and Backspace removes up to a tab stop's
  worth of spaces when they are all spaces.
* Comments: Ctrl-/ (or Alt-/) comments out the current line or every
  selected line using the language's comment marker (`//`, `#`, `--`, ...),
  lined up at the smallest indentation; for HTML, CSS and Markdown each line
  is wrapped in `<!-- ... -->` or `/* ... */`. If all the lines are already
  commented, it uncomments them instead. The selection is kept, so pressing
  it again toggles back, and Ctrl-Z undoes it in one step.
* Trailing whitespace: with `trim-trailing-whitespace = yes`, saving removes
  spaces and tabs at the ends of lines (as an edit, so Ctrl-Z brings them
  back). Leave it off for Markdown files that use two trailing spaces as a
  line break.
* Indent / dedent: select several lines and press Tab to indent them all one
  level, or Shift-Tab to dedent them all one level; with no selection
  Shift-Tab dedents the current line.
* Matching brackets: the bracket at the cursor (or just before it) is
  highlighted in blue together with its partner, across lines if needed.
* Move line: Alt-Up / Alt-Down swap the current line with the line above or
  below it.
* Auto-pairs (`auto-pairs = yes`, the default): typing `(`, `[`, `{` or `"`
  inserts the matching closer and leaves the cursor between them; typing the
  closer again skips past the one that was just inserted.
* Search (Ctrl-F) is regex-aware: the query is a POSIX extended regex
  (`.`, `*`, `+`, `?`, `[a-z]`, `^`, `$`, `\\|` and so on). Every match is
  highlighted as you type (the current match in blue, the others in grey) and
  the arrows step between them. While the pattern is still incomplete it is
  matched literally instead. Matching is per line: `^`/`$` anchor to the
  start/end of a line and patterns cannot span lines.
* Auto indent: Enter copies the previous line's leading whitespace, plus one
  extra level when the line opens a block with `{`, `(` or `[`.
* Wrapping (`wrap = soft|hard|none`, default `soft`):
  - `soft`  long lines flow across multiple screen lines; the file itself is
            never modified.
  - `hard`  as you type past the wrap column, a newline is inserted at the
            last word boundary so words are never split (a word longer than
            the line simply overflows). This *changes the file* - it is
            undoable with Ctrl-Z, but there is no way to un-wrap existing
            text. Pick `soft` unless you want files hard-wrapped.
  - `none`  the original horizontal scrolling behaviour.
  `wrap-column = N` overrides the wrap position (0 = full text width).
* The screen is redrawn as soon as the window is resized. kilo uses the
  terminal's alternate screen, so after quitting, what was on the terminal
  before is back. The right side of the status bar shows
  `filetype | line/total | col N` (columns are 1-based screen columns).

Syntax highlighting
-------------------

Batteries-included filetypes: C/C++, Python, JavaScript, TypeScript, Rust,
Go, shell, JSON, Markdown, HTML, CSS, Lua, Ruby, Make, Fortran, Java, C#,
Kotlin, Swift, PHP, SQL, YAML, TOML, Dockerfile, Perl, R, Zig, Haskell,
Scala, Dart, Elixir, COBOL, Pascal, Ada, Lisp (Common Lisp, Scheme, Racket,
Emacs Lisp, Clojure), BASIC (QBasic, FreeBASIC, Visual Basic), Forth and
assembly (NASM/MASM `.asm`, GNU as `.s`). They are recognised by the end of the file name
(`.c`, `.py`, ...), by names like `Makefile` and `Dockerfile`, or for
scripts without an extension by a first line such as `#!/bin/sh` or
`#!/usr/bin/env python3`. SQL keywords match in any case.

COBOL (`.cob`, `.cbl`, `.cpy`) is understood in both layouts: free format,
with `*>` comments, and the traditional fixed format, where columns 1-6
hold a sequence number and a `*` or `/` in column 7 makes the whole line a
comment. Keywords match in any case, and hyphenated words are kept whole
(`WORKING-STORAGE` and `END-IF` are keywords, `MY-DATA` is not). Ctrl-/
puts `*>` after the sequence and indicator columns on fixed-format lines.

The other old languages have their quirks handled too: Pascal's `{ ... }`
and `(* ... *)` comments and `'...'` strings (a backslash is just a
character); BASIC's `'` and `REM` comments (`REMAINDER` is not a comment);
Lisp's `;` and `#| ... |#` comments, with `'x` a quote rather than a string
and hyphenated names kept whole; Forth's words made of punctuation
(`: square dup * ;`), `\` and `( ... )` comments; and for GNU as, `# ` and
`//` comments without mistaking ARM's `#1` immediates for one. Pascal, Ada,
BASIC, Forth and assembly keywords match in any case.

The languages are the `HLDB` array in `src/filetypes.c`. Adding one is a
matter of adding an extension list, a keyword list (suffix a keyword with
`|` to colour it as a "type") and comment delimiters to `HLDB`.

Colour themes

`theme = ...` in `.kilorc` picks one of:

    default   the original 16 basic colours; works in every terminal
    night     256 colours, for dark backgrounds
    paper     256 colours, for light backgrounds
    mono      no colours: bold, dim, italic and underline only

Any part can be changed with `color-<part> = <style>`, where the parts are
`text`, `comment`, `keyword`, `type`, `string`, `number`, `match` (the
current search match and matching brackets), `search` (the other matches),
`line-number` and `whitespace`. A style is any mix of:

    a colour      black red green yellow blue magenta cyan white gray,
                  bright-red etc., a 256-colour number (0-255), or #rrggbb
    on <colour>   a background colour
    bold dim italic underline reverse

for example `color-comment = italic #7f848e` or `color-match = black on
yellow`. `#rrggbb` needs a terminal with true colour (most modern ones;
macOS Terminal.app is an exception), while numbers 0-255 work almost
everywhere. Mistakes are reported in the message bar when kilo starts.

Configuration
-------------

Options are read from `~/.kilorc` first, then `./.kilorc` (the local file
overrides the global one). Format: `key = value` (or `key value`), one per
line; `#` starts a comment. Booleans accept yes/no/true/false/on/off/1/0.
See `kilorc.example` for a documented sample. Recognised keys:

    tab-stop N          width of a tab stop (default 8)
    quit-times N        Ctrl-Q presses required to quit a modified buffer (3)
    soft-tabs yes|no    Tab inserts spaces (default yes)
    auto-indent yes|no  Enter copies indentation (default yes)
    line-numbers yes|no gutter with line numbers (default yes)
    wrap soft|hard|none line wrapping mode (default soft)
    wrap-column N       wrap position override (default 0 = text width)
    modal yes|no        vim-style modal editing (default no)
    system-clipboard yes|no  OSC-52 clipboard sync on copy (default yes)
    auto-pairs yes|no   auto-close () [] {} and "" (default yes)
    mouse yes|no        click, drag-select and wheel-scroll (default yes)
    recent-files yes|no remember recently opened files for Ctrl-O (default yes)
    auto-reload yes|no  reload unmodified files changed on disk (default yes)
    save-place yes|no   reopen files where the cursor was (default yes)
    compile-command CMD the command F7 runs (default: make, if there is a
                        makefile)
    theme NAME          default, night, paper or mono (see Colour themes)
    color-PART STYLE    change one colour of the theme (see Colour themes)
    show-whitespace yes|no   show tabs as → and trailing spaces as · (no)
    trim-trailing-whitespace yes|no   strip spaces/tabs at line ends on save (no)

Known limitations
-----------------

* Undo history is kept in memory per buffer and older transactions are
  dropped past ~16 MB; it is persisted to a hidden sibling `.`<name>`.kilo-history`
  file on save, and discarded again if the source file is changed externally
  between sessions.
* A string opened with `"` or `'` carries its highlighting onto following
  lines until it is closed. Python's `"""..."""` / `'''...'''`, JavaScript
  and TypeScript template strings and Go raw strings (`` `...` ``) are
  recognised as multi-line strings; the `${...}` inside a template string is
  coloured as part of the string. Rust distinguishes `'x'` char literals from `'a` lifetimes; the rarer
  multi-character or unicode (`'\u{...}'`) char literals are not recognised.
* The ncurses rewrite suggested by the guide was deliberately not done: the
  hand-written terminal layer is the heart of the tutorial, and the display
  features above build directly on it.

License
-------

MIT; see `LICENSE`. The editor started from the snaptoken "Build Your Own
Text Editor" guide (which is itself based on antirez's `kilo`), and the
extensions above are original work.
