#!/usr/bin/env python3
"""End-to-end tests: run kilo in a pseudo-terminal, press keys, check the
screen and the files it writes. Needs Python 3 and pyte (pip install pyte).

    make test                         # or: python3 tests/test_kilo.py
    KILO=./kilo-debug python3 tests/test_kilo.py   # against another build
    python3 tests/test_kilo.py paste  # only tests whose name contains "paste"
"""
import os
import shutil
import signal
import sys
import tempfile
import time
import traceback

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from term import Kilo  # noqa: E402

TESTS = []


def test(fn):
    TESTS.append(fn)
    return fn


def write(d, name, data, mode=None):
    path = os.path.join(d, name)
    with open(path, "wb") as f:
        f.write(data.encode() if isinstance(data, str) else data)
    if mode is not None:
        os.chmod(path, mode)
    return path


def read(d, name):
    with open(os.path.join(d, name), "rb") as f:
        return f.read().decode()


# ---------------------------------------------------------------- UTF-8 ---

@test
def utf8_cursor_moves_by_character_and_column(d):
    write(d, "a.txt", "hello\twörld 日本語 end\nline2 short\n日本語日本語\n")
    with Kilo(["a.txt"], cwd=d) as k:
        k.keys(k.END)
        assert k.cursor() == (0, 26), k.cursor()        # 2 gutter + 24 columns
        k.keys(k.DOWN)
        assert k.cursor() == (1, 13), k.cursor()        # end of "line2 short"
        k.keys(k.DOWN)
        assert k.cursor() == (2, 14), k.cursor()        # back towards column 24
        k.keys(k.LEFT, k.LEFT, k.BS)                    # LEFT steps a wide char
        assert k.lines()[2] == "3 日本語本語", k.lines()[2]
        k.send("é€😀")
        assert k.lines()[2] == "3 日本語é€😀本語"
        assert k.cursor() == (2, 12), k.cursor()
        k.send(k.CTRL("s"))
    assert read(d, "a.txt").splitlines()[2] == "日本語é€😀本語"


@test
def utf8_soft_wrap_never_splits_wide_characters(d):
    # 30 columns - 2 for the gutter = 28: fourteen wide characters, or
    # thirteen plus one narrow one; a wide one never straddles the edge
    write(d, "w.txt", "x日本語のテキストはとても長い行になることがあります\n")
    with Kilo(["w.txt"], cwd=d, cols=30, rows=8) as k:
        assert k.lines()[0] == "1 x日本語のテキストはとても長", k.lines()[0]
        assert k.lines()[1] == "  い行になることがあります", k.lines()[1]


@test
def utf8_horizontal_scroll(d):
    write(d, ".kilorc", "wrap = none\n")
    write(d, "h.txt", "ab" + "日" * 30 + "Z\n")
    with Kilo(["h.txt"], cwd=d, cols=20, rows=6) as k:
        k.keys(k.END)
        line = k.lines()[0]
        assert line.endswith("Z"), line
        assert k.cursor() == (0, 19), k.cursor()   # just after the Z
        k.keys(k.HOME)
        assert k.lines()[0].startswith("1 ab日日"), k.lines()[0]


@test
def invalid_bytes_and_controls_are_shown_safely(d):
    write(d, "bin.txt", b"ok\xff\x01end\n")
    with Kilo(["bin.txt"], cwd=d) as k:
        assert k.lines()[0] == "1 ok?Aend", k.lines()[0]
        k.keys(k.HOME, k.RIGHT, k.RIGHT, k.DEL)   # delete the 0xff byte
        k.send(k.CTRL("s"))
    assert open(os.path.join(d, "bin.txt"), "rb").read() == b"ok\x01end\n"


@test
def search_finds_utf8(d):
    write(d, "s.txt", "first\nzweite Zeile: größer\nthird\n")
    with Kilo(["s.txt"], cwd=d) as k:
        k.send(k.CTRL("f"))
        k.send("größ")
        k.send(k.ENTER)
        assert k.lines()[-2].endswith("2/3 | col 15"), k.lines()[-2]


# ------------------------------------------------------------- saving ---

@test
def save_keeps_crlf_missing_newline_permissions_and_symlink(d):
    write(d, "crlf.txt", b"one\r\ntwo\r\nthree", mode=0o640)
    os.symlink("crlf.txt", os.path.join(d, "link.txt"))
    with Kilo(["link.txt"], cwd=d) as k:
        assert "crlf" in k.lines()[-2]
        k.keys(k.END)
        k.send("!")
        k.send(k.CTRL("s"))
    assert open(os.path.join(d, "crlf.txt"), "rb").read() == b"one!\r\ntwo\r\nthree"
    assert os.stat(os.path.join(d, "crlf.txt")).st_mode & 0o777 == 0o640
    assert os.path.islink(os.path.join(d, "link.txt"))
    assert not [f for f in os.listdir(d) if "kilo-tmp" in f]


@test
def save_warns_about_changes_made_elsewhere(d):
    write(d, "ext.txt", "a\n")
    with Kilo(["ext.txt"], cwd=d) as k:
        k.send("X")                      # unsaved edits: no automatic reload
        time.sleep(0.05)
        write(d, "ext.txt", "changed elsewhere\n")
        k.send(k.CTRL("s"))
        assert "changed on disk" in k.lines()[-1], k.lines()[-1]
        k.send("n")
        assert read(d, "ext.txt") == "changed elsewhere\n"
        k.send(k.CTRL("s"))
        k.send("y")
    assert read(d, "ext.txt") == "Xa\n"


@test
def unmodified_files_reload_when_changed_on_disk(d):
    write(d, "r.txt", "".join("line %d\n" % i for i in range(1, 7)))
    with Kilo(["r.txt"], cwd=d) as k:
        k.keys(k.DOWN, k.DOWN, k.DOWN, k.RIGHT, k.RIGHT)
        write(d, "r.txt", "CHANGED\n" + "".join("line %d\n" % i for i in range(2, 7)))
        assert k.wait_until(lambda: k.lines()[0] == "1 CHANGED"), k.lines()[0]
        assert "Reloaded r.txt" in k.lines()[-1], k.lines()[-1]
        assert "(modified)" not in k.lines()[-2]
        assert k.cursor() == (3, 4), k.cursor()          # stayed on line 4
        k.send(k.CTRL("z"))                              # back to what we had
        assert k.lines()[0] == "1 line 1" and "(modified)" in k.lines()[-2]


@test
def modified_files_are_left_alone_until_f5(d):
    write(d, "m.txt", "disk one\n")
    with Kilo(["m.txt"], cwd=d) as k:
        k.send("my edit ")
        write(d, "m.txt", "disk two\n")
        assert k.wait_until(lambda: "changed on disk -- F5" in k.lines()[-1]), k.lines()[-1]
        assert k.lines()[0] == "1 my edit disk one"      # untouched
        k.send("\x1b[15~")                               # F5
        assert k.lines()[0] == "1 disk two", k.lines()[0]
        assert "(modified)" not in k.lines()[-2]
        k.send(k.CTRL("z"))
        assert k.lines()[0] == "1 my edit disk one", k.lines()[0]


@test
def reload_in_the_other_split_pane(d):
    # a.txt's 12 lines need a wider line-number gutter than long.txt's one,
    # so the two panes wrap at different widths
    write(d, "a.txt", "aaa\n" * 12)
    write(d, "long.txt", "short\n")
    with Kilo(["a.txt", "long.txt"], cwd=d, cols=61, rows=8) as k:
        k.send("\x1b\\")                      # split; right pane active
        k.send("\x1b2")                         # right pane: long.txt
        k.send("\x1b[1;3D")                     # back to the left: a.txt
        write(d, "long.txt", "x" * 40 + "\n")   # wraps in a 30-column pane
        right = lambda: [l[31:].rstrip() for l in k.screen.display]
        assert k.wait_until(lambda: right()[0].startswith("1 xxx")), right()
        assert right()[0] == "1 " + "x" * 28 and right()[1] == "  " + "x" * 12, right()[:2]


@test
def deleted_files_and_auto_reload_off(d):
    write(d, "g.txt", "here\n")
    with Kilo(["g.txt"], cwd=d) as k:
        os.unlink(os.path.join(d, "g.txt"))
        assert k.wait_until(lambda: "was deleted on disk" in k.lines()[-1]), k.lines()[-1]
        assert k.lines()[0] == "1 here"
        k.send(k.CTRL("s"))                               # saves it again
    assert read(d, "g.txt") == "here\n"
    write(d, ".kilorc", "auto-reload = no\n")
    with Kilo(["g.txt"], cwd=d) as k:
        write(d, "g.txt", "there\n")
        assert k.wait_until(lambda: "changed on disk -- F5" in k.lines()[-1]), k.lines()[-1]
        assert k.lines()[0] == "1 here"


@test
def new_file_is_created_on_save(d):
    with Kilo(["new.txt"], cwd=d) as k:
        k.send("hi")
        k.send(k.CTRL("s"))
    assert read(d, "new.txt") == "hi\n"


# ------------------------------------------------- paste, cut, replace ---

@test
def bracketed_paste_is_literal_and_one_undo_step(d):
    write(d, "p.c", "int main() {\n}\n")
    with Kilo(["p.c"], cwd=d) as k:
        assert b"\x1b[?2004h" in k.raw and b"\x1b[?1049h" in k.raw
        k.keys(k.DOWN, k.HOME)
        k.send('\x1b[200~if (x) {\r\n    y("a");\r\n}\r\n\x1b[201~')
        assert k.lines()[1:5] == ["2 if (x) {", '3     y("a");', "4 }", "5 }"], k.lines()
        k.send(k.CTRL("z"))
        assert k.lines()[1] == "2 }", k.lines()


