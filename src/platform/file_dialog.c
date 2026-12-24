#include "platform/file_dialog.h"
#include "core/str.h"
#include "jobs/jobs.h"
#include "platform/win.h"
#include <shobjidl.h>

typedef struct {
    bool save, folders;
    HWND owner;
    wchar_t *title, *folder, *name, *ext, *kind[8][2];
    int kinds, chosen;
    char *path;
    void (*done)(const char *, void *);
    void *user;
} Ask;

static bool open_now;

static wchar_t *copy(const char *s) { return s ? utf8_to_wide(s) : NULL; }

static void answer(void *arg)
{
    Ask *a = arg;
    open_now = false;
    a->done(a->path, a->user);
    wchar_t *all[] = { a->title, a->folder, a->name, a->ext };
    for (int i = 0; i < COUNT(all); i++) mem_free(all[i]);
    for (int i = 0; i < a->kinds; i++) { mem_free(a->kind[i][0]); mem_free(a->kind[i][1]); }
    mem_free(a->path);
    mem_free(a);
}

static void show(Ask *a)
{
    IFileDialog *d = NULL;
    IShellItem *folder = NULL, *item = NULL;
    COMDLG_FILTERSPEC spec[8];
    FILEOPENDIALOGOPTIONS o = 0;
    PWSTR path = NULL;
    if (FAILED(CoCreateInstance(a->save ? &CLSID_FileSaveDialog : &CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, &IID_IFileDialog, (void **)&d))) return;
    for (int i = 0; i < a->kinds; i++) spec[i] = (COMDLG_FILTERSPEC){ a->kind[i][0], a->kind[i][1] };
    if (a->kinds) {
        IFileDialog_SetFileTypes(d, (UINT)a->kinds, spec);
        IFileDialog_SetFileTypeIndex(d, (UINT)a->chosen + 1);
    }
    IFileDialog_SetTitle(d, a->title);
    if (a->ext) IFileDialog_SetDefaultExtension(d, a->ext);
    if (a->name) IFileDialog_SetFileName(d, a->name);
    if (a->folder && SUCCEEDED(SHCreateItemFromParsingName(a->folder, NULL, &IID_IShellItem, (void **)&folder))) IFileDialog_SetFolder(d, folder);
    IFileDialog_GetOptions(d, &o);
    IFileDialog_SetOptions(d, o | FOS_FORCEFILESYSTEM | (a->folders ? FOS_PICKFOLDERS : 0));
    if (SUCCEEDED(IFileDialog_Show(d, a->owner)) && SUCCEEDED(IFileDialog_GetResult(d, &item)) && SUCCEEDED(IShellItem_GetDisplayName(item, SIGDN_FILESYSPATH, &path))) {
        a->path = wide_to_utf8(path);
        CoTaskMemFree(path);
    }
    if (item) IShellItem_Release(item);
    if (folder) IShellItem_Release(folder);
    IFileDialog_Release(d);
}

static DWORD WINAPI run(void *arg)
{
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    show(arg);
    CoUninitialize();
    jobs_to_ui(answer, arg);
    return 0;
}

bool file_ask(const FileAsk *q)
{
    if (open_now) return false;
    Ask *a = mem_alloc(sizeof *a);
    a->save = q->save;
    a->folders = q->folders;
    a->owner = q->owner;
    a->title = copy(q->title);
    a->folder = copy(q->folder);
    a->name = copy(q->name);
    a->ext = copy(q->ext);
    a->kinds = q->kinds;
    a->chosen = q->chosen;
    for (int i = 0; i < q->kinds; i++) { a->kind[i][0] = copy(q->kind[i].name); a->kind[i][1] = copy(q->kind[i].pattern); }
    a->done = q->done;
    a->user = q->user;
    HANDLE t = CreateThread(NULL, 0, run, a, 0, NULL);
    if (!t) { answer(a); return false; }
    CloseHandle(t);
    open_now = true;
    return true;
}
