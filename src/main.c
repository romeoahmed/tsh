/* Read and execute one command per line. */

#include <err.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <unistd.h>

#include "tsh.h"

static int eval(const char *line, int status) {
    struct cmd c = parse_line(line);
    if (c.argc == 0 && c.bg) {
        warnx("syntax error near '&'");
        status = 2;
    } else if (c.argc != 0) {
        status = run_builtin(c.argc, c.argv, status);
        if (status < 0) {
            status = run_external(&c, line);
        }
    }
    free(c.argv);
    free(c.words);
    return status;
}

/*
 * Unblock SIGCHLD in pselect so a child that exits just before the wait
 * still wakes the shell. Readable input and a signal can arrive together.
 */
static void wait_input(const sigset_t *mask) {
    while (!interactive || prompt_interrupted == 0) {
        fd_set input;
        FD_ZERO(&input);
        FD_SET(STDIN_FILENO, &input);
        int ready = pselect(1, &input, nullptr, nullptr, nullptr, mask);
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
 * A pipe or terminal cannot take back bytes read past the newline.
 * Leave the next byte for the foreground program.
 */
static char *stream_line(const char *prompt, const sigset_t *mask) {
    if (prompt != nullptr) {
        fputs(prompt, stdout);
        fflush(stdout);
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
    if (interactive && prompt_interrupted) {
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
 * getline may read ahead. Flush the input stream to leave the shared file
 * offset at the end of this command. Clear EOF after an unterminated line
 * because a child may reposition the file before the next read.
 */
static char *file_line(void) {
    char *line = nullptr;
    size_t size = 0;
    ssize_t n = getline(&line, &size, stdin);
    if (ferror(stdin) || (n == -1 && !feof(stdin))) {
        err(1, "stdin");
    }
    if (n == -1) {
        free(line);
        return nullptr;
    }
    if (fflush(stdin) == EOF) {
        err(1, "stdin");
    }
    clearerr(stdin);
    if (line[n - 1] == '\n') {
        line[n - 1] = '\0';
    }
    return line;
}

static char *read_command(const char *prompt, bool regular_file) {
    sigset_t blocked = {};
    sigemptyset(&blocked);
    sigaddset(&blocked, SIGCHLD);
    sigaddset(&blocked, SIGINT);
    sigset_t saved = {};
    sigprocmask(SIG_BLOCK, &blocked, &saved);
    job_collect();
    char *line = nullptr;
    if (regular_file) {
        line = file_line();
    } else {
        sigset_t mask = saved;
        sigdelset(&mask, SIGCHLD);
        line = stream_line(
            prompt, interactive || job_current() != nullptr ? &mask : nullptr);
    }
    sigprocmask(SIG_SETMASK, &saved, nullptr);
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
    struct stat st = {};
    if (fstat(STDIN_FILENO, &st) == -1) {
        err(1, "stdin");
    }
    job_init();
    const char *prompt = interactive && !driver_mode ? "tsh> " : nullptr;
    int status = 0;
    char *line = nullptr;
    while ((line = read_command(prompt, S_ISREG(st.st_mode))) != nullptr) {
        status = eval(line, status);
        free(line);
    }
    if (prompt != nullptr) {
        puts("exit");
    }
    job_hangup();
    return status;
}
