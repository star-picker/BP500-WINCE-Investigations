#include "bp.h"

typedef void *(*FN_LOAD)(const unsigned short *);
typedef int (*FN_DRAW)(void *, void *, int, int);
typedef int (*FN_DIM)(void *);
typedef void (*FN_UNLOAD)(void *);

static HMODULE hImg;
static FN_LOAD pLoad;
static FN_DRAW pDraw;
static FN_DIM pW, pH;
static FN_UNLOAD pUnload;

static void *g_imgAbout;
static void *g_imgCompany;
static void *g_imgFinger;
static void *g_imgRfid;
static void *g_imgKeypad;
static void *g_icons[11];

static void *LoadOne(const WCHAR *file)
{
    WCHAR path[160];
    void *img;
    BpSetW(path, g_baseDir, 160); BpAppend(path, L"res\\", 160);
    BpAppend(path, file, 160);
    img = pLoad(path);
    if (!img) {
        BpSetW(path, L"\\NANDFlash\\MATS\\PICTURE\\", 160);
        BpAppend(path, file, 160);
        img = pLoad(path);
    }
    if (img) BpLog(L"asset loaded");
    return img;
}

void AssetsLoad(void)
{
    if (hImg) return;
    { WCHAR mp[220]; BpJoin(mp, 220, L"MIMAGE.dll"); hImg = LoadLibraryW(mp); }
    if (!hImg) hImg = LoadLibraryW(L"MIMAGE.dll");
    if (!hImg) { BpLog(L"assets: MIMAGE missing"); return; }
    pLoad = (FN_LOAD)GetProcAddressW((void *)hImg, L"Image_LoadFromFile");
    pDraw = (FN_DRAW)GetProcAddressW((void *)hImg, L"Image_Draw");
    pW = (FN_DIM)GetProcAddressW((void *)hImg, L"Image_GetWidth");
    pH = (FN_DIM)GetProcAddressW((void *)hImg, L"Image_GetHeight");
    pUnload = (FN_UNLOAD)GetProcAddressW((void *)hImg, L"Image_Unload");

    if (!pLoad || !pDraw) { BpLog(L"assets: exports missing"); return; }
    g_imgAbout = LoadOne(L"ABOUT.JPG");
    g_imgCompany = LoadOne(L"COMPANY.JPG");
    g_imgFinger = LoadOne(L"FINGER1.BMP");
    g_imgRfid = LoadOne(L"RFID.JPG");
    g_imgKeypad = LoadOne(L"KEYPAD1.JPG");
    {
        int i;
        for (i = 0; i < 11; i++) {
            WCHAR nm[24];
            void *img;
            WCHAR path[160];
            BpSetW(nm, L"icons\\icon", 24);
            if (i < 10) BpAppend(nm, L"0", 24);
            BpAppendDec(nm, i, 24);
            BpAppend(nm, L".bmp", 24);
            BpSetW(path, g_baseDir, 160); BpAppend(path, L"res\\", 160);
            BpAppend(path, nm, 160);
            img = pLoad(path);
            g_icons[i] = img;
        }
    }
}

static void DrawImg(HDC hdc, void *img, int x, int y)
{
    if (!img || !pDraw) return;
    pDraw(img, hdc, x, y);
}

static void DrawImgCentered(HDC hdc, void *img, int y)
{
    int w;
    if (!img || !pDraw) return;
    w = pW ? pW(img) : 0;
    pDraw(img, hdc, (g_w - w) / 2, y);
}

void AssetsDrawAbout(HDC hdc, int top)
{ DrawImgCentered(hdc, g_imgAbout, top); }
void AssetsDrawCompany(HDC hdc, int top)
{ DrawImgCentered(hdc, g_imgCompany, top); }
void AssetsDrawFinger(HDC hdc, int top)
{ DrawImgCentered(hdc, g_imgFinger, top); }
void AssetsDrawRfid(HDC hdc, int top)
{ DrawImgCentered(hdc, g_imgRfid, top); }
void AssetsDrawKeypad(HDC hdc, int top)
{ DrawImgCentered(hdc, g_imgKeypad, top); }
int AssetsDrawFile(HDC hdc, const WCHAR *path, int x, int y)
{
    void *img;
    if (!pLoad || !pDraw || !path || !path[0]) return 0;
    img = pLoad(path);
    if (!img) return 0;
    pDraw(img, hdc, x, y);
    if (pUnload) pUnload(img);
    return 1;
}

