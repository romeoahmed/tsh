/* Shared command, job and signal interfaces. */

#pragma once

#include <err.h>
#include <signal.h>
#include <stddef.h>
#include <sys/types.h>

#if __has_include(<stdcountof.h>)
#include <stdcountof.h>
#else
#define countof(a) (sizeof(a) / sizeof((a)[0]))
#endif

[[gnu::returns_nonnull]] static inline void *must(void *p) {
    if (p == nullptr) {
        err(1, nullptr);
    }
    return p;
}

/*
 * The command borrows the original line for job reports. The caller
 * frees argv and words after dispatch. Each argument points into words,
 * and a null pointer follows the last argument.
 */
struct cmd {
    const char *line;
    char **argv;
    char *words;
    size_t argc;
    bool bg;
};

[[nodiscard]] struct cmd parse_line(const char *line);
[[nodiscard]] int parse_number(const char *s);
[[nodiscard]] int parse_signal(const char *name);

/* Dispatch a nonempty command and return its shell status. */
[[nodiscard]] int run_command(const struct cmd *c, int last_status);
[[nodiscard]] int run_external(const struct cmd *c);
[[noreturn]] void exec_program(const char *file, char *const argv[]);

struct job;

extern bool interactive;

/*
 * Handlers set these flags. The input loop clears prompt_interrupted.
 * job_collect clears sigchld_received before checking for state changes.
 */
extern volatile sig_atomic_t prompt_interrupted;
extern volatile sig_atomic_t sigchld_received;

void set_signal_mask(int how, const sigset_t *mask, sigset_t *previous);

void job_init(void);
void job_collect(void);
void job_list(void);
void job_hangup(void);

[[nodiscard]] struct job *job_by_jid(int jid);
[[nodiscard]] struct job *job_by_pid(pid_t pid);
[[nodiscard]] struct job *job_current(void);

[[nodiscard]] int job_start(const char *file, const struct cmd *c);
[[nodiscard]] int job_fg(struct job *j);
[[nodiscard]] int job_bg(const struct job *j);
[[nodiscard]] bool job_kill(const struct job *j, int sig);
