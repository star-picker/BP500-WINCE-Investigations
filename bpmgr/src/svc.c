#include "bp.h"

volatile int g_fpBusy;
int g_fpMode;
WCHAR g_fpStatus[256];
unsigned char g_raw[0x8000];
int g_rawLen;
unsigned char g_raw8[15200];
int g_raw8Len;

static int g_fpSlot;
static int g_fpUid;
static int g_fpFinger;
static int g_fpSaved;
static int g_lastScore;
static WCHAR g_pendingImg[160];
static int g_pendingQuality;
WCHAR g_rfidText[40];
WCHAR g_cardText[256];
unsigned char g_cardBuf[0x440];
int g_cardBufLen;
WCHAR g_writeText[48];
static int g_rfidBindUid;
extern int g_pendingAct;

static void Status(const WCHAR *s)
{
    BpSetW(g_fpStatus, s, 256);
    UiRepaintStatus();
}

static DWORD WINAPI FpWorker(LPVOID p)
{
    int mode = g_fpMode;
    (void)p;
    if (!HwFpOpen()) {
        Status(L"sensor open FAIL (see log)");
        g_fpBusy = 0;
        return 0;
    }
    Status(L"put finger...");
    if (mode == 1) HwFpEnroll(g_fpSlot);
    else if (mode == 2) HwFpVerify(g_fpSlot);
    else HwFpIdentify();
    g_fpBusy = 0;
    return 0;
}

static void StartWorker(void)
{
    HANDLE th;
    if (g_fpBusy) { Status(L"busy..."); return; }
    g_fpBusy = 1;
    g_fpSaved = 0;
    th = CreateThread(NULL, 0, FpWorker, NULL, 0, NULL);
    if (!th) {
        g_fpBusy = 0;
        Status(L"thread fail");
    }
}

void SvcStartEnroll(int slot, int uid, int finger)
{
    g_fpMode = 1;
    g_fpSlot = slot;
    g_fpUid = uid;
    g_fpFinger = finger;
    Status(L"opening sensor...");
    StartWorker();
}

void SvcStartVerify(int slot, int uid, int finger)
{
    g_fpMode = 2;
    g_fpSlot = slot;
    g_fpUid = uid;
    g_fpFinger = finger;
    Status(L"opening sensor...");
    StartWorker();
}

void SvcStartIdentify(void)
{
    g_fpMode = 3;
    g_fpSlot = 0;
    g_fpUid = 0;
    g_fpFinger = 0;
    Status(L"opening sensor...");
    StartWorker();
}

void SvcStartAdmin(void)
{
    g_fpMode = 4;
    g_fpSlot = 0;
    g_fpUid = 0;
    g_fpFinger = 0;
    Status(L"admin fingerprint required");
    StartWorker();
}

static DWORD WINAPI RfidWorker(LPVOID p)
{
    unsigned char uid[8];
    int i, ok;
    (void)p;
    Status(L"reading card...");
    ZeroMemory(uid, sizeof(uid));
    ok = HwRfidReadUid(uid);
    BpLogStep(L"rfid uid", ok);
    if (!ok) {
        Status(L"no card / read fail");
        return 0;
    }
    g_rfidText[0] = 0;
    for (i = 0; i < 4; i++) {
        BpAppendHex(g_rfidText, uid[i], 2, 40);
        if (i < 3) BpAppend(g_rfidText, L" ", 40);
    }
    if (g_rfidBindUid > 0) {
        int rc = DbBindCard(g_rfidBindUid, g_rfidText);
        BpSetW(g_fpStatus, rc ? L"card bound: " : L"bind FAILED: ", 256);
        BpAppend(g_fpStatus, g_rfidText, 256);
    } else {
        BpSetW(g_fpStatus, L"UID: ", 256);
        BpAppend(g_fpStatus, g_rfidText, 256);
    }
    UiRepaintStatus();
    return 0;
}

void SvcStartRfidRead(int bindUid)
{
    g_rfidBindUid = bindUid;
    CreateThread(NULL, 0, RfidWorker, NULL, 0, NULL);
}

static DWORD WINAPI CardDataWorker(LPVOID p)
{
    unsigned char uid[8];
    unsigned char buf[0x440];
    int i, ok;
    (void)p;
    Status(L"reading card data...");
    ZeroMemory(uid, sizeof(uid));
    ok = HwRfidReadUid(uid);
    if (!ok) { Status(L"no card"); return 0; }
    ZeroMemory(buf, sizeof(buf));
    ok = HwRfidReadCard(uid, buf, sizeof(buf));
    BpLogStep(L"card data", ok);
    if (ok != 0 && ok != 1) { Status(L"card read failed"); return 0; }
    CopyMemory(g_cardBuf, buf, sizeof(g_cardBuf));
    g_cardBufLen = sizeof(g_cardBuf);
    g_cardText[0] = 0;
    for (i = 0; i < 32; i++) {
        BpAppendHex(g_cardText, buf[i], 2, 256);
        BpAppend(g_cardText, (i % 8 == 7) ? L"\n" : L" ", 256);
    }
    BpSetW(g_fpStatus, L"card data (first 32 bytes):", 256);
    UiRepaintStatus();
    return 0;
}

