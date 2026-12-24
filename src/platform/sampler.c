#include "platform/sampler.h"
#include "jobs/jobs.h"
#include "platform/clock.h"
#include "platform/win.h"
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>

typedef LONG (NTAPI *QueryFn)(int, void *, ULONG, ULONG *);
typedef struct { LARGE_INTEGER idle, kernel, user, dpc, interrupt; ULONG interrupts; } CpuTimes;

static Sample last, measuring;
static void (*on_ready)(void);
static void *thread;
static HANDLE awake, stop;

/* ---- processor ---- */

static u64 ft(FILETIME t) { return (u64)t.dwHighDateTime << 32 | t.dwLowDateTime; }

static void read_cpu(Sample *s, bool first)
{
    static QueryFn query;
    static CpuTimes before[MAX_LOGICAL];
    static u64 iro_before;
    CpuTimes now[MAX_LOGICAL];
    ULONG got = 0;
    if (!query) query = (QueryFn)(void (*)(void))GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemInformation");
    if (!query || query(8, now, sizeof now, &got) < 0) return;
    int n = (int)(got / sizeof *now);
    u64 all = 0, busy = 0;
    for (int i = 0; i < n; i++) {
        /* the time in the kernel includes the time doing nothing */
        u64 total = (u64)(now[i].kernel.QuadPart - before[i].kernel.QuadPart + now[i].user.QuadPart - before[i].user.QuadPart);
        u64 idle = (u64)(now[i].idle.QuadPart - before[i].idle.QuadPart);
        u64 used = total > idle ? total - idle : 0;
        s->logical[i] = total ? (float)((double)used / (double)total) : 0;
        all += total;
        busy += used;
    }
    FILETIME a, b, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &a, &b, &kernel, &user);
    u64 iro = ft(kernel) + ft(user);
    if (!first && all) {
        s->cpu = (float)((double)busy / (double)all);
        s->cpu_iro = fmin2(s->cpu, (float)((double)(iro - iro_before) / (double)all));
    }
    iro_before = iro;
    memcpy(before, now, sizeof before);
}

static int by_use(const void *a, const void *b)
{
    float x = ((const ThreadSample *)a)->use, y = ((const ThreadSample *)b)->use;
    return x < y ? 1 : x > y ? -1 : strcmp(((const ThreadSample *)a)->name, ((const ThreadSample *)b)->name);
}

static void read_threads(Sample *s, double dt)
{
    static ThreadTime before[SAMPLE_THREADS];
    static int nbefore;
    ThreadTime now[SAMPLE_THREADS];
    int n = threads_times(now, SAMPLE_THREADS);
    s->threads = 0;
    for (int i = 0; i < n; i++) {
        ThreadSample *t = &s->thread[s->threads++];
        memcpy(t->name, now[i].name, sizeof t->name);
        t->use = 0;
        for (int k = 0; k < nbefore; k++)
            if (before[k].id == now[i].id && dt > 0) t->use = fclamp((float)((now[i].cpu - before[k].cpu) / dt), 0, 1);
    }
    memcpy(before, now, sizeof before);
    nbefore = n;
    qsort(s->thread, (size_t)s->threads, sizeof *s->thread, by_use);
}

/* ---- memory and disk ---- */

static void read_memory(Sample *s, double dt)
{
    static u64 io_before;
    MEMORYSTATUSEX m = { .dwLength = sizeof m };
    PROCESS_MEMORY_COUNTERS_EX p = { .cb = sizeof p };
    IO_COUNTERS io;
    GlobalMemoryStatusEx(&m);
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&p, sizeof p);
    s->ram = m.ullTotalPhys;
    s->ram_used = m.ullTotalPhys - m.ullAvailPhys;
    s->ram_iro = p.PrivateUsage;
    if (GetProcessIoCounters(GetCurrentProcess(), &io)) {
        u64 now = io.ReadTransferCount + io.WriteTransferCount;
        s->disk_iro = io_before && dt > 0 ? (float)((double)(now - io_before) / dt) : 0;
        io_before = now;
    }
}

/* ---- graphics: the counters the Task Manager uses ---- */

static PDH_HQUERY pdh;
static PDH_HCOUNTER c_use, c_mem, c_mem_iro;

static void open_gpu(void)
{
    if (PdhOpenQueryW(NULL, 0, &pdh)) { pdh = NULL; return; }
    if (PdhAddEnglishCounterW(pdh, L"\\GPU Engine(*)\\Utilization Percentage", 0, &c_use)) c_use = NULL;
    if (PdhAddEnglishCounterW(pdh, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &c_mem)) c_mem = NULL;
    if (PdhAddEnglishCounterW(pdh, L"\\GPU Process Memory(*)\\Dedicated Usage", 0, &c_mem_iro)) c_mem_iro = NULL;
    PdhCollectQueryData(pdh);
}

static PDH_FMT_COUNTERVALUE_ITEM_W *values(PDH_HCOUNTER c, DWORD *n)
{
    static u8 *buf;             /* one at a time, reused */
    static DWORD cap;
    DWORD size = cap;
    *n = 0;
    if (!c) return NULL;
    PDH_STATUS st = PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, n, (void *)buf);
    if (st == (PDH_STATUS)PDH_MORE_DATA) {
        cap = size + 4096;
        buf = mem_realloc(buf, cap);
        size = cap;
        st = PdhGetFormattedCounterArrayW(c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, n, (void *)buf);
    }
    return st ? NULL : (void *)buf;
}

