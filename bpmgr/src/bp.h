#ifndef BP_H
#define BP_H

#define UNICODE
#define _UNICODE
#include <windows.h>

/* ---------- paths ---------- */
#define BP_DB_PATH  L"\\SDMemory\\tool\\bpmgr.db"
#define BP_LOG_PATH L"\\SDMemory\\tool\\bpmgr.log"
#define BP_FP_DIR   L"\\SDMemory\\tool\\fp"
#define BP_TPL_DIR  L"\\SDMemory\\tool\\tpl"
#define BP_EXP_DIR  L"\\SDMemory\\tool\\export"

/* ---------- limits ---------- */
#define BP_MAX_USERS 128
#define BP_MAX_FINGERS 10
#define BP_MAX_BUTTONS 40
#define BP_NAME_LEN 24
#define BP_MAX_EVENTS 64

/* ---------- roles ---------- */
#define ROLE_USER 0
#define ROLE_ADMIN 1
#define ROLE_OPERATOR 2

/* ---------- pages ---------- */
enum {
    PAGE_MAIN = 0,
    PAGE_USERS,
    PAGE_DETAIL,
    PAGE_ENROLL,
    PAGE_IDENT,
    PAGE_RFID,
    PAGE_BIND,
    PAGE_EVENTS,
    PAGE_KEYBOARD,
    PAGE_SETTINGS,
    PAGE_CONFIRM,
    PAGE_ADMIN,
    PAGE_IMAGE,
    PAGE_DIAG,
    PAGE_VERIFY,
    PAGE_CARDDATA,
    PAGE_GALLERY,
    PAGE_GVIEW,
    PAGE_EDIT,
    PAGE_EVENTDETAIL,
    PAGE_GPS,
    PAGE_CARDWRITE,
    PAGE_INFO,
    PAGE_COUNT
};

/* ---------- actions ---------- */
enum {
    ACT_NONE = 0,
    ACT_MAIN_IDENT = 1, ACT_MAIN_USERS, ACT_MAIN_RFID, ACT_MAIN_EVENTS, ACT_MAIN_GPS,
    ACT_MAIN_EXPORT, ACT_MAIN_DIAG, ACT_MAIN_SETTINGS, ACT_MAIN_INFO, ACT_EXIT,
    ACT_USERS_ADD = 20, ACT_USERS_BACK, ACT_USERS_PREV, ACT_USERS_NEXT,
    ACT_USERS_SEL_BASE = 40,
    ACT_DETAIL_FINGER_BASE = 60,
    ACT_DETAIL_RENAME = 80, ACT_DETAIL_DELETE, ACT_DETAIL_BIND, ACT_DETAIL_BACK,
    ACT_ENROLL_CANCEL = 110, ACT_ENROLL_BACK,
    ACT_IDENT_RUN = 120, ACT_IDENT_BACK,
    ACT_RFID_READ = 140, ACT_RFID_BIND, ACT_RFID_BACK,
    ACT_BIND_READ = 150, ACT_BIND_BACK,
    ACT_EVENTS_EXPORT = 160, ACT_EVENTS_BACK, ACT_EVENTS_TODAY, ACT_EVENTDETAIL_BACK, ACT_EVENTS_KIND,
    ACT_KEY_BASE = 200,
    ACT_CONFIRM_YES = 300, ACT_CONFIRM_NO,
    ACT_ADMIN_CANCEL = 310, ACT_ADMIN_BACK,
    ACT_DETAIL_IMAGE = 320, ACT_IMAGE_BACK, ACT_DIAG_BACK,
    ACT_DETAIL_VERIFY = 330,
    ACT_SET_UNLOCK = 340, ACT_SET_COMPANY, ACT_SET_CLEAR, ACT_SET_LOCK, ACT_SET_BACKUP, ACT_SET_BACK,
    ACT_VERIFY_CANCEL = 350, ACT_VERIFY_BACK,
    ACT_RFID_DATA = 360, ACT_CARDDATA_READ, ACT_CARDDATA_BACK,
    ACT_USERS_IMAGES = 370, ACT_USERS_SEARCH = 371, ACT_DETAIL_IMAGES = 372, ACT_DETAIL_EDIT = 373,
    ACT_EDIT_FIELD_BASE = 410, ACT_EDIT_SAVE = 420, ACT_EDIT_BACK = 421,
    ACT_GALLERY_BASE = 380, ACT_GALLERY_BACK = 430, ACT_GVIEW_BACK = 431,
    ACT_IMAGE_ZOOM = 440,
    ACT_GPS_INIT = 450, ACT_GPS_READ, ACT_GPS_STOP, ACT_GPS_BACK,
    ACT_CARDW_READ = 460, ACT_CARDW_TEXT, ACT_CARDW_WRITE, ACT_CARDW_BACK,
    ACT_INFO_BACK = 400
};

