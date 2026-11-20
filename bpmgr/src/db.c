#include "bp.h"

/* ---------- sqlite dynamic binding ---------- */
typedef int (*FN_OPEN16)(const unsigned short *, void **);
typedef int (*FN_EXEC)(void *, const char *, void *, void *, void *);
typedef int (*FN_EXEC16)(void *, const unsigned short *, void *, void *, void *);
typedef int (*FN_PREP16)(void *, const unsigned short *, int, void **, void **);
typedef int (*FN_STEP)(void *);
typedef int (*FN_FIN)(void *);
typedef int (*FN_COLINT)(void *, int);
typedef const unsigned short *(*FN_COLTEXT)(void *, int);
typedef int (*FN_CLOSE)(void *);

static HMODULE hSql;
static void *g_db;
static FN_OPEN16 pOpen;
static FN_EXEC16 pExec;
static FN_PREP16 pPrep;
static FN_STEP   pStep;
static FN_FIN    pFin;
static FN_COLINT pColInt;
static FN_COLTEXT pColText;
static FN_CLOSE  pClose;

BP_USER g_users[BP_MAX_USERS];
int g_userCount;
int g_selUser = -1;
int g_selFinger = -1;
int g_nextUid = 1;
BP_EVENT g_events[BP_MAX_EVENTS];
int g_eventCount;

const WCHAR *g_fingerName[BP_MAX_FINGERS] = {
    L"R-THUMB", L"R-INDEX", L"R-MID", L"R-RING", L"R-PINKY",
    L"L-THUMB", L"L-INDEX", L"L-MID", L"L-RING", L"L-PINKY"
};

static void GenCode(WCHAR *out);

static void SqlLoad(void)
{
    if (hSql) return;
    { WCHAR sp[220]; BpJoin(sp, 220, L"SQLITECE.dll"); hSql = LoadLibraryW(sp); }
    if (!hSql) hSql = LoadLibraryW(L"SQLITECE.dll");
    if (!hSql) { BpLog(L"db: SQLITECE missing"); return; }
    pOpen   = (FN_OPEN16)GetProcAddressW((void *)hSql, L"sqlite3_open16");
    pExec   = (FN_EXEC16)GetProcAddressW((void *)hSql, L"sqlite3_exec16");
    pPrep   = (FN_PREP16)GetProcAddressW((void *)hSql, L"sqlite3_prepare16");
    pStep   = (FN_STEP)GetProcAddressW((void *)hSql, L"sqlite3_step");
    pFin    = (FN_FIN)GetProcAddressW((void *)hSql, L"sqlite3_finalize");
    pColInt = (FN_COLINT)GetProcAddressW((void *)hSql, L"sqlite3_column_int");
    pColText= (FN_COLTEXT)GetProcAddressW((void *)hSql, L"sqlite3_column_text16");
    pClose  = (FN_CLOSE)GetProcAddressW((void *)hSql, L"sqlite3_close");
}

static void DbQuote(const WCHAR *in, WCHAR *out, int max)
{
    int n = 0;
    out[n++] = L'\'';
    while (*in && n < max - 3) {
        if (*in == L'\'') { out[n++] = L'\''; }
        out[n++] = *in++;
    }
    out[n++] = L'\'';
    out[n] = 0;
}

int DbExec(const WCHAR *sql)
{
    void *st = NULL, *tail = NULL;
    int r;
    if (!pPrep || !g_db) return -1;
    r = pPrep(g_db, sql, -1, &st, &tail);
    if (r != 0 || !st) { BpLogStep(L"db prepare", r); return -2; }
    r = pStep(st);
    pFin(st);
    return r;
}

