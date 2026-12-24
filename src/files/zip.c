#include "files/zip.h"
#include "core/deflate.h"
#include "files/encoder.h"
#include "jobs/jobs.h"

#define PIECE (256u << 10)
#define NAMES_UTF8 0x800

/* ---- writing ---- */

static void local_head(StrBuf *b, const ZipEntry *e)
{
    size_t n = strlen(e->name);
    put_le32(b, 0x04034B50);
    put_le16(b, 20);
    put_le16(b, NAMES_UTF8);
    put_le16(b, e->deflated ? 8 : 0);
    put_le32(b, 0x00210000);            /* no date: the first one there is */
    put_le32(b, e->crc);
    put_le32(b, e->packed);
    put_le32(b, e->size);
    put_le16(b, (u32)n);
    put_le16(b, 0);
    sb_add(b, e->name, n);
}

void zip_begin(ZipOut *z, const char *name)
{
    ZipEntry e = { 0 };
    StrBuf b = { 0 };
    str_copy(e.name, sizeof e.name, name);
    z->bad |= fs_out_at(z->f) > 0xFFFFFFF0u;
    e.at = (u32)fs_out_at(z->f);
    local_head(&b, &e);
    fs_out_add(z->f, b.s, b.n);
    sb_free(&b);
    vec_push(&z->list, e);
}

void zip_add(ZipOut *z, const void *data, size_t n)
{
    ZipEntry *e = &z->list.v[z->list.n - 1];
    z->bad |= (u64)e->size + n > 0xFFFFFFF0u;
    e->crc = crc32_add(e->crc, data, n);
    e->size += (u32)n;
    e->packed = e->size;
    fs_out_add(z->f, data, n);
}

/* What was not known when the head was written. */
void zip_end(ZipOut *z)
{
    const ZipEntry *e = &z->list.v[z->list.n - 1];
    StrBuf b = { 0 };
    local_head(&b, e);
    fs_out_patch(z->f, e->at, b.s, b.n);
    sb_free(&b);
}

typedef struct { const u8 *p; size_t n; StrBuf *out; int count; } Pack;

static void pack(int i, void *ctx)
{
    const Pack *k = ctx;
    size_t at = (size_t)i * PIECE, n = k->n - at < PIECE ? k->n - at : PIECE;
    deflate_piece(&k->out[i], k->p + at, n, i == k->count - 1);
}

bool zip_file(ZipOut *z, const char *name, const char *path)
{
    FsMap m;
    if (!fs_map(path, &m)) {
        if (!fs_exists(path)) return false;
        zip_begin(z, name);             /* an empty one cannot be mapped */
        zip_end(z);
        return true;
    }
    if (m.n > 0xFFFFFFF0u) { fs_unmap(&m); z->bad = true; return false; }
    Pack k = { m.p, (size_t)m.n, NULL, (int)((m.n + PIECE - 1) / PIECE) };
    u64 small = 0;
    k.out = mem_alloc((size_t)k.count * sizeof *k.out);
    jobs_for(k.count, pack, &k);
    for (int i = 0; i < k.count; i++) small += k.out[i].n;
    zip_begin(z, name);
    if (small >= m.n) zip_add(z, m.p, (size_t)m.n);
    else {
        ZipEntry *e = &z->list.v[z->list.n - 1];
        e->deflated = true;
        e->crc = crc32_add(0, m.p, (size_t)m.n);
        e->size = (u32)m.n;
        e->packed = (u32)small;
        for (int i = 0; i < k.count; i++) fs_out_add(z->f, k.out[i].s, k.out[i].n);
    }
    zip_end(z);
    for (int i = 0; i < k.count; i++) sb_free(&k.out[i]);
    mem_free(k.out);
    fs_unmap(&m);
    return true;
}

