/*
 * Jobs: starting them, moving them between foreground and background,
 * and keeping track of what happened to them.
 *
 * Each job is a single process that leads its own process group, so the
 * job's pid is also its process group id.  Signals for a job go to the
 * whole group, and the terminal is handed to the group.  That keeps
 * working when a job is someday more than one process.
 *
 * Whoever owns the terminal is in the foreground: the terminal driver
 * delivers ^C and ^Z to that process group, and a background group that
 * reads from the terminal is stopped with SIGTTIN.  To run a job in the
 * foreground the shell gives it the terminal with tcsetpgrp(3) and takes
 * the terminal back when the job stops or ends.  A stopped job's
 * terminal modes are saved and restored when it is continued in the
 * foreground; the shell's own modes are restored every time it gets the
 * terminal back.
 *
 * After fork both the shell and the child put the child into its own
 * group, and for a foreground job the child takes the terminal itself.
 * Doing it on both sides closes the race where either runs first: the
 * child must not exec before it is in its group and owns the terminal,
 * and the shell must not wait on or signal a group that does not exist
 * yet.  The calls on the losing side fail harmlessly and are ignored.
 *
 * The shell ignores the job control signals, so ^Z or a background read
 * never stops the shell itself; that also lets it call tcsetpgrp(3)
 * while it is in the background.  SIGINT is caught only to interrupt a
 * read at the prompt.  The child puts all of these back to their
 * defaults before it executes the program.  Signals are blocked across
 * fork until then: a ^C or kill that reaches the new job early stays
 * pending and takes its default action, instead of running the shell's
 * handler in the child and getting lost.
 *
 * State changes are collected with waitpid(2) and nowhere else: blocking
 * while a foreground job runs, and with WNOHANG before each prompt.  No
 * signal handler touches the job table, so it needs no locking.  Changes
 * to background jobs are reported before the next prompt, as other
 * shells do by default.
 */

#include <err.h>
#include <errno.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "tsh.h"

static_assert(sizeof(pid_t) <= sizeof(int)); /* pids are parsed as int */

static constexpr int shell_sigs[] = {
    SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU,
};

bool interactive;
static struct job jobs[max_jobs];
static size_t seq;
static int last_status;
static struct termios shell_tmodes;

/* Being caught is all it takes to interrupt a read. */
static void onintr(int) {}

void job_init(void) {
    interactive = isatty(STDIN_FILENO) == 1;

    /* If we were started in the background, wait to be brought forward. */
    if (interactive) {
        for (pid_t pgrp; (pgrp = getpgrp()) != tcgetpgrp(STDIN_FILENO);) {
            kill(-pgrp, SIGTTIN);
        }
    }

    /* No SA_RESTART, so that ^C interrupts getline() at the prompt. */
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        struct sigaction sa = {
            .sa_handler = shell_sigs[i] == SIGINT ? onintr : SIG_IGN,
        };
        sigemptyset(&sa.sa_mask);
        if (sigaction(shell_sigs[i], &sa, nullptr) == -1) {
            err(1, "sigaction");
        }
    }

    if (!interactive) {
        return;
    }
    pid_t pid = getpid();
    if (getpgrp() != pid && setpgid(pid, pid) == -1) {
        err(1, "setpgid");
    }
    if (tcsetpgrp(STDIN_FILENO, pid) == -1) {
        err(1, "tcsetpgrp");
    }
    if (tcgetattr(STDIN_FILENO, &shell_tmodes) == -1) {
        err(1, "tcgetattr");
    }
}

/* In the child: default actions for the shell's signals, then unblock. */
static void sig_default(void) {
    struct sigaction sa = {.sa_handler = SIG_DFL};
    sigset_t none = {};

    sigemptyset(&sa.sa_mask);
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        sigaction(shell_sigs[i], &sa, nullptr);
    }
    sigemptyset(&none);
    sigprocmask(SIG_SETMASK, &none, nullptr);
}

int job_id(const struct job *j) { return (int)(j - jobs) + 1; }

int job_status(void) { return last_status; }

/*
 * Take a free slot for a job running argv.  The slot belongs to the job
 * from now on, even before it has a process.
 */
