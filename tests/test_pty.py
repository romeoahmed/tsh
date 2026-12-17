"""Drive a fresh controlling terminal for each job-control scenario."""

import errno
import os
import pty
import re
import select
import signal
import sys
import tempfile
import time
import unittest
from contextlib import suppress
from pathlib import Path
from typing import BinaryIO

PROMPT = b"tsh> "
TIMEOUT = 5


def stopped(sig: signal.Signals) -> bytes:
    return f"stopped by signal {sig}\r\n".encode()


def terminated(sig: signal.Signals) -> bytes:
    return f"terminated by signal {sig}\r\n".encode()


class Terminal(unittest.TestCase):
    def start(self, script: BinaryIO | None = None):
        """With a script on stdin, the terminal still sends Ctrl-C and Ctrl-Z to tsh."""
        env = dict(
            os.environ,
            LC_ALL="C",
            TEST_TSH=str(TSH),
            PATH=f"{PROBE_DIR}:/usr/bin:/bin",
        )
        self.pending = b""
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            try:
                signal.signal(signal.SIGPIPE, signal.SIG_DFL)
                if script is not None:
                    os.dup2(script.fileno(), 0)
                    signal.signal(signal.SIGCHLD, signal.SIG_IGN)
                    signal.pthread_sigmask(signal.SIG_BLOCK, {signal.SIGUSR1})
                os.execve(TSH, ["tsh"], env)
            except OSError as exc:
                print(f"Cannot start tsh: {exc}", file=sys.stderr, flush=True)
            finally:
                os._exit(127)

        self.addCleanup(self.close_terminal)
        if script is None:
            self.expect(PROMPT)

    def close_terminal(self):
        os.close(self.fd)
        if self.pid is not None:
            with suppress(ProcessLookupError):
                os.kill(self.pid, signal.SIGKILL)
            os.waitpid(self.pid, 0)

    def send(self, data: bytes, expect: bytes | None = None):
        while data:
            written = os.write(self.fd, data)
            self.assertGreater(written, 0)
            data = data[written:]
        if expect is not None:
            self.expect(expect)

    def read(self, deadline: float, want: bytes) -> bool:
        """Closing the slave yields EOF on macOS and can yield EIO on Linux."""
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([self.fd], [], [], remaining)[0]:
            self.fail(f"Timed out waiting for {want!r}, got {self.pending!r}")
        try:
            chunk = os.read(self.fd, 4096)
        except OSError as exc:
            if exc.errno != errno.EIO:
                raise
            return False
        self.pending += chunk
        return bool(chunk)

    def expect(self, want: bytes) -> bytes:
        """Consume each match once, even when a read contains multiple replies."""
        deadline = time.monotonic() + TIMEOUT
        while want not in self.pending:
            if not self.read(deadline, want):
                self.fail(f"EOF waiting for {want!r}, got {self.pending!r}")
        before, match, self.pending = self.pending.partition(want)
        return before + match

    def finish(self, status: int = 0):
        deadline = time.monotonic() + TIMEOUT
        while self.read(deadline, b"EOF"):
            pass
        _, result = os.waitpid(self.pid, 0)
        self.pid = None
        self.assertEqual(os.waitstatus_to_exitcode(result), status, self.pending)

    def quit(self):
        self.send(b"quit\n")
        self.finish()

    def test_interrupt(self):
        """Wait for both the terminal echo and cat's reply before sending Ctrl-C."""
        self.start()
        self.send(b"garbage", b"garbage")
        self.send(b"\x03", PROMPT)

        self.send(b"cat\nping\n", b"ping\r\nping\r\n")
        self.send(b"\x03", terminated(signal.SIGINT))
        self.expect(PROMPT)
        self.send(b"exit\n")
        self.finish(128 + signal.SIGINT)

    def test_suspend(self):
        self.start()
        self.send(b"trapsig\n", b"ready")
        self.send(b"\x1a", b"caught SIGTSTP")
        self.expect(stopped(signal.SIGTSTP))
        self.send(b"fg\n", b"caught SIGCONT")
        self.send(b"pong\n", b"got pong")
        os.kill(self.pid, signal.SIGINT)
        self.expect(b"caught SIGINT")
        self.expect(PROMPT)

        self.send(b"trapsig modes\n", stopped(signal.SIGSTOP))
        self.send(b"bg\n", b"echo on\r\n")
        self.send(b"jobs\n", b"Running trapsig modes")
        self.send(b"fg\n", b"echo off\r\n")
        self.expect(PROMPT)
        self.quit()

    def test_ttin(self):
        self.start()
        self.send(b"trapsig &\n", stopped(signal.SIGTTIN))
        self.send(b"jobs\n", b"Stopped trapsig &")
        self.send(b"fg\n", b"caught SIGCONT")
        self.send(b"pong\n", b"got pong")
        self.send(b"\x04", PROMPT)
        self.quit()

    def test_bgkill(self):
        self.start()
        self.send(b"sleep  15&\n", b") sleep  15&")
        self.send(b"kill -SIGSTOP %1\n", stopped(signal.SIGSTOP))
        self.send(b"bg %1\n", b") sleep  15&")
        self.send(b"jobs\n", b"Running sleep  15&")
        self.send(b"kill -STOP %1\n", stopped(signal.SIGSTOP))
        self.send(b"kill %1\n", terminated(signal.SIGTERM))
        self.send(b"bg extra args\n", b"usage: bg")
        self.send(b"exit\n")
        self.finish(2)

    def test_current(self):
        """A newly stopped job takes priority. Its slot is reusable on exit."""
        self.start()
        self.send(b"trapsig first &\n")
        first = self.expect(stopped(signal.SIGTTIN))
        match = re.search(rb"Job \[1\] \((\d+)\)", first)
        self.assertIsNotNone(match, first)
        self.send(b"trapsig second &\n", stopped(signal.SIGTTIN))

        self.send(b"fg\n", b"caught SIGCONT")
        self.send(b"\x04", PROMPT)
        self.send(b"jobs\n", b"Stopped trapsig first &")

        self.send(b"trapsig reused &\n", b"Job [2] (")
        self.expect(stopped(signal.SIGTTIN))
        self.send(b"fg " + match[1] + b"\n", b"caught SIGCONT")
        self.send(b"\x04", PROMPT)
        self.send(b"jobs\n", b"Stopped trapsig reused &")
        self.quit()

    def test_reader(self):
        """Bring the reader forward without waiting for a SIGTTIN stop."""
        self.start()
        self.send(b"trapsig &\n", b"ready")
        self.send(b"fg %1\npong\n", b"got pong")
        self.send(b"\x04", PROMPT)
        self.quit()

    def test_batch(self):
        """The shell must collect children and preserve the inherited signal mask."""
        with tempfile.TemporaryFile() as script:
            script.write(b"cat &\nfg %1\ntrapsig batch\nfg %1\nexit\n")
            script.seek(0)
            self.start(script)
        self.expect(b"batch ready")
        self.send(b"\x1a", b"caught SIGTSTP")
        self.expect(stopped(signal.SIGTSTP))
        self.expect(b"caught SIGCONT")
        self.send(b"\x03", b"caught SIGINT")
        self.finish()

    def test_startup(self):
        """Extra spaces distinguish terminal echo from the nested shell's output."""
        self.start()
        self.send(b"trapsig shell &\n", stopped(signal.SIGTTIN))
        self.send(b"fg\n/bin/echo nested    shell\n", b"nested shell\r\n")
        self.expect(PROMPT)
        self.send(b"exit 37\n", PROMPT)
        self.send(b"exit\n")
        self.finish(37)


if __name__ == "__main__":
    TSH = Path(sys.argv.pop(1)).resolve()
    PROBE_DIR = Path(sys.argv.pop(1)).resolve().parent
    unittest.main()
