/* What the device is using, once a second, from a thread that sleeps while
   nobody is looking. */
#ifndef IRO_PLATFORM_SAMPLER_H
#define IRO_PLATFORM_SAMPLER_H

#include "core/base.h"

#define MAX_CORES 64
#define MAX_LOGICAL 64
#define SAMPLE_GPUS 4
#define SAMPLE_THREADS 80

typedef struct { u8 first, count; u8 logical[8]; u8 efficiency; } Core;    /* its hardware threads */
typedef struct { int cores, logical; Core core[MAX_CORES]; bool hybrid; char name[64]; } Topology;

typedef struct { u32 luid_low; i32 luid_high; float total, iro; u64 memory, iro_memory; } GpuSample;
typedef struct { char name[32]; float use; } ThreadSample;       /* of one hardware thread, 0 to 1 */

typedef struct {
    u32 number;                         /* 0: nothing measured yet */
    float cpu, cpu_iro;                 /* 0 to 1, of the whole processor */
    float logical[MAX_LOGICAL];
    u64 ram, ram_used, ram_iro;
    float disk_iro;                     /* bytes a second, reading and writing */
    GpuSample gpu[SAMPLE_GPUS];
    int gpus;
    bool gpu_known;                     /* false: Windows does not say */
    ThreadSample thread[SAMPLE_THREADS];
    int threads;
} Sample;

const Topology *topology(void);

/* ready() is called on the interface thread. */
void sampler_start(void (*ready)(void));
void sampler_stop(void);
void sampler_watch(bool on);
const Sample *sampler_last(void);       /* interface thread */

#endif
