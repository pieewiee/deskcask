/* Redraw Outlook after its layout settles. No input simulation or background timer. */
#define UNICODE
#include <windows.h>
#include <stdio.h>

static DWORD target;
static HWND pending;
static UINT_PTR timer;
static unsigned paints;

static BOOL outlook(HWND h)
{
    WCHAR name[64];
    DWORD pid;
    if (!GetWindowThreadProcessId(h, &pid) || (target && pid != target)) return FALSE;
    return GetClassNameW(h, name, 64) && !lstrcmpiW(name, L"rctrl_renwnd32");
}

static BOOL CALLBACK find_window(HWND h, LPARAM once)
{
    if (!outlook(h) || !IsWindowVisible(h) || IsIconic(h)) return TRUE;
    if (!once) {
        GetWindowThreadProcessId(h, &target);
        pending = h;
        return FALSE;
    }
    if (RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN)) paints++;
    return TRUE;
}

static void schedule(HWND h)
{
    pending = h;
    if (timer) KillTimer(NULL, timer);
    timer = SetTimer(NULL, 0, 180, NULL);
}

static void CALLBACK on_event(HWINEVENTHOOK hook, DWORD event, HWND h, LONG object,
                              LONG child, DWORD thread, DWORD time)
{
    if (!h || (event == EVENT_OBJECT_LOCATIONCHANGE && object != OBJID_WINDOW)) return;
    HWND root = GetAncestor(h, GA_ROOT);
    if (!outlook(root)) return;
    if (event == EVENT_OBJECT_LOCATIONCHANGE && h != root) return;
    schedule(root);
}

int main(int argc, char **argv)
{
    if (argc == 1) {
        EnumWindows(find_window, TRUE);
        printf("Outlook redraw: %u\n", paints);
        return paints ? 0 : 1;
    }
    if (argc != 2 || lstrcmpA(argv[1], "watch")) return 2;
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\MS365OutlookRedraw");
    if (!mutex) return 3;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    for (int i = 0; i < 80 && !target; i++) {
        EnumWindows(find_window, FALSE);
        if (!target) Sleep(500);
    }
    if (!target) return 4;
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, target);
    if (!process) return 5;
    const DWORD events[] = {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND,
        EVENT_OBJECT_SHOW, EVENT_OBJECT_FOCUS, EVENT_OBJECT_SELECTION,
        EVENT_OBJECT_LOCATIONCHANGE};
    for (unsigned i = 0; i < sizeof events / sizeof *events; i++)
        if (!SetWinEventHook(events[i], events[i], NULL, on_event, target, 0,
                             WINEVENT_OUTOFCONTEXT)) return 6;
    schedule(pending);
    MSG msg;
    while (MsgWaitForMultipleObjects(1, &process, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            if (msg.message == WM_TIMER && timer && msg.wParam == timer) {
                KillTimer(NULL, timer);
                timer = 0;
                if (outlook(pending) && IsWindowVisible(pending) && !IsIconic(pending) &&
                    RedrawWindow(pending, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN)) paints++;
            }
            DispatchMessageW(&msg);
        }
    }
    printf("Outlook redraws: %u\n", paints);
    return 0;
}
