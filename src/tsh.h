/* Shared command, job and signal interfaces. */

#pragma once

#include <err.h>
#include <stddef.h>
#include <sys/types.h>
#include <termios.h>

/* Prefer C2y countof for its array operand check. */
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

enum job_state : unsigned char {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE, /* the job leader has exited or was killed */
};

struct job {
    char *cmd;             /* owned display string, nullptr in a free slot */
    size_t seq;            /* order of the last start or stop */
    pid_t pid;             /* also the process group id */
    int status;            /* last status from waitpid() */
    struct termios tmodes; /* terminal settings to restore on fg */
    enum job_state state;
    bool notify; /* a job report is pending */
};

struct cmd {
    char **argv; /* words, pointing into the parsed line */
    size_t argc;
    bool bg;
};

/* builtin.c */
[[nodiscard]] bool builtin(size_t argc, char *const argv[], int *status);

/* exec.c */
[[nodiscard]] char *lookup(const char *name, int *status);
[[noreturn]] void execute(const char *file, char *const argv[]);

/* job.c */
extern bool interactive;
void job_init(void);
[[nodiscard]] int job_start(const char *file, const struct cmd *c);
[[nodiscard]] int job_fg(struct job *j);
[[nodiscard]] int job_bg(struct job *j);
[[nodiscard]] bool job_kill(struct job *j, int sig);
void job_collect(void);
void job_notify(bool all);
void job_hangup(void);
[[nodiscard]] struct job *job_alloc(char *const argv[]);
void job_free(struct job *j);
[[nodiscard]] struct job *job_find(const char *spec);
[[nodiscard]] struct job *job_current(void);
[[nodiscard]] int job_id(const struct job *j);

/* parse.c */
[[nodiscard]] struct cmd parse_line(char *line);
[[nodiscard]] bool parse_number(const char *s, int *n);

/* sig.c */
[[nodiscard]] int sig_number(const char *name);
[[nodiscard]] const char *sig_text(int sig);
