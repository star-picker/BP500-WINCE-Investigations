#include "bp.h"

int g_page = PAGE_MAIN;
int g_w, g_h;
HWND g_hwnd;
int g_pendingAct;

static int g_needPaint;
static int g_statusDirty;
static RECT g_btn[BP_MAX_BUTTONS];
static const WCHAR *g_btnText[BP_MAX_BUTTONS];
static int g_btnCount;
static int g_btnAction[BP_MAX_BUTTONS];
static RECT g_statusRc;
static WCHAR g_status[512];
static WCHAR g_diag[256];
static WCHAR g_line[8][64];
static WCHAR g_kbKeys[40][2];
static int g_kbMode;
static int g_confirmKind = 1;
static int g_eventsToday;
static int g_focus;
static int g_galSel;
static int g_usersMode;      /* 0 normal, 1 pick user for images */
static int g_galleryFrom;    /* 0 users, 1 detail */
static WCHAR g_search[BP_NAME_LEN];
static int g_userPage;
static int g_userList[64];
static int g_userListCount;
static WCHAR g_imgPath[160];
WCHAR g_imgInfo[96];
static int g_evSel;
static int g_evScroll;
static int g_evDetail;
static int g_imgZoom;
static int g_evKind;
static int g_adminModal;
static RECT g_modalCancel;
static HWND g_edit;
static int g_editField = -1;
static WCHAR g_editBuf[64];

static const WCHAR *g_fieldLabels[4] = { L"NAME", L"ID NO", L"DEPT", L"PHONE" };
static const WCHAR *g_fieldCols[4] = { L"name", L"idno", L"dept", L"phone" };

static void FieldGet(int f, const BP_USER *u, WCHAR *out)
{
    out[0] = 0;
    if (!u) return;
    if (f == 0) BpSetW(out, u->name, 64);
    else if (f == 1) BpSetW(out, u->idno, 64);
    else if (f == 2) BpSetW(out, u->dept, 64);
    else if (f == 3) BpSetW(out, u->phone, 64);
}

typedef int (*FN_SIPSHOW)(DWORD);
static FN_SIPSHOW pSipShow;
static int SipEnsure(void)
{
    if (!pSipShow) {
        HMODULE h = GetModuleHandleW(L"coredll.dll");
        if (!h) h = LoadLibraryW(L"coredll.dll");
        if (h) pSipShow = (FN_SIPSHOW)GetProcAddressW((void *)h, L"SipShowIM");
    }
    return pSipShow ? 1 : 0;
}

static WNDPROC g_editOldProc;
static void EditClose(int save);

static LRESULT CALLBACK EditProc(HWND h, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_KEYDOWN) {
        if (wp == VK_RETURN) { UiAction(ACT_EDIT_SAVE); return 0; }
        if (wp == VK_ESCAPE) { EditClose(0); g_editField = -1; return 0; }
    }
    return CallWindowProcW(g_editOldProc, h, msg, wp, lp);
}

static void EditClose(int save)
{
    if (!g_edit) {
        if (pSipShow) pSipShow(0);
        SetFocus(g_hwnd);
        return;
    }
    if (save) {
        int n = GetWindowTextW(g_edit, g_editBuf, 60);
        g_editBuf[n] = 0;
    }
    SetFocus(g_hwnd);
    if (pSipShow) pSipShow(0);
    DestroyWindow(g_edit);
    g_edit = NULL;
}

static void EditStart(int field)
{
    const BP_USER *u = DbUserById(g_selUser);
    RECT rc;
    if (g_edit && g_editField == field) { EditClose(0); g_editField = -1; return; }
    EditClose(0);
    g_editField = field;
    FieldGet(field, u, g_editBuf);
    rc.left = 8;
    rc.top = g_statusRc.top + 4;
    rc.right = g_w - 8;
    rc.bottom = rc.top + 34;
    if (SipEnsure()) {
        EditClose(0);
        g_edit = CreateWindowExW(0, L"EDIT", g_editBuf,
                                 WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL,
                                 rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top,
                                 g_hwnd, NULL, NULL, NULL);
        if (g_edit) {
            SetWindowTextW(g_edit, g_editBuf);
            g_editOldProc = (WNDPROC)SetWindowLongW(g_edit, GWL_WNDPROC, (LONG)EditProc);
            SetFocus(g_edit);
            pSipShow(1);
        }
    }
}
static WCHAR g_kbBuf[BP_NAME_LEN];

static int IsBackAct(int a)
{
    switch (a) {
    case ACT_USERS_BACK: case ACT_DETAIL_BACK: case ACT_ENROLL_BACK:
    case ACT_ENROLL_CANCEL: case ACT_IDENT_BACK: case ACT_RFID_BACK:
    case ACT_BIND_BACK: case ACT_EVENTS_BACK: case ACT_CONFIRM_NO:
    case ACT_ADMIN_BACK: case ACT_ADMIN_CANCEL: case ACT_IMAGE_BACK:
    case ACT_DIAG_BACK: case ACT_SET_BACK: case ACT_VERIFY_BACK:
    case ACT_VERIFY_CANCEL: case ACT_CARDDATA_BACK: case ACT_GALLERY_BACK:
    case ACT_GVIEW_BACK: case ACT_EDIT_BACK: case ACT_INFO_BACK:
    case ACT_KEY_BASE + 35:
        return 1;
    }
    return 0;
}

static COLORREF BtnColor(int i)
{
    int a = g_btnAction[i];
    if (i == g_focus && a != ACT_NONE) return RGB(45, 120, 225);
    if (a == ACT_EXIT || a == ACT_DETAIL_DELETE || a == ACT_CONFIRM_YES) return RGB(175, 45, 45);
    if (IsBackAct(a)) return RGB(215, 185, 45);
    switch (a) {
    case ACT_USERS_ADD: return RGB(35, 130, 70);
    case ACT_USERS_SEARCH: return RGB(30, 120, 120);
    case ACT_USERS_IMAGES: return RGB(110, 70, 160);
    case ACT_USERS_PREV: case ACT_USERS_NEXT: return RGB(85, 85, 105);
    case ACT_DETAIL_RENAME: return RGB(110, 70, 160);
    case ACT_DETAIL_IMAGES: return RGB(30, 120, 140);
    case ACT_DETAIL_VERIFY: return RGB(190, 110, 30);
    case ACT_DETAIL_BIND: case ACT_RFID_BIND: return RGB(35, 130, 70);
    case ACT_DETAIL_EDIT: return RGB(40, 110, 190);
    case ACT_EDIT_SAVE: return RGB(35, 130, 70);
    case ACT_MAIN_IDENT: return RGB(35, 120, 170);
    default: break;
    }
    if (i == 0) return RGB(40, 90, 160);
    if (g_page == PAGE_DETAIL || g_page == PAGE_ENROLL || g_page == PAGE_ADMIN)
        return RGB(30, 110, 60);
    return RGB(70, 70, 80);
}

void UiRepaintAll(void) { g_needPaint = 1; }
void UiRepaintStatus(void) { if (g_adminModal) g_needPaint = 1; else g_statusDirty = 1; }
void UiAdminModalClose(void) { g_adminModal = 0; }

static void Layout1(int top, int hgt)
{
    int i;
    for (i = 0; i < g_btnCount; i++) {
        g_btn[i].left = 8;
        g_btn[i].right = g_w - 8;
        g_btn[i].top = top + i * (hgt + 6);
        g_btn[i].bottom = g_btn[i].top + hgt;
    }
}

static void LayoutGrid(int cols, int top, int hgt)
{
    int w = (g_w - 16 - (cols - 1) * 6) / cols;
    int i, row, col;
    for (i = 0; i < g_btnCount; i++) {
        row = i / cols;
        col = i % cols;
        g_btn[i].left = 8 + col * (w + 6);
        g_btn[i].right = g_btn[i].left + w;
        g_btn[i].top = top + row * (hgt + 6);
        g_btn[i].bottom = g_btn[i].top + hgt;
    }
}

static void LayoutDetail(void)
{
    int w = (g_w - 22) / 2;
    int top = 24;
    int i, r;
    for (i = 0; i < BP_MAX_FINGERS; i++) {
        r = i % 5;
        if (i < 5) { g_btn[i].left = 8; g_btn[i].right = 8 + w; }
        else { g_btn[i].left = 8 + w + 6; g_btn[i].right = 8 + 2 * w + 6; }
        g_btn[i].top = top + r * 38;
        g_btn[i].bottom = g_btn[i].top + 34;
    }
    top = 24 + 5 * 38 + 4;
    {
        int nAct = g_btnCount - BP_MAX_FINGERS;
        int cols = 2;
        int rows = (nAct - 1 + cols - 1) / cols;
        int hgt = 32;
        int k;
        if (rows < 1) rows = 1;
        for (k = 0; k < nAct - 1; k++) {
            int row = k / cols;
            int col = k % cols;
            g_btn[BP_MAX_FINGERS + k].left = 8 + col * (w + 6);
            g_btn[BP_MAX_FINGERS + k].right = g_btn[BP_MAX_FINGERS + k].left + w;
            g_btn[BP_MAX_FINGERS + k].top = top + row * (hgt + 4);
            g_btn[BP_MAX_FINGERS + k].bottom = g_btn[BP_MAX_FINGERS + k].top + hgt;
        }
        if (nAct > 0) {
            int bi = BP_MAX_FINGERS + nAct - 1;
            g_btn[bi].left = 8;
            g_btn[bi].right = g_w - 8;
            g_btn[bi].top = top + rows * (hgt + 4) + 2;
            g_btn[bi].bottom = g_btn[bi].top + hgt;
        }
    }
}