@test
def cut_and_paste_lines(d):
    write(d, "c.txt", "one\ntwo\nthree\n")
    with Kilo(["c.txt"], cwd=d) as k:
        k.send("\x1b[1;2B")          # Shift-Down selects "one\n"
        k.send(k.CTRL("x"))
        assert k.lines()[0] == "1 two"
        k.keys(k.DOWN)
        k.send(k.CTRL("v"))
        k.send(k.CTRL("s"))
    assert read(d, "c.txt") == "two\none\nthree\n"


@test
def replace_with_regex_groups(d):
    write(d, "r.txt", "foo(1) foo(2)\nbar foo(3)\n")
    with Kilo(["r.txt"], cwd=d) as k:
        k.send(k.CTRL("\\"))
        k.send(r"foo\(([0-9])\)" + "\r")
        k.send(r"bar[\1]" + "\r")
        assert "Replace this?" in k.lines()[-1]
        k.send("y")
        k.send("n")
        k.send("y")
        assert "Replaced 2" in k.lines()[-1], k.lines()[-1]
        k.send(k.CTRL("s"))
    assert read(d, "r.txt") == "bar[1] foo(2)\nbar bar[3]\n"


@test
def replace_all_wraps_around_and_undoes_in_one_step(d):
    write(d, "r.txt", "cat cat\ncat\n")
    with Kilo(["r.txt"], cwd=d) as k:
        k.keys(k.DOWN)                         # start in the middle
        k.send("\x1br")                        # Alt-R
        k.send("cat\r")
        k.send("\r")                           # replace with nothing
        k.send("a")
        assert "Replaced 3" in k.lines()[-1], k.lines()[-1]
        k.send(k.CTRL("z"))
        k.send(k.CTRL("s"))
    assert read(d, "r.txt") == "cat cat\ncat\n"


# ---------------------------------------------------------------- mouse ---

@test
def mouse_click_drag_and_wheel(d):
    write(d, "m.txt", "".join("line %d\n" % i for i in range(1, 60)))
    with Kilo(["m.txt"], cwd=d, cols=40, rows=10) as k:
        k.send("\x1b[<0;8;3M\x1b[<0;8;3m")            # click row 3, col 8
        assert k.cursor() == (2, 7), k.cursor()
        k.send("\x1b[<0;5;2M\x1b[<32;7;3M\x1b[<0;7;3m")  # drag
        k.send(k.CTRL("c"))
        assert "Copied 9" in k.lines()[-1], k.lines()[-1]
        k.send("\x1b[<65;5;3M")                        # wheel down
        assert k.lines()[0].startswith(" 4 "), k.lines()[0]


# --------------------------------------------------------- terminal glue ---

@test
def resize_redraws_without_a_keypress(d):
    write(d, "z.txt", "x\n")
    with Kilo(["z.txt"], cwd=d, cols=40, rows=8) as k:
        k.resize(70, 12)
        k.wait_until(lambda: len(k.lines()) == 12 and "z.txt" in k.lines()[-2])
        assert len(k.lines()) == 12 and "z.txt" in k.lines()[-2]
        assert k.lines()[-2].endswith("col 1"), k.lines()[-2]


@test
def multiple_files_and_reopening_switches(d):
    write(d, "a.txt", "aaa\n")
    write(d, "b.txt", "bbb\n")
    with Kilo(["a.txt", "b.txt"], cwd=d) as k:
        assert k.lines()[-2].startswith("[1/2] a.txt")
        k.send("\x1b2")
        assert k.lines()[0] == "1 bbb"
        k.send(k.CTRL("o"))
        k.send("./a.txt\r")
        assert "Already open as buffer 1" in k.lines()[-1]
        assert k.lines()[0] == "1 aaa"


@test
def modal_editing_with_utf8(d):
    write(d, ".kilorc", "modal = yes\n")
    write(d, "v.txt", "äbc\n")
    with Kilo(["v.txt"], cwd=d) as k:
        k.send("x")                       # deletes the whole "ä"
        assert k.lines()[0] == "1 bc", k.lines()[0]
        k.send("A")
        k.send("ü")
        k.send(k.ESC)
        k.send(k.CTRL("s"))
    assert read(d, "v.txt") == "bcü\n"


@test
def hard_wrap_counts_columns_not_bytes(d):
    write(d, ".kilorc", "wrap = hard\nwrap-column = 10\nline-numbers = no\n")
    with Kilo(["hw.txt"], cwd=d) as k:
        k.send("ééé ééé ééé")
        k.send(k.CTRL("s"))
    assert read(d, "hw.txt") == "ééé ééé\nééé\n", repr(read(d, "hw.txt"))


# ------------------------------------------------------------- recovery ---

@test
def recovery_file_survives_hangup_and_can_be_restored(d):
    write(d, "r.txt", "original\n")
    with Kilo(["r.txt"], cwd=d) as k:
        k.keys(k.END)
        k.send(" plus unsaved work")
        swap = os.path.join(d, ".r.txt.kilo-swap")
        assert k.wait_until(lambda: os.path.exists(swap))
        assert read(d, ".r.txt.kilo-swap") == "original plus unsaved work\n"
        os.kill(k.pid, signal.SIGHUP)
        assert k.wait_until(lambda: not k.alive())
    assert read(d, "r.txt") == "original\n"
    with Kilo(["r.txt"], cwd=d, cols=100) as k:
        assert "were recovered" in k.lines()[-1], k.lines()[-1]
        k.send("r")
        assert k.lines()[0] == "1 original plus unsaved work"
        k.send(k.CTRL("z"))
        assert k.lines()[0] == "1 original"
        k.send(k.CTRL("r"))
        k.send(k.CTRL("s"))
    assert read(d, "r.txt") == "original plus unsaved work\n"
    assert not os.path.exists(os.path.join(d, ".r.txt.kilo-swap"))


@test
def quitting_on_purpose_removes_the_recovery_file(d):
    write(d, "q.txt", "x\n")
    with Kilo(["q.txt"], cwd=d) as k:
        k.send("y")
        assert k.wait_until(lambda: os.path.exists(os.path.join(d, ".q.txt.kilo-swap")))
        for _ in range(4):
            k.send(k.CTRL("q"))
        assert k.wait_until(lambda: not k.alive())
    assert not os.path.exists(os.path.join(d, ".q.txt.kilo-swap"))
    assert read(d, "q.txt") == "x\n"


# ------------------------------------------------------------- movement ---

CTRL_LEFT, CTRL_RIGHT = "\x1b[1;5D", "\x1b[1;5C"
CTRL_SHIFT_RIGHT = "\x1b[1;6C"
CTRL_HOME, CTRL_END = "\x1b[1;5H", "\x1b[1;5F"
CTRL_DEL = "\x1b[3;5~"
CTRL_BS = "\x08"          # what most terminals send for Ctrl-Backspace
ALT_BS = "\x1b\x7f"
F1 = "\x1bOP"


@test
def word_movement_and_deletion(d):
    write(d, "w.txt", "foo bar_baz, qux\nsecond line\n")
    with Kilo(["w.txt"], cwd=d) as k:
        k.send(CTRL_RIGHT)
        assert k.cursor() == (0, 2 + 4), k.cursor()          # start of bar_baz
        k.send(CTRL_RIGHT)
        assert k.cursor() == (0, 2 + 13), k.cursor()         # start of qux
        k.send(CTRL_LEFT)
        assert k.cursor() == (0, 2 + 4), k.cursor()
        k.send(k.END)
        k.send(CTRL_BS)                                      # deletes "qux"
        assert k.lines()[0] == "1 foo bar_baz,", k.lines()[0]
        k.send(CTRL_BS)                                      # ", " then ...
        assert k.lines()[0] == "1 foo bar_baz", k.lines()[0]
        k.send(ALT_BS)                                       # "bar_baz"
        assert k.lines()[0] == "1 foo", k.lines()[0]
        k.send(k.HOME)
        k.send(CTRL_DEL)                                     # "foo "
        assert k.lines()[0] == "1", k.lines()[0]
        k.send(CTRL_DEL)                                     # joins the next line
        assert k.lines()[0] == "1 second line", k.lines()[0]
        k.send(k.CTRL("z"))
        k.send(CTRL_END)
        assert k.lines()[-2].endswith("2/2 | col 12"), k.lines()[-2]
        k.send(CTRL_HOME)
        assert k.cursor() == (0, 2)


@test
def ctrl_shift_arrows_select_words(d):
    write(d, "s.txt", "alpha beta gamma\n")
    with Kilo(["s.txt"], cwd=d) as k:
        k.send(CTRL_SHIFT_RIGHT)
        k.send(CTRL_SHIFT_RIGHT)
        k.send(k.CTRL("x"))
        assert k.lines()[0] == "1 gamma", k.lines()[0]


@test
def up_down_remember_the_column(d):
    write(d, "c.txt", "0123456789abc\nxy\n\n0123456789abc\n")
    with Kilo(["c.txt"], cwd=d) as k:
        for _ in range(10):
            k.send(k.RIGHT, wait=0.03)
        k.keys(k.DOWN, k.DOWN, k.DOWN)        # through "xy" and an empty line
        assert k.cursor() == (3, 2 + 10), k.cursor()
        k.keys(k.UP, k.UP, k.UP)
        assert k.cursor() == (0, 2 + 10), k.cursor()
        k.keys(k.DOWN, k.LEFT, k.DOWN, k.DOWN)  # a sideways move resets it
        assert k.cursor() == (3, 2 + 1), k.cursor()


@test
def up_down_move_by_screen_line_when_wrapped(d):
    write(d, ".kilorc", "wrap-column = 20\n")
    write(d, "l.txt", "x" * 50 + "\nshort\n")
    with Kilo(["l.txt"], cwd=d, cols=50, rows=8) as k:
        k.keys(k.RIGHT, k.RIGHT, k.RIGHT)
        k.keys(k.DOWN)
        assert k.cursor() == (1, 2 + 3), k.cursor()   # same line, 2nd segment
        assert "1/2" in k.lines()[-2]
        k.keys(k.DOWN)
        assert k.cursor() == (2, 2 + 3), k.cursor()   # 3rd segment
        k.keys(k.DOWN)
        assert "2/2" in k.lines()[-2] and k.cursor() == (3, 2 + 3)
        k.keys(k.UP)
        assert k.cursor() == (2, 2 + 3) and "1/2" in k.lines()[-2]


