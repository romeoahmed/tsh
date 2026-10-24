/*
 * Declarations shared by the tsh sources.  Each source file opens with a
 * comment on its part of the shell; main.c gives the overview.
 */

#pragma once

#include <err.h>
#include <stddef.h>
#include <termios.h>

/* C2y countof, which refuses pointers, where the compiler has it. */
#if __has_include(<stdcountof.h>)
#include <stdcountof.h>
#else
#define countof(a) (sizeof(a) / sizeof((a)[0]))
#endif

static constexpr int max_jobs = 64;

/* Running out of memory is fatal; wrap allocations in must(). */
[[gnu::returns_nonnull]] static inline void *must(void *p) {
    if (p == nullptr) {
        err(1, nullptr);
    }
    return p;
}

enum job_state : unsigned char {
    JOB_RUNNING,
    JOB_STOPPED,
    JOB_DONE, /* exited or killed; reported once, then freed */
};

struct job {
    char *cmd;             /* command line; nullptr if the slot is free */
    size_t seq;            /* the highest is the current job */
    pid_t pid;             /* also the process group id */
    int status;            /* last status from waitpid() */
    struct termios tmodes; /* terminal modes to continue with */
    enum job_state state;
    bool notify; /* state changed, not reported yet */
};

struct cmd {
    char **argv; /* words, pointing into the parsed line */
    int argc;
    bool bg;
};

/* builtin.c */
[[nodiscard]] bool builtin(int argc, char *const argv[]);

/* exec.c */
[[nodiscard]] char *lookup(const char name[static 1]);
[[noreturn]] void execute(const char file[static 1], char *const argv[]);

/* job.c */
extern bool interactive;
void job_init(void);
void job_start(const char file[static 1], const struct cmd *c);
void job_fg(struct job *j);
void job_bg(struct job *j);
[[nodiscard]] bool job_kill(struct job *j, int sig);
void job_notify(bool all);
void job_hangup(void);
[[nodiscard]] struct job *job_alloc(char *const argv[]);
void job_free(struct job *j);
[[nodiscard]] struct job *job_find(const char spec[static 1]);
[[nodiscard]] struct job *job_current(void);
[[nodiscard]] int job_id(const struct job *j);
[[nodiscard]] int job_status(void);

/* parse.c */
[[nodiscard]] struct cmd parse_line(char line[static 1]);
[[nodiscard]] bool parse_number(const char s[static 1], int *n);

/* sig.c */
[[nodiscard]] int sig_number(const char name[static 1]);
[[nodiscard]] const char *sig_text(int sig);