int DbOpen(void)
{
    void *db = NULL;
    int r;

    SqlLoad();
    if (!pOpen) return 0;

    r = pOpen(g_dbPath, &db);
    BpLogStep(L"db open", r);
    if (r != 0 || !db) return 0;
    g_db = db;

    DbExec(L"PRAGMA journal_mode=DELETE");
    DbExec(L"PRAGMA synchronous=FULL");
    DbExec(L"CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT)");
    DbExec(L"CREATE TABLE IF NOT EXISTS users(uid INTEGER PRIMARY KEY, name TEXT NOT NULL,"
           L" role INTEGER DEFAULT 0, dept TEXT, note TEXT, photo TEXT, created TEXT,"
           L" code TEXT, idno TEXT, phone TEXT)");
    DbExec(L"CREATE TABLE IF NOT EXISTS fingers(uid INTEGER, finger INTEGER,"
           L" slot INTEGER UNIQUE, image TEXT, quality INTEGER, created TEXT,"
           L" PRIMARY KEY(uid,finger))");
    DbExec(L"CREATE TABLE IF NOT EXISTS cards(uid INTEGER, card_uid TEXT UNIQUE,"
           L" card_type INTEGER, sector INTEGER, bound_at TEXT)");
    DbExec(L"CREATE TABLE IF NOT EXISTS events(id INTEGER PRIMARY KEY, ts TEXT, uid INTEGER,"
           L" kind INTEGER, finger INTEGER, score INTEGER, slot INTEGER, extra TEXT)");
    DbExec(L"CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT)");
    DbExec(L"INSERT OR IGNORE INTO meta(key,value) VALUES('schema_version','1')");

    DbLoadUsers();
    return 1;
}

void DbClose(void)
{
    if (g_db && pClose) pClose(g_db);
    g_db = NULL;
}

void DbLoadUsers(void)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[128];

    g_userCount = 0;
    if (!g_db) return;
    BpSetW(sql, L"SELECT uid,name,role,code,idno,dept,phone FROM users ORDER BY uid", 128);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;

    while (pStep(st) == 100) {
        int uid = pColInt(st, 0);
        const unsigned short *nm = pColText(st, 1);
        int role = pColInt(st, 2);
        const unsigned short *cd = pColText(st, 3);
        const unsigned short *idn = pColText(st, 4);
        const unsigned short *dp = pColText(st, 5);
        const unsigned short *ph = pColText(st, 6);
        if (g_userCount < BP_MAX_USERS) {
            BP_USER *u = &g_users[g_userCount];
            u->uid = uid;
            u->role = role;
            if (nm) BpSetW(u->name, nm, BP_NAME_LEN); else BpSetW(u->name, L"?", BP_NAME_LEN);
            u->code[0] = 0; u->idno[0] = 0; u->dept[0] = 0; u->phone[0] = 0;
            if (cd) BpSetW(u->code, cd, 12);
            if (idn) BpSetW(u->idno, idn, 24);
            if (dp) BpSetW(u->dept, dp, 24);
            if (ph) BpSetW(u->phone, ph, 20);
            g_userCount++;
        }
    }
    pFin(st);

    g_nextUid = 1;
    {
        int i;
        for (i = 0; i < g_userCount; i++)
            if (g_users[i].uid >= g_nextUid) g_nextUid = g_users[i].uid + 1;
    }
    BpLogStep(L"db users", g_userCount);
}

int DbAddUser(const WCHAR *name, int role)
{
    WCHAR sql[256], q[BP_NAME_LEN * 2 + 4];
    int uid = g_nextUid;

    WCHAR code[12];
    DbQuote(name, q, BP_NAME_LEN * 2 + 4);
    GenCode(code);
    BpSetW(sql, L"INSERT INTO users(uid,name,role,created,code) VALUES(", 256);
    BpAppendDec(sql, uid, 256);
    BpAppend(sql, L",", 256);
    BpAppend(sql, q, 256);
    BpAppend(sql, L",", 256);
    BpAppendDec(sql, role, 256);
    BpAppend(sql, L",datetime('now'),'", 256);
    BpAppend(sql, code, 256);
    BpAppend(sql, L"')", 256);
    { int rc = DbExec(sql);
      if (rc != 101 && rc != 100) {
        BpLog(L"db add user failed");
        DbLoadUsers();
        return 0;
      }
    }
    DbLoadUsers();
    return uid;
}

void DbRenameUser(int uid, const WCHAR *name)
{
    WCHAR sql[256], q[BP_NAME_LEN * 2 + 4];
    DbQuote(name, q, BP_NAME_LEN * 2 + 4);
    BpSetW(sql, L"UPDATE users SET name=", 256);
    BpAppend(sql, q, 256);
    BpAppend(sql, L" WHERE uid=", 256);
    BpAppendDec(sql, uid, 256);
    DbExec(sql);
    DbLoadUsers();
}

