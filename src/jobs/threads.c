/* Named threads and the time each one has used. */
#include "core/str.h"
#include "jobs/jobs.h"
#include "platform/win.h"

typedef struct { HANDLE h; u32 id; char name[32]; } Entry;
typedef struct { ThreadFn fn; void *arg; char name[32]; } Start;

static SRWLOCK lock = SRWLOCK_INIT;
static VEC(Entry) entries;

void thread_register_current(const char *name)
{
    Entry e = { 0 };
    e.id = GetCurrentThreadId();
    str_copy(e.name, sizeof e.name, name);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &e.h, 0, FALSE, DUPLICATE_SAME_ACCESS);
    wchar_t *w = utf8_to_wide(name);
    SetThreadDescription(GetCurrentThread(), w);
    mem_free(w);
    AcquireSRWLockExclusive(&lock);
    vec_push(&entries, e);
    ReleaseSRWLockExclusive(&lock);
}

static void unregister_current(void)
{
    u32 id = GetCurrentThreadId();
    AcquireSRWLockExclusive(&lock);
    for (int i = 0; i < entries.n; i++) {
        if (entries.v[i].id != id) continue;
        CloseHandle(entries.v[i].h);
        vec_remove(&entries, i);
        break;
    }
    ReleaseSRWLockExclusive(&lock);
}

static DWORD WINAPI entry(void *p)
{
    Start s = *(Start *)p;
    mem_free(p);
    thread_register_current(s.name);
    s.fn(s.arg);
    unregister_current();
    return 0;
}

void *thread_start(const char *name, ThreadFn fn, void *arg)
{
    Start *s = mem_alloc(sizeof *s);
    s->fn = fn;
    s->arg = arg;
    str_copy(s->name, sizeof s->name, name);
    HANDLE h = CreateThread(NULL, 0, entry, s, 0, NULL);
    if (!h) mem_free(s);
    return h;
}

void thread_join(void *t)
{
    if (!t) return;
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

static double seconds(FILETIME t) { return (double)((u64)t.dwHighDateTime << 32 | t.dwLowDateTime) * 1e-7; }

int threads_times(ThreadTime *out, int cap)
{
    int n = 0;
    AcquireSRWLockShared(&lock);
    for (int i = 0; i < entries.n && n < cap; i++) {
        FILETIME a, b, kernel, user;
        if (!GetThreadTimes(entries.v[i].h, &a, &b, &kernel, &user)) continue;
        memcpy(out[n].name, entries.v[i].name, sizeof out[n].name);
        out[n].id = entries.v[i].id;
        out[n++].cpu = seconds(kernel) + seconds(user);
    }
    ReleaseSRWLockShared(&lock);
    return n;
}
