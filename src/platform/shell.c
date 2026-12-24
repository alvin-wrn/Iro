#include "platform/shell.h"
#include "core/str.h"
#include "platform/win.h"
#include <shlobj.h>

static DWORD WINAPI show(void *arg)
{
    wchar_t *w = arg;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    PIDLIST_ABSOLUTE id = ILCreateFromPathW(w);
    if (id) { SHOpenFolderAndSelectItems(id, 0, NULL, 0); ILFree(id); }
    CoUninitialize();
    mem_free(w);
    return 0;
}

/* The explorer may take its time: not on the thread of the interface. */
void shell_show(const char *path)
{
    wchar_t *w = utf8_to_wide(path);
    HANDLE t = CreateThread(NULL, 0, show, w, 0, NULL);
    if (t) CloseHandle(t); else mem_free(w);
}
