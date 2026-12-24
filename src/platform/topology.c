/* The cores of the processor and the hardware threads of each one. */
#include "core/str.h"
#include "platform/sampler.h"
#include "platform/win.h"

static void read_name(Topology *t)
{
    wchar_t w[128];
    DWORD n = sizeof w;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString", RRF_RT_REG_SZ, NULL, w, &n)) return;
    char *s = wide_to_utf8(w);
    str_copy(t->name, sizeof t->name, s);
    mem_free(s);
    for (size_t k = strlen(t->name); k && t->name[k - 1] == ' ';) t->name[--k] = 0;
}

const Topology *topology(void)
{
    static Topology t;
    if (t.cores) return &t;
    DWORD n = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, NULL, &n);
    u8 *buf = mem_alloc(n);
    if (GetLogicalProcessorInformationEx(RelationProcessorCore, (void *)buf, &n))
        for (DWORD at = 0; at < n && t.cores < MAX_CORES;) {
            const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *e = (const void *)(buf + at);
            at += e->Size;
            if (e->Processor.GroupMask[0].Group) continue;
            Core *c = &t.core[t.cores++];
            c->efficiency = e->Processor.EfficiencyClass;
            for (int b = 0; b < 64 && c->count < 8; b++)
                if (e->Processor.GroupMask[0].Mask >> b & 1) { c->logical[c->count++] = (u8)b; t.logical++; }
            c->first = c->logical[0];
            if (c->efficiency != t.core[0].efficiency) t.hybrid = true;
        }
    mem_free(buf);
    if (!t.cores) { t.cores = t.logical = 1; t.core[0].count = 1; }
    read_name(&t);
    return &t;
}