@test
def page_down_keeps_the_cursor_in_place_on_screen(d):
    write(d, "p.txt", "".join("line %d\n" % i for i in range(1, 101)))
    with Kilo(["p.txt"], cwd=d, cols=40, rows=12) as k:     # 10 text rows
        k.keys(k.DOWN, k.DOWN)
        k.send("\x1b[6~")
        assert k.cursor()[0] == 2, k.cursor()
        assert "12/100" in k.lines()[-2], k.lines()[-2]
        k.send("\x1b[5~")
        assert "3/100" in k.lines()[-2] and k.cursor()[0] == 2


@test
def search_and_goto_show_the_target_mid_screen(d):
    write(d, "s.txt", "".join("line %d\n" % i for i in range(1, 101)))
    with Kilo(["s.txt"], cwd=d, cols=40, rows=12) as k:
        k.send(k.CTRL("f"))
        k.send("line 5$\r")                      # already on screen: no scroll
        assert k.lines()[0] == "  1 line 1", k.lines()[0]
        k.send(k.CTRL("f"))
        k.send("line 60$\r")
        assert "60/100" in k.lines()[-2]
        assert k.cursor()[0] == 5, k.cursor()     # middle of 10 rows
        k.send(k.CTRL("g"))
        k.send("90\r")
        assert k.cursor()[0] == 5, k.cursor()


@test
def help_screen_opens_scrolls_and_closes(d):
    write(d, "h.txt", "text\n")
    with Kilo(["h.txt"], cwd=d, cols=80, rows=12) as k:
        assert "F1 = all keys" in k.lines()[-1]
        k.send(F1)
        assert "-- keys" in k.lines()[0], k.lines()[0]
        assert k.lines()[1] == "FILES", k.lines()[1]
        k.send("\x1b[6~")
        assert k.lines()[1] != "FILES"
        k.resize(60, 20)
        k.wait_until(lambda: "-- keys" in k.lines()[0] and len(k.lines()) == 20)
        assert "-- keys" in k.lines()[0] and len(k.lines()) == 20
        k.send("x")                               # closes; not typed
        assert k.lines()[0] == "1 text", k.lines()[0]
        k.send(k.CTRL("s"))
    assert read(d, "h.txt") == "text\n"


# -------------------------------------------------------------- comments ---

CTRL_SLASH = "\x1f"


@test
def toggle_comment_line_and_selection(d):
    write(d, "t.c", "int a;\n    if (x) {\n        y();\n    }\n")
    with Kilo(["t.c"], cwd=d) as k:
        k.send(CTRL_SLASH)
        assert k.lines()[0] == "1 // int a;", k.lines()[0]
        k.send(CTRL_SLASH)
        assert k.lines()[0] == "1 int a;", k.lines()[0]
        k.keys(k.DOWN, "\x1b[1;2B", "\x1b[1;2B", "\x1b[1;2B")
        k.send(CTRL_SLASH)
        assert k.lines()[1:4] == ["2     // if (x) {", "3     //     y();",
                                  "4     // }"], k.lines()[1:4]
        k.send(CTRL_SLASH)                       # selection kept: toggles back
        assert k.lines()[1:4] == ["2     if (x) {", "3         y();", "4     }"]
        k.send(CTRL_SLASH)
        k.send(k.CTRL("z"))                      # one undo step
        assert k.lines()[2] == "3         y();", k.lines()[2]
        k.send(k.CTRL("s"))
    assert read(d, "t.c") == "int a;\n    if (x) {\n        y();\n    }\n"


@test
def toggle_comment_keeps_the_cursor_on_its_text(d):
    write(d, "t.c", "x;\nlonger_line(1);\n")
    with Kilo(["t.c"], cwd=d) as k:
        k.keys(k.DOWN, k.END)                    # after "longer_line(1);"
        k.send("\x1b[1;2A")                      # select up into "x;"
        k.send(CTRL_SLASH)
        assert k.lines()[1] == "2 // longer_line(1);"
        assert k.lines()[-2].endswith("1/2 | col 6"), k.lines()[-2]  # still after "x;"
        k.keys(k.ESC, k.DOWN, k.END)
        k.send(CTRL_SLASH)
        k.send("!")
        assert k.lines()[1] == "2 longer_line(1);!", k.lines()[1]


@test
def toggle_comment_per_language(d):
    write(d, "a.py", "x = 1\n")
    write(d, "b.html", "<p>hi</p>\n")
    write(d, "c.json", "{}\n")
    with Kilo(["a.py", "b.html", "c.json"], cwd=d) as k:
        k.send(CTRL_SLASH)
        assert k.lines()[0] == "1 # x = 1", k.lines()[0]
        k.send("\x1b2")
        k.send(CTRL_SLASH)
        assert k.lines()[0] == "1 <!-- <p>hi</p> -->", k.lines()[0]
        k.send(CTRL_SLASH)
        assert k.lines()[0] == "1 <p>hi</p>", k.lines()[0]
        k.send("\x1b3")
        k.send(CTRL_SLASH)
        assert "json files have no comments" in k.lines()[-1], k.lines()[-1]


# ----------------------------------------------------------- highlighting ---

def fg(k, y, x):
    return k.screen.buffer[y][x].fg


@test
def python_triple_quoted_strings_span_lines(d):
    write(d, "t.py", 'x = """first\ndef inside\n"""\ndef f(): pass\n')
    with Kilo(["t.py"], cwd=d) as k:
        assert fg(k, 1, 2) == "magenta", fg(k, 1, 2)    # "def" inside: string
        assert fg(k, 3, 2) == "brown", fg(k, 3, 2)      # "def" after: keyword


@test
def js_template_strings_and_go_raw_strings_span_lines(d):
    write(d, "t.js", "let s = `a\nlet b`;\nlet c = 1;\n")
    write(d, "t.go", "x := `C:\\`\nvar y = 1\n")
    with Kilo(["t.js", "t.go"], cwd=d) as k:
        assert fg(k, 1, 2) == "magenta", fg(k, 1, 2)
        assert fg(k, 2, 2) == "brown", fg(k, 2, 2)
        k.send("\x1b2")
        assert fg(k, 1, 2) == "brown", fg(k, 1, 2)      # backslash didn't escape `


# file name, a keyword that starts a line, the line-comment marker
LANGUAGES = [
    ("a.c", "return", "//"), ("a.py", "def", "#"), ("a.js", "function", "//"),
    ("a.ts", "const", "//"), ("a.rs", "fn", "//"), ("a.go", "func", "//"),
    ("a.sh", "if", "#"), ("a.lua", "local", "--"), ("a.rb", "def", "#"),
    ("Makefile", "ifeq", "#"), ("a.f90", "program", "!"),
    ("A.java", "public", "//"), ("a.cs", "namespace", "//"), ("a.kt", "fun", "//"),
    ("a.swift", "func", "//"), ("a.php", "function", "//"), ("a.sql", "select", "--"),
    ("a.yaml", "true", "#"), ("a.toml", "false", "#"), ("Dockerfile", "FROM", "#"),
    ("a.pl", "sub", "#"), ("a.R", "function", "#"), ("a.zig", "const", "//"),
    ("a.hs", "module", "--"), ("a.scala", "def", "//"), ("a.dart", "class", "//"),
    ("a.ex", "defmodule", "#"), ("a.cob", "MOVE", "*>"),
    ("a.pas", "begin", "//"), ("a.adb", "procedure", "--"), ("a.lisp", "defun", ";"),
    ("a.bas", "print", "'"), ("a.fs", "dup", "\\"), ("a.asm", "mov", ";"),
    ("a.s", "mov", "# "),
]


@test
def every_language_highlights_keywords_and_comments(d):
    bad = []
    for name, kw, comment in LANGUAGES:
        write(d, name, "%s x\n%s note\n" % (kw, comment))
        with Kilo([name], cwd=d, cols=60, rows=6) as k:
            got = (fg(k, 0, 2), fg(k, 1, 2))
            if got != ("brown", "cyan"):
                bad.append((name, got, k.lines()[-2]))
    assert not bad, bad


@test
def language_detection_details(d):
    os.makedirs(os.path.join(d, "my.config"))
    write(d, "my.config/x.c", "int x;\n")
    write(d, "script", "#!/usr/bin/env python3\nimport os\n")
    write(d, "q.sql", "SELECT 1;\n")
    write(d, "B.java", "int x;\n")
    with Kilo(["my.config/x.c", "script", "q.sql", "B.java"], cwd=d, cols=70) as k:
        assert " c | " in k.lines()[-2], k.lines()[-2]      # not fooled by ".config"
        k.send("\x1b2")
        assert "python" in k.lines()[-2] and fg(k, 1, 2) == "brown"
        k.send("\x1b3")
        assert fg(k, 0, 2) == "brown"                        # SQL in capitals
        k.send("\x1b4")
        assert fg(k, 0, 2) == "green"                        # a Java type


