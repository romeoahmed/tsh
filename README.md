# tsh

A small Unix shell with job control, written in GNU C23 for Linux and macOS.

It reads one command per line, runs programs as jobs in the foreground or
background, and lets you move jobs between the two with the terminal's own
job control: ^C and ^Z go to the foreground job, `fg` and `bg` move jobs,
and `kill` signals them.

## Usage

```
$ build/Debug/tsh
tsh> sleep 100 &
[1] 4242
tsh> vi notes.txt
^Z
[2]+ Stopped                 vi notes.txt
tsh> jobs
[1]  Running                 sleep 100 &
[2]+ Stopped                 vi notes.txt
tsh> kill -INT %1
[1]  Interrupt               sleep 100
tsh> fg
vi notes.txt
```

A command line is a list of words separated by blanks; there is no quoting,
expansion, redirection or piping.  A trailing `&` runs the command in the
background.  The first word is a builtin or a program, looked up in `PATH`
unless it contains a slash.

| Builtin | Meaning |
| --- | --- |
| `cd [dir]` | change directory, by default to `$HOME` |
| `exit [status]` | hang up on remaining jobs and exit; also on end of input |
| `jobs` | list jobs |
| `fg [job]` | continue a job in the foreground |
| `bg [job]` | continue a stopped job in the background |
| `kill [-sig] target...` | send a signal, `TERM` by default |

A job is `%n` or a process id and defaults to the current job, the one most
recently stopped or started in the background.  A signal is a name such as
`INT` or `SIGINT`, or a number.

## Design

The shell follows the terminal model of job control used by real shells.
Every job is a process in its own process group, and the group that owns
the terminal is the foreground: the terminal driver delivers ^C and ^Z to
it, and stops background groups that read from the terminal.  The shell
hands the terminal to a foreground job and takes it back when the job stops
or ends, saving and restoring terminal modes so that programs like `vi`
suspend and resume cleanly.

Job state is collected synchronously with `waitpid`: blocking while a
foreground job runs and polling before each prompt.  The shell's only signal
handler, for `SIGINT`, does nothing but interrupt reading a line, so no
handler touches shared state.  The shell looks programs up in `PATH` itself
and runs them with `execv`; no system shell is ever involved.

Each source file starts with a comment explaining its part:

| File | Part |
| --- | --- |
| `src/main.c` | overview and the read-eval loop |
| `src/job.c` | process groups, terminal handoff, signals, job table |
| `src/exec.c` | `PATH` lookup and `execv` |
| `src/builtin.c` | builtin commands |
| `src/parse.c` | splitting lines, parsing numbers |
| `src/sig.c` | signal names and descriptions |

## Building

Requires CMake 4.4, Ninja, a C23 compiler such as GCC 15 or Clang 21, and
clang-tidy and clang-format 22 or later.

```
cmake --workflow --preset dev
```

This configures, builds with clang-tidy, strict warnings and (in Debug)
AddressSanitizer and UndefinedBehaviorSanitizer, then runs the tests in
parallel.  Compiler, linker and CMake warnings are all errors.
`CMakeLists.txt` holds only what the code needs, as target properties;
the checks live in the presets.
CI runs the `ci` preset on GitHub's `ubuntu-26.04` image: `dev` with the
image's default GCC and its versioned LLVM 22 tools.

The committed `dev` preset uses the tools found on `PATH`.  To use other
ones, such as Homebrew LLVM on macOS, add an uncommitted
`CMakeUserPresets.json`:

```json
{
  "version": 12,
  "configurePresets": [
    {
      "name": "local",
      "inherits": "dev",
      "cacheVariables": {
        "CMAKE_C_COMPILER": "/opt/homebrew/opt/llvm/bin/clang",
        "CMAKE_C_CLANG_TIDY": "/opt/homebrew/opt/llvm/bin/clang-tidy",
        "CLANG_FORMAT": "/opt/homebrew/opt/llvm/bin/clang-format"
      }
    }
  ],
  "buildPresets": [{ "name": "local", "inherits": "dev", "configurePreset": "local" }],
  "testPresets": [{ "name": "local", "inherits": "dev", "configurePreset": "local" }],
  "workflowPresets": [
    {
      "name": "local",
      "steps": [
        { "type": "configure", "name": "local" },
        { "type": "build", "name": "local" },
        { "type": "test", "name": "local" }
      ]
    }
  ]
}
```

and run `cmake --workflow --preset local`.

## Tests

- `unit.parse`, `unit.job`: line splitting, number and signal parsing, the
  job table.
- `pty.*`: end-to-end scenarios that run tsh on a pseudo-terminal and type
  into it, ^C and ^Z included, so they exercise real terminal job control.
  `tests/trapsig.c` is a helper job that catches its own signals; CTest
  puts it on tsh's `PATH`.
- `format`: the sources match `.clang-format`.

clang-tidy runs on every compile, with whole check groups enabled and every
warning an error; `.clang-tidy` lists the few exclusions and why.