void DbDeleteUser(int uid)
{
    WCHAR sql[128];
    BpSetW(sql, L"DELETE FROM fingers WHERE uid=", 128);
    BpAppendDec(sql, uid, 128);
    DbExec(sql);
    BpSetW(sql, L"DELETE FROM cards WHERE uid=", 128);
    BpAppendDec(sql, uid, 128);
    DbExec(sql);
    BpSetW(sql, L"DELETE FROM users WHERE uid=", 128);
    BpAppendDec(sql, uid, 128);
    DbExec(sql);
    DbLoadUsers();
}

int DbFingerSlot(int uid, int finger)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[160];
    int slot = 0;

    if (!g_db) return 0;
    BpSetW(sql, L"SELECT slot FROM fingers WHERE uid=", 160);
    BpAppendDec(sql, uid, 160);
    BpAppend(sql, L" AND finger=", 160);
    BpAppendDec(sql, finger, 160);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return 0;
    if (pStep(st) == 100) slot = pColInt(st, 0);
    pFin(st);
    return slot;
}

int DbNextSlot(void)
{
    void *st = NULL, *tail = NULL;
    int slot = 1;

    if (!g_db) return 1;
    if (pPrep(g_db, L"SELECT MAX(slot) FROM fingers", -1, &st, &tail) != 0 || !st) return 1;
    if (pStep(st) == 100) slot = pColInt(st, 0) + 1;
    pFin(st);
    if (slot < 1) slot = 1;
    return slot;
}

void DbSetFinger(int uid, int finger, int slot)
{
    WCHAR sql[192];
    BpSetW(sql, L"INSERT OR REPLACE INTO fingers(uid,finger,slot,created) VALUES(", 192);
    BpAppendDec(sql, uid, 192);
    BpAppend(sql, L",", 192);
    BpAppendDec(sql, finger, 192);
    BpAppend(sql, L",", 192);
    BpAppendDec(sql, slot, 192);
    BpAppend(sql, L",datetime('now'))", 192);
    DbExec(sql);
}

void DbSetFingerImage(int uid, int finger, const WCHAR *path, int quality)
{
    WCHAR sql[300], q[200];
    BpSetW(sql, L"UPDATE fingers SET image=", 300);
    DbQuote(path, q, 200);
    BpAppend(sql, q, 300);
    BpAppend(sql, L",quality=", 300);
    BpAppendDec(sql, quality, 300);
    BpAppend(sql, L" WHERE uid=", 300);
    BpAppendDec(sql, uid, 300);
    BpAppend(sql, L" AND finger=", 300);
    BpAppendDec(sql, finger, 300);
    DbExec(sql);
}

void DbAddEvent(int kind, int uid, int finger, int slot, int score)
{
    WCHAR sql[300];
    BpSetW(sql, L"INSERT INTO events(ts,uid,kind,finger,score,slot) VALUES(datetime('now'),", 300);
    BpAppendDec(sql, uid, 300);
    BpAppend(sql, L",", 300);
    BpAppendDec(sql, kind, 300);
    BpAppend(sql, L",", 300);
    BpAppendDec(sql, finger, 300);
    BpAppend(sql, L",", 300);
    BpAppendDec(sql, score, 300);
    BpAppend(sql, L",", 300);
    BpAppendDec(sql, slot, 300);
    BpAppend(sql, L")", 300);
    DbExec(sql);
}

void DbLookupSlot(int slot, int *uid, int *finger)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[160];
    *uid = 0;
    *finger = 0;
    if (!g_db) return;
    BpSetW(sql, L"SELECT uid,finger FROM fingers WHERE slot=", 160);
    BpAppendDec(sql, slot, 160);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    if (pStep(st) == 100) {
        *uid = pColInt(st, 0);
        *finger = pColInt(st, 1);
    }
    pFin(st);
}


void DbDelFinger(int uid, int finger)
{
    WCHAR sql[160];
    BpSetW(sql, L"DELETE FROM fingers WHERE uid=", 160);
    BpAppendDec(sql, uid, 160);
    BpAppend(sql, L" AND finger=", 160);
    BpAppendDec(sql, finger, 160);
    DbExec(sql);
}

