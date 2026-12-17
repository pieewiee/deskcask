/* wintool: list or control Wine windows for manual testing.
 *   wintool <output> list
 *   wintool <output> click <title> <x%> <y%>   left click at a percentage of the window size
 *   wintool <output> key <title> <vk-code>     virtual key (13 = Enter)
 *   wintool <output> show <title> <n>          ShowWindow: 3 maximize, 9 restore, 6 minimize
 * Build with zig cc -target x86_64-windows-gnu -O2 -o wintool.exe wintool.c   (./setup.sh shims also builds it) */
#include <windows.h>
#include <stdio.h>
#include <string.h>

static FILE *out; static const char *want; static HWND found;

static BOOL CALLBACK each(HWND h, LPARAM list) {
    char t[256] = "", c[128] = ""; RECT r; DWORD pid = 0;
    if (!IsWindowVisible(h)) return TRUE;
    GetWindowTextA(h, t, sizeof t); GetClassNameA(h, c, sizeof c); GetWindowRect(h, &r); GetWindowThreadProcessId(h, &pid);
    if (list) {  /* Flag windows unresponsive for two seconds */
        DWORD_PTR res; BOOL ok = SendMessageTimeoutA(h, WM_NULL, 0, 0, SMTO_ABORTIFHUNG, 2000, &res) != 0;
        fprintf(out, "%p pid=%lu [%ld,%ld %ldx%ld] %sclass=%s title=%s\n", (void *)h, pid, r.left, r.top, r.right - r.left, r.bottom - r.top, ok ? "" : "HUNG ", c, t);
    }
    else if (!found && r.right - r.left > 50 && (strstr(t, want) || strstr(c, want))) found = h;
    return TRUE;
}

static BOOL CALLBACK each_monitor(HMONITOR m, HDC dc, RECT *r, LPARAM p) {  /* Work area excludes panels */
    MONITORINFO mi = { sizeof mi };
    if (GetMonitorInfoA(m, &mi)) fprintf(out, "monitor [%ld,%ld %ldx%ld] workarea [%ld,%ld %ldx%ld]\n",
        mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
        mi.rcWork.left, mi.rcWork.top, mi.rcWork.right - mi.rcWork.left, mi.rcWork.bottom - mi.rcWork.top);
    return TRUE;
}

int main(int argc, char **argv) {
    if (argc < 3 || !(out = fopen(argv[1], "w"))) return 2;
    if (!strcmp(argv[2], "list")) {
        HDC dc = GetDC(NULL);
        fprintf(out, "screen=%dx%d dpi=%d caption=%d\n", GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN),
                GetDeviceCaps(dc, LOGPIXELSX), GetSystemMetrics(SM_CYCAPTION));
        ReleaseDC(NULL, dc); EnumDisplayMonitors(NULL, NULL, each_monitor, 0); EnumWindows(each, 1); return 0;
    }
    if (argc < 5) return 2;
    want = argv[3]; EnumWindows(each, 0);
    if (!found) { fprintf(out, "No window matching '%s'\n", want); return 1; }
    SetForegroundWindow(found); Sleep(200);
    if (!strcmp(argv[2], "show") && argc >= 5) {  /* 3 = maximize, 9 = restore, 6 = minimize */
        ShowWindow(found, atoi(argv[4])); fprintf(out, "show %d to %p\n", atoi(argv[4]), (void *)found); return 0;
    }
    INPUT in[2] = {0};
    if (!strcmp(argv[2], "click") && argc >= 6) {
        RECT r; GetWindowRect(found, &r);
        int x = r.left + (r.right - r.left) * atoi(argv[4]) / 100, y = r.top + (r.bottom - r.top) * atoi(argv[5]) / 100;
        SetCursorPos(x, y); Sleep(200);
        in[0].type = in[1].type = INPUT_MOUSE; in[0].mi.dwFlags = MOUSEEVENTF_LEFTDOWN; in[1].mi.dwFlags = MOUSEEVENTF_LEFTUP;
        fprintf(out, "click %p at %d,%d\n", (void *)found, x, y);
    } else {
        in[0].type = in[1].type = INPUT_KEYBOARD; in[0].ki.wVk = in[1].ki.wVk = (WORD)atoi(argv[4]); in[1].ki.dwFlags = KEYEVENTF_KEYUP;
        fprintf(out, "key %d to %p\n", atoi(argv[4]), (void *)found);
    }
    SendInput(1, &in[0], sizeof(INPUT)); Sleep(80); SendInput(1, &in[1], sizeof(INPUT));
    return 0;
}
