/*
 * tsh: a small shell with job control.
 *
 * Each line is one command: words separated by blanks, the first naming a
 * builtin or a program.  A program runs as a job, one process in its own
 * process group.  A trailing "&" runs it in the background; otherwise the
 * shell waits until it ends or stops.
 *
 * The process group that owns the terminal is the foreground, and the
 * terminal driver sends it ^C (SIGINT) and ^Z (SIGTSTP) directly.  The
 * shell only decides who owns the terminal (job.c); it sends signals
 * itself just for fg, bg, kill and exit.
 *
 * Everything is synchronous.  Job state comes from waitpid(2), blocking
 * for a foreground job and polling before each prompt.  The one signal
 * handler, for SIGINT, only interrupts reading, so ^C abandons the line.
 *
 * Without a terminal on standard input there is no prompt and no
 * terminal handoff; jobs run the same way.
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