static void KbFill(void)
{
    int i;
    for (i = 0; i < 33; i++) {
        if (i < 26) g_kbKeys[i][0] = (WCHAR)(L'A' + i);
        else if (i == 26) g_kbKeys[i][0] = L' ';
        else if (i == 27) g_kbKeys[i][0] = L'.';
        else if (i == 28) g_kbKeys[i][0] = L'-';
        else g_kbKeys[i][0] = L' ';
        g_kbKeys[i][1] = 0;
    }
}

void UiSetupPage(int page)
{
    int i;

    if (page != PAGE_EDIT) EditClose(0);
    g_page = page;
    g_needPaint = 0;
    g_focus = 0;
    if (page != PAGE_DETAIL) g_selFinger = -1;

    if (page == PAGE_MAIN) {
        g_btnCount = 10;
        g_btnText[0] = L"IDENTIFY";  g_btnAction[0] = ACT_MAIN_IDENT;
        g_btnText[1] = L"USERS";     g_btnAction[1] = ACT_MAIN_USERS;
        g_btnText[2] = L"RFID CARD"; g_btnAction[2] = ACT_MAIN_RFID;
        g_btnText[3] = L"EVENTS";    g_btnAction[3] = ACT_MAIN_EVENTS;
        g_btnText[4] = L"GPS";       g_btnAction[4] = ACT_MAIN_GPS;
        g_btnText[5] = L"EXPORT";    g_btnAction[5] = ACT_MAIN_EXPORT;
        g_btnText[6] = L"SETTINGS";  g_btnAction[6] = ACT_MAIN_SETTINGS;
        g_btnText[7] = L"DIAG";      g_btnAction[7] = ACT_MAIN_DIAG;
        g_btnText[8] = L"INFO / LOG";g_btnAction[8] = ACT_MAIN_INFO;
        g_btnText[9] = L"EXIT";      g_btnAction[9] = ACT_EXIT;
        BpSetW(g_status, AdminUnlocked() ? L"admin unlocked" : L"bpmgr v1.27 portable", 512);
        { int hgt = (g_h - 130) / 10; if (hgt > 40) hgt = 40; if (hgt < 22) hgt = 22; Layout1(26, hgt); }
    } else if (page == PAGE_USERS) {
        int n = 0, k, shown = 0, total = 0, perPage = 5, first;
        g_userListCount = 0;
        for (k = 0; k < g_userCount; k++) {
            WCHAR hay[64];
            const WCHAR *needle = g_search;
            int match = 1;
            if (needle[0]) {
                int a = 0, b = 0, ok = 0;
                BpSetW(hay, g_users[k].name, 64);
                while (hay[a] && !ok) {
                    b = 0;
                    while (hay[a + b] && needle[b] && hay[a + b] == needle[b]) b++;
                    if (!needle[b]) ok = 1;
                    a++;
                }
                if (!ok) {
                    a = 0;
                    BpSetW(hay, g_users[k].code, 64);
                    while (hay[a] && !ok) {
                        b = 0;
                        while (hay[a + b] && needle[b] && hay[a + b] == needle[b]) b++;
                        if (!needle[b]) ok = 1;
                        a++;
                    }
                }
                match = ok;
            }
            if (!match) continue;
            if (g_userListCount < 64) g_userList[g_userListCount++] = k;
            total++;
        }
        if (g_userPage < 0) g_userPage = 0;
        if (total > 0 && g_userPage * perPage >= total) g_userPage = (total - 1) / perPage;
        first = g_userPage * perPage;
        for (k = first; k < total && shown < perPage; k++) {
            int ui = g_userList[k];
            BpSetW(g_line[shown], L"", 64);
            BpAppend(g_line[shown], g_users[ui].name, 64);
            BpAppend(g_line[shown], L" #", 64);
            BpAppend(g_line[shown], g_users[ui].code, 64);
            if (g_users[ui].role == ROLE_ADMIN) BpAppend(g_line[shown], L" *", 64);
            g_btnText[n] = g_line[shown];
            g_btnAction[n] = ACT_USERS_SEL_BASE + shown;
            n++;
            shown++;
        }
        g_btnText[n] = g_usersMode == 1 ? L"BACK" : L"ADD USER";
        g_btnAction[n] = g_usersMode == 1 ? ACT_USERS_BACK : ACT_USERS_ADD;
        n++;
        if (g_usersMode == 0) {
            if (g_userPage > 0) { g_btnText[n] = L"PREV PAGE"; g_btnAction[n] = ACT_USERS_PREV; n++; }
            if (total > (g_userPage + 1) * perPage) { g_btnText[n] = L"NEXT PAGE"; g_btnAction[n] = ACT_USERS_NEXT; n++; }
            g_btnText[n] = L"SEARCH"; g_btnAction[n] = ACT_USERS_SEARCH; n++;
            g_btnText[n] = L"ALL IMAGES"; g_btnAction[n] = ACT_USERS_IMAGES; n++;
            g_btnText[n] = L"BACK"; g_btnAction[n] = ACT_USERS_BACK; n++;
        }
        g_btnCount = n;
        if (g_usersMode == 1) BpSetW(g_status, L"pick a user to view images", 512);
        else if (g_search[0]) { BpSetW(g_status, L"search: ", 512); BpAppend(g_status, g_search, 512); }
        else BpSetW(g_status, g_userCount ? L"tap a user" : L"no users yet - ADD USER creates admin", 512);
        BpAppend(g_status, L"\nusers ", 512);
        BpAppendDec(g_status, total, 512);
        BpAppend(g_status, L"  page ", 512);
        BpAppendDec(g_status, g_userPage + 1, 512);
        { int hgt = (g_h - 130) / (g_btnCount > 0 ? g_btnCount : 1); if (hgt > 44) hgt = 44; if (hgt < 26) hgt = 26; Layout1(26, hgt); }
    } else if (page == PAGE_DETAIL) {
        static WCHAR fbuf[BP_MAX_FINGERS][40];
        static const int order[BP_MAX_FINGERS] = { 5, 6, 7, 8, 9, 0, 1, 2, 3, 4 };
        int n = 0;
        for (i = 0; i < BP_MAX_FINGERS; i++) {
            int f = order[i];
            BpSetW(fbuf[i], g_fingerName[f], 40);
            BpAppend(fbuf[i], DbFingerSlot(g_selUser, f) ? L" *" : L"", 40);
            g_btnText[n] = fbuf[i];
            g_btnAction[n] = ACT_DETAIL_FINGER_BASE + f;
            n++;
        }
        g_btnText[n] = L"EDIT INFO";  g_btnAction[n] = ACT_DETAIL_EDIT; n++;
        g_btnText[n] = L"IMAGES";     g_btnAction[n] = ACT_DETAIL_IMAGES; n++;
        g_btnText[n] = L"VERIFY";     g_btnAction[n] = ACT_DETAIL_VERIFY; n++;
        g_btnText[n] = L"LAST IMAGE"; g_btnAction[n] = ACT_DETAIL_IMAGE; n++;
        g_btnText[n] = L"RENAME";     g_btnAction[n] = ACT_DETAIL_RENAME; n++;
        g_btnText[n] = L"BIND CARD";  g_btnAction[n] = ACT_DETAIL_BIND; n++;
        g_btnText[n] = L"DELETE";     g_btnAction[n] = ACT_DETAIL_DELETE; n++;
        g_btnText[n] = L"BACK";       g_btnAction[n] = ACT_DETAIL_BACK; n++;
        g_btnCount = n;
        BpSetW(g_status, L"user: ", 512);
        { const BP_USER *u = DbUserById(g_selUser);
          if (u) { BpAppend(g_status, u->name, 512); BpAppend(g_status, L"  #", 512); BpAppend(g_status, u->code, 512); } }
        { WCHAR card[64]; DbGetCard(g_selUser, card, 64); if (card[0]) { BpAppend(g_status, L"   card ", 512); BpAppend(g_status, card, 512); } }
        LayoutDetail();
    } else if (page == PAGE_ENROLL) {
        g_btnCount = 2;
        g_btnText[0] = L"CANCEL"; g_btnAction[0] = ACT_ENROLL_CANCEL;
        g_btnText[1] = L"BACK";   g_btnAction[1] = ACT_ENROLL_BACK;
        Layout1(26, 46);
    } else if (page == PAGE_IDENT) {
        g_btnCount = 2;
        g_btnText[0] = L"START IDENTIFY"; g_btnAction[0] = ACT_IDENT_RUN;
        g_btnText[1] = L"BACK";          g_btnAction[1] = ACT_IDENT_BACK;
        Layout1(26, 46);
    } else if (page == PAGE_RFID) {
        g_btnCount = 4;
        g_btnText[0] = L"READ UID";   g_btnAction[0] = ACT_RFID_READ;
        g_btnText[1] = L"READ DATA";  g_btnAction[1] = ACT_RFID_DATA;
        g_btnText[2] = L"WRITE DATA"; g_btnAction[2] = ACT_CARDW_READ;
        g_btnText[3] = L"BACK";       g_btnAction[3] = ACT_RFID_BACK;
        Layout1(26, 44);
    } else if (page == PAGE_BIND) {
        g_btnCount = 3;
        g_btnText[0] = L"READ UID";     g_btnAction[0] = ACT_BIND_READ;
        g_btnText[1] = L"BIND TO USER"; g_btnAction[1] = ACT_RFID_BIND;
        g_btnText[2] = L"BACK";         g_btnAction[2] = ACT_BIND_BACK;
        Layout1(26, 46);
    } else if (page == PAGE_CARDWRITE) {
        g_btnCount = 4;
        g_btnText[0] = L"READ CARD";  g_btnAction[0] = ACT_CARDW_READ;
        g_btnText[1] = L"SET TEXT";   g_btnAction[1] = ACT_CARDW_TEXT;
        g_btnText[2] = L"WRITE CARD"; g_btnAction[2] = ACT_CARDW_WRITE;
        g_btnText[3] = L"BACK";       g_btnAction[3] = ACT_CARDW_BACK;
        Layout1(26, 44);
        BpSetW(g_fpStatus, L"text: ", 256);
        BpAppend(g_fpStatus, g_writeText[0] ? g_writeText : L"(empty)", 256);
        BpAppend(g_fpStatus, g_cardBufLen > 0 ? L"\ncard read OK - ready to write" : L"\nread card first", 256);
    } else if (page == PAGE_EVENTS) {
        int e1 = 0, e2 = 0, e3 = 0, k;
        int top;
        g_btnCount = 4;
        g_btnText[0] = L"EXPORT CSV"; g_btnAction[0] = ACT_EVENTS_EXPORT;
        g_btnText[1] = g_eventsToday ? L"SHOW ALL" : L"TODAY ONLY"; g_btnAction[1] = ACT_EVENTS_TODAY;
        g_btnText[2] = g_evKind == 0 ? L"KIND: ALL" : (g_evKind == 1 ? L"KIND: ENROLL" : (g_evKind == 2 ? L"KIND: VERIFY" : L"KIND: IDENT"));
        g_btnAction[2] = ACT_EVENTS_KIND;
        g_btnText[3] = L"BACK"; g_btnAction[3] = ACT_EVENTS_BACK;
        top = g_h - 2 * 46 - 8;
        g_btn[3].left = 8; g_btn[3].right = g_w - 8; g_btn[3].top = g_h - 44; g_btn[3].bottom = g_h - 8;
        g_btn[2].left = 8; g_btn[2].right = (g_w - 8 - 6) / 2 + 8; g_btn[2].top = g_h - 88; g_btn[2].bottom = g_h - 52;
        g_btn[1].left = g_btn[2].right + 6; g_btn[1].right = g_w - 8; g_btn[1].top = g_h - 88; g_btn[1].bottom = g_h - 52;
        g_btn[0].left = 8; g_btn[0].right = g_w - 8; g_btn[0].top = g_h - 132; g_btn[0].bottom = g_h - 96;
        (void)top;
        if (g_evSel < 0) g_evSel = 0;
        if (g_evSel >= g_eventCount) g_evSel = g_eventCount > 0 ? g_eventCount - 1 : 0;
        for (k = 0; k < g_eventCount; k++) {
            if (g_events[k].kind == 1) e1++;
            else if (g_events[k].kind == 2) e2++;
            else e3++;
        }
        BpSetW(g_status, L"", 512);
        BpAppendDec(g_status, g_eventCount, 512);
        BpAppend(g_status, L" events   enroll ", 512); BpAppendDec(g_status, e1, 512);
        BpAppend(g_status, L"  verify ", 512); BpAppendDec(g_status, e2, 512);
        BpAppend(g_status, L"  ident ", 512); BpAppendDec(g_status, e3, 512);
    } else if (page == PAGE_GPS) {
        g_btnCount = 4;
        g_btnText[0] = L"START GPS"; g_btnAction[0] = ACT_GPS_INIT;
        g_btnText[1] = L"READ";      g_btnAction[1] = ACT_GPS_READ;
        g_btnText[2] = L"STOP";      g_btnAction[2] = ACT_GPS_STOP;
        g_btnText[3] = L"BACK";      g_btnAction[3] = ACT_GPS_BACK;
        Layout1(26, 40);
        BpSetW(g_status, SvcGpsRead(), 512);
    } else if (page == PAGE_EVENTDETAIL) {
        g_btnCount = 1;
        g_btnText[0] = L"BACK"; g_btnAction[0] = ACT_EVENTDETAIL_BACK;
        Layout1(26, 46);
        BpSetW(g_status, L"", 512);
        if (g_evDetail >= 0 && g_evDetail < g_eventCount) {
            const BP_EVENT *ev = &g_events[g_evDetail];
            const BP_USER *u = DbUserById(ev->uid);
            BpAppend(g_status, L"event #", 512); BpAppendDec(g_status, ev->id, 512);
            BpAppend(g_status, L"\ntime  ", 512); BpAppend(g_status, ev->ts, 512);
            BpAppend(g_status, L"\nuser  ", 512); BpAppend(g_status, u ? u->name : L"?", 512);
            BpAppend(g_status, L"  #", 512); BpAppend(g_status, u ? u->code : L"?", 512);
            BpAppend(g_status, L"\nkind  ", 512);
            BpAppend(g_status, ev->kind == 1 ? L"ENROLL" : (ev->kind == 2 ? L"VERIFY" : L"IDENTIFY"), 512);
            BpAppend(g_status, L"\nfinger ", 512);
            if (ev->finger >= 0 && ev->finger < BP_MAX_FINGERS) BpAppend(g_status, g_fingerName[ev->finger], 512);
            else BpAppend(g_status, L"-", 512);
            BpAppend(g_status, L"\nscore ", 512); BpAppendDec(g_status, ev->score, 512);
            BpAppend(g_status, L"   slot ", 512);
        }
    } else if (page == PAGE_KEYBOARD) {
        KbFill();
        for (i = 0; i < 33; i++) { g_btnText[i] = g_kbKeys[i]; g_btnAction[i] = ACT_KEY_BASE + i; }
        g_btnText[33] = L"DEL";    g_btnAction[33] = ACT_KEY_BASE + 33;
        g_btnText[34] = L"OK";     g_btnAction[34] = ACT_KEY_BASE + 34;
        g_btnText[35] = L"CANCEL"; g_btnAction[35] = ACT_KEY_BASE + 35;
        g_btnCount = 36;
        LayoutGrid(6, 24, 32);
        BpSetW(g_status, L"name: ", 512);
        BpAppend(g_status, g_kbBuf, 512);
    } else if (page == PAGE_CONFIRM) {
        g_btnCount = 2;
        g_btnText[0] = g_confirmKind == 2 ? L"YES, CLEAR" : L"YES, DELETE";
        g_btnAction[0] = ACT_CONFIRM_YES;
        g_btnText[1] = L"NO, CANCEL"; g_btnAction[1] = ACT_CONFIRM_NO;
        Layout1(26, 46);
        if (g_confirmKind == 3) BpSetW(g_status, L"WRITE data to card? (data blocks 1-2)", 512);
        else if (g_confirmKind == 2) BpSetW(g_status, L"clear ALL fingerprints (module + db) ?", 512);
        else {
            BpSetW(g_status, L"delete user ", 512);
            { const BP_USER *u = DbUserById(g_selUser); BpAppend(g_status, u ? u->name : L"?", 512); }
            BpAppend(g_status, L" ?", 512);
        }
    } else if (page == PAGE_ADMIN) {
        g_btnCount = 2;
        g_btnText[0] = L"CANCEL"; g_btnAction[0] = ACT_ADMIN_CANCEL;
        g_btnText[1] = L"BACK";   g_btnAction[1] = ACT_ADMIN_BACK;
        Layout1(26, 46);
    } else if (page == PAGE_IMAGE) {
        g_btnCount = 2;
        g_btnText[0] = g_imgZoom ? L"ZOOM: FIT" : L"ZOOM: 1:1";
        g_btnAction[0] = ACT_IMAGE_ZOOM;
        g_btnText[1] = L"BACK"; g_btnAction[1] = ACT_IMAGE_BACK;
        BpSetW(g_status, g_imgInfo, 512);
        BpAppend(g_status, L"  zoom ", 512);
        BpAppend(g_status, g_imgZoom ? L"1:1" : L"FIT", 512);
        Layout1(26, 40);
    } else if (page == PAGE_DIAG) {
        int cnt = 0;
        g_btnCount = 1;
        g_btnText[0] = L"BACK"; g_btnAction[0] = ACT_DIAG_BACK;
        BpSetW(g_status, L"MFPS: ", 512); BpAppend(g_status, HwFpDeviceReady() ? L"ok" : L"missing", 512);
        BpAppend(g_status, L"   RFID: ", 512); BpAppend(g_status, HwRfidAvailable() ? L"ok" : L"missing", 512);
        BpAppend(g_status, L"\nusers ", 512); BpAppendDec(g_status, g_userCount, 512);
        BpAppend(g_status, L"   events ", 512); BpAppendDec(g_status, g_eventCount, 512);
        BpAppend(g_status, L"\nadmin ", 512); BpAppend(g_status, AdminUnlocked() ? L"unlocked" : L"locked", 512);
        BpAppend(g_status, L"   admins ", 512); BpAppendDec(g_status, AdminCount(), 512);
        if (HwFpDeviceReady()) {
            int r = HwFpTplCount(&cnt);
            BpAppend(g_status, L"\ntemplates: ", 512);
            if (r == 0) BpAppendDec(g_status, cnt, 512); else BpAppend(g_status, L"n/a", 512);
        }
        BpAppend(g_status, L"\nscreen ", 512); BpAppendDec(g_status, g_w, 512);
        BpAppend(g_status, L"x", 512); BpAppendDec(g_status, g_h, 512);
        Layout1(26, 46);
    } else if (page == PAGE_SETTINGS) {
        WCHAR u[16], co[BP_NAME_LEN];
        g_btnCount = 6;
        g_btnText[0] = L"UNLOCK"; g_btnAction[0] = ACT_SET_UNLOCK;
        g_btnText[1] = L"COMPANY"; g_btnAction[1] = ACT_SET_COMPANY;
        g_btnText[2] = L"BACKUP DB"; g_btnAction[2] = ACT_SET_BACKUP;
        g_btnText[3] = L"CLEAR FINGERS"; g_btnAction[3] = ACT_SET_CLEAR;
        g_btnText[4] = L"LOCK NOW"; g_btnAction[4] = ACT_SET_LOCK;
        g_btnText[5] = L"BACK"; g_btnAction[5] = ACT_SET_BACK;
        DbGetSetting(L"unlock_sec", u, 16);
        DbGetSetting(L"company", co, BP_NAME_LEN);
        BpSetW(g_status, L"unlock ", 512); BpAppend(g_status, u[0] ? u : L"120", 512);
        BpAppend(g_status, L"s   company: ", 512); BpAppend(g_status, co[0] ? co : L"(none)", 512);
        BpAppend(g_status, L"\nadmin: ", 512); BpAppend(g_status, AdminUnlocked() ? L"unlocked" : L"locked", 512);
        Layout1(26, 38);
    } else if (page == PAGE_VERIFY) {
        g_btnCount = 2;
        g_btnText[0] = L"CANCEL"; g_btnAction[0] = ACT_VERIFY_CANCEL;
        g_btnText[1] = L"BACK";   g_btnAction[1] = ACT_VERIFY_BACK;
        Layout1(26, 46);
    } else if (page == PAGE_CARDDATA) {
        g_btnCount = 2;
        g_btnText[0] = L"READ AGAIN"; g_btnAction[0] = ACT_CARDDATA_READ;
        g_btnText[1] = L"BACK";       g_btnAction[1] = ACT_CARDDATA_BACK;
        Layout1(26, 46);
        BpSetW(g_status, g_cardText[0] ? g_cardText : L"no data yet", 512);
    } else if (page == PAGE_GALLERY) {
        int n = 0;
        for (i = 0; i < g_galCount && i < 7; i++) {
            static WCHAR ggbuf[7][48];
            BpSetW(ggbuf[i], L"", 48);
            BpAppend(ggbuf[i], g_gal[i].name, 48);
            BpAppend(ggbuf[i], L"  ", 48);
            BpAppend(ggbuf[i], g_fingerName[g_gal[i].finger], 48);
            g_btnText[n] = ggbuf[i];
            g_btnAction[n] = ACT_GALLERY_BASE + i;
            n++;
        }
        g_btnText[n] = L"BACK"; g_btnAction[n] = ACT_GALLERY_BACK; n++;
        g_btnCount = n;
        BpSetW(g_status, L"fingerprint images", 512);
        { int hgt = (g_h - 130) / (g_btnCount > 0 ? g_btnCount : 1); if (hgt > 46) hgt = 46; if (hgt < 26) hgt = 26; Layout1(26, hgt); }
    } else if (page == PAGE_GVIEW) {
        g_btnCount = 2;
        g_btnText[0] = g_imgZoom ? L"ZOOM: FIT" : L"ZOOM: 1:1";
        g_btnAction[0] = ACT_IMAGE_ZOOM;
        g_btnText[1] = L"BACK"; g_btnAction[1] = ACT_GVIEW_BACK;
        Layout1(26, 40);
        if (g_galSel >= 0 && g_galSel < g_galCount) {
            BpSetW(g_status, g_gal[g_galSel].name, 512);
            BpAppend(g_status, L"  ", 512);
            BpAppend(g_status, g_fingerName[g_gal[g_galSel].finger], 512);
        }
    } else if (page == PAGE_EDIT) {
        g_btnCount = 6;
        for (i = 0; i < 4; i++) { g_btnText[i] = g_fieldLabels[i]; g_btnAction[i] = ACT_EDIT_FIELD_BASE + i; }
        g_btnText[4] = L"SAVE"; g_btnAction[4] = ACT_EDIT_SAVE;
        g_btnText[5] = L"BACK"; g_btnAction[5] = ACT_EDIT_BACK;
        Layout1(26, 40);
        BpSetW(g_status, L"user: ", 512);
        { const BP_USER *u = DbUserById(g_selUser);
          if (u) { BpAppend(g_status, u->name, 512); BpAppend(g_status, L"  #", 512); BpAppend(g_status, u->code, 512); } }
        BpAppend(g_status, L"\ntap a field to edit (system IME)", 512);
    } else {
        g_btnCount = 1;
        g_btnText[0] = L"BACK"; g_btnAction[0] = ACT_INFO_BACK;
        BpSetW(g_status, L"BP500 Manager  v1.27 portable\nFingerprint + RFID archive system\nTarget: WinCE 6.0 / ARMv5 (i.MX233)\nLocal-only data, no network upload\n\nDB  bpmgr.db\nLOG bpmgr.log\nIMG fp\\   EXP export-*\\", 512);
        Layout1(26, 46);
    }

    g_statusRc.left = 8;
    g_statusRc.top = g_btn[g_btnCount - 1].bottom + 8;
    g_statusRc.right = g_w - 8;
    g_statusRc.bottom = g_statusRc.top + 120;
    if (page != PAGE_INFO && page != PAGE_DIAG) g_diag[0] = 0;

    BpLogStep(L"page", page);
    UiRepaintAll();
}

