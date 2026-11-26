/*
 * Builtins run in the shell so they can change its directory, control its
 * jobs or exit with the previous command's status.  A %n operand names a
 * job's process group.  A numeric operand to kill names one process.
 */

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
    if (argc > 2 ||
        (argc == 2 && (!parse_number(argv[1], &status) || status > 255))) {
        warnx("usage: exit [0-255]");
        return 2;
    }
    job_hangup();
    exit(status);
}

static int b_jobs(size_t argc, char *const[]) {
    if (argc > 1) {
        warnx("usage: jobs");
        return 2;
    }
    job_notify(true);
    return 0;
}

static int move_job(size_t argc, char *const argv[]) {
    if (argc > 2) {
        warnx("usage: %s [job]", argv[0]);
        return 2;
    }
    job_collect();
    struct job *j = argc == 2 ? job_find(argv[1]) : job_current();
    if (j == nullptr) {
        if (argc == 2) {
            warnx("%s: %s: no such job", argv[0], argv[1]);
        } else {
            warnx("%s: no current job", argv[0]);
        }
        return 1;
    }
    if (j->state == JOB_DONE) {
        warnx("%s: %%%d: job has terminated", argv[0], job_id(j));
        return 1;
    }
    if (strcmp(argv[0], "fg") == 0) {
        puts(j->cmd);
        return job_fg(j);
    }
    if (j->state == JOB_RUNNING) {
        warnx("bg: %%%d: job already in background", job_id(j));
        return 1;
    }
    return job_bg(j);
}

static bool kill_one(const char *arg, int sig) {
    int pid = 0;

    if (arg[0] == '%') {
        struct job *j = job_find(arg);
        if (j == nullptr || j->state == JOB_DONE) {
            warnx("kill: %s: no such job", arg);
        } else if (job_kill(j, sig)) {
            return true;
        } else {
            warn("kill: %s", arg);
        }
    } else if (!parse_number(arg, &pid) || pid == 0) {
        warnx("kill: %s: not a process id", arg);
    } else if (kill(pid, sig) == -1) {
        warn("kill: %s", arg);
    } else {
        return true;
    }
    return false;
}

static int b_kill(size_t argc, char *const argv[]) {
    int sig = SIGTERM;
    size_t i = 1;

    if (argc > 1 && argv[1][0] == '-') {
        sig = sig_number(argv[1] + 1);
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
    {"jobs", b_jobs}, {"kill", b_kill},
};

/* On a match, replace the previous command status with the builtin result. */
bool builtin(size_t argc, char *const argv[], int *status) {
    if (strcmp(argv[0], "exit") == 0) {
        *status = b_exit(argc, argv, *status);
        return true;
    }
    for (size_t i = 0; i < countof(builtins); i++) {
        if (strcmp(argv[0], builtins[i].name) == 0) {
            *status = builtins[i].run(argc, argv);
            return true;
        }
    }
    return false;
}