/* ---------- model ---------- */
typedef struct {
    int uid;
    WCHAR name[BP_NAME_LEN];
    WCHAR code[12];
    WCHAR idno[24];
    WCHAR dept[24];
    WCHAR phone[20];
    int role;
} BP_USER;

typedef struct { int uid; WCHAR name[BP_NAME_LEN]; int finger; WCHAR path[160]; } BP_GAL_ITEM;
extern BP_GAL_ITEM g_gal[32];

typedef struct {
    int id;
    int uid;
    int kind;
    int finger;
    int score;
    WCHAR ts[20];
} BP_EVENT;

extern BP_USER g_users[BP_MAX_USERS];
extern int g_userCount;
extern int g_selUser;
extern int g_selFinger;
extern int g_nextUid;
extern BP_EVENT g_events[BP_MAX_EVENTS];
extern int g_eventCount;

extern int g_page;
extern int g_w, g_h;
extern HWND g_hwnd;

/* ---------- util.c ---------- */
void BpSetW(WCHAR *d, const WCHAR *s, int max);
void BpAppend(WCHAR *d, const WCHAR *s, int max);
void BpAppendDec(WCHAR *d, int v, int max);
void BpAppendHex(WCHAR *d, unsigned int v, int digits, int max);
void BpLog(const WCHAR *s);
void BpLogStep(const WCHAR *name, int v);
int  BpWriteFileAtomic(const WCHAR *path, const void *data, DWORD size);

/* ---------- db.c ---------- */
typedef void (*DbRowFn)(void *ctx, int ncol, const WCHAR **cols);
int  DbForEach(const WCHAR *sql, DbRowFn fn, void *ctx);
int  DbOpen(void);
int  DbQuickCheck(void);
void DbClose(void);
int  DbExec(const WCHAR *sql);
void DbLoadUsers(void);
int  DbAddUser(const WCHAR *name, int role);
void DbRenameUser(int uid, const WCHAR *name);
void DbDeleteUser(int uid);
int  DbFingerSlot(int uid, int finger);
int  DbNextSlot(void);
void DbSetFinger(int uid, int finger, int slot);
void DbDelFinger(int uid, int finger);
void DbSetFingerImage(int uid, int finger, const WCHAR *path, int quality);
void DbBackfillImages(void);
void DbLoadGallery(int uidFilter);
void DbMigrateUsers(void);
void DbSetUserField(int uid, const WCHAR *field, const WCHAR *val);
int  DbFingerImageCount(int uid);
int  DbGetFingerImage(int uid, int finger, WCHAR *out, int max);
int  HwFpDrawImage(void *hdc, int x, int y);
extern int g_galCount;
void DbAddEvent(int kind, int uid, int finger, int slot, int score);
void DbLoadEvents(int limit);
void DbLoadEventsToday(int limit);
void DbLoadEventsFilter(int kind, int onlyToday, int limit);
void SvcGpsInit(void);
void SvcGpsStop(void);
const WCHAR *SvcGpsRead(void);
int SvcGpsStarted(void);
void SvcStartRfidWrite(void);
extern unsigned char g_cardBuf[0x440];
extern int g_cardBufLen;
extern WCHAR g_writeText[48];
void DbLookupSlot(int slot, int *uid, int *finger);
int  DbBindCard(int uid, const WCHAR *card);
int  DbCardOwner(const WCHAR *card);
void DbUnbindCard(int uid);
void DbGetCard(int uid, WCHAR *out, int max);
void DbSetSetting(const WCHAR *key, const WCHAR *val);
void DbGetSetting(const WCHAR *key, WCHAR *out, int max);
const BP_USER *DbUserById(int uid);

