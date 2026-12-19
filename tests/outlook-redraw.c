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
    CHECK(RegisterClassW(&cls) || GetLastError()==ERROR_CLASS_ALREADY_EXISTS);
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
    CHECK(MoveWindow(root,-3000,-3000,700,300,FALSE));
    CHECK(MoveWindow(frame,260,0,397,97,FALSE));
    CHECK(MoveWindow(grid,260,97,397,203,FALSE));
    HWND left=make(L"NetUINativeHWNDHost",root,0,300);
    HWND tree=make(L"NetUIHWND",left,0,300);
    CHECK(MoveWindow(left,0,0,230,300,FALSE));
    CHECK(MoveWindow(tree,0,0,230,300,FALSE));
    RECT pane={0,0,230,300}, row={38,95,156,118};
    dc=GetDC(tree);
    CHECK(FillRect(dc,&pane,dark));
    CHECK(!black_box(tree));
    CHECK(FillRect(dc,&row,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(tree,dc);
    CHECK(black_box(tree));
    ValidateRect(root,NULL);
    ValidateRect(grid,NULL);
    ValidateRect(tree,NULL);
    probe_headers();
    CHECK(side_checked==1 && side_repaired==1);
    CHECK(GetUpdateRect(tree,NULL,FALSE));
    CHECK(!GetUpdateRect(grid,NULL,FALSE));
    CHECK(!GetUpdateRect(root,NULL,FALSE));
    on_event(NULL,EVENT_OBJECT_FOCUS,grid,OBJID_CLIENT,0,0,0);
    on_event(NULL,EVENT_OBJECT_SELECTION,root,OBJID_WINDOW,0,0,0);
    on_event(NULL,EVENT_OBJECT_SHOW,grid,OBJID_WINDOW,0,0,0);
    CHECK(!timer);
    probe_headers();
    probe_headers();
    CHECK(side_checked==2 && side_repaired==2);
    ValidateRect(tree,NULL);
    ValidateRect(root,NULL);
    on_event(NULL,EVENT_SYSTEM_MINIMIZEEND,root,OBJID_WINDOW,0,0,0);
    CHECK(timer && !restore_pass);
    probe_headers();
    CHECK(side_checked==2);
    check_restore();
    CHECK(timer && restore_pass==1 && side_repaired==3);
    check_restore();
    check_restore();
    CHECK(!timer && restore_pass==3 && !GetUpdateRect(root,NULL,FALSE));
    ShowWindow(grid, SW_HIDE);
    CHECK(!list_header(root));
    HWND reader=make(L"rctrl_renwnd32",root,0,300);
    HWND panel=make(L"AfxWndW",reader,0,300);
    HWND view=make(L"AfxWndW",panel,0,300);
    HWND dialog=make(L"#32770",view,0,300);
    HWND bandhost=make(L"rctrl_renwnd32",dialog,0,47);
    HWND striphost=make(L"NetUINativeHWNDHost",bandhost,0,47);
    HWND strip=make(L"NetUIHWND",striphost,0,47);
    CHECK(attachment_bar(root)==strip);
    dc=GetDC(strip);
    RECT striprect={0,0,397,47};
    CHECK(FillRect(dc,&striprect,dark));
    CHECK(!black_surface(strip));
    CHECK(FillRect(dc,&striprect,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(strip,dc);
    CHECK(black_surface(strip));
    check_pane(strip,ATTACHMENT);
    CHECK(details_repaired==1);
    MSG msg;
    CHECK(PeekMessageW(&msg,strip,WM_MOUSEMOVE,WM_MOUSEMOVE,PM_REMOVE));
    CHECK(PeekMessageW(&msg,strip,WM_MOUSELEAVE,WM_MOUSELEAVE,PM_REMOVE));
    CHECK(!PeekMessageW(&msg,strip,WM_LBUTTONDOWN,WM_LBUTTONUP,PM_REMOVE));
    ShowWindow(strip,SW_HIDE);
    CHECK(!attachment_bar(root));
    HWND dock=make(L"MsoCommandBarDock",root,0,98);
    HWND cmd=make(L"MsoCommandBar",dock,0,98);
    HWND work=make(L"MsoWorkPane",cmd,0,98);
    HWND paneui=make(L"NUIPane",work,0,98);
    HWND ribbonui=make(L"NetUIHWND",paneui,0,98);
    CHECK(ribbon(root)==ribbonui);
    dc=GetDC(ribbonui);
    CHECK(FillRect(dc,&full,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(ribbonui,dc);
    ValidateRect(root,NULL);
    check_pane(ribbonui,RIBBON);
    CHECK(details_repaired==2 && GetUpdateRect(root,NULL,FALSE));
    HWND word = make(L"_WwB", root, 0, 180);
    HWND editor = make(L"_WwG", word, 0, 180);
    InvalidateRect(word, NULL, FALSE);
    InvalidateRect(editor, NULL, FALSE);
    CHECK(!editor_stalled(root, editor, 1000));
    CHECK(!editor_stalled(root, editor, 1050));
    CHECK(!editor_stalled(root, editor, 1750));
    ValidateRect(editor, NULL);
    InvalidateRect(editor, &row, FALSE);
    CHECK(!editor_stalled(root, editor, 2500));
    InvalidateRect(editor, NULL, FALSE);
    CHECK(!editor_stalled(root, editor, 3250));
    CHECK(!editor_stalled(root, editor, 4000));
    CHECK(editor_stalled(root, editor, 4750));
    CHECK(!editor_stalled(root, editor, 5500));
    CHECK(!editor_stalled(root, editor, 6250));
    CHECK(!editor_stalled(root, editor, 7000));
    DeleteObject(dark);
    DestroyWindow(root);
    puts("test: header, folder box, attachment bar, ribbon, scoped updates, selection, editor stalls and retry limit passed");
    return 0;
}
