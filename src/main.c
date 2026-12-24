/* Iro [--data folder]: with a folder, everything of the user is kept there. */
#include "app/app.h"
#include "core/str.h"
#include "platform/win.h"
#include <shellapi.h>

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR line, int show)
{
    (void)inst; (void)prev; (void)line; (void)show;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    int n = 0;
    wchar_t **args = CommandLineToArgvW(GetCommandLineW(), &n);
    char *data = NULL;
    for (int i = 1; i + 1 < n; i++) if (!wcscmp(args[i], L"--data")) data = wide_to_utf8(args[i + 1]);
    LocalFree(args);
    int code = app_run(data);
    mem_free(data);
    return code;
}
