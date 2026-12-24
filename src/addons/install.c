/* Downloading the files of an add-on, checking them, and only then writing them. */
#include "addons/addons.h"
#include "app/version.h"
#include "core/sha256.h"
#include "core/str.h"
#include "jobs/jobs.h"
#include "platform/fs.h"
#include "platform/http.h"
#include "platform/win.h"

#define MOST (64u << 20)

/* Relative addresses are of the plugins folder of the repository. IRO_CATALOG can
   name a folder of this computer instead, to try add-ons before publishing them. */
char *addon_fetch(const char *url, size_t most, size_t *n)
{
    char full[1100], local[600];
    DWORD len = GetEnvironmentVariableA("IRO_CATALOG", local, sizeof local);
    bool absolute = str_starts(url, "https://");
    if (len && len < sizeof local && !absolute) {
        snprintf(full, sizeof full, "%s/%s", local, url);
        return fs_read(full, n);
    }
    if (absolute && !str_starts(url, "https://github.com/" IRO_REPOSITORY "/")) return NULL;
    snprintf(full, sizeof full, "%s%s", absolute ? "" : "https://raw.githubusercontent.com/" IRO_REPOSITORY "/main/plugins/", url);
    return http_get(full, most, n);
}

typedef struct { Install *in_; volatile LONG left; } Fetch;
typedef struct { Fetch *f; int i; } One;

static void fetched(void *arg) { Install *in_ = arg; in_->fetched(in_); }

static void fetch_one(void *arg)
{
    One *o = arg;
    Fetch *f = o->f;
    Install *in_ = f->in_;
    const AddonFile *file = &in_->files.v[o->i];
    size_t n = 0;
    char hex[65], *data = addon_fetch(file->url, MOST, &n);
    if (data) sha256_hex(data, n, hex);
    if (!data) in_->error = "addon.error.network";
    else if (_stricmp(hex, file->sha256)) { in_->error = "addon.error.checksum"; mem_free(data); data = NULL; }
    in_->data[o->i] = data;
    in_->files.v[o->i].size = (u32)n;
    mem_free(o);
    if (!InterlockedDecrement(&f->left)) {
        mem_free(f);
        jobs_to_ui(fetched, in_);
    }
}

void install_fetch(Install *in_)
{
    int n = in_->files.n;
    Fetch *f = mem_alloc(sizeof *f);
    in_->data = mem_alloc((size_t)n * sizeof *in_->data);
    f->in_ = in_;
    f->left = n;
    for (int i = 0; i < n; i++) {
        One *o = mem_alloc(sizeof *o);
        o->f = f;
        o->i = i;
        jobs_run_blocking(fetch_one, o);
    }
}

static void written(void *arg) { Install *in_ = arg; in_->written(in_); }

static void write_all(void *arg)
{
    Install *in_ = arg;
    /* plugin.json goes last: without it, what is there is not an add-on yet */
    for (int turn = 0; turn < 2 && !in_->error; turn++)
        for (int i = 0; i < in_->files.n && !in_->error; i++) {
            const AddonFile *f = &in_->files.v[i];
            if ((strcmp(f->path, "plugin.json") == 0) != (turn == 1)) continue;
            StrBuf p = { 0 };
            sb_printf(&p, "%s/%s", in_->folder, f->path);
            char *slash = strrchr(p.s, '/');
            *slash = 0;
            fs_mkdirs(p.s);
            *slash = '/';
            if (!fs_write(p.s, in_->data[i], f->size)) in_->error = "addon.error.write";
            sb_free(&p);
        }
    jobs_to_ui(written, in_);
}

void install_write(Install *in_) { jobs_run_blocking(write_all, in_); }

void install_free(Install *in_)
{
    for (int i = 0; in_->data && i < in_->files.n; i++) mem_free(in_->data[i]);
    mem_free(in_->data);
    vec_free(&in_->files);
    mem_free(in_);
}
