/* Manage process groups, job status, and the controlling terminal. */

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <paths.h>
#include <signal.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

#include "tsh.h"

static constexpr int max_jobs = 64;

/*
 * A job owns a copy of the original command, including whitespace and '&'.
 * Its ID is the slot index plus one. The slot is free when line is null.
 */
struct job {
    char *line;
    size_t seq;            /* Sequence number of the last start or stop. */
    struct termios tmodes; /* Valid after a foreground stop. */
    pid_t pid;             /* The leader's PID is also the process group ID. */
    bool stopped;
    bool has_tmodes;
};

static constexpr int shell_sigs[] = {
    SIGINT, SIGQUIT, SIGTSTP, SIGTTIN, SIGTTOU,
};

bool interactive;
volatile sig_atomic_t prompt_interrupted;
volatile sig_atomic_t sigchld_received;

static struct job jobs[max_jobs];
static size_t last_sequence;

/*
 * Zero means there is no foreground job. Block SIGINT and SIGTSTP while
 * changing this ID and transferring control of the terminal.
 */
static volatile sig_atomic_t foreground_pgid;

static struct sigaction inherited_actions[countof(shell_sigs)];
static struct termios shell_tmodes;

/*
 * Several children can change state before a single SIGCHLD arrives.
 * The flag tells the input loop to call waitpid until no changes remain.
 */
static void note_sigchld(int) { sigchld_received = 1; }

/*
 * The terminal signals its foreground group directly. The lab driver
 * signals tsh instead, so forward those signals to the entire group.
 * With no foreground job, SIGINT cancels the line being typed.
 */
static void forward_signal(int sig) {
    int saved = errno;
    sig_atomic_t pgid = foreground_pgid;

    if (pgid > 0) {
        kill(-pgid, sig);
    } else if (sig == SIGINT) {
        prompt_interrupted = 1;
    }

    errno = saved;
}

void set_signal_mask(int how, const sigset_t *mask, sigset_t *previous) {
    if (sigprocmask(how, mask, previous) == -1) {
        err(1, "sigprocmask");
    }
}

static void set_action(int sig, void (*handler)(int)) {
    struct sigaction sa = {
        .sa_handler = handler,
        .sa_flags = sig == SIGTSTP ? SA_RESTART : 0,
    };
    sigemptyset(&sa.sa_mask);
    if (sigaction(sig, &sa, nullptr) == -1) {
        err(1, "sigaction");
    }
}

/* Stop until the parent gives us the terminal, even if it ignored SIGTTIN. */
static void wait_for_terminal(void) {
    sigset_t controls = {};
    sigemptyset(&controls);
    sigaddset(&controls, SIGTTIN);
    set_action(SIGTTIN, SIG_DFL);
    set_signal_mask(SIG_UNBLOCK, &controls, nullptr);

    pid_t pgrp = getpgrp();
    for (;;) {
        pid_t fg = tcgetpgrp(STDIN_FILENO);
        if (fg == -1) {
            err(1, "tcgetpgrp");
        }
        if (fg == pgrp) {
            return;
        }
        if (kill(-pgrp, SIGTTIN) == -1) {
            err(1, "SIGTTIN");
        }
    }
}

/*
 * In script mode, preserve ignored terminal signals and save the original
 * dispositions for the child to restore before exec.
 */
static void shell_signals(void) {
    sigset_t controls = {};
    sigemptyset(&controls);
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        int sig = shell_sigs[i];
        if (interactive) {
            sigaddset(&controls, sig);
        } else if (sigaction(sig, nullptr, &inherited_actions[i]) == -1) {
            err(1, "sigaction");
        } else if (inherited_actions[i].sa_handler == SIG_IGN) {
            continue;
        }
        set_action(sig,
                   sig == SIGINT || sig == SIGTSTP ? forward_signal : SIG_IGN);
    }
    if (interactive) {
        set_signal_mask(SIG_UNBLOCK, &controls, nullptr);
    }
}

