/* Exercise the repaint helper with a synthetic Outlook layout in our process.
 * No interaction with the user's Outlook windows or message data. */
#define main redraw_main
#include "../tools/outlook-redraw.c"
#undef main
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "test: failed line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

static HWND make(const WCHAR *name, HWND parent, int y, int height)
{
    WNDCLASSW cls = {0};
    cls.hInstance = GetModuleHandleW(NULL);
    cls.lpfnWndProc = DefWindowProcW;
    cls.hbrBackground = GetStockObject(DKGRAY_BRUSH);
    cls.lpszClassName = name;
    CHECK(RegisterClassW(&cls));
    HWND window = CreateWindowExW(parent ? 0 : WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        name, L"", parent ? WS_CHILD | WS_VISIBLE : WS_POPUP,
        parent ? 0 : -3000, y, 397, height, parent, NULL, cls.hInstance, NULL);
    CHECK(window);
    return window;
}

int main(void)
{
    target = GetCurrentProcessId();
    HWND root = make(L"rctrl_renwnd32", NULL, -3000, 300);
    HWND frame = make(L"AfxWndW", root, 0, 97);
    HWND host = make(L"NetUINativeHWNDHost", frame, 0, 97);
    HWND ui = make(L"NetUIHWND", host, 0, 97);
    HWND grid = make(L"OutlookGrid", root, 97, 203);
    CHECK(!list_header(root));
    CHECK(SetLayeredWindowAttributes(root, 0, 0, LWA_ALPHA));
    ShowWindow(root, SW_SHOWNOACTIVATE);
    CHECK(list_header(root) == ui);
    HDC dc = GetDC(ui);
    RECT full = {0, 0, 397, 97}, band = {0, 43, 397, 97};
    HBRUSH dark = CreateSolidBrush(RGB(37,37,37));
    CHECK(FillRect(dc, &full, dark));
    CHECK(!black_band(dc, 397, 97));
    CHECK(FillRect(dc, &band, GetStockObject(BLACK_BRUSH)));
    CHECK(black_band(dc, 397, 97));
    CHECK(!black_band(dc, 397, 32));
    ReleaseDC(ui, dc);
    ValidateRect(ui, NULL);
    ValidateRect(grid, NULL);
    probe_headers();
    CHECK(checked == 1 && repaired == 1);
    CHECK(GetUpdateRect(ui, NULL, FALSE));
    CHECK(!GetUpdateRect(grid, NULL, FALSE));
    probe_headers();
    probe_headers();
    CHECK(repaired == 2 && checked == 2);
    CHECK(UpdateWindow(ui));
    dc = GetDC(ui);
    CHECK(!black_band(dc, 397, 97));
    ReleaseDC(ui, dc);
    ShowWindow(grid, SW_HIDE);
    CHECK(!list_header(root));
    DeleteObject(dark);
    DestroyWindow(root);
    puts("test: header detection, scoped repaint and retry limit passed");
    return 0;
}