@test
def cobol_fixed_and_free_format(d):
    write(d, "HELLO.CBL",
          "000100 IDENTIFICATION DIVISION.\n"
          "000200* A FIXED-FORMAT COMMENT LINE\n"
          "000300 WORKING-STORAGE SECTION.\n"
          "000400 01  MY-DATA        PIC X(20) VALUE 'Hi'.\n"
          "000500     MOVE 1 TO WS-COUNT.  *> inline comment\n"
          "000600     display my-data\n")

    with Kilo(["HELLO.CBL"], cwd=d, cols=80, rows=10) as k:
        def at(y, word):
            return k.screen.buffer[y][k.screen.display[y].index(word)].fg
        assert "cobol" in k.lines()[-2], k.lines()[-2]
        assert at(0, "IDENTIFICATION") == "brown"
        assert at(1, "000200") == "cyan" and at(1, "COMMENT") == "cyan"
        assert at(2, "WORKING-STORAGE") == "brown"       # hyphenated keyword
        assert at(3, "MY-DATA") == "default"             # not "DATA" the keyword
        assert at(3, "PIC") == "green" and at(3, "'Hi'") == "magenta"
        assert at(4, "*>") == "cyan" and at(4, "WS-COUNT") == "default"
        assert at(5, "display") == "brown"               # any case
        # Ctrl-/ on fixed-format lines: "*>" goes after the sequence number
        # and indicator columns, lined up with the code
        k.keys(k.DOWN, k.DOWN, k.DOWN, k.DOWN, "\x1b[1;2B", "\x1b[1;2B")
        k.send("\x1f")
        assert k.lines()[4] == "5 000500     *> MOVE 1 TO WS-COUNT.  *> inline comment", k.lines()[4]
        assert k.lines()[5] == "6 000600     *> display my-data", k.lines()[5]
        assert at(4, "*> MOVE") == "cyan"
        k.send("\x1f")
        assert k.lines()[4] == "5 000500     MOVE 1 TO WS-COUNT.  *> inline comment", k.lines()[4]
    write(d, "free.cob", "IDENTIFICATION DIVISION.\n    display 'x'.\n")
    with Kilo(["free.cob"], cwd=d, cols=80, rows=10) as k:
        k.send("\x1f")                                   # free format: column 1
        assert k.lines()[0] == "1 *> IDENTIFICATION DIVISION.", k.lines()[0]


OLD_PROGRAMS = {
    "hello.pas": "program Hello; { a brace\n  comment } (* a paren\n  comment *)\n"
                 "var s: string = 'C:\\path'; // line comment\nBEGIN writeln(s); end.\n",
    "hello.adb": "procedure Hello is   -- comment\n   C : Character := 'x';\n"
                 "   N : Natural := S'Length;\nbegin Put_Line (\"Hi \\ there\"); end Hello;\n",
    "hello.lisp": "(defun greet (name) ; comment\n  (format t \"Hi ~a\" name))\n"
                  "#| block\ncomment |# (define-syntax my-if 'sym)\n",
    "hello.bas": "10 PRINT \"HELLO\" ' comment\n20 REM a remark\n"
                 "30 LET REMAINDER = 5: rem lower case\n40 GOTO 10\n",
    "hello.fs": ": square ( n -- n*n ) dup * ; \\ comment\n.\" hello\" cr 2dup \\foo\n",
    "hello.asm": "section .text  ; comment\n    mov rax, 60\n    xor EDI, edi\n",
    "hello.s": "    .globl main  # comment\nmain: mov x0, #1   // arm comment\n"
               "    /* block */ ret\n",
}

# (file, line, text, which occurrence, colour)
OLD_CHECKS = [
    ("hello.pas", 1, "(*", 0, "cyan"), ("hello.pas", 2, "comment *)", 0, "cyan"),
    ("hello.pas", 3, "'C", 0, "magenta"), ("hello.pas", 3, "// line", 0, "cyan"),
    ("hello.pas", 4, "BEGIN", 0, "brown"),             # backslash didn't escape '
    ("hello.adb", 1, "'x'", 0, "magenta"), ("hello.adb", 2, "Length", 0, "default"),
    ("hello.adb", 3, "end", 0, "brown"),                # "\" didn't escape "
    ("hello.lisp", 3, "define-syntax", 0, "brown"), ("hello.lisp", 3, "comment", 0, "cyan"),
    ("hello.lisp", 3, "sym", 0, "default"),             # 'sym is not a string
    ("hello.bas", 1, "REM", 0, "cyan"), ("hello.bas", 2, "REMAINDER", 0, "default"),
    ("hello.bas", 2, "rem lower", 0, "cyan"), ("hello.bas", 0, "' comment", 0, "cyan"),
    ("hello.fs", 0, ":", 0, "brown"), ("hello.fs", 0, "( n", 0, "cyan"),
    ("hello.fs", 0, "*", 1, "brown"), ("hello.fs", 0, ";", 0, "brown"),
    ("hello.fs", 1, "\" hello", 0, "magenta"), ("hello.fs", 1, "2dup", 0, "brown"),
    ("hello.fs", 1, "\\foo", 0, "default"),
    ("hello.asm", 1, "rax", 0, "green"), ("hello.asm", 2, "EDI", 0, "green"),
    ("hello.s", 0, "# comment", 0, "cyan"), ("hello.s", 1, "#1", 0, "default"),
    ("hello.s", 1, "// arm", 0, "cyan"), ("hello.s", 2, "ret", 0, "brown"),
]


@test
def old_languages_details(d):
    for name, text in OLD_PROGRAMS.items():
        write(d, name, text)
    bad = []
    for name in OLD_PROGRAMS:
        with Kilo([name], cwd=d, cols=70, rows=10) as k:
            for f, y, text, n, colour in OLD_CHECKS:
                if f != name:
                    continue
                line = k.screen.display[y]
                x = -1
                for _ in range(n + 1):
                    x = line.find(text, x + 1)
                got = k.screen.buffer[y][x].fg if x >= 0 else "missing"
                if got != colour:
                    bad.append((f, y, text, got, colour))
    assert not bad, bad


@test
def basic_comment_toggle(d):
    write(d, "t.bas", "PRINT 1\n")
    with Kilo(["t.bas"], cwd=d) as k:
        k.send("\x1f")
        assert k.lines()[0] == "1 ' PRINT 1", k.lines()[0]


# ---------------------------------------------------------------- themes ---

@test
def themes_and_colour_overrides(d):
    write(d, "t.c", "int x;\nreturn 0;\n")
    write(d, ".kilorc", "theme = night\n")
    with Kilo(["t.c"], cwd=d) as k:
        assert fg(k, 0, 2) == "5fd7ff", fg(k, 0, 2)     # type: 256-colour 81
        assert fg(k, 1, 2) == "ff5f87", fg(k, 1, 2)     # keyword: 204
    write(d, ".kilorc", "color-keyword = bold #00ff00\ntheme = paper\n")
    with Kilo(["t.c"], cwd=d) as k:
        cell = k.screen.buffer[1][2]
        assert cell.fg == "00ff00" and cell.bold, (cell.fg, cell.bold)
        assert fg(k, 0, 2) == "005faf", fg(k, 0, 2)     # paper's type colour
    write(d, ".kilorc", "theme = neon\ncolor-comment = sparkly\n")
    with Kilo(["t.c"], cwd=d) as k:
        assert "can't use color-comment = sparkly" in k.lines()[-1], k.lines()[-1]


# ------------------------------------------------------------ whitespace ---

@test
def show_whitespace(d):
    write(d, ".kilorc", "show-whitespace = yes\n")
    write(d, "w.txt", "a\tb  \n")
    with Kilo(["w.txt"], cwd=d) as k:
        assert k.lines()[0] == "1 a\u2192      b\u00b7\u00b7", repr(k.lines()[0])


@test
def trim_trailing_whitespace_on_save(d):
    write(d, ".kilorc", "trim-trailing-whitespace = yes\n")
    write(d, "w.txt", "x  \ny\t\nz\n")
    with Kilo(["w.txt"], cwd=d) as k:
        k.send(k.CTRL("s"))
        assert "trimmed 2 lines" in k.lines()[-1], k.lines()[-1]
        assert read(d, "w.txt") == "x\ny\nz\n"
        k.send(k.CTRL("z"))
        assert "(modified)" in k.lines()[-2]


# ------------------------------------------------------------ file picker ---

CTRL_O = "\x0f"


def make_tree(d):
    os.makedirs(os.path.join(d, "src"))
    for name in ["main.c", "notes.md", ".hidden", "src/keys.c", "src/kilo.h"]:
        write(d, name, name + "\n")


def selected_label(k):
    for y in range(2, k.rows - 1):
        if k.screen.buffer[y][4].reverse:
            return k.lines()[y].strip()
    return None


@test
def picker_lists_recent_files_then_the_folder(d):
    make_tree(d)
    with Kilo(["notes.md"], cwd=d) as k:     # opening it makes it recent
        pass
    with Kilo(["main.c"], cwd=d) as k:
        k.send(CTRL_O)
        lines = [l.strip() for l in k.lines()]
        assert lines[0] == "Open a file", lines[0]
        assert lines[2:5] == ["Recent files", "main.c", "notes.md"], lines
        # the folder (the tests' home folder, hence "~/"), without the two
        # recent files again, and without hidden files
        assert lines[5:9] == ["~/", "../", "src/", ""], lines
        assert ".hidden" not in lines, lines
        assert selected_label(k) == "main.c"
        k.send(".")                                  # a dot shows hidden files
        assert ".hidden" in [l.strip() for l in k.lines()]
        k.send(k.ESC)
        assert k.lines()[0] == "1 main.c", k.lines()[0]   # cancelled


@test
def picker_filters_and_moves_into_folders(d):
    make_tree(d)
    with Kilo([], cwd=d) as k:
        k.send(CTRL_O)
        k.send("sr")
        assert selected_label(k) == "src/"
        k.send(k.TAB)                                # complete the folder
        assert k.lines()[1].strip() == "> src/", k.lines()[1]
        k.send("kh")                                 # letters in order
        assert selected_label(k) == "kilo.h", selected_label(k)
        k.send(k.ENTER)
        assert k.lines()[0] == "1 src/kilo.h", k.lines()[0]
        assert not k.lines()[-2].startswith("[")     # reused the empty buffer
        k.send(CTRL_O)
        k.send("src/")
        k.send(k.UP)                                 # onto "../"
        assert selected_label(k) == "../"
        k.send(k.ENTER)
        assert k.lines()[1].strip() == "> src/../", k.lines()[1]
        k.send("main" + k.ENTER)
        assert k.lines()[0] == "1 main.c", k.lines()[0]
        assert k.lines()[-2].startswith("[2/2]"), k.lines()[-2]


