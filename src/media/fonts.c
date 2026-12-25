#include "media/fonts.h"
#include "core/str.h"
#include "files/resources.h"
#include "files/woff.h"
#include "platform/fs.h"
#include "platform/win.h"

#define BATCH 48                /* files between one look at the list and the next */
#define RESTING 12              /* open ones that nobody is using */

/* ---- the open ones ---- */

typedef enum { READING, READY, BROKEN } State;
struct Typeface { Typeface *next; char where[520]; int face, refs; u32 used; State state; Font *font; ResourceView v; u8 *own; };

static SRWLOCK lock = SRWLOCK_INIT;
static CONDITION_VARIABLE read_ = CONDITION_VARIABLE_INIT;
static Typeface *open;
static u32 turn;

static void windows_fonts(char *out, size_t cap)
{
    wchar_t w[MAX_PATH];
    GetWindowsDirectoryW(w, MAX_PATH);
    char *s = wide_to_utf8(w);
    snprintf(out, cap, "%s\\Fonts\\", s);
    mem_free(s);
}

static void load(Typeface *t)
{
    char fonts[MAX_PATH * 3];
    Font *f = NULL;
    windows_fonts(fonts, sizeof fonts);
    if (resource_view(t->where, &t->v)) {
        const u8 *p = t->v.p;
        size_t n = t->v.n;
        u8 *open_ = woff_read(p, n, &n);
        if (open_) { t->own = open_; p = open_; resource_unview(&t->v); }
        /* a mapped file cannot be deleted or written: only those of Windows are kept so */
        else if (_strnicmp(t->where, fonts, strlen(fonts))) {
            t->own = mem_alloc(n + 1);
            memcpy(t->own, p, n);
            p = t->own;
            resource_unview(&t->v);
        }
        f = font_open_memory(p, n, t->face);
    }
    AcquireSRWLockExclusive(&lock);
    t->font = f;
    t->state = f ? READY : BROKEN;
    ReleaseSRWLockExclusive(&lock);
    WakeAllConditionVariable(&read_);
}

static void close_(Typeface *t)
{
    font_close(t->font);
    resource_unview(&t->v);
    mem_free(t->own);
    mem_free(t);
}

/* With the lock. Finds it, or adds it to be read. */
static Typeface *take(const char *where, int face, bool *fresh)
{
    int resting = 0;
    Typeface *t = open, **oldest = NULL;
    while (t && (t->face != face || t->state == BROKEN || _stricmp(t->where, where))) t = t->next;
    *fresh = !t;
    if (!t) {
        for (Typeface **p = &open; *p; p = &(*p)->next)
            if (!(*p)->refs) { resting++; if (!oldest || (*p)->used < (*oldest)->used) oldest = p; }
        if (resting > RESTING) { Typeface *o = *oldest; *oldest = o->next; close_(o); }
        t = mem_alloc(sizeof *t);
        str_copy(t->where, sizeof t->where, where);
        t->face = face;
        t->next = open;
        open = t;
    }
    t->refs++;
    t->used = ++turn;
    return t;
}

Typeface *typeface_get(const char *where, int face)
{
    bool fresh;
    AcquireSRWLockExclusive(&lock);
    Typeface *t = take(where, face, &fresh);
    ReleaseSRWLockExclusive(&lock);
    if (fresh) load(t);
    AcquireSRWLockExclusive(&lock);
    while (t->state == READING) SleepConditionVariableSRW(&read_, &lock, INFINITE, 0);
    bool ok = t->state == READY;
    ReleaseSRWLockExclusive(&lock);
    if (ok) return t;
    typeface_free(t);
    return NULL;
}

typedef struct { Typeface *t; JobFn ready; } Wanted;
static void want(void *arg) { Wanted *w = arg; load(w->t); jobs_to_ui(w->ready, NULL); typeface_free(w->t); mem_free(w); }

