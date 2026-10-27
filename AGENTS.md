# AGENTS.md

tsh is a small job-control shell in GNU C23. README.md covers usage and
design; each source file opens with a comment on its part.

## Build and test

```
cmake --workflow --preset dev     # configure, build, test
cmake --workflow --preset local   # same, if CMakeUserPresets.json exists
cmake --workflow --preset ci      # what CI runs on ubuntu-26.04
ctest --preset dev -R pty         # one group of tests
```

The build fails on any compiler, linker, clang-tidy or CMake warning;
clang-tidy and clang-format must be 22 or later. Debug builds use ASan
and UBSan. Run clang-format on changed files before testing; the
`format` test checks them.

## Layout

- `src/`: the shell. `tsh.h` holds all shared declarations; `job.c` holds
  process groups, terminal handoff, signals and the job table.
- `tests/`: unit tests (`test_*.c`, using `check.h`), the pty end-to-end
  driver (`pty.c`) and its helper job (`trapsig.c`).

## Conventions

- Write GNU C23: `nullptr`, `constexpr`, `auto`, attributes, `countof`,
  `must()` for allocations, `err(3)` for errors. No `(void)` casts on
  ignored results; where glibc marks a result `warn_unused_result`, as for
  `read` and `write`, GCC rejects the cast anyway, so handle it.
- Spell contracts in types: `buf[static n]` for a parameter that needs n
  elements, `char *const argv[]` for vectors that are only read, an
  unnamed parameter for one that is unused. Strings stay `const char *`:
  an array bound cannot say "NUL-terminated", and GCC checks the bound.
  Initialize every local where it is defined; pass scratch buffers as
  compound literals such as `(char[n]){}` rather than keeping them static.
- Comments and text in English. Explain a file's part and the reasons in
  its opening comment; comment functions only when the code cannot say it;
  keep comments out of function bodies.
- In CMake, put what the code needs on targets (`target_*`, file sets,
  test properties) and the checks in `CMakePresets.json`. The only
  project-wide variables are the C standard ones; CMakeLists.txt says why.
- Never run a system shell: no `system`, `popen`, `execvp` or `execlp`.
- Signal handlers may only use async-signal-safe functions. Job state
  changes only through `waitpid` in job.c, never in a handler.
- Behavior changes get a pty scenario. Steps wait for output that proves
  something happened; they never sleep.
- On macOS a terminal read that was stopped and continued fails with
  EINTR, so `cat` cannot be resumed there; use `trapsig` in tests.
