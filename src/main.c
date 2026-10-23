/*
 * tsh: a small shell with job control.
 *
 * The shell reads one command per line and splits it into words at
 * blanks.  The first word names a builtin or a program to run as a job.
 * A job is one process in a process group of its own.  With a trailing
 * "&" the job runs in the background; otherwise the shell waits until it
 * finishes or stops.
 *
 * Job control follows the terminal model used by real shells.  The
 * process group that owns the terminal is the foreground, and the
 * terminal driver sends ^C (SIGINT) and ^Z (SIGTSTP) straight to that
 * group.  The shell never forwards those keys.  Its part is to decide who
 * owns the terminal (job.c), and it sends signals itself only for fg, bg,
 * kill and on exit.
 *
 * Everything happens synchronously in the loop below.  Job state changes
 * are collected with waitpid(2): blocking while a foreground job runs,
 * and polling before each prompt.  No signal handler touches shared
 * state; the only handler, for SIGINT, exists to interrupt reading a
 * line.
 *
 * When standard input is not a terminal, tsh runs commands and jobs the
 * same way but leaves out what needs a terminal: the prompt and handing
 * the terminal over.
 */

#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "tsh.h"

static void eval(char *line) {
    struct cmd c = parse_line(line);

    if (c.argc == 0) {
        if (c.bg) {
            warnx("syntax error near '&'");
        }
    } else if (!builtin(c.argc, c.argv)) {
        char *file = lookup(c.argv[0]);
        if (file != nullptr) {
            job_start(file, &c);
        }
        free(file);
    }
    free(c.argv);
}

int main(int argc, char *argv[]) {
    if (argc != 1) {
        fprintf(stderr, "usage: %s\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    job_init();

    char *line = nullptr;
    size_t size = 0;
    for (;;) {
        job_notify(false);
        if (interactive) {
            fputs("tsh> ", stdout);
            fflush(stdout);
        }
        if (getline(&line, &size, stdin) != -1) {
            eval(line);
        } else if (feof(stdin)) {
            break;
        } else if (errno == EINTR) {
            /* ^C at the prompt; the terminal has dropped the line. */
            clearerr(stdin);
            putchar('\n');
        } else {
            err(1, "stdin");
        }
    }
    free(line);
    if (interactive) {
        puts("exit");
    }
    job_hangup();
    return job_status();
}