@test
def picker_creates_new_files(d):
    make_tree(d)
    with Kilo(["notes.md"], cwd=d) as k:
        k.send(CTRL_O)
        k.send("fresh.txt")
        assert selected_label(k) == "+ new file: fresh.txt"
        k.send(k.ENTER)
        k.send("hello")
        k.send(k.CTRL("s"))
        k.send(CTRL_O)
        k.send("main")                               # main.c matches...
        assert selected_label(k) == "main.c"
        k.send(k.UP)                                 # ...but Up picks "new"
        assert selected_label(k) == "+ new file: main"
        k.send(k.ENTER)
        assert "main - 0 lines" in k.lines()[-2], k.lines()[-2]
    assert read(d, "fresh.txt") == "hello\n"


@test
def picker_mouse_click_opens(d):
    make_tree(d)
    with Kilo([], cwd=d) as k:
        k.send(CTRL_O)
        y = [l.strip() for l in k.lines()].index("notes.md")
        k.send("\x1b[<0;6;%dM\x1b[<0;6;%dm" % (y + 1, y + 1))
        assert k.lines()[0] == "1 notes.md", k.lines()[0]


@test
def folder_argument_opens_the_picker_there(d):
    make_tree(d)
    with Kilo(["src"], cwd=d) as k:
        assert k.lines()[1].strip() == "> src/", k.lines()[1]
        assert selected_label(k) == "keys.c"
        k.send(k.ENTER)
        assert k.lines()[0] == "1 src/keys.c", k.lines()[0]


@test
def recent_files_can_be_turned_off_and_skip_missing_files(d):
    make_tree(d)
    write(d, "gone.txt", "x\n")
    with Kilo(["gone.txt"], cwd=d) as k:
        pass
    os.unlink(os.path.join(d, "gone.txt"))
    with Kilo(["main.c"], cwd=d) as k:
        k.send(CTRL_O)
        assert "gone.txt" not in k.screen_text()
    state = os.path.join(d, ".local", "state", "kilo", "recent-files")
    assert "gone.txt" in read(d, state)              # kept, in case it returns
    shutil.rmtree(os.path.join(d, ".local"))
    write(d, ".kilorc", "recent-files = no\n")
    with Kilo(["main.c"], cwd=d) as k:
        k.send(CTRL_O)
        assert "Recent files" not in k.screen_text()
    assert not os.path.exists(state)


# ------------------------------------------------------- search in files ---

ALT_SHIFT_F = "\x1bF"


def make_project(d):
    os.makedirs(os.path.join(d, "src"))
    os.makedirs(os.path.join(d, "node_modules", "x"))
    os.makedirs(os.path.join(d, ".git"))
    write(d, "main.c", "int main(void) {\n    return helper(1);\n}\n")
    write(d, "src/util.c", "// helper functions\nint helper(int x) {\n"
                           "\treturn x + 1;  /* Helper */\n}\n")
    write(d, "node_modules/x/a.js", "helper\n")
    write(d, ".git/config", "helper\n")
    write(d, "blob.bin", b"bin\0helper\n")


def grep_selected(k):
    for y in range(2, k.rows - 1):
        if k.screen.buffer[y][2].reverse:
            return k.lines()[y].strip()
    return None


@test
def search_in_files_lists_matches_by_file(d):
    make_project(d)
    with Kilo(["main.c"], cwd=d, cols=70, rows=14) as k:
        k.send(ALT_SHIFT_F)
        k.send("helper")
        lines = [l.strip() for l in k.lines()]
        assert "4 matches in 2 files" in lines[0], lines[0]
        assert lines[2:8] == ["main.c", "2  return helper(1);", "src/util.c",
                              "1  // helper functions", "2  int helper(int x) {",
                              "3  return x + 1;  /* Helper */"], lines
        assert grep_selected(k) == "2  return helper(1);"
        k.send("zzz")
        assert "(no matches)" in k.screen_text()


@test
def search_in_files_opens_results_and_keeps_its_place(d):
    make_project(d)
    with Kilo(["main.c"], cwd=d, cols=70, rows=14) as k:
        k.send(ALT_SHIFT_F)
        k.send("helper")
        k.keys(k.DOWN, k.DOWN)
        k.send(k.ENTER)
        assert k.lines()[-2].startswith("[2/2] src/util.c"), k.lines()[-2]
        assert k.lines()[-2].endswith("2/4 | col 5"), k.lines()[-2]
        k.send(ALT_SHIFT_F)                         # back to the same place
        k.pump(0.3)
        assert grep_selected(k) == "2  int helper(int x) {", grep_selected(k)
        k.send(k.DOWN)
        k.send(k.ENTER)
        assert k.lines()[-2].endswith("3/4 | col 27"), k.lines()[-2]   # at "Helper"


@test
def search_in_files_from_ctrl_f_and_smart_case(d):
    make_project(d)
    with Kilo(["main.c"], cwd=d, cols=70, rows=14) as k:
        k.send(k.CTRL("f"))
        k.send("Helper")
        k.send(k.CTRL("f"))                         # Ctrl-F again: all files
        assert k.lines()[1].strip() == "> Helper", k.lines()[1]
        assert "1 match in 1 file" in k.lines()[0], k.lines()[0]   # capitals: exact case
        k.send(k.ESC)
        assert k.lines()[0] == "1 int main(void) {"   # cursor left where it was


@test
def search_in_files_sees_unsaved_changes(d):
    make_project(d)
    with Kilo(["main.c"], cwd=d, cols=70, rows=14) as k:
        k.send("zebra ")
        k.send(ALT_SHIFT_F)
        k.send("zebra")
        assert "1 match in 1 file" in k.lines()[0], k.lines()[0]
        assert k.lines()[3].strip().startswith("1  zebra int main"), k.lines()[3]


# ------------------------------------------------------------ split screen ---

ALT_BACKSLASH = "\x1b\\"
ALT_LEFT, ALT_RIGHT = "\x1b[1;3D", "\x1b[1;3C"
F6 = "\x1b[17~"


def panes(k):
    """The left and right halves of each screen line."""
    w = (k.cols - 1) // 2
    return [(l[:w].rstrip(), l[w + 1:].rstrip()) for l in k.screen.display]


@test
def split_screen_two_files_side_by_side(d):
    write(d, "a.c", "int a;\n")
    write(d, "b.txt", "bee\n")
    with Kilo(["a.c", "b.txt"], cwd=d, cols=61, rows=10) as k:
        k.send(ALT_BACKSLASH)
        assert k.screen.display[0][30] == "\u2502", repr(k.screen.display[0])
        k.send("\x1b2")                          # right pane shows b.txt
        rows = panes(k)
        assert rows[0] == ("1 int a;", "1 bee"), rows[0]
        k.send("X")
        k.send(ALT_LEFT)
        k.send("Y")
        k.send(k.CTRL("s"))
        k.send(F6)
        k.send(k.CTRL("s"))
        k.send(ALT_BACKSLASH)                    # unsplit: the active pane stays
        assert k.lines()[0] == "1 Xbee", k.lines()[0]
        assert "\u2502" not in k.screen.display[0]
    assert read(d, "a.c") == "Yint a;\n"
    assert read(d, "b.txt") == "Xbee\n"


@test
def split_screen_same_file_with_separate_cursors(d):
    write(d, "a.c", "one\ntwo\nthree\n")
    with Kilo(["a.c"], cwd=d, cols=81, rows=10) as k:
        k.send(ALT_BACKSLASH)
        k.keys(k.DOWN, k.DOWN, k.END)
        k.send("!")
        rows = panes(k)
        assert rows[2] == ("3 three!", "3 three!"), rows[2]   # edit shows in both
        assert rows[-2][1].endswith("3/3 | col 7"), rows[-2]
        assert rows[-2][0].endswith("1/3 | col 1"), rows[-2]  # left cursor unmoved
        k.send(ALT_LEFT)
        assert k.cursor() == (0, 2), k.cursor()
        k.keys(k.DOWN, k.DOWN)
        k.send(k.CTRL("k"))                     # delete "three!" and "two" here:
        k.send(k.CTRL("k"))                     # the right pane's cursor was on it
        assert [r[0] for r in panes(k)[:2]] == ["1 one", "  ~"], panes(k)
        k.send(F6)                               # right pane: cursor pulled back in
        k.send("?")
        assert panes(k)[0] == ("1 one", "1 one"), panes(k)
        assert panes(k)[1] == ("2 ?", "2 ?"), panes(k)


@test
def split_screen_mouse_picks_and_scrolls_panes(d):
    write(d, "long.txt", "".join("line %d\n" % i for i in range(1, 41)))
    with Kilo(["long.txt"], cwd=d, cols=61, rows=10) as k:
        k.send(ALT_BACKSLASH)                    # right pane active
        k.send("\x1b[<0;6;3M\x1b[<0;6;3m")      # click the left pane, row 3
        assert k.cursor() == (2, 5), k.cursor()
        assert panes(k)[-2][0].endswith("3/40 | col 3"), panes(k)[-2]
        k.send("\x1b[<65;40;3M")                 # wheel over the right pane
        assert panes(k)[0][1].startswith(" 4 line 4"), panes(k)[0]
        assert panes(k)[0][0].startswith(" 1 line 1")  # the left didn't move
        assert k.cursor() == (2, 5), k.cursor()          # and kept the focus


@test
def split_screen_closing_a_buffer(d):
    write(d, "a.c", "int a;\n")
    write(d, "b.txt", "bee\n")
    with Kilo(["a.c", "b.txt"], cwd=d, cols=61, rows=10) as k:
        k.send(ALT_BACKSLASH)
        k.send("\x1b2")
        k.send(k.CTRL("w"))                      # close b.txt in the right pane
        rows = panes(k)
        assert rows[0] == ("1 int a;", "1 int a;"), rows[0]
        k.send(ALT_LEFT)
        k.send("Z")
        assert panes(k)[0] == ("1 Zint a;", "1 Zint a;"), panes(k)[0]


# ------------------------------------------------------- Emacs-ish extras ---

