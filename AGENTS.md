# Working on tsh

tsh is a GNU C23 shell for Linux and macOS. See [README.md](README.md)
for the command language and examples.

## Build and test

- From the repository root, run `cmake --workflow --preset dev` to
  configure, build and test. Use `cmake --workflow --preset local` when
  `CMakeUserPresets.json` defines that workflow. Ubuntu CI runs
  `cmake --workflow --preset ci`.
- Format changed C sources and headers with clang-format before testing.
  Use clang-format and clang-tidy 22 or later. The presets treat warnings
  as errors and enable ASan and UBSan in Debug.
- After building, run `ctest --preset dev -R '^pty\.'` for the terminal
  scenarios. Use the matching test preset when working with `local`.

## Shell invariants

- `src/tsh.h` holds the shared declarations. `src/job.c` owns process
  groups, terminal handoff and the job table. Record child state changes
  from `waitpid`. Signal handlers may call only async-signal-safe functions.
- Keep program lookup in `src/exec.c` and launch with `execv`. Never
  invoke a system shell. This rules out `system`, `popen`, and the
  shell fallback in `execvp` and `execlp`.
- Cover behavior changes with a scenario in `tests/pty.c`. Match output
  that proves the event occurred, accounting for terminal echo. Never
  sleep to synchronize steps. Use `tests/trapsig.c` for a reader that
  must survive suspension. On macOS its resumed read can return `EINTR`.
  `tests/batch.cmake` checks file and pipe input and command status.

## Code conventions

- Follow the GNU C23 idioms in nearby code, including `nullptr`,
  `constexpr`, `auto`, attributes and `countof`. Use `must()` for
  allocations and the `err(3)` family for diagnostics. Handle required
  return values, including those of `read` and `write`. Omit `(void)`
  casts on discarded results.
- Express minimum buffer sizes as `buf[static n]`, read-only argument
  slots as `char *const argv[]`, and strings as `const char *`. Leave
  unused parameters unnamed. Initialize locals at their definitions and
  use compound literals such as `(char[n]){}` for temporary buffers.
- Write comments and documentation in English. Open each source file
  with its purpose. Put ordering constraints, ownership and portability
  notes above the function or declaration they explain. Keep function
  bodies free of comments.
- Put build requirements on CMake targets and tests. Keep development
  checks in `CMakePresets.json`. The C dialect settings are project-wide
  so the compiler and analysis tools use the same language mode.
