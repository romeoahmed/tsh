# Working on tsh

The command language and Shell Lab trace invocation are in [README.md](README.md).

## Build and test

Format changed C sources and headers with clang-format before testing.
Use clang-format and clang-tidy 22 or later. Run the workflow and the
terminal scenarios from the repository root.

```sh
cmake --workflow --preset local
ctest --preset local -R '^pty\.'
```

Use `local` when `CMakeUserPresets.json` defines it, otherwise use `dev`
for both commands. Ubuntu CI runs `cmake --workflow --preset ci`. Set the
GNU C23 dialect project-wide so the compiler and analysis tools agree.
Put build requirements on targets and tests. Keep development checks in
`CMakePresets.json`. The presets treat warnings as errors and enable
ASan and UBSan in Debug.

## Shell invariants

- `src/main.c` leaves standard input immediately after the command line
  before launching a child. A foreground child can consume more input,
  including from a pipe. Preserve the original command for job reports.
- `src/job.c` owns the job table, process groups and terminal settings.
  Record stops, continuations and exits from `waitpid`. Use only
  async-signal-safe functions in handlers. Check signal flags even when
  `pselect` also reports readable input.
- `src/exec.c` owns program lookup and launches programs with `execv`.
  Report `ENOEXEC` to the caller. Never invoke a system shell, including
  through `system`, `popen`, `execvp` or `execlp`.

## Source and test conventions

Keep shared declarations in `src/tsh.h`. Follow the surrounding GNU C23
idioms, including `nullptr`, `constexpr`, `auto`, attributes and `countof`.
Use `must()` for allocations and the `err(3)` family for diagnostics.
Handle required return values, including those of `read` and `write`.
Omit `(void)` casts on discarded results.

Use `buf[static n]` for minimum buffer sizes, `char *const argv[]` for
read-only argument slots and `const char *` for strings. Leave unused
parameters unnamed. Initialize locals at their definitions and use
compound literals such as `(char[n]){}` for temporary buffers.

Write comments and documentation in English. Open each source file with
its purpose. Put ownership, ordering and portability notes above the
declaration or function they explain. Use complete sentences for multi-line
comments. Keep function bodies free of comments. [OpenBSD style(9)](https://man.openbsd.org/style.9)

Cover behavior changes in `tests/pty.c`. Synchronize on observable output
or terminal state and account for terminal echo. Never sleep between steps
to synchronize them. Use `tests/trapsig.c` for readers that survive
suspension. A resumed read can return `EINTR` on macOS. Use
`tests/batch.cmake` for file and pipe input, diagnostics and exit status.
