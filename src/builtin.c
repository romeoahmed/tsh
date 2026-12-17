/* Dispatch commands and run builtins in the shell process. */

#include <err.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "tsh.h"

static int b_cd(size_t argc, char *const argv[]) {
    if (argc > 2) {
        warnx("usage: cd [dir]");
        return 2;
    }

    const char *dir = argc == 2 ? argv[1] : getenv("HOME");
    if (dir == nullptr) {
        warnx("cd: HOME not set");
        return 1;
    }
    if (chdir(dir) == -1) {
        warn("cd: %s", dir);
        return 1;
    }
    return 0;
}

static int b_exit(size_t argc, char *const argv[], int status) {
    if (argc == 2) {
        status = parse_number(argv[1]);
    }
    if (argc > 2 || status < 0 || status > 255) {
        warnx("usage: exit [0-255]");
        return 2;
    }
    job_hangup();
    exit(status);
}

static int b_quit(size_t argc, char *const argv[]) {
    if (argc != 1) {
        warnx("usage: quit");
        return 2;
    }
    return b_exit(argc, argv, 0);
}

static int b_jobs(size_t argc, char *const[]) {
    if (argc > 1) {
        warnx("usage: jobs");
        return 2;
    }
    job_list();
    return 0;
}

/* Keep PID and job ID diagnostics consistent with the Shell Lab traces. */
static struct job *select_job(char *const argv[]) {
    const char *name = argv[0];
    const char *arg = argv[1];

    if (arg == nullptr) {
        if (!interactive) {
            fprintf(stderr, "%s command requires PID or %%jobid argument\n",
                    name);
            return nullptr;
        }
        struct job *j = job_current();
        if (j == nullptr) {
            warnx("%s: no current job", name);
        }
        return j;
    }

    bool jid = arg[0] == '%';
    int id = parse_number(jid ? arg + 1 : arg);
    if (id <= 0) {
        fprintf(stderr, "%s: argument must be a PID or %%jobid\n", name);
        return nullptr;
    }

    struct job *j = jid ? job_by_jid(id) : job_by_pid(id);
    if (j != nullptr) {
        return j;
    }
    if (jid) {
        fprintf(stderr, "%s: No such job\n", arg);
    } else {
        fprintf(stderr, "(%s): No such process\n", arg);
    }
    return nullptr;
}

static int move_job(size_t argc, char *const argv[]) {
    if (argc > 2) {
        warnx("usage: %s [job]", argv[0]);
        return 2;
    }

    job_collect();
    struct job *j = select_job(argv);
    if (j == nullptr) {
        return 1;
    }
    return strcmp(argv[0], "fg") == 0 ? job_fg(j) : job_bg(j);
}

/* A job ID addresses the whole process group. A PID addresses one process. */
static bool kill_one(const char *arg, int sig) {
    if (arg[0] == '%') {
        const struct job *j = job_by_jid(parse_number(arg + 1));
        if (j == nullptr) {
            warnx("kill: %s: no such job", arg);
            return false;
        }
        if (job_kill(j, sig)) {
            return true;
        }
    } else {
        int pid = parse_number(arg);
        if (pid <= 0) {
            warnx("kill: %s: not a process id", arg);
            return false;
        }
        if (kill(pid, sig) == 0) {
            return true;
        }
    }
    warn("kill: %s", arg);
    return false;
}

static int b_kill(size_t argc, char *const argv[]) {
    int sig = SIGTERM;
    size_t i = 1;

    if (argc > 1 && argv[1][0] == '-') {
        sig = parse_signal(argv[1] + 1);
        if (sig == -1) {
            warnx("kill: %s: unknown signal", argv[1] + 1);
            return 2;
        }
        i++;
    }
    if (i == argc) {
        warnx("usage: kill [-sig] %%job | pid ...");
        return 2;
    }

    job_collect();
    int status = 0;
    for (; i < argc; i++) {
        if (!kill_one(argv[i], sig)) {
            status = 1;
        }
    }
    return status;
}

static const struct {
    const char *name;
    int (*run)(size_t argc, char *const argv[]);
} builtins[] = {
    {"bg", move_job}, {"cd", b_cd},     {"fg", move_job},
    {"jobs", b_jobs}, {"kill", b_kill}, {"quit", b_quit},
};

/* Only exit needs the previous command's status. */
int run_command(const struct cmd *c, int last_status) {
    const char *name = c->argv[0];
    if (strcmp(name, "exit") == 0) {
        return b_exit(c->argc, c->argv, last_status);
    }

    for (size_t i = 0; i < countof(builtins); i++) {
        if (strcmp(name, builtins[i].name) == 0) {
            return builtins[i].run(c->argc, c->argv);
        }
    }
    return run_external(c);
}
