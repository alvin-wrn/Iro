/* mkshader in.hlsl out.h: compiles the shaders with the compiler that comes with
   Windows, so that the program neither needs it nor waits for it. */
#include "platform/win.h"
#include "platform/fs.h"
#include <d3dcompiler.h>

typedef HRESULT (WINAPI *CompileFn)(LPCVOID, SIZE_T, LPCSTR, const D3D_SHADER_MACRO *, ID3DInclude *, LPCSTR, LPCSTR, UINT, UINT, ID3DBlob **, ID3DBlob **);

int main(int argc, char **argv)
{
    if (argc != 3) return 1;
    HMODULE dll = LoadLibraryExW(L"d3dcompiler_47.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    CompileFn compile = dll ? (CompileFn)(void (*)(void))GetProcAddress(dll, "D3DCompile") : NULL;
    size_t n;
    char *src = fs_read(argv[1], &n);
    if (!compile || !src) { fprintf(stderr, "mkshader: no compiler or no source\n"); return 1; }
    StrBuf out = { 0 };
    sb_puts(&out, "/* Written by tools/mkshader.c */\n");
    static const char *entry[2] = { "vs", "ps" }, *model[2] = { "vs_5_0", "ps_5_0" };
    for (int i = 0; i < 2; i++) {
        ID3DBlob *code = NULL, *err = NULL;
        HRESULT hr = compile(src, n, argv[1], NULL, NULL, entry[i], model[i], D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &err);
        if (err) fprintf(stderr, "%s\n", (const char *)ID3D10Blob_GetBufferPointer(err));
        if (FAILED(hr)) return 1;
        const u8 *p = ID3D10Blob_GetBufferPointer(code);
        size_t len = ID3D10Blob_GetBufferSize(code);
        sb_printf(&out, "static const unsigned char shader_%s[] = {", entry[i]);
        for (size_t k = 0; k < len; k++) sb_printf(&out, "%s%u,", k % 24 ? "" : "\n", p[k]);
        sb_puts(&out, "\n};\n");
    }
    return fs_write(argv[2], out.s, out.n) ? 0 : 1;
}