/* Inheriting SIG_IGN for SIGCHLD can discard a child's wait status. */
void job_init(void) {
    interactive = isatty(STDIN_FILENO) == 1;

    set_action(SIGCHLD, note_sigchld);
    if (interactive) {
        wait_for_terminal();
    }

    shell_signals();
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

static void restore_signals(const sigset_t *saved) {
    set_action(SIGCHLD, SIG_DFL);
    for (size_t i = 0; i < countof(shell_sigs); i++) {
        int sig = shell_sigs[i];
        if (interactive) {
            set_action(sig, SIG_DFL);
        } else if (sigaction(sig, &inherited_actions[i], nullptr) == -1) {
            err(1, "sigaction");
        }
    }
    set_signal_mask(SIG_SETMASK, saved, nullptr);
}

static int job_id(const struct job *j) { return (int)(j - jobs) + 1; }

static struct job *job_alloc(const char *line) {
    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->line == nullptr) {
            *j = (struct job){
                .line = must(strdup(line)),
                .seq = ++last_sequence,
            };
            return j;
        }
    }
    warnx("too many jobs");
    return nullptr;
}

static void job_free(struct job *j) {
    free(j->line);
    *j = (struct job){};
}

struct job *job_by_pid(pid_t pid) {
    if (pid <= 0) {
        return nullptr;
    }

    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->pid == pid) {
            return j;
        }
    }
    return nullptr;
}

struct job *job_by_jid(int jid) {
    if (jid < 1 || jid > max_jobs) {
        return nullptr;
    }
    struct job *j = &jobs[jid - 1];
    return j->line != nullptr ? j : nullptr;
}

/*
 * The most recently started or stopped job is the default for bg and fg.
 * Resuming a job preserves its place in that order.
 */
struct job *job_current(void) {
    struct job *cur = nullptr;

    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->line != nullptr && (cur == nullptr || j->seq > cur->seq)) {
            cur = j;
        }
    }
    return cur;
}

static void announce(const struct job *j) {
    printf("[%d] (%d) %s\n", job_id(j), j->pid, j->line);
}

static int record_stop_or_exit(struct job *j, int status) {
    if (WIFSTOPPED(status)) {
        j->stopped = true;
        j->seq = ++last_sequence;
        printf("Job [%d] (%d) stopped by signal %d\n", job_id(j), j->pid,
               WSTOPSIG(status));
        return 128 + WSTOPSIG(status);
    }

    int code = 0;
    if (WIFSIGNALED(status)) {
        code = 128 + WTERMSIG(status);
        printf("Job [%d] (%d) terminated by signal %d\n", job_id(j), j->pid,
               WTERMSIG(status));
    } else {
        code = WEXITSTATUS(status);
    }

    job_free(j);
    return code;
}

/*
 * With no foreground job, drain all available state changes without waiting.
 * Otherwise, wait for that job to stop or exit and handle other jobs as they
 * change state. Return the raw wait status so the caller can reclaim the
 * terminal before printing the foreground job's status.
 */
static int collect(const struct job *fg) {
    int flags = WUNTRACED | WCONTINUED | (fg == nullptr ? WNOHANG : 0);
    pid_t pid = 0;

    for (;;) {
        int status = 0;
        pid = waitpid(-1, &status, flags);
        if (pid == -1 && errno == EINTR) {
            continue;
        }
        if (pid <= 0) {
            break;
        }

        struct job *j = job_by_pid(pid);
        if (j == nullptr) {
            continue;
        }
        if (WIFCONTINUED(status)) {
            j->stopped = false;
        } else if (j == fg) {
            return status;
        } else {
            record_stop_or_exit(j, status);
        }
    }

    if (pid == -1 && (fg != nullptr || errno != ECHILD)) {
        err(1, "waitpid");
    }
    return 0;
}

void job_collect(void) {
    sigchld_received = 0;
    collect(nullptr);
}

