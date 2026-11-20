#include "bp.h"

static HMODULE HwLoadDll(const WCHAR *name)
{
    WCHAR p[220];
    HMODULE m;
    BpJoin(p, 220, name); m = LoadLibraryW(p);
    if (m) return m;
    BpSetW(p, L"\\\\SDMemory\\\\tool\\\\", 220); BpAppend(p, name, 220);
    m = LoadLibraryW(p);
    if (m) return m;
    return LoadLibraryW(name);
}

typedef int (*FN_I)(int);
typedef int (*FN_V)(void);
typedef int (*FN_RAW)(void *, int *);
typedef int (*FN_FPOPEN)(const unsigned short *, int, int);
typedef int (*FN_SN)(unsigned char *);
typedef int (*FN_TPLCNT)(unsigned int *);
typedef int (*FN_RW)(unsigned char *, unsigned char *, unsigned int);

static HMODULE hFps, hRfid, hPower;
static FN_I pOpenDevice, pSetUpImage, pSetImageType, pEnrollUser, pVerifyUserEx;
static FN_I pSetMsgMainHandle, pDeleteTemplate, pPowerRfid, pRfidAntenna;
static FN_V pCloseDeviceEx, pGenFpChar, pIdentifyUsers, pPowerInit, pPowerFps;
static FN_V pRfidInit, pClearTemplates;
static FN_RAW pGetRawImage, pGetFpCharByEnl;
static FN_FPOPEN pFPOpenDevice;
static FN_SN pGetSerialNo;
static FN_RW pReadCard, pWriteCard;
static FN_TPLCNT pTplCount;
typedef int (*FN_DRAWIMG)(void *, int, int);
static FN_DRAWIMG pDrawImage;

int HwLoadAll(void)
{
    int found = 0;
    hFps = HwLoadDll(L"MFPS.dll");
    if (!hFps) hFps = LoadLibraryW(L"MFPS.dll");
    hRfid = HwLoadDll(L"MRFID.dll");
    if (!hRfid) hRfid = LoadLibraryW(L"MRFID.dll");
    hPower = HwLoadDll(L"MPOWER.dll");
    if (!hPower) hPower = LoadLibraryW(L"MPOWER.dll");

    if (hFps) {
        pOpenDevice = (FN_I)GetProcAddressW((void *)hFps, L"OpenDevice");
        pCloseDeviceEx = (FN_V)GetProcAddressW((void *)hFps, L"CloseDeviceEx");
        pSetUpImage = (FN_I)GetProcAddressW((void *)hFps, L"SetUpImage");
        pSetImageType = (FN_I)GetProcAddressW((void *)hFps, L"SetImageType");
        pGenFpChar = (FN_V)GetProcAddressW((void *)hFps, L"GenFpChar");
        pEnrollUser = (FN_I)GetProcAddressW((void *)hFps, L"EnrollUser");
        pVerifyUserEx = (FN_I)GetProcAddressW((void *)hFps, L"VerifyUserEx");
        pIdentifyUsers = (FN_V)GetProcAddressW((void *)hFps, L"IdentifyUsers");
        pSetMsgMainHandle = (FN_I)GetProcAddressW((void *)hFps, L"SetMsgMainHandle");
        pGetRawImage = (FN_RAW)GetProcAddressW((void *)hFps, L"GetRawImage");
        pGetFpCharByEnl = (FN_RAW)GetProcAddressW((void *)hFps, L"GetFpCharByEnl");
        pDeleteTemplate = (FN_I)GetProcAddressW((void *)hFps, L"DeleteTemplate");
        pClearTemplates = (FN_V)GetProcAddressW((void *)hFps, L"ClearTemplates");
        pFPOpenDevice = (FN_FPOPEN)GetProcAddressW((void *)hFps, L"FPOpenDevice");
        pTplCount = (FN_TPLCNT)GetProcAddressW((void *)hFps, L"GetTemplatesCount");
        pDrawImage = (FN_DRAWIMG)GetProcAddressW((void *)hFps, L"DrawImage");
        found++;
    }
    if (hRfid) {
        pRfidInit = (FN_V)GetProcAddressW((void *)hRfid, L"Rfid_Init");
        pRfidAntenna = (FN_I)GetProcAddressW((void *)hRfid, L"Rfid_Antenna");
        pGetSerialNo = (FN_SN)GetProcAddressW((void *)hRfid, L"Rfid_GetSerialNo");
        pReadCard = (FN_RW)GetProcAddressW((void *)hRfid, L"Rfid_ReadCard");
        pWriteCard = (FN_RW)GetProcAddressW((void *)hRfid, L"Rfid_WriteCard");
        found++;
    }
    if (hPower) {
        pPowerInit = (FN_V)GetProcAddressW((void *)hPower, L"Power_Init");
        pPowerFps = (FN_V)GetProcAddressW((void *)hPower, L"Power_Fps");
        pPowerRfid = (FN_I)GetProcAddressW((void *)hPower, L"Power_Rfid");
        found++;
    }
    BpLogStep(L"hw libs", found);
    return found;
}

void HwPowerFps(int on)
{
    if (pPowerInit) { __try { pPowerInit(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"Power_Init AV"); } }
    if (pPowerFps) { __try { pPowerFps(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"Power_Fps AV"); } }
    BpLogStep(L"power fps", on);
}

void HwPowerRfid(int on)
{
    if (pPowerInit) { __try { pPowerInit(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"Power_Init AV"); } }
    if (pPowerRfid) { __try { pPowerRfid(on); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"Power_Rfid AV"); } }
}

