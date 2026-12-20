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
                        LC_ALL="C.UTF-8", HOME=cwd or os.environ.get("HOME", "/tmp"),
                        KILO_TEST_SYNC="1")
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
        # wait until kilo has started and drawn its first screen: ask it
        # "done yet?" rather than guessing how long that takes
        self.pump(0.05, expect=True)
        self.send(b"")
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

    def _read(self, timeout):
        """Read whatever kilo writes within `timeout`: True if something
        came, False if nothing did, None if kilo has exited."""
        r, _, _ = select.select([self.fd], [], [], timeout)
        if not r:
            return False
        try:
            data = os.read(self.fd, 65536)
        except OSError:
            return None
        if not data:
            return None
        self.raw += data
        if b"\x1b[6n" in data:
            os.write(self.fd, b"\x1b[%d;%dR" % (self.rows, self.cols))
        self.stream.feed(data.replace(self.SYNC_REPLY, b""))
        return True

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
            got = self._read(0.01)
            if got is None:
                break
            if got:
                last = time.time()

    SYNC_ASK, SYNC_REPLY = b"\x1b[5n", b"\x1b[0n"

    def send(self, s, wait=0.05, sync=True):
        """Send keys and wait until kilo has handled and drawn all of them.

        After the keys we send a "done yet?" probe (kilo answers it only
        with KILO_TEST_SYNC set, and only once everything before it has
        been handled), so this doesn't depend on timing. sync=False just
        waits `wait` seconds (for the random-keys test)."""
        if isinstance(s, str):
            s = s.encode()
        os.write(self.fd, s)
        if not sync:
            self.pump(wait, expect=True)
            return
        if s.endswith(b"\x1b"):
            # a lone Esc: kilo waits ~0.1s to see whether more of an escape
            # sequence follows, so don't let the probe look like one
            time.sleep(0.2)
        replies = self.raw.count(self.SYNC_REPLY)
        os.write(self.fd, self.SYNC_ASK)
        deadline = time.time() + 10
        while self.raw.count(self.SYNC_REPLY) <= replies and time.time() < deadline:
            if self._read(0.05) is None:
                break         # kilo exited (e.g. the keys quit it)
        self.pump(0.01)

    def keys(self, *seq, wait=0.05):
        for s in seq:
            self.send(s, wait)

    def wait_until(self, condition, timeout=5.0):
        """Keep reading kilo's output until condition() is true (for things
        no key triggers: a resize, kilo exiting, a recovery file written
        while idle). Returns the final condition()."""
        deadline = time.time() + timeout
        while not condition() and time.time() < deadline:
            self._read(0.05)
        return condition()

    def lines(self):
        return [l.rstrip() for l in self.screen.display]

    def screen_text(self):
        return "\n".join(self.lines())

    def cursor(self):
        return (self.screen.cursor.y, self.screen.cursor.x)

    def alive(self):
        if getattr(self, "exited", False):
            return False
        try:
            pid, _ = os.waitpid(self.pid, os.WNOHANG)
        except ChildProcessError:
            pid = self.pid
        if pid != 0:
            self.exited = True   # collected: don't ask the OS again
        return pid == 0
