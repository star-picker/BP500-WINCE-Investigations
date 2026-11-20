#include "bp.h"

static DWORD g_adminUntil;

int AdminUnlocked(void)
{
    return (g_adminUntil != 0 && GetTickCount() < g_adminUntil) ? 1 : 0;
}

void AdminGrant(void)
{
    g_adminUntil = GetTickCount() + 120000;
    BpLog(L"admin unlocked 120s");
}

void AdminLock(void)
{
    g_adminUntil = 0;
}

int AdminCount(void)
{
    int i, n = 0;
    for (i = 0; i < g_userCount; i++)
        if (g_users[i].role == ROLE_ADMIN) n++;
    return n;
}

int AdminHasFinger(void)
{
    int i, f;
    for (i = 0; i < g_userCount; i++) {
        if (g_users[i].role != ROLE_ADMIN) continue;
        for (f = 0; f < BP_MAX_FINGERS; f++) {
            if (DbFingerSlot(g_users[i].uid, f)) return 1;
        }
    }
    return 0;
}