void DbLoadEvents(int limit)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[200];
    int n = 0;

    g_eventCount = 0;
    if (!g_db) return;
    BpSetW(sql, L"SELECT id,uid,kind,finger,score,ts FROM events ORDER BY id DESC LIMIT ", 200);
    BpAppendDec(sql, limit, 200);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    while (pStep(st) == 100 && n < BP_MAX_EVENTS) {
        const unsigned short *ts = pColText(st, 5);
        BP_EVENT *e = &g_events[n];
        e->id = pColInt(st, 0);
        e->uid = pColInt(st, 1);
        e->kind = pColInt(st, 2);
        e->finger = pColInt(st, 3);
        e->score = pColInt(st, 4);
        if (ts) BpSetW(e->ts, ts, 20);
        else BpSetW(e->ts, L"?", 20);
        n++;
    }
    pFin(st);
    g_eventCount = n;
}

int DbBindCard(int uid, const WCHAR *card)
{
    WCHAR sql[300], q[80];
    DbQuote(card, q, 80);
    BpSetW(sql, L"INSERT OR REPLACE INTO cards(uid,card_uid,bound_at) VALUES(", 300);
    BpAppendDec(sql, uid, 300);
    BpAppend(sql, L",", 300);
    BpAppend(sql, q, 300);
    BpAppend(sql, L",datetime('now'))", 300);
    { int rc = DbExec(sql); return (rc == 101 || rc == 100) ? 1 : 0; }
}

int DbCardOwner(const WCHAR *card)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[300], q[80];
    int uid = 0;
    DbQuote(card, q, 80);
    if (!g_db) return 0;
    BpSetW(sql, L"SELECT uid FROM cards WHERE card_uid=", 300);
    BpAppend(sql, q, 300);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return 0;
    if (pStep(st) == 100) uid = pColInt(st, 0);
    pFin(st);
    return uid;
}

void DbUnbindCard(int uid)
{
    WCHAR sql[160];
    BpSetW(sql, L"DELETE FROM cards WHERE uid=", 160);
    BpAppendDec(sql, uid, 160);
    DbExec(sql);
}

void DbGetCard(int uid, WCHAR *out, int max)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[160];
    BpSetW(out, L"", max);
    if (!g_db) return;
    BpSetW(sql, L"SELECT card_uid FROM cards WHERE uid=", 160);
    BpAppendDec(sql, uid, 160);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    if (pStep(st) == 100) {
        const unsigned short *c = pColText(st, 0);
        if (c) BpSetW(out, c, max);
    }
    pFin(st);
}


int DbForEach(const WCHAR *sql, DbRowFn fn, void *ctx)
{
    void *st = NULL, *tail = NULL;
    int rows = 0;
    if (!g_db || !pPrep) return -1;
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return -2;
    while (pStep(st) == 100) {
        const WCHAR *cols[16];
        WCHAR nums[16][20];
        int nc = 0;
        int c;
        const unsigned short *txt;
        while (nc < 16) {
            txt = pColText(st, nc);
            if (!txt && nc == 0) break;
            if (!txt) break;
            cols[nc] = txt;
            nc++;
        }
        (void)nums;
        (void)c;
        if (fn) fn(ctx, nc, cols);
        rows++;
    }
    pFin(st);
    return rows;
}


void DbSetSetting(const WCHAR *key, const WCHAR *val)
{
    WCHAR sql[400], qk[80], qv[200];
    DbQuote(key, qk, 80);
    DbQuote(val, qv, 200);
    BpSetW(sql, L"INSERT OR REPLACE INTO settings(key,value) VALUES(", 400);
    BpAppend(sql, qk, 400);
    BpAppend(sql, L",", 400);
    BpAppend(sql, qv, 400);
    BpAppend(sql, L")", 400);
    DbExec(sql);
}

void DbGetSetting(const WCHAR *key, WCHAR *out, int max)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[200], qk[80];
    BpSetW(out, L"", max);
    if (!g_db) return;
    DbQuote(key, qk, 80);
    BpSetW(sql, L"SELECT value FROM settings WHERE key=", 200);
    BpAppend(sql, qk, 200);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    if (pStep(st) == 100) {
        const unsigned short *v = pColText(st, 0);
        if (v) BpSetW(out, v, max);
    }
    pFin(st);
}


