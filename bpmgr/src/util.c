#include "bp.h"

WCHAR g_baseDir[180];
WCHAR g_dbPath[220];
WCHAR g_logPath[220];
WCHAR g_fpDir[220];
WCHAR g_tplDir[220];
WCHAR g_expDir[220];
WCHAR g_bakDir[220];

void BpInitPaths(void)
{
    WCHAR exe[260];
    int n, i;
    DWORD r = GetModuleFileNameW(NULL, exe, 260);
    if (r == 0) { BpSetW(exe, L"\\SDMemory\\tool\\bpmgr.exe", 260); r = (DWORD)lstrlenW(exe); }
    n = (int)r;
    i = n - 1;
    while (i >= 0 && exe[i] != L'\\') i--;
    if (i >= 0) exe[i + 1] = 0; else exe[0] = 0;
    BpSetW(g_baseDir, exe, 180);
    BpSetW(g_dbPath, g_baseDir, 220); BpAppend(g_dbPath, L"bpmgr.db", 220);
    BpSetW(g_logPath, g_baseDir, 220); BpAppend(g_logPath, L"bpmgr.log", 220);
    BpSetW(g_fpDir, g_baseDir, 220); BpAppend(g_fpDir, L"fp", 220);
    BpSetW(g_tplDir, g_baseDir, 220); BpAppend(g_tplDir, L"tpl", 220);
    BpSetW(g_expDir, g_baseDir, 220); BpAppend(g_expDir, L"export", 220);
    BpSetW(g_bakDir, g_baseDir, 220); BpAppend(g_bakDir, L"backup", 220);
    CreateDirectoryW(g_fpDir, NULL);
    CreateDirectoryW(g_tplDir, NULL);
    CreateDirectoryW(g_expDir, NULL);
    CreateDirectoryW(g_bakDir, NULL);
}

void BpJoin(WCHAR *out, int max, const WCHAR *rel)
{
    BpSetW(out, g_baseDir, max);
    BpAppend(out, rel, max);
}

void BpSetW(WCHAR *d, const WCHAR *s, int max)
{
    int i = 0;
    while (s[i] && i < max - 1) { d[i] = s[i]; i++; }
    d[i] = 0;
}

void BpAppend(WCHAR *d, const WCHAR *s, int max)
{
    int n = 0, i = 0;
    while (d[n] && n < max - 1) n++;
    while (s[i] && n < max - 1) d[n++] = s[i++];
    d[n] = 0;
}

void BpAppendDec(WCHAR *d, int v, int max)
{
    WCHAR t[16], c[2];
    int i = 0;
    c[1] = 0;
    if (v < 0) { BpAppend(d, L"-", max); v = -v; }
    if (v == 0) t[i++] = L'0';
    while (v > 0 && i < 15) { t[i++] = (WCHAR)(L'0' + v % 10); v /= 10; }
    while (i > 0) { c[0] = t[--i]; BpAppend(d, c, max); }
}

void BpAppendHex(WCHAR *d, unsigned int v, int digits, int max)
{
    const WCHAR *hx = L"0123456789ABCDEF";
    int i;
    for (i = digits - 1; i >= 0; i--) {
        WCHAR c[2];
        c[0] = hx[(v >> (i * 4)) & 15];
        c[1] = 0;
        BpAppend(d, c, max);
    }
}

void BpLog(const WCHAR *s)
{
    const WCHAR *paths[2] = { BP_LOG_PATH, L"\\Storage Card\\tool\\bpmgr.log" };
    int p;
    for (p = 0; p < 2; p++) {
        HANDLE h = CreateFileW(paths[p], GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                               FILE_ATTRIBUTE_NORMAL, NULL);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD w = 0;
            int n = 0;
            while (s[n]) n++;
            SetFilePointer(h, 0, NULL, FILE_END);
            WriteFile(h, s, n * 2, &w, NULL);
            WriteFile(h, L"\r\n", 4, &w, NULL);
            CloseHandle(h);
            return;
        }
    }
}

void BpLogStep(const WCHAR *name, int v)
{
    WCHAR b[128];
    BpSetW(b, name, 100);
    BpAppend(b, L"=", 128);
    BpAppendDec(b, v, 128);
    BpLog(b);
}

int BpWriteFileAtomic(const WCHAR *path, const void *data, DWORD size)
{
    WCHAR tmp[160];
    HANDLE h;
    DWORD wr = 0;
    int tryNo;

    BpSetW(tmp, path, 150);
    BpAppend(tmp, L".tmp", 160);

    for (tryNo = 0; tryNo < 5; tryNo++) {
        h = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                        FILE_ATTRIBUTE_NORMAL, NULL);
        if (h == INVALID_HANDLE_VALUE) { Sleep(100); continue; }
        if (!WriteFile(h, data, size, &wr, NULL) || wr != size) {
            CloseHandle(h);
            DeleteFileW(tmp);
            Sleep(100);
            continue;
        }
        CloseHandle(h);
        DeleteFileW(path);
        if (MoveFileW(tmp, path)) return 1;
        Sleep(100);
    }
    return 0;
}
