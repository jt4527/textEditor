"""Drive kilo in a pseudo-terminal and look at what it draws.

Usage from a test:
    with Kilo(["file.txt"]) as k:
        k.send("hello")
        k.send(k.CTRL("s"))
        print(k.screen_text())
"""
import os
import pty
import select
import signal
import struct
import fcntl
import termios
import time

import pyte

HERE = os.path.dirname(os.path.abspath(__file__))
KILO = os.path.abspath(os.environ.get("KILO", os.path.join(HERE, "..", "kilo")))


class Kilo:
    UP, DOWN, RIGHT, LEFT = "\x1b[A", "\x1b[B", "\x1b[C", "\x1b[D"
    HOME, END, DEL = "\x1b[H", "\x1b[F", "\x1b[3~"
    ESC, ENTER, BS, TAB = "\x1b", "\r", "\x7f", "\t"

    @staticmethod
    def CTRL(c):
        return chr(ord(c) & 0x1F)

    def __init__(self, args=(), cols=60, rows=12, cwd=None, env=None):
        self.cols, self.rows = cols, rows
        self.args = list(args)
        self.cwd = cwd
        self.env = dict(os.environ, TERM="xterm-256color", LANG="C.UTF-8",
                        LC_ALL="C.UTF-8", HOME=cwd or os.environ.get("HOME", "/tmp"))
        # keep the recent-files list inside the test's folder
        self.env.pop("XDG_STATE_HOME", None)
        if env:
            self.env.update(env)
        self.raw = b""

    def __enter__(self):
        self.screen = pyte.Screen(self.cols, self.rows)
        self.stream = pyte.ByteStream(self.screen)
        pid, fd = pty.fork()
        if pid == 0:
            if self.cwd:
                os.chdir(self.cwd)
            os.execve(KILO, [KILO] + self.args, self.env)
        self.pid, self.fd = pid, fd
        self.resize(self.cols, self.rows, signal_child=False)
        self.pump(0.2, expect=True)
        return self

    def __exit__(self, *exc):
        self.pump(0.05)
        for marker in (b"ERROR: AddressSanitizer", b"runtime error:"):
            if marker in self.raw and exc[0] is None:
                i = max(0, self.raw.rfind(b"\n", 0, self.raw.index(marker)))
                os.kill(self.pid, signal.SIGKILL)
                raise AssertionError("sanitizer report:\n" +
                                     self.raw[i:i + 3000].decode(errors="replace"))
        try:
            os.kill(self.pid, signal.SIGKILL)
        except ProcessLookupError:
            pass
        try:
            os.waitpid(self.pid, 0)
        except ChildProcessError:
            pass
        os.close(self.fd)

    def resize(self, cols, rows, signal_child=True):
        self.cols, self.rows = cols, rows
        fcntl.ioctl(self.fd, termios.TIOCSWINSZ, struct.pack("HHHH", rows, cols, 0, 0))
        self.screen.resize(rows, cols)
        if signal_child:
            os.kill(self.pid, signal.SIGWINCH)

    # Every key makes kilo redraw, so after sending keys we wait until it has
    # answered and then gone quiet, instead of for a fixed time. That keeps
    # the tests reliable on slow machines (CI, sanitizer builds).
    QUIET = 0.06          # this long without output = done drawing
    PATIENCE = 5.0        # give up waiting for any answer after this long

    def pump(self, wait=0.15, expect=False):
        start = time.time()
        last = None       # time of the last output seen
        while True:
            now = time.time()
            if now - start >= max(wait, self.PATIENCE):
                break
            if now - start >= wait:
                if last is not None and now - last >= self.QUIET:
                    break
                if last is None and not expect:
                    break
            r, _, _ = select.select([self.fd], [], [], 0.01)
            if not r:
                continue
            try:
                data = os.read(self.fd, 65536)
            except OSError:
                break
            if not data:
                break
            last = time.time()
            self.raw += data
            # answer cursor-position queries like a real terminal would
            if b"\x1b[6n" in data:
                os.write(self.fd, b"\x1b[%d;%dR" % (self.rows, self.cols))
            self.stream.feed(data)

    def send(self, s, wait=0.05):
        if isinstance(s, str):
            s = s.encode()
        os.write(self.fd, s)
        self.pump(wait, expect=True)

    def keys(self, *seq, wait=0.05):
        for s in seq:
            self.send(s, wait)

    def lines(self):
        return [l.rstrip() for l in self.screen.display]

    def screen_text(self):
        return "\n".join(self.lines())

    def cursor(self):
        return (self.screen.cursor.y, self.screen.cursor.x)

    def alive(self):
        pid, _ = os.waitpid(self.pid, os.WNOHANG)
        return pid == 0
