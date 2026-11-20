#include "bp.h"

static unsigned char g_buf[262144];
static int g_len;

static void Put(const char *s)
{
    while (*s && g_len < (int)sizeof(g_buf) - 4) g_buf[g_len++] = (unsigned char)*s++;
}

static void PutW(const WCHAR *w)
{
    char tmp[512];
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, tmp, sizeof(tmp), NULL, NULL);
    if (n > 1) { tmp[n - 1] = 0; Put(tmp); }
}

static void CsvCell(const WCHAR *w)
{
    const WCHAR *p = w;
    int quote = 0;
    while (*p) {
        if (*p == L'"' || *p == L',') { quote = 1; break; }
        p++;
    }
    if (!quote) { PutW(w); return; }
    Put("\"");
    PutW(w);
    Put("\"");
}

static void Row(void *ctx, int ncol, const WCHAR **cols)
{
    int i;
    (void)ctx;
    for (i = 0; i < ncol; i++) {
        if (i) Put(",");
        CsvCell(cols[i] ? cols[i] : L"");
    }
    Put("\r\n");
}

static int WriteTo(const WCHAR *dir, const WCHAR *name, const WCHAR *header, const WCHAR *sql)
{
    WCHAR path[220];
    int ok;
    BpSetW(path, dir, 220);
    BpAppend(path, L"\\", 220);
    BpAppend(path, name, 220);
    g_len = 0;
    Put("\xEF\xBB\xBF");
    PutW(header);
    Put("\r\n");
    ok = DbForEach(sql, Row, NULL);
    if (ok < 0) { BpLog(L"export query failed"); return 0; }
    if (!BpWriteFileAtomic(path, g_buf, (DWORD)g_len)) { BpLog(L"export write failed"); return 0; }
    return 1;
}

int ExportAll(WCHAR *result, int max)
{
    int n = 0;
    CreateDirectoryW(g_expDir, NULL);
    n += WriteTo(g_expDir, L"users.csv", L"code,name,role,idno,dept,phone,created",
                 L"SELECT code,name,role,idno,dept,phone,created FROM users ORDER BY code");
    n += WriteTo(g_expDir, L"fingers.csv", L"code,finger,slot,image",
                 L"SELECT u.code,f.finger,f.slot,f.image FROM fingers f LEFT JOIN users u ON u.uid=f.uid ORDER BY u.code,f.finger");
    n += WriteTo(g_expDir, L"cards.csv", L"code,card_uid,bound_at",
                 L"SELECT u.code,c.card_uid,c.bound_at FROM cards c LEFT JOIN users u ON u.uid=c.uid ORDER BY u.code");
    n += WriteTo(g_expDir, L"events.csv", L"id,ts,code,kind,finger,score,slot",
                 L"SELECT e.id,e.ts,u.code,e.kind,e.finger,e.score,e.slot FROM events e LEFT JOIN users u ON u.uid=e.uid ORDER BY e.id");
    BpSetW(result, L"flat export: ", max);
    BpAppendDec(result, n, max);
    BpAppend(result, L"/4 files", max);
    return n;
}

int ExportSession(WCHAR *result, int max)
{
    SYSTEMTIME st;
    WCHAR root[160];
    int u, i, files = 0;

    GetLocalTime(&st);
    BpSetW(root, g_baseDir, 160); BpAppend(root, L"export-", 160);
    BpAppendDec(root, st.wYear, 160);
    if (st.wMonth < 10) BpAppend(root, L"0", 160);
    BpAppendDec(root, st.wMonth, 160);
    if (st.wDay < 10) BpAppend(root, L"0", 160);
    BpAppendDec(root, st.wDay, 160);
    if (st.wHour < 10) BpAppend(root, L"0", 160);
    BpAppendDec(root, st.wHour, 160);
    if (st.wMinute < 10) BpAppend(root, L"0", 160);
    BpAppendDec(root, st.wMinute, 160);
    CreateDirectoryW(root, NULL);

    files += WriteTo(root, L"users.csv", L"code,name,role,idno,dept,phone,created",
        L"SELECT code,name,role,idno,dept,phone,created FROM users ORDER BY code");
    files += WriteTo(root, L"cards.csv", L"code,card_uid,bound_at",
        L"SELECT u.code,c.card_uid,c.bound_at FROM cards c LEFT JOIN users u ON u.uid=c.uid ORDER BY u.code");
    files += WriteTo(root, L"events.csv", L"id,ts,code,kind,finger,score,slot",
        L"SELECT e.id,e.ts,u.code,e.kind,e.finger,e.score,e.slot FROM events e LEFT JOIN users u ON u.uid=e.uid ORDER BY e.id");

    for (u = 0; u < g_userCount; u++) {
        WCHAR udir[220], sql[500];
        int uid = g_users[u].uid;

        BpSetW(udir, root, 220);
        BpAppend(udir, L"\\", 220);
        BpAppend(udir, g_users[u].code, 220);
        CreateDirectoryW(udir, NULL);

        BpSetW(sql, L"SELECT code,name,role,idno,dept,phone,created FROM users WHERE uid=", 500);
        BpAppendDec(sql, uid, 500);
        files += WriteTo(udir, L"user.csv", L"code,name,role,idno,dept,phone,created", sql);

        BpSetW(sql, L"SELECT finger,slot,quality,image FROM fingers WHERE uid=", 500);
        BpAppendDec(sql, uid, 500);
        BpAppend(sql, L" ORDER BY finger", 500);
        files += WriteTo(udir, L"fingers.csv", L"finger,slot,quality,image", sql);

        BpSetW(sql, L"SELECT id,ts,kind,finger,score,slot FROM events WHERE uid=", 500);
        BpAppendDec(sql, uid, 500);
        BpAppend(sql, L" ORDER BY id", 500);
        files += WriteTo(udir, L"events.csv", L"id,ts,kind,finger,score,slot", sql);

        {
            WCHAR imgdir[240], src[180], dst[240];
            BpSetW(imgdir, udir, 240);
            BpAppend(imgdir, L"\\images", 240);
            CreateDirectoryW(imgdir, NULL);
            for (i = 0; i < BP_MAX_FINGERS; i++) {
                if (!DbFingerSlot(uid, i)) continue;
                if (!DbGetFingerImage(uid, i, src, 180)) continue;
                BpSetW(dst, imgdir, 240);
                BpAppend(dst, L"\\", 240);
                BpAppend(dst, g_users[u].code, 240);
                BpAppend(dst, L"_", 240);
                BpAppendDec(dst, i, 240);
                BpAppend(dst, L".bmp", 240);
                if (CopyFileW(src, dst, FALSE)) files++;
            }
        }
    }

    BpSetW(result, L"session export: ", max);
    BpAppend(result, root, max);
    BpAppend(result, L"  ", max);
    BpAppendDec(result, files, max);
    BpAppend(result, L" files", max);
    BpLog(result);
    return files;
}
