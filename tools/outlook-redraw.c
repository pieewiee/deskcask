/* Coalesce Outlook layout events and repair missed NetUI header paints. */
#define UNICODE
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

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
    if (!outlook(h) || !IsWindowVisible(h) || (once && IsIconic(h))) return TRUE;
    if (!once) {
        GetWindowThreadProcessId(h, &target);
        pending = h;
        return FALSE;
    }
    if (RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN)) paints++;
    return TRUE;
}

/* The Focused/Other tabs and the band below them share one NetUI surface.
 * Wine can leave the band completely black without emitting a WinEvent.
 * Only inspect a few points inside that control, never the mail grid. */
static BOOL black_band(HDC dc, int width, int height)
{
    if (width < 96 || height < 48) return FALSE;
    for (int y = 5; y <= 7; y++)
        for (int x = 1; x <= 5; x++)
            if (GetPixel(dc, width * x / 6, height * y / 8) != RGB(0,0,0))
                return FALSE;
    return TRUE;
}

static HWND list_header(HWND root)
{
    HWND grid = FindWindowExW(root, NULL, L"OutlookGrid", NULL);
    RECT g, r;
    if (!grid || !IsWindowVisible(grid) || !GetWindowRect(grid, &g)) return NULL;
    HWND frame = NULL;
    while ((frame = FindWindowExW(root, frame, L"AfxWndW", NULL))) {
        if (!IsWindowVisible(frame) || !GetWindowRect(frame, &r) ||
            labs(r.bottom - g.top) > 2 || labs(r.left - g.left) > 2 ||
            labs(r.right - g.right) > 2) continue;
        HWND host = FindWindowExW(frame, NULL, L"NetUINativeHWNDHost", NULL);
        HWND ui = host ? FindWindowExW(host, NULL, L"NetUIHWND", NULL) : NULL;
        if (ui && IsWindowVisible(ui)) return ui;
    }
    return NULL;
}

static unsigned checked, repaired;
static BOOL CALLBACK check_header(HWND root, LPARAM unused)
{
    if (!outlook(root) || !IsWindowVisible(root) || IsIconic(root)) return TRUE;
    HWND ui = list_header(root);
    RECT r;
    if (!ui || !GetClientRect(ui, &r)) return TRUE;
    HDC dc = GetDC(ui);
    if (!dc) return TRUE;
    BOOL black = black_band(dc, r.right, r.bottom);
    ReleaseDC(ui, dc);
    checked++;
    if (black && RedrawWindow(ui, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN))
        repaired++;
    return TRUE;
}

static void probe_headers(void)
{
    /* A deliberately black theme or a stuck renderer must not cause a paint loop. */
    static unsigned consecutive;
    static ULONGLONG resume;
    ULONGLONG now = GetTickCount64();
    if (now < resume) return;
    unsigned before = repaired;
    EnumWindows(check_header, 0);
    if (before == repaired) consecutive = 0;
    else if (++consecutive >= 2) {
        resume = now + 15000;
        consecutive = 0;
    }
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
    if (argc == 2 && !lstrcmpA(argv[1], "check")) {
        probe_headers();
        printf("Outlook headers checked: %u, redraws requested: %u\n", checked, repaired);
        return checked ? 0 : 1;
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
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, target);
    if (!process) return 5;
    const DWORD events[] = {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND,
        EVENT_OBJECT_SHOW, EVENT_OBJECT_FOCUS, EVENT_OBJECT_SELECTION,
        EVENT_OBJECT_LOCATIONCHANGE};
    for (unsigned i = 0; i < sizeof events / sizeof *events; i++)
        if (!SetWinEventHook(events[i], events[i], NULL, on_event, target, 0,
                             WINEVENT_OUTOFCONTEXT)) return 6;
    UINT_PTR probe = SetTimer(NULL, 0, 750, NULL);
    if (!probe) return 7;
    schedule(pending);
    MSG msg;
    while (MsgWaitForMultipleObjects(1, &process, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            if (msg.message == WM_TIMER && msg.wParam == probe) {
                probe_headers();
                continue;
            }
            if (msg.message == WM_TIMER && timer && msg.wParam == timer) {
                KillTimer(NULL, timer);
                timer = 0;
                if (outlook(pending) && IsWindowVisible(pending) && !IsIconic(pending) &&
                    RedrawWindow(pending, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN)) paints++;
            }
            DispatchMessageW(&msg);
        }
    }
    DWORD status;
    if (GetExitCodeProcess(process, &status) && status != STILL_ACTIVE)
        printf("Outlook exit status: 0x%08lx\n", status);
    CloseHandle(process);
    printf("Outlook redraws: %u, header redraws: %u\n", paints, repaired);
    return 0;
}
