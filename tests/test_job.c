/* Check job lookup, current-job order, slot reuse, and the table limit. */

#undef NDEBUG
#include <assert.h>

#include "tsh.h"

int main(void) {
    struct job *jobs[max_jobs] = {};
    for (size_t i = 0; i < countof(jobs); i++) {
        jobs[i] = job_alloc("sleep 1 &");
        assert(jobs[i] != nullptr);
        jobs[i]->pid = 1000 + (pid_t)i;
    }
    assert(job_alloc("extra") == nullptr);
    assert(job_by_jid(1) == jobs[0]);
    assert(job_by_pid(1001) == jobs[1]);
    assert(job_by_jid(0) == nullptr);
    assert(job_by_jid(max_jobs + 1) == nullptr);
    assert(job_current() == jobs[max_jobs - 1]);

    job_free(jobs[0]);
    assert(job_by_pid(1000) == nullptr);
    jobs[0] = job_alloc("reused");
    assert(jobs[0] != nullptr && job_by_jid(1) == jobs[0]);
    assert(job_current() == jobs[0]);

    for (size_t i = 0; i < countof(jobs); i++) {
        job_free(jobs[i]);
    }
    assert(job_current() == nullptr);
    return 0;
}