void SvcStartRfidCardData(void)
{
    CreateThread(NULL, 0, CardDataWorker, NULL, 0, NULL);
}

static DWORD WINAPI CardWriteWorker(LPVOID p)
{
    unsigned char uid[8];
    int i, n, ok;
    (void)p;
    if (g_cardBufLen <= 0) { Status(L"read card first"); return 0; }
    Status(L"writing card...");
    ZeroMemory(uid, sizeof(uid));
    ok = HwRfidReadUid(uid);
    if (!ok) { Status(L"no card"); return 0; }
    /* encode text into data blocks 1..2 (offset 16..47), keep rest as read */
    n = 0;
    while (g_writeText[n] && n < 32) { g_cardBuf[16 + n] = (unsigned char)g_writeText[n]; n++; }
    while (n < 32) { g_cardBuf[16 + n] = 0; n++; }
    ok = HwRfidWriteCard(uid, g_cardBuf, sizeof(g_cardBuf));
    BpLogStep(L"card write", ok);
    if (ok == 0 || ok == 1) {
        Status(L"card WRITE OK");
        DbAddEvent(4, 0, 0, 0, 0);
    } else {
        Status(L"card WRITE FAILED");
    }
    (void)i;
    return 0;
}

void SvcStartRfidWrite(void)
{
    CreateThread(NULL, 0, CardWriteWorker, NULL, 0, NULL);
}

void SvcCancel(void)
{
    g_fpBusy = 0;
    g_fpMode = 0;
    HwFpClose();
    HwPowerFps(0);
    Status(L"cancelled");
}

int SvcBusy(void)
{
    return g_fpBusy;
}

const WCHAR *SvcStatus(void)
{
    return g_fpStatus;
}

int SvcSaveBmp(int uid, int finger)
{
    unsigned char hdr[1078];
    unsigned char *buf;
    WCHAR path[160];
    int i, y;
    unsigned int fsize;

    if (g_raw8Len < 152 * 100) { BpLog(L"bmp: no raw8 data"); return 0; }
    buf = (unsigned char *)LocalAlloc(LMEM_FIXED, sizeof(hdr) + 152 * 100);
    if (!buf) return 0;
    ZeroMemory(hdr, sizeof(hdr));
    hdr[0] = (unsigned char)'B';
    hdr[1] = (unsigned char)'M';
    fsize = sizeof(hdr) + 152 * 100;
    hdr[2] = (unsigned char)fsize;
    hdr[3] = (unsigned char)(fsize >> 8);
    hdr[4] = (unsigned char)(fsize >> 16);
    hdr[5] = (unsigned char)(fsize >> 24);
    hdr[10] = 0x36;
    hdr[11] = 0x04;
    hdr[14] = 0x28;
    hdr[18] = 152;
    hdr[22] = 100;
    hdr[26] = 1;
    hdr[28] = 8;
    for (i = 0; i < 256; i++) {
        hdr[54 + i * 4] = (unsigned char)i;
        hdr[54 + i * 4 + 1] = (unsigned char)i;
        hdr[54 + i * 4 + 2] = (unsigned char)i;
        hdr[54 + i * 4 + 3] = 0;
    }
    CopyMemory(buf, hdr, sizeof(hdr));
    for (y = 99; y >= 0; y--) {
        CopyMemory(buf + sizeof(hdr) + (99 - y) * 152, g_raw8 + y * 152, 152);
    }

    {
        const BP_USER *u = DbUserById(uid);
        CreateDirectoryW(g_fpDir, NULL);
        BpSetW(path, g_fpDir, 160); BpAppend(path, L"\\", 160);
        if (u && u->code[0]) BpAppend(path, u->code, 160);
        else BpAppendDec(path, uid, 160);
        BpAppend(path, L"_", 160);
        BpAppendDec(path, finger, 160);
        BpAppend(path, L".bmp", 160);
    }

    if (!BpWriteFileAtomic(path, buf, sizeof(hdr) + 152 * 100)) {
        BpLog(L"bmp write FAILED");
        LocalFree(buf);
        return 0;
    }
    LocalFree(buf);
    BpSetW(g_pendingImg, path, 160);
    g_pendingQuality = g_rawLen;
    {
        WCHAR b2[200];
        BpSetW(b2, L"bmp saved ", 200);
        BpAppend(b2, path, 200);
    }
    BpLog(L"bmp saved");
    (void)uid;
    (void)finger;
    return 1;
}