struct job *job_alloc(char *const argv[]) {
    auto j = jobs;
    while (j < jobs + max_jobs && j->cmd != nullptr) {
        j++;
    }
    if (j == jobs + max_jobs) {
        warnx("too many jobs");
        return nullptr;
    }

    size_t len = 1;
    for (auto a = argv; *a != nullptr; a++) {
        len += strlen(*a) + 1;
    }
    char *cmd = must(malloc(len));
    char *p = cmd;
    for (auto a = argv; *a != nullptr; a++) {
        if (a != argv) {
            *p++ = ' ';
        }
        p = stpcpy(p, *a);
    }
    *p = '\0';

    *j = (struct job){
        .cmd = cmd,
        .state = JOB_RUNNING,
        .seq = ++seq,
        .tmodes = shell_tmodes,
    };
    return j;
}

void job_free(struct job *j) {
    free(j->cmd);
    *j = (struct job){};
}

static struct job *job_bypid(pid_t pid) {
    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->cmd != nullptr && j->pid == pid) {
            return j;
        }
    }
    return nullptr;
}

/* Find a job by "%n", its job number, or by its process id. */
struct job *job_find(const char spec[static 1]) {
    int n = 0;

    if (spec[0] == '%') {
        if (!parse_number(spec + 1, &n) || n < 1 || n > max_jobs) {
            return nullptr;
        }
        return jobs[n - 1].cmd != nullptr ? &jobs[n - 1] : nullptr;
    }
    if (!parse_number(spec, &n) || n == 0) {
        return nullptr;
    }
    return job_bypid(n);
}

/*
 * The current job is the one fg and bg act on by default: the job most
 * recently started in the background or stopped.
 */
struct job *job_current(void) {
    struct job *cur = nullptr;

    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->cmd != nullptr && j->state != JOB_DONE &&
            (cur == nullptr || j->seq > cur->seq)) {
            cur = j;
        }
    }
    return cur;
}

static constexpr size_t describe_len = sizeof("Signal 2147483647");

/* How the job is doing, in words, using buf for the words that vary. */
static const char *describe(const struct job *j,
                            char buf[static describe_len]) {
    int status = j->status;
    int sig = 0;

    switch (j->state) {
    case JOB_RUNNING:
        return "Running";
    case JOB_STOPPED:
        sig = WSTOPSIG(status);
        break;
    case JOB_DONE:
        if (WIFSIGNALED(status)) {
            sig = WTERMSIG(status);
            break;
        }
        if (WEXITSTATUS(status) == 0) {
            return "Done";
        }
        snprintf(buf, describe_len, "Exit %d", WEXITSTATUS(status));
        return buf;
    default:
        unreachable();
    }

    const char *text = sig_text(sig);
    if (text == nullptr) {
        snprintf(buf, describe_len, "Signal %d", sig);
        text = buf;
    }
    return text;
}

/* The current job is marked with '+'. */
static char mark(const struct job *j) { return j == job_current() ? '+' : ' '; }

static void print(const struct job *j) {
    printf("[%d]%c %-24s%s%s\n", job_id(j), mark(j),
           describe(j, (char[describe_len]){}), j->cmd,
           j->state == JOB_RUNNING ? " &" : "");
}

static void record(pid_t pid, int status) {
    struct job *j = job_bypid(pid);

    if (j == nullptr) {
        return;
    }
    j->status = status;
    if (WIFCONTINUED(status)) {
        j->state = JOB_RUNNING;
        return;
    }
    j->notify = true;
    if (WIFSTOPPED(status)) {
        j->state = JOB_STOPPED;
        j->seq = ++seq;
    } else {
        j->state = JOB_DONE;
    }
}

/*
 * Collect state changes without waiting, then report the jobs that
 * changed, or all jobs, and forget those that are done.
 */
void job_notify(bool all) {
    int status = 0;
    for (pid_t pid;
         (pid = waitpid(-1, &status, WNOHANG | WUNTRACED | WCONTINUED)) > 0;) {
        record(pid, status);
    }

    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->cmd == nullptr || !(all || j->notify)) {
            continue;
        }
        print(j);
        j->notify = false;
        if (j->state == JOB_DONE) {
            job_free(j);
        }
    }
}