void DbLoadEventsToday(int limit)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[220];
    int n = 0;
    g_eventCount = 0;
    if (!g_db) return;
    BpSetW(sql, L"SELECT id,uid,kind,finger,score,ts FROM events WHERE date(ts)=date('now') ORDER BY id DESC LIMIT ", 220);
    BpAppendDec(sql, limit, 220);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    while (pStep(st) == 100 && n < BP_MAX_EVENTS) {
        const unsigned short *ts = pColText(st, 5);
        BP_EVENT *e = &g_events[n];
        e->id = pColInt(st, 0);
        e->uid = pColInt(st, 1);
        e->kind = pColInt(st, 2);
        e->finger = pColInt(st, 3);
        e->score = pColInt(st, 4);
        if (ts) BpSetW(e->ts, ts, 20); else BpSetW(e->ts, L"?", 20);
        n++;
    }
    pFin(st);
    g_eventCount = n;
}


void DbBackfillImages(void)
{
    void *st = NULL, *tail = NULL;
    int uids[256], fingers[256], n = 0, i;
    WCHAR sql[128];
    if (!g_db) return;
    BpSetW(sql, L"SELECT uid,finger FROM fingers", 128);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    while (pStep(st) == 100 && n < 256) {
        uids[n] = pColInt(st, 0);
        fingers[n] = pColInt(st, 1);
        n++;
    }
    pFin(st);
    for (i = 0; i < n; i++) {
        const BP_USER *u = DbUserById(uids[i]);
        WCHAR path[160], oldp[160];
        BpSetW(path, g_fpDir, 160); BpAppend(path, L"\\", 160);
        if (u && u->code[0]) BpAppend(path, u->code, 160);
        else BpAppendDec(path, uids[i], 160);
        BpAppend(path, L"_", 160);
        BpAppendDec(path, fingers[i], 160);
        BpAppend(path, L".bmp", 160);

        BpSetW(oldp, g_fpDir, 160); BpAppend(oldp, L"\\fp_", 160);
        BpAppendDec(oldp, uids[i], 160);
        BpAppend(oldp, L"_", 160);
        BpAppendDec(oldp, fingers[i], 160);
        BpAppend(oldp, L".bmp", 160);

        if (GetFileAttributesW(path) == 0xFFFFFFFF) {
            if (GetFileAttributesW(oldp) != 0xFFFFFFFF) {
                DeleteFileW(path);
                MoveFileW(oldp, path);
                BpLog(L"fp renamed to code");
            }
        }
        if (GetFileAttributesW(path) != 0xFFFFFFFF) {
            DbSetFingerImage(uids[i], fingers[i], path, 0);
        }
    }
}

BP_GAL_ITEM g_gal[32];
int g_galCount;

void DbLoadGallery(int uidFilter)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[300];
    g_galCount = 0;
    if (!g_db) return;
    BpSetW(sql, L"SELECT f.uid, u.name, f.finger, f.image FROM fingers f LEFT JOIN users u ON u.uid=f.uid WHERE f.image IS NOT NULL AND f.image<>''", 300);
    if (uidFilter > 0) {
        BpAppend(sql, L" AND f.uid=", 300);
        BpAppendDec(sql, uidFilter, 300);
    }
    BpAppend(sql, L" ORDER BY f.uid, f.finger", 300);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    while (pStep(st) == 100 && g_galCount < 32) {
        const unsigned short *nm = pColText(st, 1);
        const unsigned short *img = pColText(st, 3);
        BP_GAL_ITEM *it = &g_gal[g_galCount];
        it->uid = pColInt(st, 0);
        it->finger = pColInt(st, 2);
        if (nm) BpSetW(it->name, nm, BP_NAME_LEN); else BpSetW(it->name, L"?", BP_NAME_LEN);
        if (img) BpSetW(it->path, img, 160); else it->path[0] = 0;
        g_galCount++;
    }
    pFin(st);
    BpLogStep(L"gallery", g_galCount);
}

static void GenCode(WCHAR *out)
{
    static int seeded;
    const WCHAR *hx = L"0123456789ABCDEF";
    int i, v;
    if (!seeded) { srand((unsigned)GetTickCount()); seeded = 1; }
    for (i = 0; i < 8; i++) {
        v = rand() & 15;
        out[i] = hx[v];
    }
    out[8] = 0;
}