Typeface *typeface_ask(const char *where, int face, JobFn ready, bool *failed)
{
    bool fresh = false;
    *failed = false;
    AcquireSRWLockExclusive(&lock);
    for (Typeface *t = open; t; t = t->next)
        if (t->state == BROKEN && t->face == face && !_stricmp(t->where, where)) *failed = true;
    Typeface *t = *failed ? NULL : take(where, face, &fresh);
    bool ok = t && t->state == READY;
    if (fresh) t->refs++;               /* that of the job */
    ReleaseSRWLockExclusive(&lock);
    if (fresh) {
        Wanted *w = mem_alloc(sizeof *w);
        *w = (Wanted){ t, ready };
        jobs_run_blocking(want, w);
    }
    if (ok) return t;
    typeface_free(t);
    return NULL;
}

void typeface_free(Typeface *t)
{
    if (!t) return;
    AcquireSRWLockExclusive(&lock);
    t->refs--;
    ReleaseSRWLockExclusive(&lock);
}

const Font *typeface_font(const Typeface *t) { return t->font; }

/* ---- which ones there are ---- */

typedef struct { char where[520]; } Path_;
typedef struct { VEC(Path_) file; bool brought; int from; SRWLOCK lock; FontList found; } Scan;

static SRWLOCK all_lock = SRWLOCK_INIT;
static CONDITION_VARIABLE all_known = CONDITION_VARIABLE_INIT;
static FontList all;                    /* of the threads */
static enum { NOT_YET, LOOKING, KNOWN } state;
static FontList shown;                  /* of the interface */
static void (*changed)(void);
static VEC(char *) brought;

static void look(int i, void *ctx)
{
    Scan *s = ctx;
    const char *where = s->file.v[s->from + i].where;
    ResourceView v;
    if (!resource_view(where, &v)) return;
    size_t size = v.n;
    u8 *own = woff_read(v.p, v.n, &size);
    const u8 *p = own ? own : v.p;
    for (int k = 0, n = font_faces(p, size); k < n; k++) {
        Font *f = font_open_memory(p, size, k);
        FontFace o = { .face = k, .brought = s->brought };
        if (f && !font_names(f, &o.is)) {           /* those of the web often have none: that of the file */
            const char *last = where;
            for (const char *q = where; *q; q++) if (*q == '\\' || *q == '/' || *q == '|') last = q + 1;
            str_copy(o.is.family, sizeof o.is.family, last);
            char *dot = strrchr(o.is.family, '.');
            if (dot && dot != o.is.family) *dot = 0;
            str_copy(o.is.style, sizeof o.is.style, "Regular");
            o.is.weight = 400;
        }
        if (f && o.is.family[0] != '@') {
            o.where = mem_strdup(where);
            AcquireSRWLockExclusive(&s->lock);
            vec_push(&s->found, o);
            ReleaseSRWLockExclusive(&s->lock);
        }
        font_close(f);
    }
    mem_free(own);
    resource_unview(&v);
}

static int by_name(const void *pa, const void *pb)
{
    const FontFace *a = pa, *b = pb;
    int c = _stricmp(a->is.family, b->is.family);
    if (!c) c = a->is.weight - b->is.weight;
    if (!c) c = a->is.italic - b->is.italic;
    if (!c) c = _stricmp(a->is.style, b->is.style);
    return c ? c : strcmp(a->where, b->where);
}

static void drop(FontList *l) { for (int i = 0; i < l->n; i++) mem_free(l->v[i].where); vec_free(l); }

static void show(void *arg)
{
    drop(&shown);
    shown = *(FontList *)arg;
    mem_free(arg);
    if (changed) changed();
}

static void publish(void)               /* with the lock of the list */
{
    if (!changed) return;
    FontList *l = mem_alloc(sizeof *l);
    vec_reserve(l, all.n + 1);
    for (int i = 0; i < all.n; i++) { FontFace f = all.v[i]; f.where = mem_strdup(f.where); vec_push(l, f); }
    jobs_to_ui(show, l);
}

