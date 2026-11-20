#include "bp.h"

typedef void (*FN_V)(void);
typedef int (*FN_I)(int);
typedef int (*FN_INFO)(void *, int);

static HMODULE hGps;
static FN_V pInit, pOpen, pStart, pStop, pClose, pUnInit;
static FN_INFO pInfo;
static int g_started;
static WCHAR g_gpsText[512];

static void GpsLoad(void)
{
    if (hGps) return;
    { WCHAR gp[220]; BpJoin(gp, 220, L"MGPS.dll"); hGps = LoadLibraryW(gp); }
    if (!hGps) hGps = LoadLibraryW(L"MGPS.dll");
    if (!hGps) { BpLog(L"gps: dll missing"); return; }
    pInit = (FN_V)GetProcAddressW((void *)hGps, L"Gps_Init");
    pOpen = (FN_V)GetProcAddressW((void *)hGps, L"Gps_Open");
    pStart = (FN_V)GetProcAddressW((void *)hGps, L"Gps_StartMonitor");
    pStop = (FN_V)GetProcAddressW((void *)hGps, L"Gps_StopMonitor");
    pClose = (FN_V)GetProcAddressW((void *)hGps, L"Gps_Close");
    pUnInit = (FN_V)GetProcAddressW((void *)hGps, L"Gps_UnInit");
    pInfo = (FN_INFO)GetProcAddressW((void *)hGps, L"Get_GpsInfo");
    BpLogStep(L"gps funcs", (pInit ? 1 : 0) + (pOpen ? 2 : 0) + (pStart ? 4 : 0) + (pInfo ? 8 : 0));
}

void SvcGpsInit(void)
{
    GpsLoad();
    if (!hGps) { BpSetW(g_gpsText, L"MGPS.dll not found", 512); return; }
    __try { if (pInit) pInit(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"gps init AV"); }
    __try { if (pOpen) pOpen(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"gps open AV"); }
    __try { if (pStart) pStart(); } __except (EXCEPTION_EXECUTE_HANDLER) { BpLog(L"gps start AV"); }
    g_started = 1;
    BpSetW(g_gpsText, L"GPS started (monitor running)", 512);
    BpAppend(g_gpsText, L"\nfuncs init/open/start/info = ", 512);
    BpAppendDec(g_gpsText, (pInit ? 1 : 0), 512);
    BpAppendDec(g_gpsText, (pOpen ? 1 : 0), 512);
    BpAppendDec(g_gpsText, (pStart ? 1 : 0), 512);
    BpAppendDec(g_gpsText, (pInfo ? 1 : 0), 512);
    BpAppend(g_gpsText, L"\nwaiting for fix...", 512);
    BpLog(L"gps started");
}

void SvcGpsStop(void)
{
    if (!hGps) return;
    __try { if (pStop) pStop(); } __except (EXCEPTION_EXECUTE_HANDLER) { }
    __try { if (pClose) pClose(); } __except (EXCEPTION_EXECUTE_HANDLER) { }
    g_started = 0;
    BpSetW(g_gpsText, L"GPS stopped", 512);
    BpLog(L"gps stopped");
}

int SvcGpsStarted(void)
{
    return g_started;
}

const WCHAR *SvcGpsRead(void)
{
    unsigned char buf[256];
    int r = -1;
    GpsLoad();
    if (!hGps) { BpSetW(g_gpsText, L"MGPS.dll not found", 512); return g_gpsText; }
    ZeroMemory(buf, sizeof(buf));
    __try { r = pInfo ? pInfo(buf, sizeof(buf)) : -1; }
    __except (EXCEPTION_EXECUTE_HANDLER) { r = -1; BpLog(L"gps info AV"); }
    BpLogStep(L"gps info ret", r);
    {
        WCHAR b[512];
        int i;
        BpSetW(b, L"", 512);
        BpAppend(b, r >= 0 ? L"GPS data:" : L"GPS no data (ret ", 512);
        if (r < 0) { BpAppendDec(b, r, 512); BpAppend(b, L")", 512); }
        BpAppend(b, L"\n", 512);
        for (i = 0; i < 160 && i < (int)sizeof(buf); i++) {
            unsigned char ch = buf[i];
            WCHAR t[2];
            if (ch == 0) break;
            if (ch < 32 || ch > 126) ch = '.';
            t[0] = (WCHAR)ch;
            t[1] = 0;
            BpAppend(b, t, 512);
        }
        BpSetW(g_gpsText, b, 256);
    }
    return g_gpsText;
}