void SvcOnFpMsg(int code, int parm)
{
    BpLogStep(L"WM478 code", code);
    BpLogStep(L"WM478 parm", parm);

    if (code == 1) { Status(L"press finger..."); return; }
    if (code == 2) { Status(L"lift finger"); return; }
    if (code == 3) { Status(L"processing..."); return; }
    if (code == 5) {
        g_lastScore = parm;
        BpSetW(g_fpStatus, L"score=", 256);
        BpAppendDec(g_fpStatus, parm, 256);
        UiRepaintStatus();
        return;
    }
    if (code == 7) {
        int len = (int)sizeof(g_raw);
        int r = HwFpGetRaw(g_raw, &len);
        BpLogStep(L"raw", r);
        BpLogStep(L"raw len", len);
        if (r == 1) {
            int i;
            g_rawLen = len;
            if (len >= 152 * 100 * 2) {
                for (i = 0; i < 152 * 100; i++) {
                    unsigned int v = (unsigned int)g_raw[i * 2] | ((unsigned int)g_raw[i * 2 + 1] << 8);
                    g_raw8[i] = (unsigned char)(v >> 8);
                }
                g_raw8Len = 152 * 100;
            } else {
                for (i = 0; i < 152 * 100 && i < len; i++) g_raw8[i] = g_raw[i];
                g_raw8Len = (len < 152 * 100) ? len : 152 * 100;
            }
            if (g_fpMode == 1) SvcSaveBmp(g_fpUid, g_fpFinger);
            UiRepaintAll();
        }
        return;
    }
    if (code == 6) {
        unsigned char tpl[2048];
        int len = (int)sizeof(tpl);
        int r = HwFpGetTplByEnl(tpl, &len);
        BpLogStep(L"tpl by enl", r);
        BpLogStep(L"tpl len", len);
        if (g_fpMode == 2) {
            BpSetW(g_fpStatus, L"VERIFY code6 parm=", 256);
            BpAppendDec(g_fpStatus, parm, 256);
            UiRepaintStatus();
        }
        return;
    }
    if (code == 8) {
        BpLogStep(L"enroll done parm", parm);
        if (g_fpMode == 1 && !g_fpSaved) {
            const BP_USER *u;
            WCHAR b[256];
            g_fpSaved = 1;
            DbSetFinger(g_fpUid, g_fpFinger, g_fpSlot);
            if (g_pendingImg[0]) { DbSetFingerImage(g_fpUid, g_fpFinger, g_pendingImg, g_pendingQuality); g_pendingImg[0] = 0; }
            DbAddEvent(1, g_fpUid, g_fpFinger, g_fpSlot, 0);
            { const BP_USER *eu = DbUserById(g_fpUid);
              if (eu && eu->role == ROLE_ADMIN) AdminGrant(); }
            u = DbUserById(g_fpUid);
            BpSetW(b, L"ENROLL ok ", 256);
            BpAppend(b, g_fingerName[g_fpFinger], 256);
            BpAppend(b, L"  ", 256);
            BpAppend(b, u ? u->name : L"?", 256);
            BpSetW(g_fpStatus, b, 256);
            UiRepaintStatus();
        } else if (g_fpMode == 2) {
            WCHAR b2[128];
            DbAddEvent(2, g_fpUid, g_fpFinger, g_fpSlot, g_lastScore);
            BpSetW(b2, L"VERIFY score=", 128);
            BpAppendDec(b2, g_lastScore, 128);
            BpAppend(b2, L"  parm=", 128);
            BpAppendDec(b2, parm, 128);
            BpSetW(g_fpStatus, b2, 256);
            UiRepaintStatus();
        } else {
            BpSetW(g_fpStatus, L"result parm=", 256);
            BpAppendDec(g_fpStatus, parm, 256);
            UiRepaintStatus();
        }
        return;
    }
    if (code == 0x10) {
        int uid = 0, finger = 0;
        const BP_USER *u;
        WCHAR b[256];
        if (g_fpMode == 4) {
            const BP_USER *au;
            DbLookupSlot(parm, &uid, &finger);
            au = DbUserById(uid);
            if (au && au->role == ROLE_ADMIN) {
                int pending;
                AdminGrant();
                UiAdminModalClose();
                pending = g_pendingAct;
                g_pendingAct = 0;
                g_fpBusy = 0;
                g_fpMode = 0;
                HwFpClose();
                if (pending) UiAction(pending);
                else UiSetupPage(PAGE_MAIN);
            } else {
                Status(L"NOT admin - access denied");
                g_fpBusy = 0;
                g_fpMode = 0;
            }
            return;
        }
        DbLookupSlot(parm, &uid, &finger);
        u = DbUserById(uid);
        if (uid > 0) DbAddEvent(3, uid, finger, parm, 0);
        BpSetW(b, L"IDENTIFIED ", 256);
        BpAppend(b, u ? u->name : L"unknown", 256);
        BpAppend(b, L"  ", 256);
        if (finger >= 0 && finger < BP_MAX_FINGERS) BpAppend(b, g_fingerName[finger], 256);
        else BpAppend(b, L"?", 256);
        BpAppend(b, L"  slot ", 256);
        BpAppendDec(b, parm, 256);
        BpSetW(g_fpStatus, b, 256);
        UiRepaintStatus();
        return;
    }
    if (code == 0x20) {
        Status(L"finger error/timeout");
        HwFpClose();
        g_fpBusy = 0;
        g_fpMode = 0;
        return;
    }
}