CTRL_P, CTRL_T = "\x10", "\x14"
ALT_V, ALT_Q = "\x1bv", "\x1bq"
ALT_U, ALT_L, ALT_C = "\x1bu", "\x1bl", "\x1bc"
ALT_COMMA, ALT_DOT = "\x1b,", "\x1b."
SHIFT_END = "\x1b[1;2F"


@test
def word_completion_cycles_nearest_first(d):
    write(d, "c.txt", "alpha alphabet alpine\nal\nalmond\n")
    with Kilo(["c.txt"], cwd=d) as k:
        k.keys(k.DOWN, k.END)
        got = []
        for _ in range(5):
            k.send(CTRL_P)
            got.append(k.lines()[1][2:])
        # earlier words nearest first, then later ones, then back to "al"
        assert got == ["alpine", "alphabet", "alpha", "almond", "al"], got
        k.send(CTRL_P)
        k.send(CTRL_P)
        k.send(k.CTRL("z"))                       # one undo for the lot
        assert k.lines()[1] == "2 al", k.lines()[1]
        k.keys(k.HOME)
        k.send(CTRL_P)
        assert "completes the word before the cursor" in k.lines()[-1]


@test
def word_completion_uses_other_buffers(d):
    write(d, "a.txt", "configuration\n")
    write(d, "b.txt", "conf\n")
    with Kilo(["a.txt", "b.txt"], cwd=d) as k:
        k.send("\x1b2")
        k.send(k.END)
        k.send(CTRL_P)
        assert k.lines()[0] == "1 configuration", k.lines()[0]


@test
def clipboard_history_with_alt_v(d):
    write(d, "v.txt", "one\ntwo\nthree\n\n")
    with Kilo(["v.txt"], cwd=d) as k:
        for _ in range(3):                         # copy each line in turn
            k.keys(k.HOME, SHIFT_END, k.CTRL("c"), k.DOWN)
        k.send(k.CTRL("v"))
        assert k.lines()[3] == "4 three", k.lines()[3]
        k.send(ALT_V)
        assert k.lines()[3] == "4 two", k.lines()[3]
        k.send(ALT_V)
        assert k.lines()[3] == "4 one", k.lines()[3]
        k.send(ALT_V)                              # round to the newest again
        assert k.lines()[3] == "4 three", k.lines()[3]
        k.send(k.CTRL("z"))                        # undoes the paste
        assert k.lines()[3] == "4", k.lines()[3]
        k.send("x")
        k.send(ALT_V)                              # only straight after a paste
        assert "right after a paste" in k.lines()[-1]
        k.keys(k.UP, k.HOME, SHIFT_END)            # paste over a selection...
        k.send(k.CTRL("v"))
        k.send(ALT_V)                              # ...and swap: still replaces it
        assert k.lines()[2] == "3 two", k.lines()[2]


@test
def change_case_and_transpose(d):
    write(d, "t.txt", "hello world\nteh \u00e9a\n")
    with Kilo(["t.txt"], cwd=d) as k:
        k.send(ALT_U)
        assert k.lines()[0] == "1 HELLO world" and k.cursor() == (0, 7)
        k.send(ALT_C)
        assert k.lines()[0] == "1 HELLO World", k.lines()[0]
        k.keys(k.HOME, SHIFT_END)
        k.send(ALT_L)                              # the selection
        assert k.lines()[0] == "1 hello world", k.lines()[0]
        k.keys(k.ESC, k.DOWN, k.HOME, k.RIGHT, k.RIGHT)
        k.send(CTRL_T)
        assert k.lines()[1] == "2 the \u00e9a", k.lines()[1]
        k.send(k.END)
        k.send(CTRL_T)                             # at the end: the last two
        assert k.lines()[1] == "2 the a\u00e9", k.lines()[1]
        k.keys(k.HOME)
        k.send(ALT_U)
        k.send(ALT_U)
        assert k.lines()[1] == "2 THE A\u00c9", k.lines()[1]


@test
def rewrap_comments_and_text(d):
    write(d, ".kilorc", "wrap-column = 30\n")
    write(d, "p.py", "    # This is a long comment that goes on and on past the wrap\n"
                     "    # column. And a second line.\n\nx = 1\n")
    write(d, "n.md", "- a list item that is long enough to need wrapping here\n"
                     "- the next item\n")
    with Kilo(["p.py", "n.md"], cwd=d, cols=80) as k:
        k.send(ALT_Q)
        lines = [l[2:] for l in k.lines()[:6]]
        assert lines == ["    # This is a long comment", "    # that goes on and on past",
                         "    # the wrap column. And a", "    # second line.", "",
                         "x = 1"], lines
        k.keys(k.DOWN, k.DOWN, k.DOWN, k.DOWN, k.DOWN)
        k.send(ALT_Q)                              # code: refused
        assert "looks like code" in k.lines()[-1], k.lines()[-1]
        k.send("\x1b2")
        k.send(ALT_Q)
        assert [l[2:] for l in k.lines()[:3]] == [
            "- a list item that is long", "  enough to need wrapping here",
            "- the next item"], k.lines()[:3]           # exactly 30 columns fits
        k.send(k.CTRL("z"))                        # one undo step
        k.send(k.CTRL("s"))
    assert read(d, "n.md").startswith("- a list item that is long enough to need "
                                      "wrapping here\n")


@test
def jump_back_and_forward(d):
    write(d, "n.txt", "".join("line %d\n" % i for i in range(1, 101)))
    write(d, "o.txt", "other\n")
    with Kilo(["n.txt"], cwd=d) as k:
        where = lambda: k.lines()[-2].split("|")[-2].strip()
        k.send(k.CTRL("g"))
        k.send("80\r")
        k.send(k.CTRL("f"))
        k.send("line 40$\r")
        k.send(k.CTRL("o"))
        k.send("o.txt\r")
        assert k.lines()[-2].startswith("[2/2] o.txt"), k.lines()[-2]
        k.send(ALT_COMMA)
        assert k.lines()[-2].startswith("[1/2] n.txt") and where() == "40/100"
        k.send(ALT_COMMA)
        assert where() == "80/100", where()
        k.send(ALT_COMMA)
        assert where() == "1/100", where()
        k.send(ALT_COMMA)
        assert "No earlier place" in k.lines()[-1]
        k.keys(ALT_DOT, ALT_DOT)
        assert where() == "40/100", where()
        k.send(ALT_DOT)
        assert k.lines()[-2].startswith("[2/2] o.txt"), k.lines()[-2]


@test
def save_place_reopens_where_you_were(d):
    write(d, "n.txt", "".join("line %d\n" % i for i in range(1, 101)))
    with Kilo(["n.txt"], cwd=d) as k:
        k.send(k.CTRL("g"))
        k.send("70\r")
        k.keys(k.RIGHT, k.RIGHT)
        k.send(k.CTRL("q"))
    with Kilo(["n.txt"], cwd=d) as k:
        assert k.lines()[-2].endswith("70/100 | col 3"), k.lines()[-2]
        assert "line 70" in k.screen_text()
    write(d, ".kilorc", "save-place = no\n")
    with Kilo(["n.txt"], cwd=d) as k:
        assert k.lines()[-2].endswith("1/100 | col 1"), k.lines()[-2]


# ---------------------------------------------------------- robustness ---

@test
def random_keys_do_not_crash(d):
    import random
    rng = random.Random(1234)
    write(d, "f.c", "int main() {\n\treturn 0; // é 日本\n}\n/* comment\n")
    keys = ["a", "Z", " ", "(", "\"", "é", "日", "😀", "\t", "\r", "\x7f",
            "\x1b[3~", "\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D", "\x1b[H",
            "\x1b[F", "\x1b[5~", "\x1b[6~", "\x1b[1;2C", "\x1b[1;2B",
            "\x1b[1;3A", "\x1b[1;3B", "\x1b[Z", "\x1a", "\x12", "\x04",
            "\x0b", "\x03", "\x18", "\x16", "\x00", "\x1b",
            "\x1b[200~x\r\n\ty日\x1b[201~", "\x1b[<0;5;3M", "\x1b[<0;5;3m",
            "\x1b[<65;5;3M", "\x1b[<64;5;3M", "\x1b[<32;9;4M",
            CTRL_LEFT, CTRL_RIGHT, CTRL_SHIFT_RIGHT, CTRL_HOME, CTRL_END,
            CTRL_DEL, CTRL_BS, ALT_BS, F1, "\x1b[6~", CTRL_SLASH, "`", '"""',
            CTRL_O, "\x15", "\x17", ALT_SHIFT_F, ALT_BACKSLASH, ALT_LEFT,
            ALT_RIGHT, F6, "\x1b2", "\x0e", "\x17", "\x1b[15~", CTRL_P, CTRL_T,
            ALT_V, ALT_Q, ALT_U, ALT_L, ALT_C, ALT_COMMA, ALT_DOT, "\x07",
            "\x1bOR", "\x1bOS", "\x1bOS", "\x1b[1;2S", "\x1b[19~", "\x1b[19;2~", "\x1b|", "\x1b[1;4A", "\x1b[1;4B",
            "\x1b[1;4C", "\x1b[1;4D", "\x1b[<8;6;3M", "\x1b[<40;9;5M", "\x1bx"]
    with Kilo(["f.c"], cwd=d, cols=30, rows=8) as k:
        for i in range(400):
            k.send(rng.choice(keys), wait=0.005, sync=False)
            if i % 100 == 99:
                k.resize(rng.randint(20, 60), rng.randint(5, 15))
        k.pump(0.3)
        assert k.alive(), "kilo exited"
        k.send(k.CTRL("s"))
        assert k.alive()


@test
def search_starts_at_the_cursor_and_wraps(d):
    write(d, "s.txt", "cat one\ndog\ncat two\ndog\ncat three\n")
    with Kilo(["s.txt"], cwd=d) as k:
        k.keys(k.DOWN, k.DOWN, k.DOWN)
        k.send(k.CTRL("f"))
        k.send("cat\r")
        assert k.cursor() == (4, 2), k.cursor()      # the next one, not the first
        k.send(k.END)
        k.send(k.CTRL("f"))
        k.send("cat\r")
        assert k.cursor() == (0, 2), k.cursor()      # none below: from the top


