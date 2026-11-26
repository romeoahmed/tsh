/*
 * Each job's pid is its process group id.  Both parent and child set the
 * group after fork so either can run first.  Both also perform the terminal
 * handoff so a foreground child can read as soon as it execs.
 *
 * With file or pipe input there is no terminal handoff.  The SIGINT handler
 * uses only the foreground group id.  The main loop collects state changes
 * with waitpid, even while it waits for a particular job.
 */

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "tsh.h"

/* Process ids fit both the command parser and the SIGINT handler. */
static_assert(sizeof(pid_t) <= sizeof(int));
static_assert(sizeof(pid_t) <= sizeof(sig_atomic_t));

static constexpr int shell_sigs[] = {
    SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU,
};

bool interactive;
static struct job jobs[max_jobs];
static size_t seq;
static volatile sig_atomic_t batch_fg;
static struct sigaction batch_actions[countof(shell_sigs)];
static struct termios shell_tmodes;

/* With SA_RESTART clear, catching SIGINT interrupts the prompt read. */
static void onintr(int) {}

static void batch_intr(int sig) {
    int saved = errno;
    sig_atomic_t pid = batch_fg;
    if (pid > 0) {
        kill(-pid, sig);
    }
    errno = saved;
}

static void set_action(int sig, void (*handler)(int)) {
    struct sigaction sa = {.sa_handler = handler};
    sigemptyset(&sa.sa_mask);
    if (sigaction(sig, &sa, nullptr) == -1) {
        err(1, "sigaction");
    }
}

static void batch_signals(void) {
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        int sig = shell_sigs[i];
        if (sigaction(sig, nullptr, &batch_actions[i]) == -1) {
            err(1, "sigaction");
        }
        if (sig != SIGINT || batch_actions[i].sa_handler != SIG_IGN) {
            set_action(sig, sig == SIGINT ? batch_intr : SIG_IGN);
        }
    }
}

/* Restore SIGTTIN before waiting for the parent to foreground this shell. */
static void interactive_signals(void) {
    sigset_t controls = {};
    sigemptyset(&controls);
    sigaddset(&controls, SIGTTIN);
    set_action(SIGTTIN, SIG_DFL);
    sigprocmask(SIG_UNBLOCK, &controls, nullptr);
    pid_t pgrp = getpgrp();
    pid_t fg = 0;
    while ((fg = tcgetpgrp(STDIN_FILENO)) != -1 && fg != pgrp) {
        if (kill(-pgrp, SIGTTIN) == -1) {
            err(1, "SIGTTIN");
        }
    }
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        int sig = shell_sigs[i];
        set_action(sig, sig == SIGINT ? onintr : SIG_IGN);
        sigaddset(&controls, sig);
    }
    sigprocmask(SIG_UNBLOCK, &controls, nullptr);
}

/* An inherited SIG_IGN for SIGCHLD can discard status before waitpid. */
void job_init(void) {
    interactive = isatty(STDIN_FILENO) == 1;

    set_action(SIGCHLD, SIG_DFL);
    if (!interactive) {
        batch_signals();
        return;
    }
    interactive_signals();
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

static void restore_signals(const sigset_t *saved) {
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        int sig = shell_sigs[i];
        if (interactive) {
            set_action(sig, SIG_DFL);
        } else if (sigaction(sig, &batch_actions[i], nullptr) == -1) {
            err(1, "sigaction");
        }
    }
    sigprocmask(SIG_SETMASK, saved, nullptr);
}

int job_id(const struct job *j) { return (int)(j - jobs) + 1; }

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

