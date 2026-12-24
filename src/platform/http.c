#include "platform/http.h"
#include "core/str.h"
#include "platform/win.h"
#include <winhttp.h>

static HINTERNET session;
static volatile LONG closing;
static SRWLOCK lock = SRWLOCK_INIT;

static HINTERNET get_session(void)
{
    AcquireSRWLockExclusive(&lock);
    if (!session && !closing) {
        session = WinHttpOpen(L"Iro", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
        if (session) {
            DWORD all = WINHTTP_DECOMPRESSION_FLAG_ALL;
            WinHttpSetOption(session, WINHTTP_OPTION_DECOMPRESSION, &all, sizeof all);
            WinHttpSetTimeouts(session, 8000, 8000, 10000, 15000);
        }
    }
    HINTERNET s = session;
    ReleaseSRWLockExclusive(&lock);
    return s;
}

void http_cancel_all(void)
{
    InterlockedExchange(&closing, 1);
    AcquireSRWLockExclusive(&lock);
    if (session) WinHttpCloseHandle(session);
    session = NULL;
    ReleaseSRWLockExclusive(&lock);
}

char *http_get(const char *url, size_t most, size_t *n)
{
    HINTERNET s = get_session(), c = NULL, r = NULL;
    wchar_t *w = utf8_to_wide(url), host[256], path[2048];
    URL_COMPONENTS u = { .dwStructSize = sizeof u, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = path, .dwUrlPathLength = 2048 };
    StrBuf b = { 0 };
    bool ok = s && WinHttpCrackUrl(w, 0, 0, &u) && u.nScheme == INTERNET_SCHEME_HTTPS;
    if (ok) ok = (c = WinHttpConnect(s, host, u.nPort, 0)) != NULL;
    if (ok) ok = (r = WinHttpOpenRequest(c, L"GET", path, NULL, NULL, NULL, WINHTTP_FLAG_SECURE)) != NULL;
    if (ok) ok = WinHttpSendRequest(r, NULL, 0, NULL, 0, 0, 0) && WinHttpReceiveResponse(r, NULL);
    DWORD status = 0, len = sizeof status;
    if (ok) ok = WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &len, NULL) && status == 200;
    while (ok && !closing) {
        char part[16384];
        DWORD got = 0;
        if (!WinHttpReadData(r, part, sizeof part, &got)) { ok = false; break; }
        if (!got) break;
        if (b.n + got > most) { ok = false; break; }
        sb_add(&b, part, got);
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    mem_free(w);
    if (!ok || closing || !b.s) { sb_free(&b); return NULL; }
    *n = b.n;
    return b.s;
}