# ---------------------------------------------------------------- macros ---

F3 = "\x1bOR"
F4 = "\x1bOS"
SHIFT_F4 = "\x1b[1;2S"
SHIFT_DOWN = "\x1b[1;2B"


@test
def macro_records_and_plays(d):
    write(d, "m.txt", "alpha one\nbeta two\ngamma three\ndelta four\n")
    with Kilo(["m.txt"], cwd=d) as k:
        k.send(F3)
        assert "REC" in k.lines()[-2], k.lines()[-2]
        # wrap the first word in stars, then go to the next line
        k.keys(k.HOME, '*', k.END, '*', k.DOWN, k.HOME)
        k.send(F3)
        assert "REC" not in k.lines()[-2]
        assert "6 keys" in k.lines()[-1], k.lines()[-1]
        k.send(F4)
        assert k.lines()[1] == '2 *beta two*', k.lines()[1]
        k.send(SHIFT_F4)
        k.send("2\r")
        assert [l[2:] for l in k.lines()[:4]] == [
            '*alpha one*', '*beta two*', '*gamma three*', '*delta four*'], k.lines()[:4]
        k.send(k.CTRL("z"))                        # both plays in one step
        assert [l[2:] for l in k.lines()[:4]] == [
            '*alpha one*', '*beta two*', 'gamma three', 'delta four'], k.lines()[:4]
        assert "macro" in k.lines()[-1], k.lines()[-1]
        k.send(k.CTRL("r"))                        # and redone in one
        assert k.lines()[3] == '4 *delta four*', k.lines()[3]


@test
def macro_plays_on_each_selected_line(d):
    write(d, "m.txt", "one\ntwo\nthree\nfour\nfive\n")
    with Kilo(["m.txt"], cwd=d) as k:
        # record: duplicate-ish edit that adds a line, to check line tracking
        k.send(F3)
        k.keys(k.END, "\r", "-")
        k.send(F4)                                 # F4 also stops recording
        assert [l[2:] for l in k.lines()[:3]] == ["one", "-", "two"], k.lines()[:3]
        k.keys(k.DOWN, k.HOME, SHIFT_DOWN, SHIFT_DOWN)   # select "two" and "three"
        k.send(F4)
        assert "2 lines" in k.lines()[-1], k.lines()[-1]
        k.send(k.CTRL("s"))
    assert read(d, "m.txt") == "one\n-\ntwo\n-\nthree\n-\nfour\nfive\n", read(d, "m.txt")


@test
def macro_keeps_esc_apart_and_works_in_prompts(d):
    write(d, "m.txt", "x foo y\nfoo\nfoo\n")
    with Kilo(["m.txt"], cwd=d) as k:
        k.send(F3)
        k.send(k.CTRL("f"))
        k.send("foo")
        k.send("\r")
        k.send("\x1b")                           # Esc on its own...
        k.send("j")                                # ...then a plain "j", not Alt-J
        k.send(k.END)
        k.send(F3)
        assert k.lines()[0].startswith("1 x jfoo"), k.lines()[0]
        k.send(F4)
        k.send(F4)
        assert [l[2:] for l in k.lines()[:3]] == ["x jfoo y", "jfoo", "jfoo"], k.lines()[:3]


# --------------------------------------------------------------- compile ---

F7 = "\x1b[18~"
F8 = "\x1b[19~"
SHIFT_F8 = "\x1b[19;2~"


@test
def compile_lists_errors_and_jumps_to_them(d):
    write(d, "a.c", "int main(void) {\n    return x;\n}\n")
    write(d, "b.py", "import os\n\nos.boom()\n")
    os.makedirs(os.path.join(d, "sub"))
    write(d, "sub/c.h", "one\ntwo\nthree\n")
    write(d, "build.sh",
          "echo 'cc -o a a.c'\n"
          "echo 'a.c:2:12: error: \x27x\x27 undeclared'\n"
          "echo 'a.c:1:5: note: in main'\n"
          "echo \"make: Entering directory '$PWD/sub'\"\n"
          "echo 'c.h:3: warning: something odd'\n"
          "echo \"make: Leaving directory '$PWD/sub'\"\n"
          "echo '  File \"b.py\", line 3, in <module>'\n"
          "exit 2\n", 0o755)
    with Kilo(["a.c"], cwd=d, cols=80, rows=14) as k:
        k.send(F7)
        assert "type a command" in k.lines()[0], k.lines()[0]
        k.send("./build.sh\r")
        assert k.wait_until(lambda: "failed (exit 2)" in k.lines()[0]), k.screen_text()
        assert "2 errors, 1 warning" in k.lines()[0], k.lines()[0]
        k.send("\r")                              # the first error is chosen
        assert k.cursor()[0] == 1 and k.lines()[1].startswith("2 "), k.screen_text()
        assert "1/3 a.c:2: error:" in k.lines()[-1], k.lines()[-1]
        k.send(F8)                                 # skips the note, into sub/
        assert "2/3 sub/c.h:3: warning" in k.lines()[-1], k.lines()[-1]
        assert k.lines()[2].startswith("3 three"), k.screen_text()
        k.send(F8)
        assert "3/3 b.py:3:" in k.lines()[-1], k.lines()[-1]
        k.send(F8)                                 # round to the first again
        assert "1/3 a.c:2:" in k.lines()[-1], k.lines()[-1]
        k.send(SHIFT_F8)
        assert "3/3 b.py:3:" in k.lines()[-1], k.lines()[-1]


@test
def compile_saves_first_runs_again_and_stops(d):
    write(d, ".kilorc", "compile-command = cat t.txt; exit 0\n")
    write(d, "t.txt", "old\n")
    with Kilo(["t.txt"], cwd=d, cols=80) as k:
        k.send("new ")
        k.send(F7)
        assert "$ cat t.txt; exit 0" in k.lines()[1], k.lines()[1]
        k.send("\r")
        assert k.wait_until(lambda: "finished OK" in k.lines()[0]), k.screen_text()
        assert "new old" in k.screen_text(), k.screen_text()    # saved first
        assert "0 errors" in k.lines()[0]
        k.send("\x1b")
        k.send(F8)
        assert "no errors" in k.lines()[-1], k.lines()[-1]
        k.send(F7)                                 # runs straight away now
        assert k.wait_until(lambda: "finished OK" in k.lines()[0]), k.screen_text()
        k.send(k.CTRL("u"))
        k.send("echo start; sleep 30\r")
        assert k.wait_until(lambda: "start" in k.screen_text()), k.screen_text()
        assert "running" in k.lines()[0], k.lines()[0]
        t0 = time.time()
        k.send("\x1b")                           # Esc stops it
        assert k.wait_until(lambda: "stopped" in k.lines()[0], 3), k.lines()[0]
        assert time.time() - t0 < 3
        k.send("\x1b")
        assert k.lines()[0].startswith("1 new old"), k.lines()[0]


# ---------------------------------------------------------------- filter ---

ALT_PIPE = "\x1b|"


@test
def filter_selection_and_file_through_commands(d):
    write(d, "f.txt", "head\npear\napple\npear\nfig\ntail \u00e9t\u00e9\n")
    with Kilo(["f.txt"], cwd=d, cols=80) as k:
        k.keys(k.DOWN, SHIFT_DOWN, SHIFT_DOWN, SHIFT_DOWN, SHIFT_DOWN)   # 4 whole lines
        k.send(ALT_PIPE)
        assert "Filter the selection" in k.lines()[-1], k.lines()[-1]
        k.send("sort\r")
        assert [l[2:] for l in k.lines()[:6]] == ["head", "apple", "fig", "pear", "pear",
                                                  "tail \u00e9t\u00e9"], k.lines()[:6]
        assert "4 lines out" in k.lines()[-1], k.lines()[-1]
        k.send(ALT_PIPE)                           # still selected: chain another
        assert "(Enter: sort)" in k.lines()[-1], k.lines()[-1]
        k.send("uniq\r")
        assert [l[2:] for l in k.lines()[:5]] == ["head", "apple", "fig", "pear",
                                                  "tail \u00e9t\u00e9"], k.lines()[:5]
        k.send(k.ESC)
        # part of a line: no newline added or lost
        k.keys(CTRL_HOME, k.RIGHT, SHIFT_END)
        k.send(ALT_PIPE)
        k.send("tr a-z A-Z\r")
        assert k.lines()[0] == "1 hEAD", k.lines()[0]
        # a failing command changes nothing and says why
        k.send(ALT_PIPE)
        k.send("echo oops >&2; exit 3\r")
        assert "oops (exit 3) -- nothing changed" in k.lines()[-1], k.lines()[-1]
        # the whole file; the cursor stays on its line
        k.keys(k.ESC, CTRL_END, k.UP)
        k.send(ALT_PIPE)
        assert "Filter the whole file" in k.lines()[-1], k.lines()[-1]
        k.send("tac\r")
        assert [l[2:] for l in k.lines()[:5]] == ["tail \u00e9t\u00e9", "pear", "fig",
                                                  "apple", "hEAD"], k.lines()[:5]
        assert k.cursor()[0] == 3, k.cursor()
        k.send(k.CTRL("z"))                        # one step each
        k.send(k.CTRL("z"))
        k.send(k.CTRL("s"))
    assert read(d, "f.txt") == "head\napple\nfig\npear\ntail \u00e9t\u00e9\n", read(d, "f.txt")