int HwFpOpen(void)
{
    int r = 0, bi;
    int bauds[3];
    bauds[0] = 0x1c200;
    bauds[1] = 57600;
    bauds[2] = 9600;

    BpLog(L"-- fp open");
    HwPowerFps(1);
    Sleep(250);
    __try { if (pSetMsgMainHandle) { pSetMsgMainHandle((int)g_hwnd); BpLog(L"SetMsgMainHandle ok"); } }
    __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"SetMsgMainHandle AV"); }

    for (bi = 0; bi < 3 && !r; bi++) {
        __try { r = pOpenDevice ? pOpenDevice(bauds[bi]) : 0; }
        __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; BpLog(L"OpenDevice AV"); }
        BpLogStep(L"OpenDevice", r);
        BpLogStep(L"  baud", bauds[bi]);
        if (!r && pFPOpenDevice) {
            int r2;
            __try { r2 = pFPOpenDevice(L"COM2:", bauds[bi], 2); }
            __except (EXCEPTION_EXECUTE_HANDLER) { r2 = 0; }
            BpLogStep(L"  FPOpen COM2", r2);
            if (!r2) {
                __try { r2 = pFPOpenDevice(L"COM3:", bauds[bi], 2); }
                __except (EXCEPTION_EXECUTE_HANDLER) { r2 = 0; }
                BpLogStep(L"  FPOpen COM3", r2);
            }
            if (r2) r = 1;
        }
    }
    if (r) {
        __try { if (pSetUpImage) pSetUpImage(1); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"SetUpImage AV"); }
        __try { if (pSetImageType) pSetImageType(0); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"SetImageType AV"); }
        BpLog(L"fp open OK");
    } else {
        BpLog(L"fp open FAILED");
    }
    return r;
}

void HwFpClose(void)
{
    if (pCloseDeviceEx) { __try { pCloseDeviceEx(); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
}

int HwFpEnroll(int slot)
{
    int r = -1;
    __try { r = pEnrollUser ? pEnrollUser(slot) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; BpLog(L"EnrollUser AV"); }
    BpLogStep(L"EnrollUser", r);
    return r;
}

int HwFpVerify(int slot)
{
    int r = -1;
    __try { r = pVerifyUserEx ? pVerifyUserEx(slot) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; BpLog(L"VerifyUserEx AV"); }
    BpLogStep(L"VerifyUserEx", r);
    return r;
}

int HwFpIdentify(void)
{
    int r = -1;
    __try { if (pIdentifyUsers) { pIdentifyUsers(); r = 0; } }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; BpLog(L"IdentifyUsers AV"); }
    BpLogStep(L"IdentifyUsers", r);
    return r;
}

int HwFpDeleteTemplate(int slot)
{
    int r = -1;
    __try { r = pDeleteTemplate ? pDeleteTemplate(slot) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    BpLogStep(L"DeleteTemplate", r);
    return r;
}

int HwFpGetRaw(unsigned char *buf, int *len)
{
    int r = -1;
    __try { r = pGetRawImage ? pGetRawImage(buf, len) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; BpLog(L"GetRawImage AV"); }
    return r;
}

int HwFpGetTplByEnl(unsigned char *buf, int *len)
{
    int r = -1;
    __try { r = pGetFpCharByEnl ? pGetFpCharByEnl(buf, len) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    return r;
}

int HwFpDeviceReady(void)
{
    return hFps ? 1 : 0;
}
int HwRfidAvailable(void)
{
    return (hRfid && pGetSerialNo) ? 1 : 0;
}

int HwRfidReadUid(unsigned char *uid)
{
    int i, ok = 0;
    BpLog(L"-- rfid read");
    HwPowerRfid(1);
    if (pRfidInit) { __try { pRfidInit(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"Rfid_Init AV"); } }
    if (pRfidAntenna) { __try { pRfidAntenna(1); } __except (EXCEPTION_EXECUTE_HANDLER) { } }
    Sleep(150);
    for (i = 0; i < 20; i++) {
        __try { ok = pGetSerialNo ? pGetSerialNo(uid) : 0; }
        __except (EXCEPTION_EXECUTE_HANDLER) { ok = 0; }
        if (ok) break;
        Sleep(100);
    }
    BpLogStep(L"rfid uid", ok);
    return ok;
}

int HwRfidReadCard(unsigned char *uid, unsigned char *buf, int len)
{
    int r = -1;
    __try { r = pReadCard ? pReadCard(uid, buf, (unsigned int)len) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    BpLogStep(L"ReadCard", r);
    return r;
}

int HwRfidWriteCard(unsigned char *uid, unsigned char *buf, int len)
{
    int r = -1;
    __try { r = pWriteCard ? pWriteCard(uid, buf, (unsigned int)len) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    BpLogStep(L"WriteCard", r);
    return r;
}

int HwFpDrawImage(void *hdc, int x, int y)
{
    int r = 0;
    __try { if (pDrawImage) { pDrawImage(hdc, x, y); r = 1; } }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = 0; }
    return r;
}

int HwFpClearTemplates(void)
{
    int r = -1;
    __try { if (pClearTemplates) { pClearTemplates(); r = 0; } }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    BpLogStep(L"ClearTemplates", r);
    return r;
}

int HwFpTplCount(int *count)
{
    unsigned int n = 0;
    int r = -1;
    *count = 0;
    __try { r = pTplCount ? pTplCount(&n) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; }
    *count = (int)n;
    return r;
}