static const int g_mainIcon[10] = { 8, 1, 4, 10, 9, 6, 3, 5, 7, -1 };

static void DrawButton(HDC hdc, int i)
{
    COLORREF c = BtnColor(i);
    HBRUSH br = CreateSolidBrush(c);
    RECT rc = g_btn[i];
    RECT tr = rc;
    FillRect(hdc, &rc, br);
    DeleteObject(br);
    SetBkMode(hdc, TRANSPARENT);
    if (g_page == PAGE_MAIN && i >= 0 && i < 10 && g_mainIcon[i] >= 0) {
        AssetsDrawIcon(hdc, g_mainIcon[i], rc.left + 2,
                       rc.top + ((rc.bottom - rc.top) - 40) / 2);
        tr.left += 46;
    }
    if (c == RGB(210, 180, 40)) SetTextColor(hdc, RGB(20, 20, 20));
    else SetTextColor(hdc, RGB(255, 255, 255));
    DrawTextW(hdc, g_btnText[i], -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    if (i == g_focus) {
        HPEN pen = CreatePen(PS_SOLID, 2, RGB(255, 255, 255));
        HGDIOBJ oldPen = SelectObject(hdc, pen);
        HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1);
        SelectObject(hdc, oldPen);
        SelectObject(hdc, oldBrush);
        DeleteObject(pen);
    }
}

