# tsh

tsh is a job-control shell for macOS and Linux, written in GNU C23.
It runs one command per line and puts each external job in its own process
group. It implements the [CS:APP Shell Lab](https://csapp.cs.cmu.edu/3e/labs.html).

## Build and run

The development presets require CMake 4.5 or later, Ninja, a GNU C23
compiler such as GCC 15 or Clang 21, and clang-format and clang-tidy 22
or later. If `CMakeUserPresets.json` defines `local`, run from the repository root.

```sh
cmake --workflow --preset local
./build/Debug/tsh
```

Use `cmake --workflow --preset dev` in a fresh checkout. To select Homebrew
LLVM on macOS, run `export PATH="$(brew --prefix llvm)/bin:$PATH" CC=clang`
before configuring. Both workflows build and test Debug with warnings as errors,
clang-tidy, AddressSanitizer and UndefinedBehaviorSanitizer. Ubuntu CI uses `ci`.

## Invocation and commands

`tsh [-p]` reads standard input and prints `tsh> ` at a terminal. The
`-p` option suppresses the prompt and redirects standard error to
standard output for the lab driver. External programs inherit that redirection.

Whitespace separates arguments. A final `&`, attached or separate, starts
an external command in the background. Quotes, `$`, `|`, `<` and `>` are
ordinary characters. A name containing a slash is a pathname. Other names
are looked up in `PATH`. An empty entry names the current directory. If
`PATH` is unset, tsh uses the system search path. Executable scripts need
a `#!` interpreter line.

| Builtin                 | Effect                                                                |
| ----------------------- | --------------------------------------------------------------------- |
| `jobs`                  | List each live job's number, leader PID, state and original command.  |
| `bg [job]`              | Resume a stopped job in the background.                               |
| `fg [job]`              | Bring the job to the foreground and wait for it to stop or exit.      |
| `kill [-sig] target...` | Send a signal to each target. The default is `TERM`.                  |
| `cd [dir]`              | Change directory. The default is the value of `HOME`.                 |
| `exit [status]`         | Exit with the last command's status or a decimal value from 0 to 255. |
| `quit`                  | Exit with status 0.                                                   |

For `bg` and `fg`, give a job number such as `%1` or the leader's PID.
At a terminal, omitting the operand selects the live job most recently
started or stopped. A script must supply the operand. For `kill`, a job
number selects the whole process group and a PID selects one process.
Give the signal as a number or a common uppercase name such as `TERM` or
`SIGINT`. Signal 0 checks whether the target can be signalled.

## Job control

In this macOS session, Ctrl-Z stops `sleep` and Ctrl-C terminates it.
The number in brackets identifies a job slot (1–64). tsh reuses the slot
when the leader exits. The number in parentheses is the leader's PID.

```text
tsh> sleep 60
^Z
Job [1] (4123) stopped by signal 18
tsh> bg %1
[1] (4123) sleep 60
tsh> jobs
[1] (4123) Running sleep 60
tsh> fg %1
^C
Job [1] (4123) terminated by signal 2
```

When a foreground job stops, tsh reclaims the terminal, saves the job's
settings and restores its own. A later `fg` restores the saved settings
even after `bg`. tsh forwards `SIGINT` and `SIGTSTP` sent to its PID to
the foreground group. With file or pipe input, child processes inherit
the caller's signal mask and ignored terminal signals.

## Script input and exit status

A foreground program shares tsh's standard input, starting at the byte
after its command line. Here `cat` reads the second line.

```sh
printf 'cat\nhello from stdin\n' | ./build/Debug/tsh
```

With file or pipe input, background programs read from `/dev/null`.
The shell reaps children while waiting for more input, including while
a pipe contains only part of a command.

A foreground command supplies its exit status. A signal stop or termination
gives 128 plus the signal number. A missing program or interpreter gives 127.
Other execution failures give 126. Starting a background job succeeds with
status 0. Blank lines preserve the last status, initially zero. End of input
returns that status. On exit, tsh sends `SIGHUP` to the remaining job groups.

## Shell Lab traces

From the original handout directory, build the helper programs and run
the driver with the path to your tsh executable.

```sh
./sdriver.pl -t trace15.txt -s /path/to/build/Debug/tsh -a "-p"
```

The reference output comes from Linux. PIDs, signal numbers and output from
`/bin/echo` and `/bin/ps` vary by host. Traces 11–13 check the states of
both the `mysplit` leader and its child.
