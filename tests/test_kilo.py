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
        assert k.cursor() == (2, 12), k.cursor()        # snapped to a wide char
        k.keys(k.LEFT, k.LEFT, k.BS)
        assert k.lines()[2] == "3 日本日本語", k.lines()[2]
        k.send("é€😀")
        assert k.lines()[2] == "3 日本é€😀日本語"
        assert k.cursor() == (2, 10), k.cursor()
        k.send(k.CTRL("s"))
    assert read(d, "a.txt").splitlines()[2] == "日本é€😀日本語"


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
        time.sleep(0.05)
        write(d, "ext.txt", "changed elsewhere\n")
        k.send("X")
        k.send(k.CTRL("s"))
        assert "changed on disk" in k.lines()[-1], k.lines()[-1]
        k.send("n")
        assert read(d, "ext.txt") == "changed elsewhere\n"
        k.send(k.CTRL("s"))
        k.send("y")
    assert read(d, "ext.txt") == "Xa\n"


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
        k.pump(0.4)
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
        time.sleep(0.4)
        k.pump(0.2)
        assert read(d, ".r.txt.kilo-swap") == "original plus unsaved work\n"
        os.kill(k.pid, signal.SIGHUP)
        time.sleep(0.5)
        assert not k.alive()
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
        time.sleep(0.4)
        k.pump(0.2)
        assert os.path.exists(os.path.join(d, ".q.txt.kilo-swap"))
        for _ in range(4):
            k.send(k.CTRL("q"))
        assert not k.alive()
    assert not os.path.exists(os.path.join(d, ".q.txt.kilo-swap"))
    assert read(d, "q.txt") == "x\n"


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
            "\x1b[<65;5;3M", "\x1b[<64;5;3M", "\x1b[<32;9;4M"]
    with Kilo(["f.c"], cwd=d, cols=30, rows=8) as k:
        for i in range(400):
            k.send(rng.choice(keys), wait=0.005)
            if i % 100 == 99:
                k.resize(rng.randint(20, 60), rng.randint(5, 15))
        k.pump(0.3)
        assert k.alive(), "kilo exited"
        k.send(k.CTRL("s"))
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
