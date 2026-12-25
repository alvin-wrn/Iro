#include "files/decoder.h"

size_t lzw_read(const u8 *p, size_t n, int bits, bool tiff, u8 *out, size_t cap)
{
    typedef struct { u16 prev[4096]; u16 len[4096]; u8 last[4096]; } Dict;
    Dict *d = mem_alloc(sizeof *d);
    const u8 *end = p + n;
    int clear = 1 << bits, next = clear + 2, size = bits + 1, prev = -1;
    u32 acc = 0;
    int have = 0;
    size_t at = 0;
    for (int i = 0; i < clear; i++) { d->last[i] = (u8)i; d->len[i] = 1; }
    while (at < cap) {
        while (have < size && p < end) { if (tiff) acc = acc << 8 | *p++; else acc |= (u32)*p++ << have; have += 8; }
        if (have < size) break;
        int code = (int)((tiff ? acc >> (have - size) : acc) & ((1u << size) - 1));
        have -= size;
        if (!tiff) acc >>= size;
        if (code == clear) { next = clear + 2; size = bits + 1; prev = -1; continue; }
        if (code == clear + 1) break;
        if (code > next || (code == next && prev < 0) || (code > clear && prev < 0)) break;
        /* one that is not there yet: the one before, with its own beginning at the end */
        int from = code == next ? prev : code, len = d->len[from] + (code == next);
        size_t stop = at + (size_t)len;
        size_t w = stop;
        if (code == next) w--;
        for (int c = from; w > at; c = d->prev[c]) { w--; if (w < cap) out[w] = d->last[c]; if (c < clear) break; }
        u8 first = out[at];
        if (code == next && stop - 1 < cap) out[stop - 1] = first;
        if (prev >= 0 && next < 4096) {
            d->prev[next] = (u16)prev;
            d->last[next] = first;
            d->len[next] = (u16)(d->len[prev] + 1);
            next++;
        }
        while (size < 12 && next + (tiff ? 1 : 0) >= 1 << size) size++;
        at = stop < cap ? stop : cap;
        prev = code;
    }
    mem_free(d);
    return at;
}
