/* Iro [--data folder] [project.iro]: with a folder, everything of the user is kept there.
   Iro --export picture.png project.iro [--set "title = \"Hello\""]...: without a window, a
   project as a picture, with other values for its parameters. 0 when it could be done. */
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
    char *data = NULL, *project = NULL, *out = NULL;
    VEC(char *) set = { 0 };
    for (int i = 1; i < n; i++) {
        if (!wcscmp(args[i], L"--data") && i + 1 < n && !data) data = wide_to_utf8(args[++i]);
        else if (!wcscmp(args[i], L"--export") && i + 1 < n && !out) out = wide_to_utf8(args[++i]);
        else if (!wcscmp(args[i], L"--set") && i + 1 < n) vec_push(&set, wide_to_utf8(args[++i]));
        else if (args[i][0] != L'-' && !project) project = wide_to_utf8(args[i]);
    }
    LocalFree(args);
    int code;
    if (out) {
        /* what it says goes to where it was called from, if there is such a place */
        if (!GetStdHandle(STD_ERROR_HANDLE) && AttachConsole(ATTACH_PARENT_PROCESS) && !freopen("CONOUT$", "w", stderr)) return 2;
        code = project ? app_export(data, project, (const char *const *)set.v, set.n, out) : 2;
    } else code = app_run(data, project);
    for (int i = 0; i < set.n; i++) mem_free(set.v[i]);
    vec_free(&set);
    mem_free(out);
    mem_free(data);
    mem_free(project);
    return code;
}