static bool resume(struct job *j) {
    if (kill(-j->pid, SIGCONT) == -1) {
        warn("%%%d", job_id(j));
        return false;
    }
    j->state = JOB_RUNNING;
    return true;
}

/* Give j the terminal, with the modes it had if it was stopped. */
static void give_terminal(const struct job *j) {
    if (interactive) {
        tcsetpgrp(STDIN_FILENO, j->pid);
        if (j->state == JOB_STOPPED) {
            tcsetattr(STDIN_FILENO, TCSADRAIN, &j->tmodes);
        }
    }
}

/* Take the terminal back from j, keeping its modes if it stopped. */
static void take_terminal(struct job *j) {
    if (interactive) {
        tcsetpgrp(STDIN_FILENO, getpgrp());
        if (j->state == JOB_STOPPED) {
            tcgetattr(STDIN_FILENO, &j->tmodes);
        }
        tcsetattr(STDIN_FILENO, TCSADRAIN, &shell_tmodes);
    }
}

static void wait_for(const struct job *j) {
    while (j->state == JOB_RUNNING) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, WUNTRACED);
        if (pid != -1) {
            record(pid, status);
        } else if (errno != EINTR) {
            err(1, "waitpid");
        }
    }
}

/*
 * A foreground job has stopped or ended.  Keep its status, and report it
 * unless it simply exited.  The report starts on a new line, after the
 * ^Z or ^C the terminal echoed.
 */
static void settle(struct job *j) {
    j->notify = false;
    if (j->state == JOB_STOPPED) {
        last_status = 128 + WSTOPSIG(j->status);
        putchar('\n');
        print(j);
        return;
    }
    if (WIFSIGNALED(j->status)) {
        int sig = WTERMSIG(j->status);
        last_status = 128 + sig;
        if (sig == SIGINT) {
            putchar('\n');
        } else {
            puts(describe(j, (char[describe_len]){}));
        }
    } else {
        last_status = WEXITSTATUS(j->status);
    }
    job_free(j);
}

/* Run j in the foreground until it stops or ends, continuing it first. */
void job_fg(struct job *j) {
    give_terminal(j);
    if (j->state == JOB_RUNNING || resume(j)) {
        wait_for(j);
    }
    take_terminal(j);
    settle(j);
}

/* Continue a stopped job in the background. */
void job_bg(struct job *j) {
    if (resume(j)) {
        printf("[%d]%c %s &\n", job_id(j), mark(j), j->cmd);
    }
}

/*
 * Send sig to job j.  As other shells do, a stopped job that is told to
 * terminate or hang up is continued too, so that it can.
 */
bool job_kill(struct job *j, int sig) {
    if (kill(-j->pid, sig) == -1) {
        return false;
    }
    if (j->state == JOB_STOPPED && (sig == SIGTERM || sig == SIGHUP)) {
        kill(-j->pid, SIGCONT);
    }
    return true;
}

/* Run file as a new job, in the foreground unless c asks otherwise. */
void job_start(const char file[static 1], const struct cmd *c) {
    struct job *j = job_alloc(c->argv);
    if (j == nullptr) {
        return;
    }

    sigset_t all = {};
    sigset_t saved = {};
    sigfillset(&all);
    sigprocmask(SIG_BLOCK, &all, &saved);
    pid_t pid = fork();
    if (pid == 0) {
        pid = getpid();
        setpgid(pid, pid);
        if (interactive && !c->bg) {
            tcsetpgrp(STDIN_FILENO, pid);
        }
        sig_default();
        execute(file, c->argv);
    }
    sigprocmask(SIG_SETMASK, &saved, nullptr);
    if (pid == -1) {
        warn("fork");
        job_free(j);
        return;
    }

    setpgid(pid, pid);
    j->pid = pid;
    if (c->bg) {
        printf("[%d] %d\n", job_id(j), pid);
    } else {
        job_fg(j);
    }
}

/* On exit, hang up on the jobs that are left, as a terminal would. */
void job_hangup(void) {
    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->cmd != nullptr && j->state != JOB_DONE && !job_kill(j, SIGHUP)) {
            warn("%%%d", job_id(j));
        }
    }
}
