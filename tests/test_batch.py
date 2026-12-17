"""Check tsh's command language, exit status and shared standard input."""

import os
import re
import select
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path
from typing import BinaryIO

TIMEOUT = 5


class Batch(unittest.TestCase):
    def setUp(self):
        self.root = Path(self.enterContext(tempfile.TemporaryDirectory()))
        self.env = dict(os.environ, LC_ALL="C", PATH=f"{self.root}:/usr/bin:/bin")

    def check(
        self,
        script: bytes | BinaryIO,
        status: int = 0,
        *,
        out: bytes = b"",
        err: bytes = b"",
        driver: bool = False,
    ):
        """Pass bytes through a pipe or let the shell read an open file directly."""
        args = [TSH, "-p"] if driver else [TSH]
        source = {"input": script} if isinstance(script, bytes) else {"stdin": script}
        result = subprocess.run(
            args,
            cwd=self.root,
            env=self.env,
            capture_output=True,
            timeout=TIMEOUT,
            **source,
        )
        self.assertEqual(
            (result.returncode, result.stdout, result.stderr),
            (status, out, err),
            script,
        )

    def test_builtins(self):
        self.check(b"false\n\nexit\n", 1)
        self.check(b"false\nquit\necho unexpected\n")
        self.check(b"false\ncd /\n")
        self.check(
            b"cd missing\n", 1, err=b"tsh: cd: missing: No such file or directory\n"
        )

        self.check(b"&\n", 2, err=b"tsh: syntax error near '&'\n")
        self.check(b"kill -int %1\n", 2, err=b"tsh: kill: int: unknown signal\n")
        self.check(b"kill -0 %1\n", 1, err=b"tsh: kill: %1: no such job\n")
        self.check(b"fg %1\n", 1, err=b"%1: No such job\n")
        self.check(b"bg 2345\n", 1, err=b"(2345): No such process\n")

    def test_driver(self):
        message = b"fg command requires PID or %jobid argument\n"
        self.check(b"fg\n", 1, err=message)
        self.check(b"fg\n", 1, out=message, driver=True)

    def test_arguments(self):
        self.check(b"  \tprintf <%s>\ta  & b\r\n", out=b"<a><&><b>")
        self.check(b"fg 2147483647\n", 1, err=b"(2147483647): No such process\n")

        invalid = (b"x", b"%", b"-1", b"+1", b"1x", b"2147483648", b"9" * 30)
        script = b"".join(b"bg " + word + b"\n" for word in invalid)
        message = b"bg: argument must be a PID or %jobid\n"
        self.check(script, 1, err=message * len(invalid))

        self.check(b"exit 255", 255)
        self.check(b"exit 256", 2, err=b"tsh: usage: exit [0-255]\n")

    def test_lookup(self):
        (self.root / "echo").touch()
        (self.root / "blocked").touch()
        plain = self.root / "plain"
        plain.write_bytes(b"exit 41\n")
        plain.chmod(0o500)

        self.check(b"./absent\n", 127, err=b"./absent: Command not found\n")
        self.check(b"echo found\n", out=b"found\n")
        self.check(b"./echo\n", 126, err=b"tsh: ./echo: Permission denied\n")
        self.check(b"plain\n", 126, err=b"tsh: plain: Exec format error\n")
        self.check(b"blocked\n", 126, err=b"tsh: blocked: Permission denied\n")

    def test_shared_input(self):
        """dd reads exactly one line. The shell must resume at the next byte."""
        script = b"dd bs=1 count=8 status=none\npayload\necho resumed"
        expected = b"payload\nresumed\n"
        self.check(script, out=expected)
        with tempfile.TemporaryFile() as stream:
            stream.write(script)
            stream.seek(0)
            self.check(stream, out=expected)

    def test_partial_line(self):
        """Stop the child only after tsh has consumed the partial command."""
        reader, writer = os.pipe()
        self.addCleanup(os.close, reader)
        self.addCleanup(os.close, writer)
        shell = self.enterContext(
            subprocess.Popen(
                [TSH, "-p"],
                stdin=reader,
                stdout=subprocess.PIPE,
                cwd=self.root,
                env=self.env,
                bufsize=0,
            )
        )
        self.addCleanup(shell.kill)

        self.send(writer, b"sleep 15 &\necho par")
        line = self.read_line(shell.stdout)
        match = re.fullmatch(rb"\[1\] \((\d+)\) sleep 15 &\n", line)
        self.assertIsNotNone(match, line)
        pid = int(match[1])

        deadline = time.monotonic() + TIMEOUT
        while select.select([reader], [], [], 0)[0]:
            self.assertLess(time.monotonic(), deadline, "Unread pipe input")

        os.kill(pid, signal.SIGSTOP)
        self.assertEqual(
            self.read_line(shell.stdout),
            f"Job [1] ({pid}) stopped by signal {signal.SIGSTOP}\n".encode(),
        )
        self.send(writer, b"tial\nkill %1\n")
        self.assertEqual(self.read_line(shell.stdout), b"partial\n")
        self.assertEqual(
            self.read_line(shell.stdout),
            f"Job [1] ({pid}) terminated by signal {signal.SIGTERM}\n".encode(),
        )

        self.send(writer, b"quit\n")
        self.assertEqual(shell.wait(timeout=TIMEOUT), 0)

    def send(self, writer: int, data: bytes):
        self.assertEqual(os.write(writer, data), len(data))

    def read_line(self, stream: BinaryIO) -> bytes:
        deadline = time.monotonic() + TIMEOUT
        line = bytearray()
        while not line.endswith(b"\n"):
            remaining = deadline - time.monotonic()
            if remaining <= 0 or not select.select([stream], [], [], remaining)[0]:
                self.fail(f"Timed out after {line!r}")
            byte = stream.read(1)
            self.assertTrue(byte, f"EOF after {line!r}")
            line.extend(byte)
        return bytes(line)


if __name__ == "__main__":
    TSH = Path(sys.argv.pop(1)).resolve()
    unittest.main()
