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

static int position, page=100;
static LRESULT CALLBACK scroll_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp)
{
    if (msg!=SBM_GETSCROLLINFO) return DefWindowProcW(h,msg,wp,lp);
    SCROLLINFO *si=(SCROLLINFO *)lp;
    si->nMax=999;
    si->nPage=page;
    si->nPos=position;
    return TRUE;
}

static unsigned told;
static LPARAM told_size;
static LRESULT CALLBACK display_proc(HWND h,UINT msg,WPARAM wp,LPARAM lp)
{
    if (msg==WM_DISPLAYCHANGE) { told++; told_size=lp; }
    return DefWindowProcW(h,msg,wp,lp);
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
    CHECK(repairs[HEADER] == 2 && !repairs[RAIL] && !repairs[DRAFT]);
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
    CHECK(!restores);
    probe_headers();
    probe_headers();
    CHECK(side_checked==2 && side_repaired==2);
    ValidateRect(tree,NULL);
    ValidateRect(root,NULL);
    on_event(NULL,EVENT_SYSTEM_MINIMIZEEND,root,OBJID_WINDOW,0,0,0);
    CHECK(restores && restores->root==root && !restores->pass);
    ULONGLONG due=restores->due;
    /* A second window must not cancel the mail list's restore delay. */
    HWND second=make(L"rctrl_renwnd32",NULL,-3000,300);
    CHECK(SetLayeredWindowAttributes(second,0,0,LWA_ALPHA));
    ShowWindow(second,SW_SHOWNOACTIVATE);
    on_event(NULL,EVENT_OBJECT_SHOW,second,OBJID_WINDOW,0,0,0);
    probe_headers();
    CHECK(side_checked==2);
    CHECK(*restore_for(root) && *restore_for(second));
    /* Advance the two deadlines independently of test-machine speed. */
    (*restore_for(second))->due=due-200;
    check_restores(due-200);
    CHECK((*restore_for(second))->pass==1 && (*restore_for(root))->pass==0);
    CHECK(side_checked==2);
    check_restores(due);
    CHECK((*restore_for(root))->pass==1 && side_repaired==3);
    ShowWindow(second,SW_HIDE);
    on_event(NULL,EVENT_OBJECT_HIDE,second,OBJID_WINDOW,0,0,0);
    CHECK(!*restore_for(second) && *restore_for(root));
    DestroyWindow(second);
    check_restores(due+350);
    check_restores(due+700);
    CHECK(!restores && !GetUpdateRect(root,NULL,FALSE));
    ShowWindow(grid, SW_HIDE);
    CHECK(!list_header(root));
    HWND reading_pane=make(L"rctrl_renwnd32",root,0,300);
    HWND panel=make(L"AfxWndW",reading_pane,0,300);
    HWND view=make(L"AfxWndW",panel,0,300);
    HWND dialog=make(L"#32770",view,0,300);
    /* Outlook keeps a hidden view ahead of the visible one after switching
     * between a message and an inline reply. */
    HWND cached=make(L"AfxWndW",panel,0,300);
    HWND stale=make(L"#32770",cached,0,300);
    ShowWindow(cached,SW_HIDE);
    CHECK(SetWindowPos(cached,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE));
    CHECK(FindWindowExW(panel,NULL,L"AfxWndW",NULL)==cached);
    CHECK(!IsWindowVisible(stale) && IsWindowVisible(dialog));
    CHECK(message_dialog(root)==dialog);
    DestroyWindow(cached);
    HWND bandhost=make(L"rctrl_renwnd32",dialog,0,47);
    HWND striphost=make(L"NetUINativeHWNDHost",bandhost,0,47);
    HWND strip=make(L"NetUIHWND",striphost,0,47);
    HWND old_host=make(L"NetUINativeHWNDHost",bandhost,0,47);
    ShowWindow(old_host,SW_HIDE);
    CHECK(SetWindowPos(old_host,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE));
    CHECK(attachment_bar(message_dialog(root))==strip);
    DestroyWindow(old_host);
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
    CHECK(!attachment_bar(message_dialog(root)));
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
    HWND calendar=make(L"AfxWndW",dialog,50,158);
    HWND day=make(L"DayViewWnd",calendar,0,158);
    CHECK(meeting_preview(message_dialog(root))==day);
    CHECK(!meeting_preview(NULL));
    dc=GetDC(day);
    RECT preview={0,0,397,158};
    CHECK(FillRect(dc,&preview,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(day,dc);
    ValidateRect(root,NULL);
    ValidateRect(day,NULL);
    check_pane(day,MEETING);
    CHECK(details_repaired==3 && GetUpdateRect(day,NULL,FALSE));
    CHECK(!GetUpdateRect(root,NULL,FALSE));
    CHECK(UpdateWindow(day) && !black_surface(day));
    check_pane(day,MEETING);
    CHECK(details_repaired==3);
    ShowWindow(grid,SW_SHOWNOACTIVATE);
    dc=GetDC(day);
    RECT line={0,65,397,66}, block={16,80,137,123};
    CHECK(FillRect(dc,&preview,dark));
    CHECK(FillRect(dc,&line,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(day,dc);
    CHECK(!black_box(day));
    on_event(NULL,EVENT_OBJECT_SHOW,day,OBJID_WINDOW,0,0,0);
    CHECK(preview_timer && preview_ticks==40 && !restores);
    for (int i=0;i<4;i++) check_new_preview();
    CHECK(preview_ticks==36 && details_repaired==3);
    dc=GetDC(day);
    CHECK(FillRect(dc,&block,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(day,dc);
    CHECK(!black_surface(day) && black_box(day));
    ValidateRect(day,NULL);
    ValidateRect(root,NULL);
    check_new_preview();
    CHECK(preview_ticks==35 && details_repaired==4 && GetUpdateRect(day,NULL,FALSE));
    CHECK(UpdateWindow(day) && !black_box(day));
    for (int i=0;i<35;i++) check_new_preview();
    CHECK(!preview_timer && !preview_ticks && details_repaired==4 && !GetUpdateRect(root,NULL,FALSE));
    ShowWindow(day,SW_HIDE);
    CHECK(!meeting_preview(dialog));
    HWND message=make(L"AfxWndA",dialog,0,180);
    HWND document=make(L"_WwB",message,0,180);
    HWND body=make(L"_WwG",document,0,180);
    HWND scroll=make(L"NUIScrollbar",document,0,180);
    SetWindowLongPtrW(scroll,GWLP_WNDPROC,(LONG_PTR)scroll_proc);
    track_reader(root,message_dialog(root));
    CHECK(reader.bar==scroll && reader.body==body);
    ValidateRect(body,NULL);
    ValidateRect(grid,NULL);
    CHECK(!refresh_scroll());
    for (int i=0;i<10;i++) {
        position=i%2 ? 0 : 160;
        CHECK(refresh_scroll() && GetUpdateRect(body,NULL,FALSE));
        CHECK(!GetUpdateRect(root,NULL,FALSE) && !GetUpdateRect(grid,NULL,FALSE));
        ValidateRect(body,NULL);
        CHECK(!refresh_scroll() && !GetUpdateRect(body,NULL,FALSE));
    }
    position=20;
    page++;
    CHECK(!refresh_scroll());
    /* A read-only message can also own a caret. Only a visible compose
     * button distinguishes the inline editor from that view. */
    POINT start={20,30}, end={34,30};
    CHECK(!follow_caret(body,start));
    CHECK(!follow_caret(body,end) && !follow_caret(body,end));
    HWND send=make(L"Button",dialog,0,45);
    SetWindowLongPtrW(send,GWLP_ID,4256);
    CHECK(compose_body(body));
    /* A scroll tick can arrive before the next reader discovery pass. */
    ValidateRect(body,NULL);
    position+=10;
    CHECK(!refresh_scroll() && !GetUpdateRect(body,NULL,FALSE));
    track_reader(root,dialog);
    CHECK(!reader.bar && !refresh_scroll());
    ValidateRect(body,NULL);
    ValidateRect(document,NULL);
    ValidateRect(root,NULL);
    for (int i=0;i<32;i++)
        CHECK(!follow_caret(body,(POINT){50+i,30}));
    CHECK(!GetUpdateRect(body,NULL,FALSE));
    CHECK(follow_caret(body,(POINT){81,30}));
    RECT dirty;
    CHECK(GetUpdateRect(body,&dirty,FALSE));
    CHECK(dirty.left==81 && dirty.top==30 && dirty.right==83 && dirty.bottom==32);
    CHECK(!GetUpdateRect(document,NULL,FALSE) && !GetUpdateRect(root,NULL,FALSE));
    ValidateRect(body,NULL);
    for (int i=0;i<50;i++) CHECK(!follow_caret(body,(POINT){81,30}));
    CHECK(!GetUpdateRect(body,NULL,FALSE));
    CHECK(!follow_caret(body,start) && follow_caret(body,start));
    ValidateRect(body,NULL);
    CHECK(!follow_caret(body,end));
    CHECK(!follow_caret(NULL,start));
    CHECK(!follow_caret(body,end) && !follow_caret(body,end));
    CHECK(!GetUpdateRect(body,NULL,FALSE));
    ShowWindow(send,SW_HIDE);
    CHECK(!compose_body(body));
    track_reader(root,dialog);
    CHECK(reader.bar==scroll && !refresh_scroll());
    ShowWindow(scroll,SW_HIDE);
    position=40;
    CHECK(!refresh_scroll());
    track_reader(root,dialog);
    CHECK(!reader.bar && !refresh_scroll());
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
    /* Simulate a black pop-out while its address field has focus. */
    HWND popup=make(L"rctrl_renwnd32",NULL,-3000,300);
    HWND outer=make(L"AfxWndW",popup,0,300);
    HWND inner=make(L"AfxWndW",outer,0,300);
    HWND form=make(L"#32770",inner,0,300);
    HWND action=make(L"Button",form,0,76);
    SetWindowLongPtrW(action,GWLP_ID,4256);
    HWND field=make(L"RichEdit20WPT",form,80,40);
    HWND pageframe=make(L"AfxWndA",form,120,180);
    HWND pageword=make(L"_WwB",pageframe,0,180);
    HWND pagebody=make(L"_WwG",pageword,0,180);
    CHECK(SetLayeredWindowAttributes(popup,0,0,LWA_ALPHA));
    ShowWindow(popup,SW_SHOWNOACTIVATE);
    CHECK(MoveWindow(action,0,0,60,76,FALSE));
    CHECK(draft_dialog(popup)==form && compose_body(pagebody));
    /* The address field's focus must not suppress startup recovery.
     * Alternate invalid and valid samples as in the observed paint loop. */
    while (PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE)) {}
    CHECK(defer_draft_paint(popup,form,100));
    for (int i=0;i<12;i++) {
        if (i%2) {
            InvalidateRect(pageword,NULL,FALSE);
            InvalidateRect(pagebody,NULL,FALSE);
        } else {
            ValidateRect(pageword,NULL);
            ValidateRect(pagebody,NULL);
        }
        sample_drafts(100+i*20);
    }
    CHECK(PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    CHECK(LOWORD(msg.lParam)==396 && HIWORD(msg.lParam)==300);
    CHECK(PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    CHECK(LOWORD(msg.lParam)==397 && HIWORD(msg.lParam)==300);
    CHECK(defer_draft_paint(popup,form,1000));
    for (int i=0;i<12;i++) sample_drafts(1000+i*20);
    CHECK(!PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    /* Closed Inspectors may be hidden and reused with the same handles. */
    ShowWindow(popup,SW_HIDE);
    on_event(NULL,EVENT_OBJECT_HIDE,popup,OBJID_WINDOW,0,0,0);
    ShowWindow(popup,SW_SHOWNOACTIVATE);
    CHECK(defer_draft_paint(popup,form,2000));
    for (int i=0;i<12;i++) {
        InvalidateRect(pageword,NULL,FALSE);
        InvalidateRect(pagebody,NULL,FALSE);
        sample_drafts(2000+i*20);
    }
    CHECK(PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    CHECK(PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    CHECK(defer_draft_paint(popup,form,18000));
    for (int i=0;i<12;i++) {
        if (i==2) ValidateRect(pagebody,NULL);
        sample_drafts(18000+i*20);
    }
    CHECK(!PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    InvalidateRect(pagebody,NULL,FALSE);
    CHECK(defer_draft_paint(popup,form,19000));
    CHECK(MoveWindow(popup,-3000,-3000,420,300,FALSE));
    for (int i=0;i<12;i++) sample_drafts(19000+i*20);
    CHECK(!PeekMessageW(&msg,popup,WM_SIZE,WM_SIZE,PM_REMOVE));
    CHECK(RedrawWindow(popup,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    dc=GetDC(action);
    RECT button={0,0,60,76};
    CHECK(FillRect(dc,&button,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(action,dc);
    CHECK(RedrawWindow(popup,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    check_header(popup,0);
    CHECK(!GetUpdateRect(popup,NULL,FALSE) && !GetUpdateRect(pageword,NULL,FALSE));
    CHECK(GetUpdateRect(action,NULL,FALSE) && GetUpdateRect(field,NULL,FALSE));
    CHECK(GetUpdateRect(pagebody,&dirty,FALSE));
    CHECK(dirty.right-dirty.left==2 && dirty.bottom-dirty.top==2);
    CHECK(RedrawWindow(popup,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    dc=GetDC(action);
    CHECK(FillRect(dc,&button,dark));
    ReleaseDC(action,dc);
    check_header(popup,0);
    CHECK(!GetUpdateRect(field,NULL,FALSE) && !GetUpdateRect(pagebody,NULL,FALSE));
    DestroyWindow(popup);
    /* A meeting request in its own window has neither a mail list nor a Send button. */
    HWND request=make(L"rctrl_renwnd32",NULL,-3000,400);
    HWND request_outer=make(L"AfxWndW",request,0,400);
    HWND request_inner=make(L"AfxWndW",request_outer,0,400);
    HWND request_form=make(L"#32770",request_inner,0,400);
    HWND request_calendar=make(L"AfxWndW",request_form,0,158);
    HWND request_day=make(L"DayViewWnd",request_calendar,0,158);
    HWND request_frame=make(L"AfxWndA",request_form,160,240);
    HWND request_word=make(L"_WwB",request_frame,0,240);
    HWND request_bar=make(L"NUIScrollbar",request_word,0,240);
    HWND request_track=make(L"NetUIHWND",request_bar,0,240);
    CHECK(MoveWindow(request_bar,380,0,17,240,FALSE) && MoveWindow(request_track,0,0,17,240,FALSE));
    CHECK(SetLayeredWindowAttributes(request,0,0,LWA_ALPHA));
    ShowWindow(request,SW_SHOWNOACTIVATE);
    CHECK(!draft_dialog(request) && window_dialog(request,FALSE)==request_form);
    CHECK(body_scrollbar(request_form)==request_track);
    CHECK(RedrawWindow(request,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    check_header(request,0);
    CHECK(!GetUpdateRect(request_day,NULL,FALSE) && !GetUpdateRect(request_track,NULL,FALSE));
    dc=GetDC(request_track);
    RECT track={0,0,17,240};
    CHECK(FillRect(dc,&track,GetStockObject(WHITE_BRUSH)));
    ReleaseDC(request_track,dc);
    unsigned before=details_repaired;
    /* Outlook can answer a repaint with another black frame. Retry with growing pauses. */
    for (int i=0;i<3;i++) {
        dc=GetDC(request_day);
        CHECK(FillRect(dc,&preview,GetStockObject(BLACK_BRUSH)));
        ReleaseDC(request_day,dc);
        CHECK(RedrawWindow(request,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
        if (i) {
            check_pane(request_day,MEETING);
            CHECK(!GetUpdateRect(request_day,NULL,FALSE));
            Sleep(100u<<i);
            check_pane(request_day,MEETING);
        } else check_header(request,0);
        CHECK(GetUpdateRect(request_day,NULL,FALSE) && !GetUpdateRect(request,NULL,FALSE));
        if (!i) CHECK(GetUpdateRect(request_track,NULL,FALSE));
    }
    CHECK(details_repaired==before+4);
    DestroyWindow(request);
    memset(limits,0,sizeof limits); /* The next control can get the same handle. */
    /* A monitor change must reach Outlook once, after the layout has settled. */
    HWND other=make(L"rctrl_renwnd32",NULL,-3000,300);
    SetWindowLongPtrW(other,GWLP_WNDPROC,(LONG_PTR)display_proc);
    HWND notifier=make(L"GDI+ Test Window",NULL,-3000,300); /* hidden, another class */
    SetWindowLongPtrW(notifier,GWLP_WNDPROC,(LONG_PTR)display_proc);
    HWND item=make(L"rctrl_renwnd32",NULL,-3000,300);
    HWND item_frame=make(L"AfxWndW",item,0,300);
    HWND item_view=make(L"AfxWndW",item_frame,6,294);
    HWND item_form=make(L"#32770",item_view,0,294);
    HWND item_send=make(L"Button",item_form,0,45);
    HWND item_field=make(L"RichEdit20WPT",item_form,50,40);
    HWND item_page=make(L"AfxWndA",item_form,120,174);
    HWND item_word=make(L"_WwB",item_page,0,174);
    HWND item_body=make(L"_WwG",item_word,0,174);
    SetWindowLongPtrW(item_send,GWLP_ID,4256);
    CHECK(MoveWindow(item_view,6,6,385,294,FALSE));
    CHECK(SetLayeredWindowAttributes(other,0,0,LWA_ALPHA) && SetLayeredWindowAttributes(item,0,0,LWA_ALPHA));
    ShowWindow(other,SW_SHOWNOACTIVATE);
    ShowWindow(item,SW_SHOWNOACTIVATE);
    CHECK(draft_dialog(item)==item_form && !draft_dialog(other));
    CHECK(RedrawWindow(other,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    CHECK(RedrawWindow(item,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    struct screen laptop={1920,1200,0,0,1920,1200}, desk={3440,1440,-1920,0,5360,1440}, gap={1024,768,0,0,1024,768};
    follow_display(laptop);
    CHECK(!told);
    follow_display(laptop);
    CHECK(told==2 && told_size==MAKELPARAM(1920,1200) && !GetUpdateRect(other,NULL,FALSE));
    follow_display(gap); /* a placeholder between two layouts */
    follow_display(laptop);
    CHECK(told==2 && !GetUpdateRect(other,NULL,FALSE));
    follow_display(laptop); /* the placeholder came before the repaint: tell again */
    CHECK(told==4 && !GetUpdateRect(other,NULL,FALSE));
    follow_display(desk);
    CHECK(told==4 && !GetUpdateRect(other,NULL,FALSE) && !GetUpdateRect(item_field,NULL,FALSE));
    follow_display(desk);
    CHECK(told==6 && told_size==MAKELPARAM(3440,1440) && !GetUpdateRect(other,NULL,FALSE));
    follow_display(desk);
    CHECK(told==6 && GetUpdateRect(other,NULL,FALSE) && !GetUpdateRect(notifier,NULL,FALSE));
    /* Everything but the text, with or without a visible Send button. */
    for (int pass=0;pass<2;pass++) {
        CHECK(GetUpdateRect(item_frame,NULL,FALSE) && GetUpdateRect(item_field,NULL,FALSE));
        CHECK(!GetUpdateRect(item_word,NULL,FALSE) && !GetUpdateRect(item_body,NULL,FALSE));
        if (pass) break;
        ShowWindow(item_send,SW_HIDE);
        CHECK(!draft_dialog(item) && RedrawWindow(item,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
        repaint_display(item,0);
    }
    CHECK(RedrawWindow(other,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    for (int i=0;i<5;i++) follow_display(desk);
    CHECK(told==6 && !GetUpdateRect(other,NULL,FALSE));
    DestroyWindow(notifier);
    DestroyWindow(item);
    DestroyWindow(other);
    memset(limits,0,sizeof limits);
    /* A wide reading pane can show a partial block beyond pixel 1600. */
    HWND wide=make(L"rctrl_renwnd32",NULL,-3000,158);
    CHECK(SetLayeredWindowAttributes(wide,0,0,LWA_ALPHA));
    CHECK(MoveWindow(wide,-3000,-3000,2680,158,FALSE));
    HWND wide_day=make(L"DayViewWnd",wide,0,158);
    CHECK(MoveWindow(wide_day,0,0,2680,158,FALSE));
    ShowWindow(wide,SW_SHOWNOACTIVATE);
    RECT area={0,0,2680,158}, gridline={0,65,2680,66}, right_block={2420,80,2540,123};
    dc=GetDC(wide_day);
    CHECK(FillRect(dc,&area,dark));
    CHECK(FillRect(dc,&gridline,GetStockObject(BLACK_BRUSH)));
    CHECK(!black_box(wide_day));
    CHECK(FillRect(dc,&right_block,GetStockObject(BLACK_BRUSH)));
    ReleaseDC(wide_day,dc);
    CHECK(!black_surface(wide_day));
    CHECK(RedrawWindow(wide,NULL,NULL,RDW_VALIDATE|RDW_ALLCHILDREN));
    check_pane(wide_day,MEETING);
    CHECK(GetUpdateRect(wide_day,NULL,FALSE) && !GetUpdateRect(wide,NULL,FALSE));
    DestroyWindow(wide);
    /* Model a disconnected left-hand display. The transparent, non-activating
     * test window is moved without sending any input to the live desktop. */
    HWND fg=GetForegroundWindow();
    int edge=GetSystemMetrics(SM_XVIRTUALSCREEN);
    int top=GetSystemMetrics(SM_YVIRTUALSCREEN);
    HWND lost=make(L"rctrl_renwnd32",NULL,-3000,300);
    CHECK(SetLayeredWindowAttributes(lost,0,0,LWA_ALPHA));
    CHECK(MoveWindow(lost,edge-1720,top+113,1720,928,FALSE));
    CHECK(!recover_position(lost,TRUE,0));
    ShowWindow(lost,SW_SHOWNOACTIVATE);
    CHECK(!MonitorFromWindow(lost,MONITOR_DEFAULTTONULL));
    CHECK(recover_position(lost,TRUE,0));
    CHECK(MonitorFromWindow(lost,MONITOR_DEFAULTTONULL));
    RECT reachable, after;
    CHECK(GetWindowRect(lost,&reachable));
    CHECK(!recover_position(lost,TRUE,0));
    CHECK(GetWindowRect(lost,&after) && EqualRect(&reachable,&after));
    MONITORINFO primary={.cbSize=sizeof(primary)};
    CHECK(GetMonitorInfoW(MonitorFromPoint((POINT){0,0},MONITOR_DEFAULTTOPRIMARY),&primary));
    CHECK(MoveWindow(lost,primary.rcMonitor.left-100,primary.rcMonitor.top+20,397,300,FALSE));
    CHECK(GetWindowRect(lost,&reachable) && !recover_position(lost,TRUE,0));
    CHECK(GetWindowRect(lost,&after) && EqualRect(&reachable,&after));
    CHECK(MoveWindow(lost,edge-397,top+100,397,300,FALSE));
    CHECK(!recover_position(lost,FALSE,10000));
    CHECK(!recover_position(lost,FALSE,10750));
    CHECK(MoveWindow(lost,edge-397,top+120,397,300,FALSE));
    CHECK(!recover_position(lost,FALSE,11500));
    CHECK(!recover_position(lost,FALSE,12250));
    CHECK(recover_position(lost,FALSE,13000));
    CHECK(MonitorFromWindow(lost,MONITOR_DEFAULTTONULL));
    CHECK(GetWindowRect(lost,&after) && after.right-after.left==397 && after.bottom-after.top==300);
    CHECK(GetForegroundWindow()==fg);
    DestroyWindow(lost);
    DeleteObject(dark);
    DestroyWindow(root);
    puts("test: RDP window recovery, header, folder box, attachment bar, meeting previews including wide panes and separate windows, body scrollbar, monitor changes, scroll reversals, inline reply transitions, typing bursts, backspace, pop-out recovery, intermittent draft paints, reused drafts, visible views, overlapping restores, ribbon, scoped updates, selection, editor stalls and retry limit passed");
    return 0;
}
