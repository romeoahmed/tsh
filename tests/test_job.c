/*
 * Unit tests for the job table in job.c: allocation, lookup by %n and by
 * pid, and the choice of the current job.  The jobs are made up; no
 * process is started.
 */

#include <string.h>

#include "check.h"
#include "tsh.h"

static struct job *fake(pid_t pid) {
    char name[] = "sleep";
    char duration[] = "10";
    struct job *j = job_alloc((char *[]){name, duration, nullptr});
    if (j != nullptr) {
        j->pid = pid;
    }
    return j;
}

static void test_find(void) {
    struct job *a = fake(1000);
    struct job *b = fake(2000);

    CHECK(a != nullptr && b != nullptr);
    CHECK(strcmp(a->cmd, "sleep 10") == 0);
    CHECK(job_id(a) == 1 && job_id(b) == 2);
    CHECK(job_find("%1") == a);
    CHECK(job_find("2000") == b);
    CHECK(job_find("%3") == nullptr);
    CHECK(job_find("%0") == nullptr);
    CHECK(job_find("%65") == nullptr);
    CHECK(job_find("0") == nullptr);

    job_free(a);
    CHECK(job_find("%1") == nullptr);
    CHECK(job_find("1000") == nullptr);
    struct job *c = fake(3000);
    CHECK(c != nullptr && job_id(c) == 1);

    job_free(b);
    job_free(c);
}

static void test_current(void) {
    CHECK(job_current() == nullptr);

    struct job *a = fake(1);
    struct job *b = fake(2);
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
        all[i] = fake(i + 1);
        CHECK(all[i] != nullptr);
    }
    CHECK(fake(99) == nullptr);
    for (int i = 0; i < max_jobs; i++) {
        job_free(all[i]);
    }
}

int main(void) {
    test_find();
    test_current();
    test_full();
    return 0;
}
