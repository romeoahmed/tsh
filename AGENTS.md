# Working on tsh

tsh is a GNU C23 job-control shell for macOS and Linux. See the
[command reference](README.md#commands) and [script example](README.md#script-input)
for the behavior users rely on.

## Build and verify

Run commands from the repository root. Use `local` if `CMakeUserPresets.json`
defines it. Otherwise use `dev` for both commands below.

1. Format changed C sources and headers with `clang-format -i` before testing.
   Use clang-format and clang-tidy 22 or later.
2. Run the Debug workflow, then repeat the terminal scenarios separately.

```sh
cmake --workflow --preset dev
ctest --preset dev -R '^pty\.'
```

Ubuntu CI runs `cmake --workflow --preset ci`. The development presets treat
warnings as errors and enable ASan and UBSan in Debug. Keep these checks in
[CMakePresets.json](CMakePresets.json). Set the GNU C23 dialect project-wide
so the compiler and analysis tools agree. Put other build requirements on
the targets and tests that need them.

## Preserve shell behavior

- **Input** — [main.c](src/main.c) reads one byte at a time. Stop at the
  newline so a foreground child can read the next byte, even from a pipe.
  Check signal flags even when `pselect` also reports readable input.
- **Command lifetime** — [parse.c](src/parse.c) splits a copy of the line.
  The command borrows the original line until dispatch returns. A job keeps
  its own copy, including spacing and the final `&`, for later reports.
- **Dispatch** — [builtin.c](src/builtin.c) runs builtins in the shell.
  Preserve the wording and output streams of diagnostics checked by the
  [Shell Lab traces](README.md#shell-lab-traces).
- **Program lookup** — [exec.c](src/exec.c) searches `PATH` and calls
  `execv`. Report `ENOEXEC` to the caller. Never invoke a system shell,
  including through `system`, `popen`, `execvp` or `execlp`.
- **Job control** — [job.c](src/job.c) owns the job table, process groups
  and terminal settings. Record stops, continuations and exits from
  `waitpid`. Restore terminal ownership before reporting a foreground stop
  or exit. A later `fg` must restore saved job settings even after `bg`.
- **Signals** — Use only async-signal-safe functions in handlers. Protect
  changes to the foreground process group while handing off the terminal.
  In script mode, preserve the caller's signal mask and ignored terminal
  signals for child processes.

## Test behavior

Use Python 3.12+ and the standard library. Keep the tests focused on
observable shell behavior.

- [test_batch.py](tests/test_batch.py) covers files, pipes, diagnostics
  and exit status. When changing input handling, check that a foreground
  child can consume part of the input and leave the next command for tsh.
- [test_pty.py](tests/test_pty.py) runs job-control scenarios on a
  pseudoterminal. Synchronize on output or terminal state. Distinguish
  terminal echo from program output and never sleep to order test steps.
- [trapsig.c](tests/trapsig.c) reports native signals and terminal modes.
  Use it for readers that survive suspension. On macOS, a resumed `read`
  can return `EINTR`.

## Source conventions

- Keep shared declarations in [tsh.h](src/tsh.h) and implementation details
  in their owning source files. Follow the existing GNU C23 idioms, including
  `nullptr`, `constexpr`, `auto`, attributes and `countof`.
- Initialize locals at their definitions. Leave unused parameters unnamed.
  Use `buf[static n]` for minimum buffer sizes, `char *const argv[]` for
  read-only argument slots and `const char *` for read-only strings.
  Use compound literals such as `(char[n]){}` for temporary buffers.
- Use `must()` for allocations and the `err(3)` family for diagnostics.
  Handle required return values, including those of `read` and `write`.
  Omit `(void)` casts on discarded results.
- Write comments and documentation in English. Open each source file with
  its purpose. Put ownership, ordering and portability notes above the
  declaration or function they explain. Use complete sentences in multi-line
  comments. Keep function bodies free of comments. See
  [OpenBSD style(9)](https://man.openbsd.org/style.9).