/* ---------- hw.c ---------- */
int  HwLoadAll(void);
int  HwFpOpen(void);
void HwFpClose(void);
void HwPowerFps(int on);
void HwPowerRfid(int on);
int  HwFpEnroll(int slot);
int  HwFpVerify(int slot);
int  HwFpIdentify(void);
int  HwFpDeleteTemplate(int slot);
int  HwFpGetRaw(unsigned char *buf, int *len);
int  HwFpGetTplByEnl(unsigned char *buf, int *len);
int  HwFpDeviceReady(void);
int  HwFpClearTemplates(void);
int  HwFpTplCount(int *count);
int  HwRfidReadUid(unsigned char *uid);
int  HwRfidReadCard(unsigned char *uid, unsigned char *buf, int len);
int  HwRfidWriteCard(unsigned char *uid, unsigned char *buf, int len);
int  HwRfidAvailable(void);

/* ---------- svc.c ---------- */
extern volatile int g_fpBusy;
extern int g_fpMode;
extern WCHAR g_fpStatus[256];
extern unsigned char g_raw[0x8000];
extern int g_rawLen;
extern unsigned char g_raw8[15200];
extern int g_raw8Len;
extern WCHAR g_imgInfo[96];

void SvcStartEnroll(int slot, int uid, int finger);
void SvcStartVerify(int slot, int uid, int finger);
void SvcStartIdentify(void);
void SvcStartAdmin(void);
void SvcStartRfidRead(int bindUid);
void SvcStartRfidCardData(void);
extern WCHAR g_cardText[256];
extern WCHAR g_rfidText[40];
void SvcCancel(void);
void SvcOnFpMsg(int code, int parm);
int  SvcBusy(void);
int  SvcSaveBmp(int uid, int finger);
const WCHAR *SvcStatus(void);

/* ---------- assets.c ---------- */
void AssetsLoad(void);
void AssetsDrawAbout(HDC hdc, int top);
void AssetsDrawCompany(HDC hdc, int top);
void AssetsDrawFinger(HDC hdc, int top);
void AssetsDrawRfid(HDC hdc, int top);
void AssetsDrawKeypad(HDC hdc, int top);
void AssetsDrawIcon(HDC hdc, int idx, int x, int y);
int  AssetsDrawFile(HDC hdc, const WCHAR *path, int x, int y);
int  AssetsDrawBmpFile(HDC hdc, const WCHAR *path, int x, int y);
int  AssetsDrawBmpScaled(HDC hdc, const WCHAR *path, int x, int y, int dw, int dh);

/* ---------- admin.c ---------- */
int  AdminUnlocked(void);
void AdminLock(void);
void AdminGrant(void);
int  AdminCount(void);
int  AdminHasFinger(void);

/* ---------- export.c ---------- */
int  ExportAll(WCHAR *result, int max);
int  ExportSession(WCHAR *result, int max);

/* ---------- ui (main.c) ---------- */
void UiSetupPage(int page);
void UiPaint(HWND hwnd);
void UiAction(int act);
void UiRepaintAll(void);
void UiRepaintStatus(void);
void UiRequireAdmin(int pendingAction);
void UiAdminModalClose(void);

/* ---------- finger names ---------- */
extern const WCHAR *g_fingerName[BP_MAX_FINGERS];

typedef struct { BITMAPINFOHEADER bmiHeader; RGBQUAD bmiColors[256]; } BP_BITMAPINFO;


/* ---------- runtime paths (relative to exe dir) ---------- */
extern WCHAR g_baseDir[180];
extern WCHAR g_dbPath[220];
extern WCHAR g_logPath[220];
extern WCHAR g_fpDir[220];
extern WCHAR g_tplDir[220];
extern WCHAR g_expDir[220];
extern WCHAR g_bakDir[220];
void BpInitPaths(void);
void BpJoin(WCHAR *out, int max, const WCHAR *rel);

#endif