void UiPaint(HWND hwnd)
{
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT rc;
    HBRUSH br;
    const WCHAR *title = L"BPMGR";
    const WCHAR *st = g_status;
    int i;

    br = CreateSolidBrush(RGB(16, 16, 24));
    GetClientRect(hwnd, &rc);
    FillRect(hdc, &rc, br);
    DeleteObject(br);

    if (g_adminModal) {
        RECT box, txt;
        HBRUSH ob;
        GetClientRect(hwnd, &rc);
        ob = CreateSolidBrush(RGB(8, 8, 12));
        FillRect(hdc, &rc, ob);
        DeleteObject(ob);
        box.left = 16; box.right = g_w - 16;
        box.top = 70; box.bottom = g_h - 120;
        ob = CreateSolidBrush(RGB(40, 46, 60));
        FillRect(hdc, &box, ob);
        DeleteObject(ob);
        {
            HPEN pen = CreatePen(PS_SOLID, 2, RGB(120, 220, 255));
            HGDIOBJ op = SelectObject(hdc, pen);
            HGDIOBJ obr = SelectObject(hdc, GetStockObject(NULL_BRUSH));
            Rectangle(hdc, box.left, box.top, box.right, box.bottom);
            SelectObject(hdc, op);
            SelectObject(hdc, obr);
            DeleteObject(pen);
        }
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(120, 220, 255));
        txt.left = box.left + 10; txt.right = box.right - 10; txt.top = box.top + 8; txt.bottom = txt.top + 26;
        DrawTextW(hdc, L"ADMIN AUTHORIZATION", -1, &txt, DT_CENTER | DT_SINGLELINE);
        SetTextColor(hdc, RGB(230, 230, 230));
        txt.top = box.top + 40; txt.bottom = box.bottom - 70;
        DrawTextW(hdc, SvcStatus(), -1, &txt, DT_CENTER | DT_WORDBREAK);
        g_modalCancel.left = (g_w - 200) / 2;
        g_modalCancel.right = g_modalCancel.left + 200;
        g_modalCancel.top = box.bottom - 52;
        g_modalCancel.bottom = g_modalCancel.top + 40;
        ob = CreateSolidBrush(RGB(210, 180, 40));
        FillRect(hdc, &g_modalCancel, ob);
        DeleteObject(ob);
        SetTextColor(hdc, RGB(20, 20, 20));
        DrawTextW(hdc, L"CANCEL", -1, &g_modalCancel, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        EndPaint(hwnd, &ps);
        return;
    }

    switch (g_page) {
    case PAGE_MAIN: title = L"BPMGR  (MAIN)"; break;
    case PAGE_USERS: title = L"BPMGR  (USERS)"; break;
    case PAGE_DETAIL: title = L"BPMGR  (USER)"; break;
    case PAGE_ENROLL: title = L"BPMGR  (ENROLL)"; break;
    case PAGE_IDENT: title = L"BPMGR  (IDENTIFY)"; break;
    case PAGE_RFID: title = L"BPMGR  (RFID)"; break;
    case PAGE_BIND: title = L"BPMGR  (BIND CARD)"; break;
    case PAGE_EVENTS: title = L"BPMGR  (EVENTS)"; break;
    case PAGE_KEYBOARD: title = L"BPMGR  (NAME)"; break;
    case PAGE_CONFIRM: title = L"BPMGR  (CONFIRM)"; break;
    case PAGE_ADMIN: title = L"BPMGR  (ADMIN AUTH)"; break;
    case PAGE_IMAGE: title = L"BPMGR  (IMAGE)"; break;
    case PAGE_DIAG: title = L"BPMGR  (DIAG)"; break;
    case PAGE_SETTINGS: title = L"BPMGR  (SETTINGS)"; break;
    case PAGE_VERIFY: title = L"BPMGR  (VERIFY)"; break;
    case PAGE_CARDDATA: title = L"BPMGR  (CARD DATA)"; break;
    case PAGE_GALLERY: title = L"BPMGR  (ALL IMAGES)"; break;
    case PAGE_EDIT: title = L"BPMGR  (USER INFO)"; break;
    case PAGE_EVENTDETAIL: title = L"BPMGR  (EVENT)"; break;
    case PAGE_GPS: title = L"BPMGR  (GPS)"; break;
    case PAGE_CARDWRITE: title = L"BPMGR  (CARD WRITE)"; break;
    case PAGE_GVIEW: title = L"BPMGR  (IMAGE)"; break;
    default: title = L"BPMGR  (INFO)"; break;
    }

    if (g_page == PAGE_ENROLL || g_page == PAGE_IDENT || g_page == PAGE_RFID ||
        g_page == PAGE_BIND || g_page == PAGE_ADMIN || g_page == PAGE_VERIFY ||
        g_page == PAGE_CARDWRITE || g_page == PAGE_GPS)
        st = SvcStatus();
    if (g_page == PAGE_CARDDATA)
        st = g_cardText[0] ? g_cardText : SvcStatus();

    rc.left = 8; rc.top = 2; rc.right = g_w - 8; rc.bottom = 22;
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(120, 220, 255));
    DrawTextW(hdc, title, -1, &rc, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    for (i = 0; i < g_btnCount; i++) DrawButton(hdc, i);

    SetTextColor(hdc, RGB(200, 255, 200));
    DrawTextW(hdc, st, -1, &g_statusRc, DT_LEFT | DT_TOP | DT_WORDBREAK);

    rc.left = 8; rc.top = g_statusRc.bottom; rc.right = g_w - 8; rc.bottom = g_h - 2;
    SetTextColor(hdc, RGB(140, 140, 140));
    DrawTextW(hdc, g_diag, -1, &rc, DT_LEFT | DT_TOP | DT_WORDBREAK);

    if (g_page == PAGE_EVENTS) {
        RECT lr;
        int rowH = 22;
        int listTop = 24;
        int listBottom = g_btn[0].top - 6;
        int visible = (listBottom - listTop) / rowH;
        int k;
        (void)visible;
        lr.left = 4; lr.right = g_w - 4; lr.top = listTop; lr.bottom = listTop + rowH;
        for (k = 0; k < g_eventCount; k++) {
            const BP_EVENT *ev = &g_events[k];
            const BP_USER *u = DbUserById(ev->uid);
            WCHAR ln[80];
            if (lr.top + rowH > listBottom) break;
            if (k == g_evSel) {
                HBRUSH sb = CreateSolidBrush(RGB(45, 120, 225));
                FillRect(hdc, &lr, sb);
                DeleteObject(sb);
                SetTextColor(hdc, RGB(255, 255, 255));
            } else {
                SetTextColor(hdc, RGB(200, 210, 220));
            }
            BpSetW(ln, L"", 80);
            BpAppendDec(ln, ev->id, 80);
            BpAppend(ln, L"  ", 80);
            BpAppend(ln, ev->ts, 80);
            BpAppend(ln, L"  ", 80);
            BpAppend(ln, u ? u->name : L"?", 80);
            BpAppend(ln, ev->kind == 1 ? L"  ENROLL" : (ev->kind == 2 ? L"  VERIFY" : L"  IDENT"), 80);
            lr.left = 8;
            DrawTextW(hdc, ln, -1, &lr, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            lr.left = 4;
            lr.top += rowH;
            lr.bottom += rowH;
        }
    }

    if (g_page == PAGE_INFO) AssetsDrawAbout(hdc, g_statusRc.bottom);
    else if (g_page == PAGE_RFID) AssetsDrawRfid(hdc, g_statusRc.bottom);
    else if (g_page == PAGE_BIND) AssetsDrawRfid(hdc, g_statusRc.bottom);
    else if (g_page == PAGE_ENROLL) {
        int drew = 0;
        if (g_rawLen == 0) {
            RECT wr;
            wr.left = 8; wr.right = g_w - 8; wr.top = g_statusRc.bottom + 40; wr.bottom = wr.top + 40;
            SetTextColor(hdc, RGB(160, 160, 160));
            DrawTextW(hdc, L"waiting for fingerprint image...", -1, &wr, DT_CENTER | DT_SINGLELINE);
        }
        if (g_rawLen > 0) drew = HwFpDrawImage(hdc, (g_w - 152) / 2, g_statusRc.bottom + 8);
        if (g_rawLen > 0 && !drew) {
            BP_BITMAPINFO bi;
            int k;
            int w = g_w - 16;
            int h = w * 100 / 152;
            ZeroMemory(&bi, sizeof(bi));
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = 152;
            bi.bmiHeader.biHeight = -100;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 8;
            bi.bmiHeader.biCompression = BI_RGB;
            bi.bmiHeader.biClrUsed = 256;
            for (k = 0; k < 256; k++) {
                bi.bmiColors[k].rgbRed = (BYTE)k;
                bi.bmiColors[k].rgbGreen = (BYTE)k;
                bi.bmiColors[k].rgbBlue = (BYTE)k;
            }
            StretchDIBits(hdc, 8, g_statusRc.bottom, w, h,
                          0, 0, 152, 100, g_raw8, (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY);
        }
    }

    if (g_page == PAGE_GVIEW && g_galSel >= 0 && g_galSel < g_galCount) {
        int iw = g_imgZoom ? 152 : (g_w - 16);
        int ih = iw * 100 / 152;
        int ix = g_imgZoom ? (g_w - 152) / 2 : 8;
        int iy = g_statusRc.bottom + 8;
        RECT er;
        HBRUSH eb;
        er.left = 0; er.right = g_w; er.top = iy - 4; er.bottom = iy + ih + 4;
        eb = CreateSolidBrush(RGB(16, 16, 24));
        FillRect(hdc, &er, eb);
        DeleteObject(eb);
        if (!AssetsDrawBmpScaled(hdc, g_gal[g_galSel].path, ix, iy, iw, ih)) {
            RECT tr;
            tr.left = 8; tr.right = g_w - 8; tr.top = iy + 20; tr.bottom = tr.top + 60;
            SetTextColor(hdc, RGB(255, 90, 90));
            DrawTextW(hdc, L"BMP LOAD FAILED (gallery)", -1, &tr, DT_CENTER | DT_SINGLELINE);
        }
    }

    if (g_page == PAGE_IMAGE && g_imgPath[0]) {
        int iw = g_imgZoom ? 152 : (g_w - 16);
        int ih = iw * 100 / 152;
        int ix = g_imgZoom ? (g_w - 152) / 2 : 8;
        int iy = g_statusRc.bottom + 8;
        RECT er;
        HBRUSH eb;
        er.left = 0; er.right = g_w; er.top = iy - 4; er.bottom = iy + ih + 4;
        eb = CreateSolidBrush(RGB(16, 16, 24));
        FillRect(hdc, &er, eb);
        DeleteObject(eb);
        if (!AssetsDrawBmpScaled(hdc, g_imgPath, ix, iy, iw, ih)) {
            RECT tr;
            tr.left = 8; tr.right = g_w - 8; tr.top = iy + 20; tr.bottom = tr.top + 80;
            SetTextColor(hdc, RGB(255, 90, 90));
            DrawTextW(hdc, L"BMP LOAD FAILED (last image)", -1, &tr, DT_CENTER | DT_SINGLELINE);
            tr.top += 22; tr.bottom += 22;
            SetTextColor(hdc, RGB(180, 180, 180));
            DrawTextW(hdc, g_imgPath, -1, &tr, DT_CENTER | DT_WORDBREAK);
        }
    } else if (g_page == PAGE_IMAGE && g_rawLen > 0) {    } else if (g_page == PAGE_IMAGE && g_rawLen > 0) {
        BP_BITMAPINFO bi;
        int k;
        ZeroMemory(&bi, sizeof(bi));
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = 152;
        bi.bmiHeader.biHeight = -100;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 8;
        bi.bmiHeader.biCompression = BI_RGB;
        bi.bmiHeader.biClrUsed = 256;
        for (k = 0; k < 256; k++) {
            bi.bmiColors[k].rgbRed = (BYTE)k;
            bi.bmiColors[k].rgbGreen = (BYTE)k;
            bi.bmiColors[k].rgbBlue = (BYTE)k;
        }
        StretchDIBits(hdc, 8, g_statusRc.bottom, g_w - 16, 190,
                      0, 0, 152, 100, g_raw8, (BITMAPINFO *)&bi, DIB_RGB_COLORS, SRCCOPY);
    }

    EndPaint(hwnd, &ps);
}

static void DeleteSelectedUser(void)
{
    int f;
    for (f = 0; f < BP_MAX_FINGERS; f++) {
        int slot = DbFingerSlot(g_selUser, f);
        if (slot) HwFpDeleteTemplate(slot);
    }
    DbDeleteUser(g_selUser);
    g_selUser = -1;
}

void UiRequireAdmin(int act)
{
    if (AdminUnlocked() || AdminCount() == 0) {
        UiAction(act);
        return;
    }
    g_pendingAct = act;
    g_adminModal = 1;
    UiSetupPage(PAGE_ADMIN);
    SvcStartAdmin();
}

void UiAction(int act)
{
    BpLogStep(L"action", act);

    if ((act == ACT_DETAIL_IMAGE || act == ACT_DETAIL_IMAGES) &&
        !AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) {
        UiRequireAdmin(act);
        return;
    }

    if (act >= ACT_USERS_SEL_BASE && act < ACT_USERS_SEL_BASE + 6) {
        int idx = g_userPage * 5 + (act - ACT_USERS_SEL_BASE);
        if (idx >= 0 && idx < g_userListCount) {
            g_selUser = g_users[g_userList[idx]].uid;
            g_selFinger = -1;
            if (g_usersMode == 1) {
                g_usersMode = 0;
                g_galleryFrom = 0;
                DbLoadGallery(g_selUser);
                UiSetupPage(PAGE_GALLERY);
            } else {
                UiSetupPage(PAGE_DETAIL);
            }
        }
        return;
    }

    if (act >= ACT_DETAIL_FINGER_BASE && act < ACT_DETAIL_FINGER_BASE + BP_MAX_FINGERS) {
        int f = act - ACT_DETAIL_FINGER_BASE;
        int slot;
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) {
            UiRequireAdmin(act);
            return;
        }
        slot = DbFingerSlot(g_selUser, f);
        if (!slot) slot = DbNextSlot();
        g_selFinger = f;
        UiSetupPage(PAGE_ENROLL);
        SvcStartEnroll(slot, g_selUser, f);
        return;
    }

    if (act >= ACT_EDIT_FIELD_BASE && act < ACT_EDIT_FIELD_BASE + 4) {
        EditStart(act - ACT_EDIT_FIELD_BASE);
        return;
    }

    if (act >= ACT_GALLERY_BASE && act < ACT_GALLERY_BASE + 7) {
        int gi = act - ACT_GALLERY_BASE;
        if (gi < g_galCount) { g_galSel = gi; UiSetupPage(PAGE_GVIEW); }
        return;
    }

    if (act >= ACT_KEY_BASE && act <= ACT_KEY_BASE + 35) {
        int k = act - ACT_KEY_BASE;
        if (k < 33) {
            int n = 0;
            while (g_kbBuf[n]) n++;
            if (n < BP_NAME_LEN - 1) { g_kbBuf[n] = g_kbKeys[k][0]; g_kbBuf[n + 1] = 0; }
        } else if (k == 33) {
            int n = 0;
            while (g_kbBuf[n]) n++;
            if (n > 0) g_kbBuf[n - 1] = 0;
        } else if (k == 34) {
            if (g_kbMode == 5) {
                BpSetW(g_writeText, g_kbBuf, 48);
                UiSetupPage(PAGE_CARDWRITE);
            } else if (g_kbMode == 3) {
                BpSetW(g_search, g_kbBuf, BP_NAME_LEN);
                UiSetupPage(PAGE_USERS);
            } else if (g_kbMode == 2) {
                DbSetSetting(L"company", g_kbBuf);
                UiSetupPage(PAGE_SETTINGS);
            } else if (g_kbMode == 0 && g_selUser > 0) {
                DbRenameUser(g_selUser, g_kbBuf);
                UiSetupPage(PAGE_DETAIL);
            }
            return;
        } else {
            if (g_kbMode == 5) UiSetupPage(PAGE_CARDWRITE);
            else UiSetupPage(g_kbMode == 3 ? PAGE_USERS : (g_kbMode == 2 ? PAGE_SETTINGS : PAGE_DETAIL));
            return;
        }
        BpSetW(g_status, L"name: ", 512);
        BpAppend(g_status, g_kbBuf, 512);
        UiRepaintStatus();
        return;
    }

    switch (act) {
    case ACT_MAIN_IDENT: UiSetupPage(PAGE_IDENT); break;
    case ACT_MAIN_USERS: UiSetupPage(PAGE_USERS); break;
    case ACT_MAIN_RFID:  UiSetupPage(PAGE_RFID); break;
    case ACT_MAIN_EVENTS: g_eventsToday = 0; DbLoadEventsFilter(g_evKind, 0, 7); UiSetupPage(PAGE_EVENTS); break;
    case ACT_EVENTS_KIND:
        g_evKind = (g_evKind + 1) % 4;
        DbLoadEventsFilter(g_evKind, g_eventsToday, 7);
        UiSetupPage(PAGE_EVENTS);
        break;
    case ACT_EVENTS_TODAY: {
        g_eventsToday = g_eventsToday ? 0 : 1;
        DbLoadEventsFilter(g_evKind, g_eventsToday, 7);
        UiSetupPage(PAGE_EVENTS);
        break;
    }
    case ACT_MAIN_EXPORT: {
        WCHAR msg[128];
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_MAIN_EXPORT); break; }
        ExportSession(msg, 128);
        BpLog(msg);
        BpSetW(g_status, msg, 512);
        UiRepaintStatus();
        break;
    }
    case ACT_MAIN_INFO:  UiSetupPage(PAGE_INFO); break;
    case ACT_MAIN_DIAG:  DbLoadEvents(64); UiSetupPage(PAGE_DIAG); break;
    case ACT_MAIN_GPS:   UiSetupPage(PAGE_GPS); break;
    case ACT_IMAGE_ZOOM: g_imgZoom = g_imgZoom ? 0 : 1;
        if (g_page == PAGE_IMAGE) UiSetupPage(PAGE_IMAGE); else UiSetupPage(PAGE_GVIEW);
        break;
    case ACT_GPS_INIT: SvcGpsInit(); UiSetupPage(PAGE_GPS); break;
    case ACT_GPS_READ: UiSetupPage(PAGE_GPS); break;
    case ACT_GPS_STOP: SvcGpsStop(); UiSetupPage(PAGE_GPS); break;
    case ACT_GPS_BACK: SvcGpsStop(); UiSetupPage(PAGE_MAIN); break;
    case ACT_USERS_PREV: if (g_userPage > 0) g_userPage--; UiSetupPage(PAGE_USERS); break;
    case ACT_USERS_NEXT: g_userPage++; UiSetupPage(PAGE_USERS); break;
    case ACT_USERS_SEARCH:
        g_kbMode = 3;
        BpSetW(g_kbBuf, g_search, BP_NAME_LEN);
        UiSetupPage(PAGE_KEYBOARD);
        break;
    case ACT_USERS_IMAGES:
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_USERS_IMAGES); break; }
        g_usersMode = 1;
        UiSetupPage(PAGE_USERS);
        break;
    case ACT_DETAIL_EDIT: UiSetupPage(PAGE_EDIT); break;
    case ACT_EDIT_SAVE: {
        if (g_editField >= 0) {
            EditClose(1);
            DbSetUserField(g_selUser, g_fieldCols[g_editField], g_editBuf);
            g_editField = -1;
            BpSetW(g_status, L"saved", 512);
            UiRepaintStatus();
        }
        break;
    }
    case ACT_EDIT_BACK:
        EditClose(0);
        g_editField = -1;
        UiSetupPage(PAGE_DETAIL);
        break;
    case ACT_DETAIL_IMAGES:
        DbLoadGallery(g_selUser);
        g_galleryFrom = 1;
        UiSetupPage(PAGE_GALLERY);
        break;
    case ACT_GALLERY_BACK: UiSetupPage(g_galleryFrom ? PAGE_DETAIL : PAGE_USERS); break;
    case ACT_GVIEW_BACK: UiSetupPage(PAGE_GALLERY); break;
    case ACT_RFID_DATA: UiSetupPage(PAGE_CARDDATA); SvcStartRfidCardData(); break;
    case ACT_CARDW_READ: UiSetupPage(PAGE_CARDWRITE); SvcStartRfidCardData(); break;
    case ACT_CARDW_TEXT:
        g_kbMode = 5;
        BpSetW(g_kbBuf, g_writeText, BP_NAME_LEN);
        UiSetupPage(PAGE_KEYBOARD);
        break;
    case ACT_CARDW_WRITE:
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_CARDW_WRITE); break; }
        if (g_cardBufLen <= 0) { BpSetW(g_fpStatus, L"read card first", 256); UiRepaintStatus(); break; }
        g_confirmKind = 3;
        UiSetupPage(PAGE_CONFIRM);
        break;
    case ACT_CARDW_BACK: UiSetupPage(PAGE_RFID); break;
    case ACT_CARDDATA_READ: SvcStartRfidCardData(); break;
    case ACT_CARDDATA_BACK: UiSetupPage(PAGE_RFID); break;
    case ACT_MAIN_SETTINGS:
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_MAIN_SETTINGS); break; }
        UiSetupPage(PAGE_SETTINGS);
        break;
    case ACT_SET_UNLOCK: {
        WCHAR u[16];
        int v = 120;
        DbGetSetting(L"unlock_sec", u, 16);
        if (u[0]) v = (int)wcstol(u, NULL, 10);
        if (v < 120) v = 120;
        else if (v < 300) v = 300;
        else if (v < 600) v = 600;
        else v = 120;
        BpSetW(u, L"", 16);
        BpAppendDec(u, v, 16);
        DbSetSetting(L"unlock_sec", u);
        UiSetupPage(PAGE_SETTINGS);
        break;
    }
    case ACT_SET_COMPANY: {
        g_kbMode = 2;
        DbGetSetting(L"company", g_kbBuf, BP_NAME_LEN);
        UiSetupPage(PAGE_KEYBOARD);
        break;
    }
    case ACT_SET_CLEAR:
        g_confirmKind = 2;
        UiSetupPage(PAGE_CONFIRM);
        break;
    case ACT_SET_LOCK: AdminLock(); UiSetupPage(PAGE_SETTINGS); break;
    case ACT_SET_BACKUP: {
        SYSTEMTIME st;
        WCHAR dir[96], dst[160], msg[256];
        int ok = 0, tryNo;
        GetLocalTime(&st);
        BpSetW(dir, g_bakDir, 96);
        CreateDirectoryW(dir, NULL);
        BpSetW(dst, dir, 160);
        BpAppend(dst, L"\\bpmgr_", 160);
        BpAppendDec(dst, st.wYear, 160);
        if (st.wMonth < 10) BpAppend(dst, L"0", 160);
        BpAppendDec(dst, st.wMonth, 160);
        if (st.wDay < 10) BpAppend(dst, L"0", 160);
        BpAppendDec(dst, st.wDay, 160);
        BpAppend(dst, L"_", 160);
        BpAppendDec(dst, st.wHour, 160);
        BpAppendDec(dst, st.wMinute, 160);
        BpAppend(dst, L".db", 160);
        for (tryNo = 0; tryNo < 3 && !ok; tryNo++) {
            if (CopyFileW(g_dbPath, dst, FALSE)) ok = 1;
            else Sleep(200);
        }
        BpSetW(msg, ok ? L"backup ok: backup\\" : L"backup FAILED", 256);
        if (ok) { WCHAR *p = dst; WCHAR *name = dst; while (*p) { if (*p == L'\\') name = p + 1; p++; } BpAppend(msg, name, 256); }
        BpSetW(g_status, msg, 512);
        UiRepaintStatus();
        break;
    }
    case ACT_SET_BACK: UiSetupPage(PAGE_MAIN); break;
    case ACT_DETAIL_VERIFY: {
        int f, slot = 0;
        for (f = 0; f < BP_MAX_FINGERS; f++) {
            slot = DbFingerSlot(g_selUser, f);
            if (slot) { g_selFinger = f; break; }
        }
        if (!slot) { BpSetW(g_status, L"no enrolled finger for this user", 512); UiSetupPage(PAGE_DETAIL); break; }
        UiSetupPage(PAGE_VERIFY);
        SvcStartVerify(slot, g_selUser, f);
        break;
    }
    case ACT_VERIFY_CANCEL: SvcCancel(); break;
    case ACT_VERIFY_BACK: if (SvcBusy()) SvcCancel(); UiSetupPage(PAGE_DETAIL); break;
    case ACT_DETAIL_IMAGE: {
        int f, best = -1, bestSlot = -1;
        g_imgPath[0] = 0;
        for (f = 0; f < BP_MAX_FINGERS; f++) {
            int slot = DbFingerSlot(g_selUser, f);
            if (!slot) continue;
            if (slot > bestSlot) {
                WCHAR tmp[160];
                if (DbGetFingerImage(g_selUser, f, tmp, 160)) {
                    bestSlot = slot;
                    best = f;
                    BpSetW(g_imgPath, tmp, 160);
                }
            }
        }
        if (best < 0) {
            const BP_USER *u = DbUserById(g_selUser);
            for (f = 0; f < BP_MAX_FINGERS; f++) {
                WCHAR tmp[160];
                BpSetW(tmp, g_fpDir, 160); BpAppend(tmp, L"\\", 160);
                if (u && u->code[0]) BpAppend(tmp, u->code, 160);
                else BpAppendDec(tmp, g_selUser, 160);
                BpAppend(tmp, L"_", 160);
                BpAppendDec(tmp, f, 160);
                BpAppend(tmp, L".bmp", 160);
                if (GetFileAttributesW(tmp) != 0xFFFFFFFF) {
                    BpSetW(g_imgPath, tmp, 160);
                    best = f;
                }
            }
        }
        g_imgInfo[0] = 0;
        if (best >= 0) {
            BpAppend(g_imgInfo, g_fingerName[best], 96);
            BpAppend(g_imgInfo, L"  ", 96);
            BpAppend(g_imgInfo, g_imgPath[0] ? L"loaded" : L"no file", 96);
        } else BpSetW(g_imgInfo, L"no saved image for this user", 96);
        UiSetupPage(PAGE_IMAGE);
        break;
    }
    case ACT_IMAGE_BACK: UiSetupPage(PAGE_DETAIL); break;
    case ACT_DIAG_BACK: UiSetupPage(PAGE_MAIN); break;
    case ACT_USERS_ADD: {
        WCHAR nm[BP_NAME_LEN];
        int uid;
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_USERS_ADD); break; }
        BpSetW(nm, L"user", BP_NAME_LEN);
        BpAppendDec(nm, g_nextUid, BP_NAME_LEN);
        uid = DbAddUser(nm, AdminCount() == 0 ? ROLE_ADMIN : ROLE_USER);
        BpSetW(g_status, uid ? L"added user id=" : L"add FAILED", 512);
        if (uid) BpAppendDec(g_status, uid, 512);
        UiSetupPage(PAGE_USERS);
        break;
    }
    case ACT_USERS_BACK: UiSetupPage(PAGE_MAIN); break;
    case ACT_DETAIL_RENAME:
        g_kbMode = 0;
        BpSetW(g_kbBuf, L"", BP_NAME_LEN);
        { const BP_USER *u = DbUserById(g_selUser); if (u) BpSetW(g_kbBuf, u->name, BP_NAME_LEN); }
        UiSetupPage(PAGE_KEYBOARD);
        break;
    case ACT_DETAIL_BIND: UiSetupPage(PAGE_BIND); break;
    case ACT_DETAIL_DELETE:
        { const BP_USER *du = DbUserById(g_selUser);
          if (du && du->role == ROLE_ADMIN && AdminCount() <= 1) {
              BpSetW(g_status, L"cannot delete the last admin", 512);
              UiRepaintStatus();
              break;
          } }
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_DETAIL_DELETE); break; }
        UiSetupPage(PAGE_CONFIRM);
        break;
    case ACT_DETAIL_BACK: g_selUser = -1; UiSetupPage(PAGE_USERS); break;
    case ACT_ENROLL_CANCEL: SvcCancel(); BpSetW(g_status, L"cancelled", 512); break;
    case ACT_ENROLL_BACK: if (SvcBusy()) SvcCancel(); UiSetupPage(PAGE_DETAIL); break;
    case ACT_IDENT_RUN: SvcStartIdentify(); break;
    case ACT_IDENT_BACK: if (SvcBusy()) SvcCancel(); UiSetupPage(PAGE_MAIN); break;
    case ACT_RFID_READ: SvcStartRfidRead(0); break;
    case ACT_RFID_BIND: SvcStartRfidRead(g_selUser); break;
    case ACT_RFID_BACK: UiSetupPage(PAGE_MAIN); break;
    case ACT_BIND_READ: SvcStartRfidRead(0); break;
    case ACT_BIND_BACK: UiSetupPage(PAGE_DETAIL); break;
    case ACT_EVENTS_EXPORT: {
        WCHAR msg[128];
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) { UiRequireAdmin(ACT_EVENTS_EXPORT); break; }
        ExportAll(msg, 128);
        BpSetW(g_status, msg, 512);
        UiRepaintStatus();
        break;
    }
    case ACT_EVENTS_BACK: if (SvcBusy()) SvcCancel(); UiSetupPage(PAGE_MAIN); break;
    case ACT_EVENTDETAIL_BACK: UiSetupPage(PAGE_EVENTS); break;
    case ACT_CONFIRM_YES:
        if (g_confirmKind == 3) {
            g_confirmKind = 1;
            UiSetupPage(PAGE_CARDWRITE);
            SvcStartRfidWrite();
        } else if (g_confirmKind == 2) {
            HwFpClearTemplates();
            DbExec(L"DELETE FROM fingers");
            BpSetW(g_status, L"all fingerprints cleared", 512);
            g_confirmKind = 1;
            UiSetupPage(PAGE_SETTINGS);
        } else {
            DeleteSelectedUser();
            UiSetupPage(PAGE_USERS);
        }
        break;
    case ACT_CONFIRM_NO:
        UiSetupPage(g_confirmKind == 2 ? PAGE_SETTINGS : PAGE_DETAIL);
        break;
    case ACT_ADMIN_CANCEL: g_adminModal = 0; AdminLock(); g_pendingAct = 0; UiSetupPage(PAGE_MAIN); break;
    case ACT_ADMIN_BACK: g_adminModal = 0; AdminLock(); g_pendingAct = 0; UiSetupPage(PAGE_MAIN); break;
    case ACT_INFO_BACK: UiSetupPage(PAGE_MAIN); break;
    case ACT_EXIT: if (SvcBusy()) SvcCancel(); DestroyWindow(g_hwnd); break;
    }
}

