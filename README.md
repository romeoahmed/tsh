# tsh

tsh is a small job-control shell for Linux and macOS, written in GNU C23.
Each external command runs in its own process group. You can stop a job
with Ctrl-Z, let it run in the background, and bring it back to the terminal.

## Build and run

You need CMake 4.5 or later, Ninja, a GNU C23 compiler such as GCC 15
or Clang 21, and clang-tidy and clang-format 22 or later. Run these
commands from the repository root.

```sh
cmake --workflow --preset dev
./build/Debug/tsh
```

The workflow configures a Debug build, compiles it, and runs the tests.
On macOS with Homebrew LLVM, select its tools before the first configure
with `export PATH="$(brew --prefix llvm)/bin:$PATH"` and `export CC=clang`.

## Try job control

Start `sleep`, press Ctrl-Z, then try `bg` and `fg`. Once the job is back
in the foreground, press Ctrl-C to end it.

```text
tsh> sleep 60
^Z
[1]+ Stopped                 sleep 60
tsh> bg
[1]+ sleep 60 &
tsh> fg
sleep 60
^C
tsh> exit 0
```

The terminal sends those keystrokes as signals to its foreground process
group. When the foreground job stops, tsh saves its terminal settings
and restores its own. Bringing the job back with `fg` restores the job's settings.

## Commands

Enter one command per line. Whitespace separates arguments. A final
`&`, attached or separate, starts an external command in the background.
Quoting, expansion, pipelines and redirection are outside tsh's grammar.
Program names are searched for in `PATH` unless they contain a slash.
Executable scripts need a `#!` line naming their interpreter.

| Builtin                 | Effect                                                                 |
| ----------------------- | ---------------------------------------------------------------------- |
| `cd [dir]`              | Change directory. The default is `$HOME`.                              |
| `jobs`                  | List jobs and their states.                                            |
| `fg [job]`              | Bring a job to the foreground, resuming it if stopped.                 |
| `bg [job]`              | Resume a stopped job in the background.                                |
| `kill [-sig] target...` | Send a signal to each target. The default is `TERM`.                   |
| `exit [status]`         | Send `SIGHUP` to remaining jobs and exit. An explicit status is 0–255. |

For `fg` and `bg`, give a job number such as `%1` or the job leader's PID.
The default is the current job, marked `+` in the listing. This is the
live job most recently started or stopped. For `kill`, `%1` signals the
whole group and a PID signals one process. Signals can be named
(`INT` or `SIGINT`, for example) or numbered.

## File and pipe input

A foreground command shares tsh's standard input. Try this from your
usual shell. The second line becomes input to `cat`.

```sh
printf 'cat\nhello from stdin\n' | ./build/Debug/tsh
```

With file or pipe input, background jobs read from `/dev/null`. tsh
forwards SIGINT to the foreground group unless it inherited SIGINT
blocked or ignored.

End of input and plain `exit` return the last command's status, initially
zero. Blank lines preserve it. A missing program or interpreter gives
status 127. Other execution failures give 126.