static void scan(Scan *s)
{
    InitializeSRWLock(&s->lock);
    for (s->from = 0; s->from < s->file.n; s->from += BATCH) {
        jobs_for(imin(BATCH, s->file.n - s->from), look, s);
        AcquireSRWLockExclusive(&all_lock);
        for (int i = 0; i < s->found.n; i++) vec_push(&all, s->found.v[i]);
        if (all.n) qsort(all.v, (size_t)all.n, sizeof *all.v, by_name);
        publish();
        ReleaseSRWLockExclusive(&all_lock);
        s->found.n = 0;
    }
    vec_free(&s->found);
    vec_free(&s->file);
}

static void folder(Scan *s, const char *dir)
{
    FsList l = { 0 };
    fs_list(dir, &l);
    for (int i = 0; i < l.n; i++) {
        const char *dot = strrchr(l.v[i].name, '.');
        if (l.v[i].dir || !dot || (_stricmp(dot, ".ttf") && _stricmp(dot, ".otf") && _stricmp(dot, ".ttc") && _stricmp(dot, ".otc") && _stricmp(dot, ".woff") && _stricmp(dot, ".woff2"))) continue;
        Path_ p;
        snprintf(p.where, sizeof p.where, "%s%s", dir, l.v[i].name);
        vec_push(&s->file, p);
    }
    vec_free(&l);
}

static void know(void)
{
    AcquireSRWLockExclusive(&all_lock);
    if (state != NOT_YET) {
        while (state == LOOKING) SleepConditionVariableSRW(&all_known, &all_lock, INFINITE, 0);
        ReleaseSRWLockExclusive(&all_lock);
        return;
    }
    state = LOOKING;
    ReleaseSRWLockExclusive(&all_lock);
    Scan s = { 0 };
    char dir[MAX_PATH * 3];
    wchar_t w[MAX_PATH];
    windows_fonts(dir, sizeof dir);
    folder(&s, dir);
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", w, MAX_PATH)) {       /* those installed only for this person */
        char *local = wide_to_utf8(w);
        snprintf(dir, sizeof dir, "%s\\Microsoft\\Windows\\Fonts\\", local);
        mem_free(local);
        folder(&s, dir);
    }
    scan(&s);
    AcquireSRWLockExclusive(&all_lock);
    state = KNOWN;
    ReleaseSRWLockExclusive(&all_lock);
    WakeAllConditionVariable(&all_known);
}

static void know_job(void *arg) { (void)arg; know(); }

void fonts_start(void (*fn)(void))
{
    if (changed) return;
    AcquireSRWLockExclusive(&all_lock);
    changed = fn;
    if (state == KNOWN) publish();      /* the paint thread was before */
    ReleaseSRWLockExclusive(&all_lock);
    jobs_run_blocking(know_job, NULL);
}

const FontList *fonts_now(void) { return &shown; }

static void bring(void *arg)
{
    Scan s = { .brought = true };
    vec_push(&s.file, *(Path_ *)arg);
    mem_free(arg);
    scan(&s);
}

void fonts_bring(const char *where)
{
    for (int i = 0; i < brought.n; i++) if (!_stricmp(brought.v[i], where)) return;
    vec_push(&brought, mem_strdup(where));
    Path_ *p = mem_alloc(sizeof *p);
    str_copy(p->where, sizeof p->where, where);
    jobs_run_blocking(bring, p);
}

bool fonts_find(const char *family, const char *style, char *where, size_t cap, int *face)
{
    int best = -1;
    know();
    AcquireSRWLockShared(&all_lock);
    for (int i = 0; i < all.n; i++) {
        if (all.v[i].brought || _stricmp(all.v[i].is.family, family)) continue;
        if (!_stricmp(all.v[i].is.style, style)) { best = i; break; }
    }
    if (best >= 0) { str_copy(where, cap, all.v[best].where); *face = all.v[best].face; }
    ReleaseSRWLockShared(&all_lock);
    return best >= 0;
}

/* Once no other thread is left. */
void fonts_stop(void)
{
    drop(&all);
    drop(&shown);
    for (int i = 0; i < brought.n; i++) mem_free(brought.v[i]);
    vec_free(&brought);
    while (open) { Typeface *t = open; open = t->next; close_(t); }
    state = NOT_YET;
    changed = NULL;
}