static int Focusable(int i)
{
    return (i >= 0 && i < g_btnCount && g_btnAction[i] != ACT_NONE) ? 1 : 0;
}

static void FocusMove(int step)
{
    int i = g_focus, n = g_btnCount, guard = 0;
    if (n <= 0) return;
    if (!Focusable(i)) g_focus = 0;
    i = g_focus;
    do {
        i += step;
        if (i < 0) i = n - 1;
        if (i >= n) i = 0;
        guard++;
    } while (!Focusable(i) && guard < n + 2);
    g_focus = i;
}

static int PageBackAct(void)
{
    switch (g_page) {
    case PAGE_USERS: return ACT_USERS_BACK;
    case PAGE_DETAIL: return ACT_DETAIL_BACK;
    case PAGE_ENROLL: return ACT_ENROLL_BACK;
    case PAGE_IDENT: return ACT_IDENT_BACK;
    case PAGE_RFID: return ACT_RFID_BACK;
    case PAGE_BIND: return ACT_BIND_BACK;
    case PAGE_EVENTS: return ACT_EVENTS_BACK;
    case PAGE_KEYBOARD: return ACT_KEY_BASE + 35;
    case PAGE_CONFIRM: return ACT_CONFIRM_NO;
    case PAGE_ADMIN: return ACT_ADMIN_BACK;
    case PAGE_IMAGE: return ACT_IMAGE_BACK;
    case PAGE_DIAG: return ACT_DIAG_BACK;
    case PAGE_SETTINGS: return ACT_SET_BACK;
    case PAGE_VERIFY: return ACT_VERIFY_BACK;
    case PAGE_CARDDATA: return ACT_CARDDATA_BACK;
    case PAGE_INFO: return ACT_INFO_BACK;
    default: return ACT_NONE;
    }
}