struct job *job_find(const char *spec) {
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

/* Starts and stops determine the current job.  A resume preserves its rank. */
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

/* Poll with a null fg, or collect changes until fg stops or exits. */
static void collect(const struct job *fg) {
    int flags = WUNTRACED | WCONTINUED | (fg == nullptr ? WNOHANG : 0);
    for (;;) {
        int status = 0;
        pid_t pid = waitpid(-1, &status, flags);
        if (pid == -1 && errno == EINTR) {
            continue;
        }
        if (fg == nullptr && (pid == 0 || (pid == -1 && errno == ECHILD))) {
            return;
        }
        if (pid == -1) {
            err(1, "waitpid");
        }
        record(pid, status);
        if (fg != nullptr && pid == fg->pid && !WIFCONTINUED(status)) {
            return;
        }
    }
}

void job_collect(void) { collect(nullptr); }

void job_notify(bool all) {
    job_collect();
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

static bool resume(const struct job *j) {
    if (kill(-j->pid, SIGCONT) == -1) {
        warn("%%%d", job_id(j));
        return false;
    }
    return true;
}

static void give_foreground(const struct job *j) {
    if (!interactive) {
        batch_fg = j->pid;
        return;
    }
    tcsetpgrp(STDIN_FILENO, j->pid);
    if (j->state == JOB_STOPPED) {
        tcsetattr(STDIN_FILENO, TCSADRAIN, &j->tmodes);
    }
}

static void reclaim_foreground(struct job *j) {
    if (!interactive) {
        batch_fg = 0;
        return;
    }
    tcsetpgrp(STDIN_FILENO, getpgrp());
    if (j->state == JOB_STOPPED) {
        tcgetattr(STDIN_FILENO, &j->tmodes);
    }
    tcsetattr(STDIN_FILENO, TCSADRAIN, &shell_tmodes);
}

static int settle(struct job *j) {
    j->notify = false;
    if (j->state == JOB_STOPPED) {
        putchar('\n');
        print(j);
        return 128 + WSTOPSIG(j->status);
    }
    int status = 0;
    if (WIFSIGNALED(j->status)) {
        int sig = WTERMSIG(j->status);
        status = 128 + sig;
        if (sig == SIGINT) {
            putchar('\n');
        } else {
            puts(describe(j, (char[describe_len]){}));
        }
    } else {
        status = WEXITSTATUS(j->status);
    }
    job_free(j);
    return status;
}

/* For a new job, install the foreground group before unblocking SIGINT. */
static int foreground(struct job *j, const sigset_t *saved) {
    give_foreground(j);
    if (saved != nullptr) {
        sigprocmask(SIG_SETMASK, saved, nullptr);
    }
    if (j->state == JOB_STOPPED && !resume(j)) {
        reclaim_foreground(j);
        return 1;
    }
    collect(j);
    reclaim_foreground(j);
    return settle(j);
}

int job_fg(struct job *j) { return foreground(j, nullptr); }

int job_bg(struct job *j) {
    if (!resume(j)) {
        return 1;
    }
    j->notify = false;
    printf("[%d]%c %s &\n", job_id(j), mark(j), j->cmd);
    return 0;
}

/* A stopped job may need SIGCONT before it can act on SIGHUP or SIGTERM. */
bool job_kill(struct job *j, int sig) {
    if (kill(-j->pid, sig) == -1) {
        return false;
    }
    if (j->state == JOB_STOPPED && (sig == SIGTERM || sig == SIGHUP)) {
        kill(-j->pid, SIGCONT);
    }
    return true;
}

[[noreturn]] static void start_child(const char *file, const struct cmd *c,
                                     const sigset_t *saved) {
    if (setpgid(0, 0) == -1 && getpgrp() != getpid()) {
        err(1, "setpgid");
    }
    if (interactive && !c->bg) {
        tcsetpgrp(STDIN_FILENO, getpgrp());
    }
    if (!interactive && c->bg) {
        int fd = open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (fd == -1 || dup2(fd, STDIN_FILENO) == -1) {
            err(1, "/dev/null");
        }
        close(fd);
    }
    restore_signals(saved);
    execute(file, c->argv);
}

int job_start(const char *file, const struct cmd *c) {
    job_notify(false);
    struct job *j = job_alloc(c->argv);
    if (j == nullptr) {
        return 1;
    }

    sigset_t all = {};
    sigset_t saved = {};
    sigfillset(&all);
    sigprocmask(SIG_BLOCK, &all, &saved);
    pid_t pid = fork();
    if (pid == 0) {
        start_child(file, c, &saved);
    }
    if (pid == -1) {
        warn("fork");
        sigprocmask(SIG_SETMASK, &saved, nullptr);
        job_free(j);
        return 1;
    }

    setpgid(pid, pid);
    j->pid = pid;
    if (!c->bg) {
        return foreground(j, &saved);
    }
    sigprocmask(SIG_SETMASK, &saved, nullptr);
    printf("[%d] %d\n", job_id(j), pid);
    return 0;
}

void job_hangup(void) {
    job_collect();
    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->cmd != nullptr && j->state != JOB_DONE && !job_kill(j, SIGHUP)) {
            warn("%%%d", job_id(j));
        }
    }
}
