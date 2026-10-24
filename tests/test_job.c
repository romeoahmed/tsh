/*
 * Unit tests for the job table in job.c: allocation, lookup by %n and by
 * pid, and the choice of the current job.  The jobs are made up; no
 * process is started.
 */

#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "tsh.h"

static struct job *fake(const char *line, pid_t pid) {
    char *buf = must(strdup(line));
    struct cmd c = parse_line(buf);
    struct job *j = job_alloc(c.argv);

    if (j != nullptr) {
        j->pid = pid;
    }
    free(c.argv);
    free(buf);
    return j;
}

static void test_find(void) {
    struct job *a = fake("sleep  10", 1000);
    struct job *b = fake("cat", 2000);

    CHECK(a != nullptr && b != nullptr);
    CHECK(strcmp(a->cmd, "sleep 10") == 0);
    CHECK(job_id(a) == 1 && job_id(b) == 2);
    CHECK(job_find("%1") == a);
    CHECK(job_find("%2") == b);
    CHECK(job_find("2000") == b);
    CHECK(job_find("%3") == nullptr);
    CHECK(job_find("%0") == nullptr);
    CHECK(job_find("%") == nullptr);
    CHECK(job_find("%-1") == nullptr);
    CHECK(job_find("%99999999999") == nullptr);
    CHECK(job_find("0") == nullptr);
    CHECK(job_find("3000") == nullptr);

    job_free(a);
    CHECK(job_find("%1") == nullptr);
    CHECK(job_find("1000") == nullptr);
    struct job *c = fake("true", 3000);
    CHECK(c != nullptr && job_id(c) == 1);

    job_free(b);
    job_free(c);
}

static void test_current(void) {
    CHECK(job_current() == nullptr);

    struct job *a = fake("a", 1);
    struct job *b = fake("b", 2);
    CHECK(job_current() == b);

    b->state = JOB_DONE;
    CHECK(job_current() == a);

    job_free(a);
    job_free(b);
    CHECK(job_current() == nullptr);
}

static void test_full(void) {
    struct job *all[max_jobs] = {};

    for (int i = 0; i < max_jobs; i++) {
        all[i] = fake("x", i + 1);
        CHECK(all[i] != nullptr);
    }
    CHECK(fake("one too many", 99) == nullptr);
    for (int i = 0; i < max_jobs; i++) {
        job_free(all[i]);
    }
}

int main(void) {
    test_find();
    test_current();
    test_full();
    return check_status();
}