static void HandleKey(int vk)
{
    BpLogStep(L"key", vk);
    if (g_adminModal) {
        if (vk == VK_ESCAPE) UiAction(ACT_ADMIN_CANCEL);
        return;
    }
    if (g_edit) {
        if (vk == VK_RETURN) UiAction(ACT_EDIT_SAVE);
        else if (vk == VK_ESCAPE) { EditClose(0); g_editField = -1; }
        return;
    }
    switch (vk) {
    case VK_UP:
        if (g_page == PAGE_EVENTS) {
            if (g_evSel > 0) g_evSel--;
            InvalidateRect(g_hwnd, NULL, FALSE);
            break;
        }
        FocusMove(g_page == PAGE_KEYBOARD ? -6 : -1);
        InvalidateRect(g_hwnd, NULL, FALSE);
        break;
    case VK_DOWN:
        if (g_page == PAGE_EVENTS) {
            if (g_evSel < g_eventCount - 1) g_evSel++;
            InvalidateRect(g_hwnd, NULL, FALSE);
            break;
        }
        FocusMove(g_page == PAGE_KEYBOARD ? 6 : 1);
        InvalidateRect(g_hwnd, NULL, FALSE);
        break;
    case VK_LEFT:
        FocusMove(-1);
        InvalidateRect(g_hwnd, NULL, FALSE);
        break;
    case VK_RIGHT:
    case VK_TAB:
        FocusMove(1);
        InvalidateRect(g_hwnd, NULL, FALSE);
        break;
    case VK_RETURN:
        if (g_page == PAGE_EVENTS) {
            if (g_eventCount > 0) {
                g_evDetail = g_evSel;
                UiSetupPage(PAGE_EVENTDETAIL);
            }
        } else if (Focusable(g_focus)) UiAction(g_btnAction[g_focus]);
        break;
    case VK_ESCAPE: {
        int a = PageBackAct();
        if (a) UiAction(a);
        break;
    }
    case VK_APPS:
        UiSetupPage(PAGE_MAIN);
        break;
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_CREATE:
        g_hwnd = hwnd;
        g_w = GetSystemMetrics(SM_CXSCREEN);
        g_h = GetSystemMetrics(SM_CYSCREEN);
        BpSetW(g_diag, L"screen ", 256);
        BpAppendDec(g_diag, g_w, 256);
        BpAppend(g_diag, L"x", 256);
        BpAppendDec(g_diag, g_h, 256);
        SetTimer(hwnd, 1, 120, NULL);
        BpLog(L"=== bpmgr start ===");
        HwLoadAll();
        BpAppend(g_diag, HwFpDeviceReady() ? L"  MFPS ok" : L"  MFPS missing", 256);
        BpAppend(g_diag, HwRfidAvailable() ? L"  RFID ok" : L"  RFID missing", 256);
        AssetsLoad();
        if (!DbOpen()) {
            BpSetW(g_status, L"DB OPEN FAILED - check SD card", 512);
            BpLog(L"db open FAILED");
        } else {
            int qc = DbQuickCheck();
            if (qc != 0) {
                BpSetW(g_status, L"DB CHECK FAILED - restore backup", 512);
                BpLog(L"db quickcheck not ok");
            }
            DbMigrateUsers();
            DbBackfillImages();
        }
        UiSetupPage(PAGE_MAIN);
        if (!AdminUnlocked() && AdminCount() > 0 && AdminHasFinger()) {
            /* keep locked at startup */
        }
        return 0;

    case WM_TIMER:
        if (g_page == PAGE_GPS && SvcGpsStarted()) {
            static int tick;
            tick++;
            if (tick >= 15) {
                tick = 0;
                SvcGpsRead();
                g_statusDirty = 1;
            }
        }
        if (g_needPaint) {
            g_needPaint = 0;
            g_statusDirty = 0;
            InvalidateRect(hwnd, NULL, FALSE);
        } else if (g_statusDirty) {
            g_statusDirty = 0;
            InvalidateRect(hwnd, &g_statusRc, FALSE);
        }
        return 0;

    case WM_PAINT:
        UiPaint(hwnd);
        return 0;

    case 0x478:
        SvcOnFpMsg((int)wp, (int)lp);
        return 0;

    case WM_KEYDOWN:
        HandleKey((int)wp);
        return 0;

    case WM_LBUTTONDOWN: {
        POINT pt;
        int i;
        pt.x = LOWORD(lp);
        pt.y = HIWORD(lp);
        if (g_adminModal) {
            if (PtInRect(&g_modalCancel, pt)) UiAction(ACT_ADMIN_CANCEL);
            return 0;
        }
        if (g_page == PAGE_EVENTS) {
            int rowH = 22, listTop = 24, idx;
            if (pt.x >= 4 && pt.x <= g_w - 4 && pt.y >= listTop) {
                idx = (pt.y - listTop) / rowH;
                if (idx >= 0 && idx < g_eventCount && pt.y < g_btn[0].top - 6) {
                    g_evSel = idx;
                    g_evDetail = idx;
                    UiSetupPage(PAGE_EVENTDETAIL);
                    return 0;
                }
            }
        }
        for (i = 0; i < g_btnCount; i++) {
            if (PtInRect(&g_btn[i], pt)) break;
        }
        if (i < g_btnCount) UiAction(g_btnAction[i]);
        return 0;
    }

    case WM_DESTROY:
        DbClose();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR cmd, int show)
{
    WNDCLASSW wc;
    HWND hwnd;
    MSG msg;
    HANDLE hMutex;

    BpInitPaths();
    hMutex = CreateMutexW(NULL, FALSE, L"BPMGR_MUTEX");
    if (hMutex && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(NULL, L"bpmgr already running", L"BPMGR", MB_OK);
        return 0;
    }

    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hbrBackground = NULL;
    wc.lpszClassName = L"BPMGRWnd";
    RegisterClassW(&wc);

    hwnd = CreateWindowExW(0, L"BPMGRWnd", L"BPMGR", WS_POPUP | WS_VISIBLE,
                           0, 0, GetSystemMetrics(SM_CXSCREEN),
                           GetSystemMetrics(SM_CYSCREEN), NULL, NULL, hInst, NULL);
    if (!hwnd) {
        MessageBoxW(NULL, L"CreateWindow failed", L"BPMGR", MB_OK);
        return 1;
    }
    ShowWindow(hwnd, SW_SHOW);
    UpdateWindow(hwnd);
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
