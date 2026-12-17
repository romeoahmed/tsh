/* Read and execute one command per line. */

#include <err.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <unistd.h>

#include "tsh.h"

static int eval(const char *line, int status) {
    const struct cmd c = parse_line(line);

    if (c.argc != 0) {
        status = run_command(&c, status);
    } else if (c.bg) {
        warnx("syntax error near '&'");
        status = 2;
    }

    free(c.argv);
    free(c.words);
    return status;
}

/*
 * A signal and input can arrive together. Reap children even when
 * pselect reports readable input. The caller checks for a prompt
 * interrupt before reading the next byte.
 */
static void wait_input(const sigset_t *mask) {
    while (!interactive || prompt_interrupted == 0) {
        fd_set input;
        FD_ZERO(&input);
        FD_SET(STDIN_FILENO, &input);

        int ready =
            pselect(STDIN_FILENO + 1, &input, nullptr, nullptr, nullptr, mask);
        if (ready == -1 && errno != EINTR) {
            err(1, "pselect");
        }

        if (sigchld_received != 0) {
            job_collect();
        }
        if (ready > 0) {
            return;
        }
    }
}

/* A noninteractive shell with no jobs can block directly in read. */
static int next_byte(const sigset_t *mask) {
    for (;;) {
        if (mask != nullptr) {
            wait_input(mask);
        }
        if (interactive && prompt_interrupted != 0) {
            return '\n';
        }

        unsigned char byte = 0;
        ssize_t n = read(STDIN_FILENO, &byte, 1);
        if (n >= 0) {
            return n == 0 ? EOF : byte;
        }
        if (errno != EINTR) {
            err(1, "stdin");
        }
    }
}

/*
 * The foreground child shares stdin with the shell. Read one byte at a
 * time so the child can read everything after the command's newline,
 * even when stdin is a pipe.
 */
static char *read_line(const char *prompt, const sigset_t *mask) {
    if (prompt != nullptr &&
        (fputs(prompt, stdout) == EOF || fflush(stdout) == EOF)) {
        err(1, "prompt");
    }

    char *line = nullptr;
    size_t len = 0;
    FILE *command = must(open_memstream(&line, &len));
    int ch = 0;
    while ((ch = next_byte(mask)) != EOF && ch != '\n') {
        if (fputc(ch, command) == EOF) {
            err(1, "command input");
        }
    }
    if (fclose(command) == EOF) {
        err(1, "command input");
    }

    if (interactive && prompt_interrupted != 0) {
        prompt_interrupted = 0;
        *line = '\0';
        if (prompt != nullptr) {
            putchar('\n');
        }
    }
    if (ch == EOF && len == 0) {
        free(line);
        return nullptr;
    }
    return line;
}

/*
 * Block SIGCHLD before collecting children. If a child changes state
 * before pselect starts waiting, the pending signal wakes the shell.
 * SIGINT needs the same protection at the prompt.
 */
static char *read_command(const char *prompt) {
    sigset_t blocked = {};
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGCHLD);
    sigaddset(&blocked, SIGINT);

    sigset_t saved = {};
    set_signal_mask(SIG_BLOCK, &blocked, &saved);
    job_collect();

    sigset_t mask = saved;
    sigdelset(&mask, SIGCHLD);
    const sigset_t *wait_mask =
        interactive || job_current() != nullptr ? &mask : nullptr;
    char *line = read_line(prompt, wait_mask);

    set_signal_mask(SIG_SETMASK, &saved, nullptr);
    return line;
}

int main(int argc, char *argv[]) {
    if (argc != 1 && (argc != 2 || strcmp(argv[1], "-p") != 0)) {
        fprintf(stderr, "usage: %s [-p]\n", argv[0]);
        return 2;
    }

    bool driver_mode = argc == 2;
    if (driver_mode && dup2(STDOUT_FILENO, STDERR_FILENO) == -1) {
        err(1, "dup2");
    }
    if (setvbuf(stdout, nullptr, _IOLBF, 0) != 0) {
        errx(1, "cannot line-buffer stdout");
    }

    job_init();
    const char *prompt = interactive && !driver_mode ? "tsh> " : nullptr;

    int status = 0;
    char *line = nullptr;
    while ((line = read_command(prompt)) != nullptr) {
        status = eval(line, status);
        free(line);
    }

    if (prompt != nullptr) {
        puts("exit");
    }
    job_hangup();
    return status;
}
