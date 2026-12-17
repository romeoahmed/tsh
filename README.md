# tsh

A small **job-control shell** for macOS and Linux, written in GNU C23 for
the [CS:APP Shell Lab](https://csapp.cs.cmu.edu/3e/labs.html). Each external
command runs in its own process group.

[Quick start](#quick-start) · [Commands](#commands) · [Script input](#script-input) ·
[Tests](#tests) · [Shell Lab traces](#shell-lab-traces) · [Source](#reading-the-source)

Press <kbd>Ctrl</kbd>+<kbd>Z</kbd> to stop `sleep`. Resume it in the background,
bring it back to the foreground, then press <kbd>Ctrl</kbd>+<kbd>C</kbd>.

```text
tsh> sleep 60
^Z
Job [1] (25105) stopped by signal 18
tsh> bg %1
[1] (25105) sleep 60
tsh> jobs
[1] (25105) Running sleep 60
tsh> fg %1
^C
Job [1] (25105) terminated by signal 2
tsh> quit
```

Here `%1` identifies the job and `25105` is its leader's PID. This session
ran on macOS. PIDs and signal numbers can differ on your machine.

## Quick start

The development build requires CMake 4.5+, Ninja, a GNU C23 compiler,
clang-format and clang-tidy 22+, and Python 3.12+.

If you use **Homebrew LLVM on macOS**, select its compiler and tools
before the first build.

```sh
export PATH="$(brew --prefix llvm)/bin:$PATH" CC=clang
```

From the repository root, run the Debug workflow to build and test tsh,
then start the shell.

```sh
cmake --workflow --preset dev
./build/Debug/tsh
```

If your `CMakeUserPresets.json` defines `local`, substitute it for `dev` in
both CMake and CTest commands.

<details>
<summary>Build just the shell in Release mode</summary>

This build needs only CMake, Ninja and a GNU C23 compiler. It uses a separate
build directory so you can keep the development build.

```sh
cmake -S . -B build/shell -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build/shell
./build/shell/tsh
```

</details>

## Commands

`tsh [-p]` reads one command per line. The prompt appears when standard input
is the controlling terminal. The [lab driver](#shell-lab-traces) uses `-p`
to hide the prompt and merge standard error into standard output, including
output from child processes.

Whitespace separates arguments. Quotes, `$`, `|`, `<` and `>` are literal
characters. A final `&` starts an external command in the background.
Both `sleep 60 &` and `sleep 60&` work. Builtins always run in the shell.

For program names containing `/`, tsh uses the given path. Otherwise it
searches `PATH`. An empty entry means the current directory. If `PATH` is
unset, tsh uses the system search path. Executable scripts need a `#!`
interpreter line.

| Builtin                 | Effect                                                          |
| ----------------------- | --------------------------------------------------------------- |
| `jobs`                  | Show each job's number, leader PID, state and original command. |
| `bg [job]`              | Resume a stopped job in the background.                         |
| `fg [job]`              | Bring a job to the foreground and wait for it to stop or exit.  |
| `kill [-sig] target...` | Send a signal to each target. The default is `TERM`.            |
| `cd [dir]`              | Change directory. With no argument, go to `HOME`.               |
| `exit [status]`         | Exit with the last status or a decimal value from 0 to 255.     |
| `quit`                  | Exit with status 0.                                             |

### Job control

`bg` and `fg` accept a job number such as `%1` or the leader's PID.
At a terminal, both default to the job most recently started or stopped.
Scripts must specify the job. The shell has 64 job slots and reuses a slot
when its leader exits.

`kill -INT %1` signals the entire process group. A numeric PID targets one
process. Signals can be numbers or common uppercase names such as `INT`
and `SIGINT`. Use `kill -0 %1` to check whether the shell can signal a group.

When a foreground job stops, tsh saves its terminal settings. A later
`fg` restores them even after `bg`.
The shell restores its own settings after a stop or exit, so changes
made by `stty` do not persist at the prompt.

## Script input

A foreground program can read the bytes immediately after its command line.
Try this in your usual shell. The pipe feeds three lines to tsh.

```sh
printf 'dd bs=1 count=8 status=none\npayload\necho resumed\n' | ./build/Debug/tsh
```

```text
payload
resumed
```

`dd` reads exactly eight bytes, including the newline after `payload`.
When it exits, tsh reads the next command and runs `echo resumed`.
With file or pipe input, background programs read from `/dev/null`.
The shell still reports job stops and signal terminations while it waits
for the rest of a line.

### Exit status

The initial status is zero. Blank lines preserve it. At EOF, tsh runs any
final unterminated command and exits with the last status. On exit, it sends
`SIGHUP` to the remaining job groups.

| Event                                      | Status              |
| ------------------------------------------ | ------------------- |
| Foreground program exits normally          | Its exit status     |
| Foreground job stops or dies from a signal | 128 + signal number |
| Background job starts                      | 0                   |
| Program or interpreter missing             | 127                 |
| Other execution failure                    | 126                 |

## Tests

The development workflow runs clang-tidy during the build and enables
AddressSanitizer and UndefinedBehaviorSanitizer. CTest checks formatting
and runs the [batch](tests/test_batch.py) and [terminal](tests/test_pty.py)
suites. Both use Python's standard library. A small C program,
[trapsig](tests/trapsig.c), reports signals and terminal settings.

Run just the terminal scenarios with CTest.

```sh
ctest --preset dev -R '^pty\.'
```

<details>
<summary>Time individual tests or run one scenario</summary>

Pass `unittest` options after the executable paths. These commands show
the three slowest batch tests and run the suspend and resume scenario.

```sh
python3 tests/test_batch.py build/Debug/tsh --durations=3
python3 tests/test_pty.py build/Debug/tsh build/tests/Debug/trapsig -k suspend
```

</details>

### Shell Lab traces

In the extracted [Shell Lab handout](https://csapp.cs.cmu.edu/3e/shlab-handout.tar)
directory, build the four helpers and run the Perl driver. Replace the path
with the absolute path to your build.

```sh
make myspin mysplit mystop myint
./sdriver.pl -t trace15.txt -s /path/to/build/Debug/tsh -a "-p"
```

The driver sends `SIGINT` and `SIGTSTP` to tsh, which forwards them to
the foreground process group.

Compare the output with `tshref.out`. The reference comes from Linux, so
allow for differences in PIDs, signal numbers, `/bin/echo` and `/bin/ps`.
For traces 11–13, check the state of **both** the `mysplit` leader and
its child.

## Reading the source

Start in [main.c](src/main.c) and follow one line through
[parsing](src/parse.c) and [command dispatch](src/builtin.c).
For an external command, [exec.c](src/exec.c) finds the program and
[job.c](src/job.c) creates and tracks the process group. In an interactive
session, it also hands the terminal to the foreground job. See
[AGENTS.md](AGENTS.md) for the invariants behind these steps.