bool zip_copy(ZipOut *z, const char *name, const FsMap *from, const ZipEntry *e)
{
    const u8 *p = zip_data(from, e);
    if (!p) return false;
    zip_begin(z, name);
    ZipEntry *o = &z->list.v[z->list.n - 1];
    o->deflated = e->deflated;
    o->crc = e->crc;
    o->size = e->size;
    o->packed = e->packed;
    fs_out_add(z->f, p, e->packed);
    zip_end(z);
    return true;
}

bool zip_close(ZipOut *z)
{
    StrBuf b = { 0 };
    u64 at = fs_out_at(z->f);
    for (int i = 0; i < z->list.n; i++) {
        const ZipEntry *e = &z->list.v[i];
        size_t n = strlen(e->name);
        put_le32(&b, 0x02014B50);
        put_le16(&b, 20);
        put_le16(&b, 20);
        put_le16(&b, NAMES_UTF8);
        put_le16(&b, e->deflated ? 8 : 0);
        put_le32(&b, 0x00210000);
        put_le32(&b, e->crc);
        put_le32(&b, e->packed);
        put_le32(&b, e->size);
        put_le16(&b, (u32)n);
        for (int k = 0; k < 4; k++) put_le16(&b, 0);
        put_le32(&b, 0);
        put_le32(&b, e->at);
        sb_add(&b, e->name, n);
    }
    u32 size = (u32)b.n;
    bool ok = !z->bad && at + b.n < 0xFFFFFFF0u && z->list.n < 0xFFFF;
    put_le32(&b, 0x06054B50);
    put_le32(&b, 0);
    put_le16(&b, (u32)z->list.n);
    put_le16(&b, (u32)z->list.n);
    put_le32(&b, size);
    put_le32(&b, (u32)at);
    put_le16(&b, 0);
    fs_out_add(z->f, b.s, b.n);
    sb_free(&b);
    vec_free(&z->list);
    return ok;
}

/* ---- reading ---- */

static u32 le16(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }

bool zip_list(const FsMap *m, ZipList *out)
{
    if (m->n < 22) return false;
    /* the end may be followed by a comment */
    u64 end = m->n - 22, least = m->n > 65557 ? m->n - 65557 : 0;
    while (le32(m->p + end) != 0x06054B50) if (end-- == least) return false;
    u32 n = le16(m->p + end + 10);
    u64 at = le32(m->p + end + 16);
    for (u32 i = 0; i < n; i++) {
        if (at + 46 > end || le32(m->p + at) != 0x02014B50) return false;
        const u8 *p = m->p + at;
        u32 len = le16(p + 28), more = le16(p + 30) + le16(p + 32), method = le16(p + 10);
        if (at + 46 + len > end) return false;
        ZipEntry e = { .deflated = method == 8, .crc = le32(p + 16), .packed = le32(p + 20), .size = le32(p + 24), .at = le32(p + 42) };
        at += 46 + (u64)len + more;
        if ((method && method != 8) || !len || len >= sizeof e.name) continue;
        memcpy(e.name, p + 46, len);
        if (e.name[len - 1] != '/') vec_push(out, e);
    }
    return true;
}

const u8 *zip_data(const FsMap *m, const ZipEntry *e)
{
    if ((u64)e->at + 30 > m->n || le32(m->p + e->at) != 0x04034B50) return NULL;
    u64 at = (u64)e->at + 30 + le16(m->p + e->at + 26) + le16(m->p + e->at + 28);
    if (at + e->packed > m->n || (!e->deflated && e->packed != e->size)) return NULL;
    return m->p + at;
}

bool zip_extract(const FsMap *m, const ZipEntry *e, const char *path)
{
    const u8 *in = zip_data(m, e);
    /* nothing compresses more than some thousand times: a size like that is a trap */
    if (!in || (e->deflated && e->size / 1100 > e->packed)) return false;
    u8 *buf = e->deflated ? mem_alloc((size_t)e->size + 1) : NULL;
    const u8 *data = buf ? buf : in;
    bool ok = (!buf || inflate_exact(buf, e->size, in, e->packed)) && crc32_add(0, data, e->size) == e->crc && fs_write(path, data, e->size);
    mem_free(buf);
    return ok;
}