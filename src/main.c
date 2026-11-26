/*
 * Read one command per line.  The last command status survives blank
 * lines and supplies the default for exit and end of input.  Batch input
 * is unbuffered so a foreground child can read from the same descriptor
 * immediately after its command line, even on a pipe.
 */

#include <err.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "tsh.h"

static int eval(char *line, int status) {
    struct cmd c = parse_line(line);

    if (c.argc == 0) {
        if (c.bg) {
            status = 2;
            warnx("syntax error near '&'");
        }
    } else if (!builtin(c.argc, c.argv, &status)) {
        char *file = lookup(c.argv[0], &status);
        if (file != nullptr) {
            status = job_start(file, &c);
        }
        free(file);
    }
    free(c.argv);
    return status;
}

int main(int argc, char *argv[]) {
    if (argc != 1) {
        fprintf(stderr, "usage: %s\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    job_init();

    if (!interactive && setvbuf(stdin, nullptr, _IONBF, 0) != 0) {
        errx(1, "cannot disable stdin buffering");
    }
    int status = 0;
    char *line = nullptr;
    size_t size = 0;
    for (;;) {
        job_notify(false);
        if (interactive) {
            fputs("tsh> ", stdout);
            fflush(stdout);
        }
        if (getline(&line, &size, stdin) != -1) {
            status = eval(line, status);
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
    return status;
}
