/*
 * Builtin commands.
 *
 * These run inside the shell because they act on the shell itself: cd
 * changes its working directory, exit ends it, and the rest work on its
 * job table, which no other process can see.
 *
 *     cd [dir]                change directory, by default to $HOME
 *     exit [status]           hang up on remaining jobs and exit
 *     jobs                    list jobs
 *     fg [job]                continue a job in the foreground
 *     bg [job]                continue a stopped job in the background
 *     kill [-sig] target...   send a signal, SIGTERM by default
 *
 * A job is %n or a process id and defaults to the current job.  A kill
 * target is %n for a whole job, or any process id.
 */

#include <err.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "tsh.h"

static void b_cd(int argc, char **argv) {
    if (argc > 2) {
        warnx("usage: cd [dir]");
        return;
    }
    const char *dir = argc == 2 ? argv[1] : getenv("HOME");
    if (dir == nullptr) {
        warnx("cd: HOME not set");
    } else if (chdir(dir) == -1) {
        warn("cd: %s", dir);
    }
}

static void b_exit(int argc, char **argv) {
    int status = job_status();

    if (argc > 2 ||
        (argc == 2 && (!parse_number(argv[1], &status) || status > 255))) {
        warnx("usage: exit [0-255]");
        return;
    }
    job_hangup();
    exit(status);
}

static void b_jobs(int argc, [[maybe_unused]] char **argv) {
    if (argc > 1) {
        warnx("usage: jobs");
        return;
    }
    job_notify(true);
}

/* The job that fg or bg acts on, or nullptr after saying why not. */
static struct job *target(int argc, char **argv) {
    if (argc > 2) {
        warnx("usage: %s [job]", argv[0]);
        return nullptr;
    }
    struct job *j = argc == 2 ? job_find(argv[1]) : job_current();
    if (j == nullptr) {
        if (argc == 2) {
            warnx("%s: %s: no such job", argv[0], argv[1]);
        } else {
            warnx("%s: no current job", argv[0]);
        }
        return nullptr;
    }
    if (j->state == JOB_DONE) {
        warnx("%s: %%%d: job has terminated", argv[0], job_id(j));
        return nullptr;
    }
    return j;
}

static void b_fg(int argc, char **argv) {
    struct job *j = target(argc, argv);

    if (j != nullptr) {
        puts(j->cmd);
        job_fg(j);
    }
}

static void b_bg(int argc, char **argv) {
    struct job *j = target(argc, argv);

    if (j == nullptr) {
        return;
    }
    if (j->state == JOB_RUNNING) {
        warnx("bg: %%%d: job already in background", job_id(j));
        return;
    }
    job_bg(j);
}

/* Where kill sends to: the group of job %n, or process pid. */
static bool kill_target(const char *arg, pid_t *pid) {
    int n;

    if (arg[0] == '%') {
        struct job *j = job_find(arg);
        if (j == nullptr) {
            warnx("kill: %s: no such job", arg);
            return false;
        }
        *pid = -j->pid;
    } else if (parse_number(arg, &n) && n != 0) {
        *pid = n;
    } else {
        warnx("kill: %s: not a process id", arg);
        return false;
    }
    return true;
}

static void b_kill(int argc, char **argv) {
    int sig = SIGTERM;
    int i = 1;

    if (argc > 1 && argv[1][0] == '-') {
        sig = sig_number(argv[1] + 1);
        if (sig == -1) {
            warnx("kill: %s: unknown signal", argv[1] + 1);
            return;
        }
        i++;
    }
    if (i == argc) {
        warnx("usage: kill [-sig] %%job | pid ...");
        return;
    }
    for (; i < argc; i++) {
        pid_t pid;
        if (kill_target(argv[i], &pid) && kill(pid, sig) == -1) {
            warn("kill: %s", argv[i]);
        }
    }
}

static const struct {
    const char *name;
    void (*run)(int argc, char **argv);
} builtins[] = {
    {"bg", b_bg}, {"cd", b_cd},     {"exit", b_exit},
    {"fg", b_fg}, {"jobs", b_jobs}, {"kill", b_kill},
};

/* Run argv if it is a builtin and say whether it was. */
bool builtin(int argc, char **argv) {
    for (size_t i = 0; i < countof(builtins); i++) {
        if (strcmp(argv[0], builtins[i].name) == 0) {
            builtins[i].run(argc, argv);
            return true;
        }
    }
    return false;
}