void job_list(void) {
    job_collect();
    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->line != nullptr) {
            printf("[%d] (%d) %s %s\n", job_id(j), j->pid,
                   j->stopped ? "Stopped" : "Running", j->line);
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

/* A short-lived process group can disappear before the parent runs. */
static void give_foreground(const struct job *j) {
    foreground_pgid = j->pid;
    if (interactive && tcsetpgrp(STDIN_FILENO, j->pid) == -1 &&
        errno != EPERM && errno != ESRCH) {
        err(1, "tcsetpgrp");
    }
}

static void reclaim_foreground(struct job *j, bool stopped) {
    foreground_pgid = 0;
    if (!interactive) {
        return;
    }
    if (tcsetpgrp(STDIN_FILENO, getpgrp()) == -1) {
        err(1, "tcsetpgrp");
    }

    if (stopped) {
        if (tcgetattr(STDIN_FILENO, &j->tmodes) == -1) {
            err(1, "tcgetattr");
        }
        j->has_tmodes = true;
    }

    if (tcsetattr(STDIN_FILENO, TCSADRAIN, &shell_tmodes) == -1) {
        err(1, "tcsetattr");
    }
}

static sigset_t block_signals(void) {
    sigset_t all = {};
    sigset_t saved = {};
    sigfillset(&all);
    set_signal_mask(SIG_BLOCK, &all, &saved);
    return saved;
}

/* Forward signals while waiting. Reclaim the terminal before reporting. */
static int await_foreground(struct job *j, const sigset_t *saved) {
    set_signal_mask(SIG_SETMASK, saved, nullptr);
    int status = collect(j);

    block_signals();
    reclaim_foreground(j, WIFSTOPPED(status));
    set_signal_mask(SIG_SETMASK, saved, nullptr);

    if (interactive && (WIFSTOPPED(status) || WIFSIGNALED(status))) {
        putchar('\n');
    }
    return record_stop_or_exit(j, status);
}

/*
 * Restore modes saved at a foreground stop, even if bg has since resumed
 * the job. A job entering the foreground for the first time inherits the
 * current modes. SIGCONT also clears a pending SIGTTIN from a background read.
 */
int job_fg(struct job *j) {
    sigset_t saved = block_signals();
    if (j->has_tmodes && tcsetattr(STDIN_FILENO, TCSADRAIN, &j->tmodes) == -1) {
        err(1, "tcsetattr");
    }

    give_foreground(j);
    if (!resume(j)) {
        reclaim_foreground(j, false);
        set_signal_mask(SIG_SETMASK, &saved, nullptr);
        return 1;
    }
    return await_foreground(j, &saved);
}

int job_bg(const struct job *j) {
    if (!j->stopped) {
        warnx("bg: %%%d: job already in background", job_id(j));
        return 1;
    }
    if (!resume(j)) {
        return 1;
    }
    announce(j);
    return 0;
}

/* A stopped job may need SIGCONT before it can act on SIGHUP or SIGTERM. */
bool job_kill(const struct job *j, int sig) {
    if (kill(-j->pid, sig) == -1) {
        return false;
    }
    if (j->stopped && (sig == SIGTERM || sig == SIGHUP) &&
        kill(-j->pid, SIGCONT) == -1) {
        return errno == ESRCH;
    }
    return true;
}

[[noreturn]] static void start_child(const char *file, const struct cmd *c,
                                     const sigset_t *saved) {
    if (setpgid(0, 0) == -1) {
        err(1, "setpgid");
    }
    if (interactive && !c->bg && tcsetpgrp(STDIN_FILENO, getpgrp()) == -1) {
        err(1, "tcsetpgrp");
    }

    if (!interactive && c->bg) {
        int fd = open(_PATH_DEVNULL, O_RDONLY | O_CLOEXEC);
        if (fd == -1 || dup2(fd, STDIN_FILENO) == -1) {
            err(1, "%s", _PATH_DEVNULL);
        }
        close(fd);
    }

    restore_signals(saved);
    exec_program(file, c->argv);
}

/*
 * Parent and child both set the process group and hand off the terminal.
 * The group must exist when the parent forwards a signal. A foreground
 * child must own the terminal by the time it tries to read.
 */
int job_start(const char *file, const struct cmd *c) {
    job_collect();
    struct job *j = job_alloc(c->line);
    if (j == nullptr) {
        return 1;
    }

    sigset_t saved = block_signals();
    pid_t pid = fork();
    if (pid == 0) {
        start_child(file, c, &saved);
    }
    if (pid == -1) {
        warn("fork");
        set_signal_mask(SIG_SETMASK, &saved, nullptr);
        job_free(j);
        return 1;
    }

    if (setpgid(pid, pid) == -1 && errno != EACCES && errno != ESRCH) {
        err(1, "setpgid");
    }
    j->pid = pid;

    if (!c->bg) {
        give_foreground(j);
        return await_foreground(j, &saved);
    }

    set_signal_mask(SIG_SETMASK, &saved, nullptr);
    announce(j);
    return 0;
}

void job_hangup(void) {
    job_collect();
    for (auto j = jobs; j < jobs + max_jobs; j++) {
        if (j->line != nullptr && !job_kill(j, SIGHUP)) {
            warn("%%%d", job_id(j));
        }
    }
}
