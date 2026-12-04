/* Shared command, job and signal interfaces. */

#pragma once

#include <err.h>
#include <signal.h>
#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

/* The C2y countof macro rejects pointer operands. */
#if __has_include(<stdcountof.h>)
#include <stdcountof.h>
#else
#define countof(a) (sizeof(a) / sizeof((a)[0]))
#endif

static constexpr int max_jobs = 64;

[[gnu::returns_nonnull]] static inline void *must(void *p) {
    if (p == nullptr) {
        err(1, nullptr);
    }
    return p;
}

/* Each job owns its command line. Job IDs are one-based slot numbers. */
struct job {
    char *line;            /* original command line, nullptr in a free slot */
    size_t seq;            /* order of the last start or stop */
    struct termios tmodes; /* terminal settings at the last foreground stop */
    pid_t pid;             /* group leader and process group ID */
    bool stopped;
    bool has_tmodes;
};

/* The caller owns argv and words. Each argument points into words. */
struct cmd {
    char **argv;
    char *words;
    size_t argc;
    bool bg;
};

/* builtin.c */
[[nodiscard]] int run_builtin(size_t argc, char *const argv[], int status);

/* exec.c */
[[nodiscard]] int run_external(const struct cmd *c, const char *line);
[[noreturn]] void exec_program(const char *file, char *const argv[]);

/* job.c */
extern bool interactive;
/* Signal handlers set these flags. The command loop clears them. */
extern volatile sig_atomic_t prompt_interrupted;
extern volatile sig_atomic_t sigchld_received;
void job_init(void);
[[nodiscard]] int job_start(const char *file, const struct cmd *c,
                            const char *line);
[[nodiscard]] int job_fg(struct job *j);
[[nodiscard]] int job_bg(struct job *j);
[[nodiscard]] bool job_kill(struct job *j, int sig);
void job_collect(void);
void job_list(void);
void job_hangup(void);
[[nodiscard]] struct job *job_alloc(const char *line);
void job_free(struct job *j);
[[nodiscard]] struct job *job_by_jid(int jid);
[[nodiscard]] struct job *job_by_pid(pid_t pid);
[[nodiscard]] struct job *job_current(void);

/* parse.c */
[[nodiscard]] struct cmd parse_line(const char *line);
[[nodiscard]] int parse_number(const char *s);

/* sig.c */
[[nodiscard]] int parse_signal(const char *name);