void DbMigrateUsers(void)
{
    int i;
    DbExec(L"ALTER TABLE users ADD COLUMN code TEXT");
    DbExec(L"ALTER TABLE users ADD COLUMN idno TEXT");
    DbExec(L"ALTER TABLE users ADD COLUMN phone TEXT");
    DbExec(L"ALTER TABLE users ADD COLUMN dept TEXT");
    DbExec(L"ALTER TABLE users ADD COLUMN note TEXT");
    DbLoadUsers();
    for (i = 0; i < g_userCount; i++) {
        if (!g_users[i].code[0]) {
            WCHAR code[12], sql[200];
            GenCode(code);
            BpSetW(sql, L"UPDATE users SET code='", 200);
            BpAppend(sql, code, 200);
            BpAppend(sql, L"' WHERE uid=", 200);
            BpAppendDec(sql, g_users[i].uid, 200);
            DbExec(sql);
        }
    }
    DbLoadUsers();
    BpLog(L"users migrated");
}

void DbSetUserField(int uid, const WCHAR *field, const WCHAR *val)
{
    WCHAR sql[300], q[120];
    DbQuote(val, q, 120);
    BpSetW(sql, L"UPDATE users SET ", 300);
    BpAppend(sql, field, 300);
    BpAppend(sql, L"=", 300);
    BpAppend(sql, q, 300);
    BpAppend(sql, L" WHERE uid=", 300);
    BpAppendDec(sql, uid, 300);
    DbExec(sql);
    DbLoadUsers();
}

int DbFingerImageCount(int uid)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[160];
    int n = 0;
    if (!g_db) return 0;
    BpSetW(sql, L"SELECT COUNT(*) FROM fingers WHERE uid=", 160);
    BpAppendDec(sql, uid, 160);
    BpAppend(sql, L" AND image IS NOT NULL AND image<>''", 160);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return 0;
    if (pStep(st) == 100) n = pColInt(st, 0);
    pFin(st);
    return n;
}


int DbGetFingerImage(int uid, int finger, WCHAR *out, int max)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[200];
    BpSetW(out, L"", max);
    if (!g_db) return 0;
    BpSetW(sql, L"SELECT image FROM fingers WHERE uid=", 200);
    BpAppendDec(sql, uid, 200);
    BpAppend(sql, L" AND finger=", 200);
    BpAppendDec(sql, finger, 200);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return 0;
    if (pStep(st) == 100) {
        const unsigned short *p = pColText(st, 0);
        if (p) BpSetW(out, p, max);
    }
    pFin(st);
    return out[0] ? 1 : 0;
}


int DbQuickCheck(void)
{
    void *st = NULL, *tail = NULL;
    int r = -1;
    if (!g_db) return -1;
    if (pPrep(g_db, L"PRAGMA quick_check", -1, &st, &tail) != 0 || !st) return -2;
    if (pStep(st) == 100) {
        const unsigned short *v = pColText(st, 0);
        if (v && v[0] == L'o' && v[1] == L'k') r = 0;
        else r = 1;
    }
    pFin(st);
    BpLogStep(L"db quickcheck", r);
    return r;
}


void DbLoadEventsFilter(int kind, int onlyToday, int limit)
{
    void *st = NULL, *tail = NULL;
    WCHAR sql[300];
    int n = 0;
    g_eventCount = 0;
    if (!g_db) return;
    BpSetW(sql, L"SELECT id,uid,kind,finger,score,ts FROM events WHERE 1=1", 300);
    if (kind > 0) { BpAppend(sql, L" AND kind=", 300); BpAppendDec(sql, kind, 300); }
    if (onlyToday) BpAppend(sql, L" AND date(ts)=date('now')", 300);
    BpAppend(sql, L" ORDER BY id DESC LIMIT ", 300);
    BpAppendDec(sql, limit, 300);
    if (pPrep(g_db, sql, -1, &st, &tail) != 0 || !st) return;
    while (pStep(st) == 100 && n < BP_MAX_EVENTS) {
        const unsigned short *ts = pColText(st, 5);
        BP_EVENT *e = &g_events[n];
        e->id = pColInt(st, 0);
        e->uid = pColInt(st, 1);
        e->kind = pColInt(st, 2);
        e->finger = pColInt(st, 3);
        e->score = pColInt(st, 4);
        if (ts) BpSetW(e->ts, ts, 20); else BpSetW(e->ts, L"?", 20);
        n++;
    }
    pFin(st);
    g_eventCount = n;
}


const BP_USER *DbUserById(int uid)
{
    int i;
    for (i = 0; i < g_userCount; i++)
        if (g_users[i].uid == uid) return &g_users[i];
    return NULL;
}