void AssetsDrawIcon(HDC hdc, int idx, int x, int y)
{
    if (idx >= 0 && idx < 11) DrawImg(hdc, g_icons[idx], x, y);
}int AssetsDrawBmpFile(HDC hdc, const WCHAR *path, int x, int y)
{
    HANDLE h;
    DWORD rd = 0, size;
    unsigned char *buf;
    BP_BITMAPINFO *bi;
    void *dibBits = NULL;
    HBITMAP dib = NULL, oldBmp = NULL;
    HDC mem = NULL;
    int ok = 0;

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { BpLog(L"bmp: open fail"); return 0; }
    size = GetFileSize(h, NULL);
    if (size < 1078 || size > 200000) { CloseHandle(h); BpLog(L"bmp: size bad"); return 0; }
    buf = (unsigned char *)LocalAlloc(LMEM_FIXED, size);
    if (!buf) { CloseHandle(h); BpLog(L"bmp: alloc fail"); return 0; }
    if (ReadFile(h, buf, size, &rd, NULL) && rd == size) {
        if (buf[0] == 'B' && buf[1] == 'M') {
            int w = (int)(buf[18] | (buf[19] << 8));
            int hh = (int)(buf[22] | (buf[23] << 8));
            int bpp = (int)(buf[28] | (buf[29] << 8));
            DWORD dataOff = (DWORD)(buf[10] | (buf[11] << 8) | (buf[12] << 16) | (buf[13] << 24));
            if (bpp == 8 && w == 152 && hh == 100 && dataOff < size) {
                bi = (BP_BITMAPINFO *)LocalAlloc(LMEM_FIXED, sizeof(BP_BITMAPINFO));
                if (bi) {
                    ZeroMemory(bi, sizeof(BP_BITMAPINFO));
                    bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                    bi->bmiHeader.biWidth = 152;
                    bi->bmiHeader.biHeight = 100;
                    bi->bmiHeader.biPlanes = 1;
                    bi->bmiHeader.biBitCount = 8;
                    bi->bmiHeader.biCompression = BI_RGB;
                    bi->bmiHeader.biClrUsed = 256;
                    CopyMemory(bi->bmiColors, buf + 54, 1024);
                    dib = CreateDIBSection(hdc, (BITMAPINFO *)bi, DIB_RGB_COLORS, &dibBits, NULL, 0);
                    if (dib && dibBits) {
                        CopyMemory(dibBits, buf + dataOff, 152 * 100);
                        mem = CreateCompatibleDC(hdc);
                        if (mem) {
                            oldBmp = (HBITMAP)SelectObject(mem, dib);
                            ok = BitBlt(hdc, x, y, 152, 100, mem, 0, 0, SRCCOPY);
                            SelectObject(mem, oldBmp);
                            DeleteDC(mem);
                        }
                        if (!ok) BpLog(L"bmp: BitBlt failed");
                        else BpLog(L"bmp: drawn (dib)");
                    } else BpLog(L"bmp: CreateDIBSection failed");
                    if (dib) DeleteObject(dib);
                    LocalFree(bi);
                }
            } else {
                BpLog(L"bmp: header not 152x100 8bpp");
            }
        } else BpLog(L"bmp: not BM");
    } else BpLog(L"bmp: read fail");
    LocalFree(buf);
    CloseHandle(h);
    (void)ok;
    return ok;
}





int AssetsDrawBmpScaled(HDC hdc, const WCHAR *path, int x, int y, int dw, int dh)
{
    HANDLE h;
    DWORD rd = 0, size;
    unsigned char *buf;
    BP_BITMAPINFO *bi;
    void *dibBits = NULL;
    HBITMAP dib = NULL, oldBmp = NULL;
    HDC mem = NULL;
    int ok = 0;

    h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) { BpLog(L"bmp: open fail"); return 0; }
    size = GetFileSize(h, NULL);
    if (size < 1078 || size > 200000) { CloseHandle(h); BpLog(L"bmp: size bad"); return 0; }
    buf = (unsigned char *)LocalAlloc(LMEM_FIXED, size);
    if (!buf) { CloseHandle(h); BpLog(L"bmp: alloc fail"); return 0; }
    if (ReadFile(h, buf, size, &rd, NULL) && rd == size &&
        buf[0] == 'B' && buf[1] == 'M') {
        int w = (int)(buf[18] | (buf[19] << 8));
        int hh = (int)(buf[22] | (buf[23] << 8));
        int bpp = (int)(buf[28] | (buf[29] << 8));
        DWORD dataOff = (DWORD)(buf[10] | (buf[11] << 8) | (buf[12] << 16) | (buf[13] << 24));
        if (bpp == 8 && w == 152 && hh == 100 && dataOff < size) {
            bi = (BP_BITMAPINFO *)LocalAlloc(LMEM_FIXED, sizeof(BP_BITMAPINFO));
            if (bi) {
                ZeroMemory(bi, sizeof(BP_BITMAPINFO));
                bi->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                bi->bmiHeader.biWidth = 152;
                bi->bmiHeader.biHeight = 100;
                bi->bmiHeader.biPlanes = 1;
                bi->bmiHeader.biBitCount = 8;
                bi->bmiHeader.biCompression = BI_RGB;
                bi->bmiHeader.biClrUsed = 256;
                CopyMemory(bi->bmiColors, buf + 54, 1024);
                dib = CreateDIBSection(hdc, (BITMAPINFO *)bi, DIB_RGB_COLORS, &dibBits, NULL, 0);
                if (dib && dibBits) {
                    CopyMemory(dibBits, buf + dataOff, 152 * 100);
                    mem = CreateCompatibleDC(hdc);
                    if (mem) {
                        oldBmp = (HBITMAP)SelectObject(mem, dib);
                        ok = StretchBlt(hdc, x, y, dw, dh, mem, 0, 0, 152, 100, SRCCOPY);
                        SelectObject(mem, oldBmp);
                        DeleteDC(mem);
                    }
                    if (ok) BpLog(L"bmp: drawn scaled");
                    else BpLog(L"bmp: StretchBlt failed");
                } else BpLog(L"bmp: CreateDIBSection failed");
                if (dib) DeleteObject(dib);
                LocalFree(bi);
            }
        } else BpLog(L"bmp: header bad");
    } else BpLog(L"bmp: read fail");
    LocalFree(buf);
    CloseHandle(h);
    return ok;
}

