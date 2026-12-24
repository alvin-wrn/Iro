/* The worker pool. */
#include "jobs/jobs.h"
#include "platform/win.h"

typedef struct { JobFn fn; void *arg; } Job;

typedef struct {
    SRWLOCK lock;
    CONDITION_VARIABLE wake;
    VEC(Job) q;
    int head;
    void *threads[128];
    int nthreads;
} Lane;

static Lane compute, waiting;
static volatile LONG stopping;

static SRWLOCK ui_lock = SRWLOCK_INIT;
static VEC(Job) ui_q;
static void (*ui_wake)(void);

static void worker(void *arg)
{
    Lane *l = arg;
    for (;;) {
        AcquireSRWLockExclusive(&l->lock);
        while (l->head == l->q.n && !stopping) SleepConditionVariableSRW(&l->wake, &l->lock, INFINITE, 0);
        if (stopping) { ReleaseSRWLockExclusive(&l->lock); return; }
        Job j = l->q.v[l->head++];
        if (l->head == l->q.n) l->head = l->q.n = 0;
        ReleaseSRWLockExclusive(&l->lock);
        j.fn(j.arg);
    }
}

static void push(Lane *l, JobFn fn, void *arg, int copies)
{
    AcquireSRWLockExclusive(&l->lock);
    for (int i = 0; i < copies; i++) vec_push(&l->q, ((Job){ fn, arg }));
    ReleaseSRWLockExclusive(&l->lock);
    if (copies == 1) WakeConditionVariable(&l->wake);
    else WakeAllConditionVariable(&l->wake);
}

static void lane_start(Lane *l, const char *name, int n)
{
    InitializeSRWLock(&l->lock);
    InitializeConditionVariable(&l->wake);
    for (int i = 0; i < n && i < COUNT(l->threads); i++) {
        char s[32];
        snprintf(s, sizeof s, "%s %d", name, i + 1);
        if ((l->threads[l->nthreads] = thread_start(s, worker, l)) != NULL) l->nthreads++;
    }
}

void jobs_start(void (*wake)(void))
{
    ui_wake = wake;
    stopping = 0;
    int cpus = (int)GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    lane_start(&compute, "Worker", imax(1, cpus - 1));
    lane_start(&waiting, "I/O", 2);
}

static void lane_stop(Lane *l)
{
    /* taking the lock makes sure nobody is between looking and sleeping */
    AcquireSRWLockExclusive(&l->lock);
    ReleaseSRWLockExclusive(&l->lock);
    WakeAllConditionVariable(&l->wake);
    for (int i = 0; i < l->nthreads; i++) thread_join(l->threads[i]);
    l->nthreads = l->head = 0;
    vec_free(&l->q);
}

void jobs_stop(void)
{
    InterlockedExchange(&stopping, 1);
    lane_stop(&compute);
    lane_stop(&waiting);
}

int jobs_workers(void) { return compute.nthreads; }
void jobs_run(JobFn fn, void *arg) { push(&compute, fn, arg, 1); }
void jobs_run_blocking(JobFn fn, void *arg) { push(&waiting, fn, arg, 1); }

typedef struct {
    void (*fn)(int, void *);
    void *ctx;
    int n;
    volatile LONG next, done, refs;
} Loop;

static void loop_unref(Loop *l) { if (!InterlockedDecrement(&l->refs)) mem_free(l); }

static void loop_work(Loop *l)
{
    for (;;) {
        LONG i = InterlockedIncrement(&l->next) - 1;
        if (i >= l->n) return;
        l->fn((int)i, l->ctx);
        if (InterlockedIncrement(&l->done) == l->n) WakeByAddressAll((void *)&l->done);
    }
}

static void loop_job(void *arg)
{
    loop_work(arg);
    loop_unref(arg);
}

void jobs_for(int n, void (*fn)(int, void *), void *ctx)
{
    int helpers = imin(n - 1, compute.nthreads);
    if (helpers <= 0) {
        for (int i = 0; i < n; i++) fn(i, ctx);
        return;
    }
    Loop *l = mem_alloc(sizeof *l);
    l->fn = fn;
    l->ctx = ctx;
    l->n = n;
    l->refs = helpers + 1;
    push(&compute, loop_job, l, helpers);
    loop_work(l);
    for (LONG d; (d = l->done) != n;) WaitOnAddress(&l->done, &d, sizeof d, INFINITE);
    loop_unref(l);
}

void jobs_to_ui(JobFn fn, void *arg)
{
    AcquireSRWLockExclusive(&ui_lock);
    bool first = ui_q.n == 0;
    vec_push(&ui_q, ((Job){ fn, arg }));
    ReleaseSRWLockExclusive(&ui_lock);
    if (first && ui_wake) ui_wake();
}

/* One by one, so that a function that drains again from inside goes on from there. */
void jobs_drain_ui(void)
{
    static int head;
    for (;;) {
        AcquireSRWLockExclusive(&ui_lock);
        if (head >= ui_q.n) {
            head = ui_q.n = 0;
            ReleaseSRWLockExclusive(&ui_lock);
            return;
        }
        Job j = ui_q.v[head++];
        ReleaseSRWLockExclusive(&ui_lock);
        j.fn(j.arg);
    }
}