@test
def filter_can_be_stopped_and_empty_output_works(d):
    write(d, "f.txt", "a\nb\n")
    with Kilo(["f.txt"], cwd=d, cols=80) as k:
        k.send(ALT_PIPE)
        k.send("sleep 30\r", sync=False)
        time.sleep(0.5)
        t0 = time.time()
        k.send("\x1b")
        assert "Stopped -- nothing changed" in k.lines()[-1], k.lines()[-1]
        assert time.time() - t0 < 3
        k.send(ALT_PIPE)
        k.send("true\r")                          # no output: an empty file
        assert k.lines()[0].strip() in ("", "1", "~"), k.lines()[0]
        k.send(k.CTRL("s"))
    assert read(d, "f.txt") == "", repr(read(d, "f.txt"))


# ----------------------------------------------------------------- block ---

AS_UP, AS_DOWN, AS_RIGHT, AS_LEFT = "\x1b[1;4A", "\x1b[1;4B", "\x1b[1;4C", "\x1b[1;4D"


@test
def block_typing_and_deleting_on_many_lines(d):
    write(d, "b.txt", "x = 1\nyy = 2\nz\n\u65e5\u672c = 3\n")
    with Kilo(["b.txt"], cwd=d, cols=60) as k:
        # a thin block in column 0 over all four lines: comment them out
        k.keys(AS_DOWN, AS_DOWN, AS_DOWN)
        assert "BLOCK 4x0" in k.lines()[-2], k.lines()[-2]
        k.keys("#", " ")
        assert [l[2:] for l in k.lines()[:4]] == [
            "# x = 1", "# yy = 2", "# z", "# \u65e5\u672c = 3"], k.lines()[:4]
        k.keys(k.BS, k.BS)                         # and back out again
        assert [l[2:] for l in k.lines()[:4]] == [
            "x = 1", "yy = 2", "z", "\u65e5\u672c = 3"], k.lines()[:4]
        k.send(k.ESC)
        assert "BLOCK" not in k.lines()[-2]
        # a block from column 4 past the end of short lines: typing pads them
        k.keys(CTRL_HOME, k.RIGHT, k.RIGHT, k.RIGHT, k.RIGHT)
        k.keys(AS_DOWN, AS_DOWN, AS_DOWN, AS_RIGHT, AS_RIGHT)
        assert "BLOCK 4x2" in k.lines()[-2], k.lines()[-2]
        k.send("|")
        assert [l[2:] for l in k.lines()[:4]] == [
            "x = |", "yy =|", "z   |", "\u65e5\u672c| 3"], k.lines()[:4]
        k.send(k.ESC)
        k.send(k.CTRL("z"))                        # one undo for the lot
        k.send(k.CTRL("s"))
    assert read(d, "b.txt") == "x = 1\nyy = 2\nz\n\u65e5\u672c = 3\n", read(d, "b.txt")


@test
def block_copy_cut_and_paste(d):
    write(d, "b.txt", "ab12cd\nef34gh\nij56kl\n\tx\n")
    with Kilo(["b.txt"], cwd=d, cols=60) as k:
        k.keys(k.RIGHT, k.RIGHT)
        k.keys(AS_DOWN, AS_DOWN, AS_RIGHT, AS_RIGHT)
        k.send(k.CTRL("x"))                        # cut the digits
        assert [l[2:] for l in k.lines()[:3]] == ["abcd", "efgh", "ijkl"], k.lines()[:3]
        assert "BLOCK" not in k.lines()[-2]
        k.keys(k.END)                              # paste as a block at the end
        k.send(k.CTRL("v"))
        assert [l[2:] for l in k.lines()[:3]] == ["abcd12", "efgh34", "ijkl56"], k.lines()[:3]
        # copy a block from the middle and paste it after the tab (col 8)
        k.keys(CTRL_HOME, k.RIGHT)
        k.keys(AS_DOWN, AS_RIGHT)
        k.send(k.CTRL("c"))
        k.keys(k.DOWN, k.DOWN, k.DOWN, k.HOME, k.RIGHT)
        k.send(k.CTRL("v"))                        # second line is past the end
        k.send(k.CTRL("s"))
    assert read(d, "b.txt") == "abcd12\nefgh34\nijkl56\n\tbx\n        f\n", repr(read(d, "b.txt"))


@test
def block_with_the_mouse_and_ordinary_keys_leave_it(d):
    write(d, "b.txt", "one\ntwo\nthree\n")
    with Kilo(["b.txt"], cwd=d, cols=60) as k:
        gw = k.lines()[0].index("o")               # width of the line-number gutter
        k.send("\x1b[<8;%d;1M" % (gw + 2))        # Alt-press at "n" of "one"
        k.send("\x1b[<40;%d;3M" % (gw + 3))       # Alt-drag to row 3
        k.send("\x1b[<8;%d;3m" % (gw + 3))
        assert "BLOCK 3x1" in k.lines()[-2], k.lines()[-2]
        k.send("_")
        assert [l[2:] for l in k.lines()[:3]] == ["o_e", "t_o", "t_ree"], k.lines()[:3]
        k.send(k.UP)                               # back to normal editing
        assert "BLOCK" not in k.lines()[-2]
        k.send("!")
        assert k.lines()[1] == "2 t_!o", k.lines()[1]


# ------------------------------------------------------------------ menu ---

ALT_X = "\x1bx"


@test
def command_menu_finds_and_runs_commands(d):
    write(d, "m.txt", "hello world\nsecond\n")
    write(d, "o.txt", "other\n")
    with Kilo(["m.txt", "o.txt"], cwd=d, cols=70, rows=14) as k:
        k.send("\x1b1")
        k.send(ALT_X)
        assert "Commands" in k.lines()[0], k.lines()[0]
        k.send("dup line")                         # words in any order
        assert "Duplicate the line" in k.lines()[2] and "Ctrl-D" in k.lines()[2], k.lines()[2]
        k.send("\r")
        assert [l[2:] for l in k.lines()[:3]] == ["hello world", "hello world", "second"], \
            k.lines()[:3]
        # a command that asks something: Ctrl-G's prompt appears
        k.send(ALT_X)
        assert "Duplicate the line" in k.lines()[2], k.lines()[2]     # recently used first
        k.send("go to a line\r")
        assert "line" in k.lines()[-1].lower(), k.lines()[-1]
        k.send("3\r")
        assert k.cursor()[0] == 2, k.cursor()
        # by key name, and switching buffer
        k.send(ALT_X)
        k.send("alt-2\r")
        assert "other" in k.lines()[0], k.lines()[0]
        # a setting: show whitespace, shown with its state
        k.send(ALT_X)
        k.send("whitespace")
        assert "Show whitespace: off -> turn on" in k.screen_text(), k.screen_text()
        k.send("\r")
        assert "Show whitespace: on" in k.lines()[-1], k.lines()[-1]
        k.send(ALT_X)
        k.send("zzzz")
        assert "nothing matches" in k.screen_text()
        k.send("\x1b")
        assert "Commands" not in k.lines()[0]


@test
def command_menu_inside_a_macro(d):
    write(d, "m.txt", "a\nb\nc\n")
    with Kilo(["m.txt"], cwd=d) as k:
        k.send(F3)
        k.send(ALT_X)
        k.send("duplicate\r")
        k.send(k.DOWN)
        k.send(k.DOWN)
        k.send(F3)
        assert [l[2:] for l in k.lines()[:4]] == ["a", "a", "b", "c"], k.lines()[:4]
        k.send(F4)                                 # replays the menu, not the key twice
        assert [l[2:] for l in k.lines()[:5]] == ["a", "a", "b", "b", "c"], k.lines()[:5]


# ---------------------------------------------------------------- tetris ---

def start_tetris(k):
    k.send(ALT_X)
    k.send("tetris\r")
    assert "T E T R I S" in k.screen_text(), k.screen_text()


@test
def tetris_clears_lines_and_keeps_the_best_score(d):
    write(d, "t.txt", "my file\n")
    with Kilo(["t.txt"], cwd=d, cols=70, rows=24,
              env={"KILO_TETRIS_PIECES": "OOOOO"}) as k:
        start_tetris(k)
        L, R = k.LEFT, k.RIGHT
        for moves in ([L] * 4, [L] * 2, [], [R] * 2, [R] * 4):  # five Os side by side
            k.keys(*moves)
            k.send(" ")
        screen = k.screen_text()
        assert "Lines  2" in screen, screen          # two full lines cleared
        assert "[]" in screen                        # the next piece's ghost
        k.send("\x1b")                             # back to the file, game paused
        assert k.lines()[0] == "1 my file", k.lines()[0]
        assert "paused" in k.lines()[-1], k.lines()[-1]
        start_tetris(k)
        assert "PAUSED" in k.screen_text()
        k.send("\x1b")
    best = read(d, ".local/state/kilo/tetris-high")
    assert int(best) >= 300, best


@test
def tetris_game_over_and_again(d):
    with Kilo([], cwd=d, cols=70, rows=24, env={"KILO_TETRIS_PIECES": "O" * 12}) as k:
        start_tetris(k)
        for _ in range(10):                          # stack them up to the top
            k.send(" ")
        assert "GAME  OVER" in k.screen_text(), k.screen_text()
        k.send("\r")                                # a new game
        assert "GAME  OVER" not in k.screen_text()
        assert "Score  0" in k.screen_text(), k.screen_text()


@test
def tetris_in_a_small_window(d):
    with Kilo([], cwd=d, cols=40, rows=12) as k:
        start_tetris_small = lambda: (k.send(ALT_X), k.send("tetris\r"))
        start_tetris_small()
        assert "too small" in k.screen_text(), k.screen_text()
        k.send("\x1b")
        assert k.alive()


# -------------------------------------------------------------- runner ---

def main():
    only = sys.argv[1] if len(sys.argv) > 1 else ""
    failed = 0
    ran = 0
    for fn in TESTS:
        if only and only not in fn.__name__:
            continue
        ran += 1
        d = tempfile.mkdtemp(prefix="kilo-test-")
        try:
            fn(d)
            print("ok    ", fn.__name__)
        except Exception:
            failed += 1
            print("FAIL  ", fn.__name__)
            traceback.print_exc()
        finally:
            shutil.rmtree(d, ignore_errors=True)
    print("\n%d passed, %d failed" % (ran - failed, failed))
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