/* "pid_4120_luid_0x00000000_0x0000D1B2_phys_0_eng_3_engtype_3D" */
static GpuSample *owner(Sample *s, const wchar_t *name, unsigned *engine, bool *iro)
{
    unsigned pid = 0, hi = 0, lo = 0;
    const wchar_t *p = wcsstr(name, L"pid_"), *l = wcsstr(name, L"luid_"), *e = wcsstr(name, L"_eng_");
    if (p) swscanf(p, L"pid_%u", &pid);
    if (e) swscanf(e, L"_eng_%u", engine);
    *iro = pid == GetCurrentProcessId();
    if (!l || swscanf(l, L"luid_0x%x_0x%x", &hi, &lo) != 2) return NULL;
    for (int i = 0; i < s->gpus; i++) if (s->gpu[i].luid_low == lo && s->gpu[i].luid_high == (i32)hi) return &s->gpu[i];
    if (s->gpus == SAMPLE_GPUS) return NULL;
    s->gpu[s->gpus] = (GpuSample){ .luid_low = lo, .luid_high = (i32)hi };
    return &s->gpu[s->gpus++];
}

static void read_gpu(Sample *s)
{
    static float use[SAMPLE_GPUS][64], mine[SAMPLE_GPUS][64];
    DWORD n;
    s->gpus = 0;
    s->gpu_known = false;
    if (!pdh || PdhCollectQueryData(pdh)) return;
    memset(use, 0, sizeof use);
    memset(mine, 0, sizeof mine);
    PDH_FMT_COUNTERVALUE_ITEM_W *v = values(c_use, &n);
    s->gpu_known = v != NULL;
    for (DWORD i = 0; i < n && v; i++) {
        unsigned e = 0;
        bool iro;
        GpuSample *g = owner(s, v[i].szName, &e, &iro);
        if (!g || e > 63 || v[i].FmtValue.CStatus) continue;
        use[g - s->gpu][e] += (float)v[i].FmtValue.doubleValue;
        if (iro) mine[g - s->gpu][e] += (float)v[i].FmtValue.doubleValue;
    }
    /* a card has several engines; how busy it is, is how busy the busiest is */
    for (int g = 0; g < s->gpus; g++)
        for (int e = 0; e < 64; e++) {
            s->gpu[g].total = fclamp(fmax2(s->gpu[g].total, use[g][e] / 100), 0, 1);
            s->gpu[g].iro = fclamp(fmax2(s->gpu[g].iro, mine[g][e] / 100), 0, 1);
        }
    for (int k = 0; k < 2; k++) {
        v = values(k ? c_mem_iro : c_mem, &n);
        for (DWORD i = 0; i < n && v; i++) {
            unsigned e = 0;
            bool iro;
            GpuSample *g = owner(s, v[i].szName, &e, &iro);
            if (!g || v[i].FmtValue.CStatus) continue;
            if (!k) g->memory += (u64)v[i].FmtValue.doubleValue;
            else if (iro) g->iro_memory += (u64)v[i].FmtValue.doubleValue;
        }
    }
}

/* ---- the thread ---- */

static void publish(void *arg)
{
    last = *(Sample *)arg;
    mem_free(arg);
    on_ready();
}

static void loop(void *arg)
{
    HANDLE both[2] = { stop, awake };
    double t = 0;
    bool first = true;
    (void)arg;
    while (WaitForMultipleObjects(2, both, FALSE, INFINITE) != WAIT_OBJECT_0) {
        double now = clock_now(), dt = now - t;
        if (dt > 3) first = true;               /* it was asleep: measure from here */
        t = now;
        if (first) {
            if (!pdh) open_gpu();
            read_cpu(&measuring, true);
        } else {
            read_cpu(&measuring, false);
            read_gpu(&measuring);
        }
        read_threads(&measuring, first ? 0 : dt);
        read_memory(&measuring, first ? 0 : dt);
        if (!first) {
            measuring.number++;
            Sample *s = mem_alloc(sizeof *s);
            *s = measuring;
            jobs_to_ui(publish, s);
        }
        if (WaitForSingleObject(stop, first ? 250 : 1000) == WAIT_OBJECT_0) break;
        first = false;
        if (WaitForSingleObject(awake, 0) != WAIT_OBJECT_0 && pdh) { PdhCloseQuery(pdh); pdh = NULL; first = true; }
    }
    if (pdh) PdhCloseQuery(pdh);
    pdh = NULL;
}

void sampler_start(void (*ready)(void))
{
    on_ready = ready;
    awake = CreateEventW(NULL, TRUE, FALSE, NULL);
    stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    thread = thread_start("Monitor", loop, NULL);
}

void sampler_stop(void)
{
    SetEvent(stop);
    thread_join(thread);
    CloseHandle(awake);
    CloseHandle(stop);
}

void sampler_watch(bool on) { if (on) SetEvent(awake); else ResetEvent(awake); }
const Sample *sampler_last(void) { return &last; }
