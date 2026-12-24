/* Everything that takes time runs here and never on the interface thread.

   Two lanes: one worker for every logical processor but one, for computing, and
   two threads for work that mostly waits (network, disk, creating devices). */
#ifndef IRO_JOBS_JOBS_H
#define IRO_JOBS_JOBS_H

#include "core/base.h"

typedef void (*JobFn)(void *arg);

void jobs_start(void (*wake_ui)(void));
void jobs_stop(void);           /* waits for what is running, drops what is queued */
int jobs_workers(void);

void jobs_run(JobFn fn, void *arg);
void jobs_run_blocking(JobFn fn, void *arg);

/* Calls fn(0..n-1) from several threads, this one among them, and returns when
   all are done. May be used from any thread, also from inside a job. */
void jobs_for(int n, void (*fn)(int i, void *ctx), void *ctx);

/* From any thread: run fn later on the interface thread. */
void jobs_to_ui(JobFn fn, void *arg);
void jobs_drain_ui(void);

/* A named thread that the resource monitor can list. */
typedef void (*ThreadFn)(void *arg);
void *thread_start(const char *name, ThreadFn fn, void *arg);
void thread_join(void *thread);
void thread_register_current(const char *name);

/* CPU time used so far by each registered thread, in seconds. */
typedef struct { char name[32]; double cpu; u32 id; } ThreadTime;
int threads_times(ThreadTime *out, int cap);

#endif
