/* Repair missing NetUI paints without redrawing the mail body on selection. */
#define UNICODE
#include <windows.h>
#include <tlhelp32.h>
#include <stdio.h>
#include <stdlib.h>

static DWORD target;
static HWND pending;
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

/* Sample only side controls and the meeting preview, never the grid or
 * message body. COLORONCOLOR avoids the default AND filter's false blacks. */
static BOOL black_box(HWND ui)
{
    RECT r;
    /* A meeting preview can span a wide monitor. Keep the same maximum
     * sampling area as the original 1600 by 8192 sidebar limit. */
    if (!GetClientRect(ui,&r) || r.right<24 || r.bottom<80 ||
        r.right>8192 || r.bottom>8192 || r.right*r.bottom>1600*8192) return FALSE;
    HDC dc=GetDC(ui);
    if (!dc) return FALSE;
    int width=r.right/5, height=r.bottom/5;
    HDC mem=CreateCompatibleDC(dc);
    BITMAPINFO info={0};
    info.bmiHeader=(BITMAPINFOHEADER){sizeof(BITMAPINFOHEADER),width,-height,1,32,BI_RGB};
    DWORD *pixels=NULL;
    HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,(void **)&pixels,NULL,0);
    HGDIOBJ old=image && mem ? SelectObject(mem,image) : NULL;
    BOOL black=FALSE;
    if (old && SetStretchBltMode(mem,COLORONCOLOR) &&
        StretchBlt(mem,0,0,width,height,dc,0,0,r.right,r.bottom,SRCCOPY)) {
        GdiFlush();
        /* Require a rectangle of 4 by 3 samples and confirm its center
         * against the visible source rather than a clipped bitmap area. */
        int probes=0;
        for (int y=0;y+2<height && !black && probes<6;y++) {
            int run=0;
            for (int x=0;x<width;x++) {
                DWORD *p=pixels+y*width+x;
                if ((p[0]|p[width]|p[2*width])&0xffffff) run=0;
                else if (++run==4) {
                    int cx=(x-1)*r.right/width, cy=(y+1)*r.bottom/height;
                    black=PtVisible(dc,cx,cy) && GetPixel(dc,cx,cy)==RGB(0,0,0);
                    ++probes;
                    break;
                }
            }
        }
    }
    if (old) SelectObject(mem,old);
    if (image) DeleteObject(image);
    if (mem) DeleteDC(mem);
    ReleaseDC(ui,dc);
    return black;
}

static unsigned checked, repaired, side_checked, side_repaired;
static unsigned details_checked, details_repaired;

static BOOL black_control(HWND ui, int min_width)
{
    RECT r;
    if (!GetClientRect(ui,&r) || r.right<min_width || r.bottom<24) return FALSE;
    HDC dc=GetDC(ui);
    if (!dc) return FALSE;
    BOOL black=TRUE;
    for (int y=1;y<=4 && black;y++)
        for (int x=1;x<=7;x++)
            if (GetPixel(dc,r.right*x/8,r.bottom*y/5)!=RGB(0,0,0)) {
                black=FALSE;
                break;
            }
    ReleaseDC(ui,dc);
    return black;
}

static BOOL black_surface(HWND ui)
{
    return black_control(ui,160);
}

/* Outlook caches hidden views alongside the current message. Walk the
 * visible branch even when an older sibling comes first in the Z order. */
static HWND visible_child(HWND parent, const WCHAR *name)
{
    HWND child=NULL;
    if (!parent) return NULL;
    while ((child=FindWindowExW(parent,child,name,NULL)))
        if (IsWindowVisible(child)) return child;
    return NULL;
}

static HWND message_dialog(HWND root)
{
    HWND pane=visible_child(root,L"rctrl_renwnd32");
    HWND frame=visible_child(pane,L"AfxWndW");
    HWND view=visible_child(frame,L"AfxWndW");
    return visible_child(view,L"#32770");
}

/* The calendar preview in a meeting request is a separate control.
 * Do not match day views in the main Outlook calendar. */
static HWND meeting_preview(HWND dialog)
{
    HWND frame=NULL;
    if (!dialog) return NULL;
    while ((frame=FindWindowExW(dialog,frame,L"AfxWndW",NULL))) {
        HWND day=visible_child(frame,L"DayViewWnd");
        if (day) return day;
    }
    return NULL;
}

/* The message body's own vertical scrollbar, 17 pixels wide. */
static HWND body_scrollbar(HWND dialog)
{
    HWND word=visible_child(visible_child(dialog,L"AfxWndA"),L"_WwB");
    HWND bar=NULL;
    RECT r;
    if (!word) return NULL;
    while ((bar=FindWindowExW(word,bar,L"NUIScrollbar",NULL))) {
        HWND ui=visible_child(bar,L"NetUIHWND");
        if (ui && GetClientRect(ui,&r) && r.right>=8 && r.bottom>=80 && r.bottom>r.right) return ui;
    }
    return NULL;
}

static BOOL white_bar(HWND ui)
{
    RECT r;
    if (!GetClientRect(ui,&r)) return FALSE;
    HDC dc=GetDC(ui);
    if (!dc) return FALSE;
    BOOL white=TRUE;
    for (int y=1;y<=9 && white;y++)
        white=GetPixel(dc,r.right/2,r.bottom*y/10)==RGB(255,255,255);
    ReleaseDC(ui,dc);
    return white;
}

static HWND attachment_bar(HWND dialog)
{
    if (!dialog) return NULL;
    HWND bar=NULL;
    while ((bar=FindWindowExW(dialog,bar,L"rctrl_renwnd32",NULL))) {
        HWND host=visible_child(bar,L"NetUINativeHWNDHost");
        HWND ui=visible_child(host,L"NetUIHWND");
        RECT r;
        if (ui && GetClientRect(ui,&r) && r.right>=160 &&
            r.bottom>=24 && r.bottom<=220) return ui;
    }
    return NULL;
}

/* Both inline replies and pop-out drafts have a Send button in their
 * message dialog. The reading pane may remain alive behind a reply. */
static BOOL composing(HWND dialog)
{
    HWND send=dialog ? GetDlgItem(dialog,4256) : NULL;
    WCHAR name[32];
    return send && IsWindowVisible(send) && GetClassNameW(send,name,32) &&
           !lstrcmpiW(name,L"Button");
}

/* A separate message window has no OutlookGrid. In a draft the address field
 * usually has focus during startup, so a focused Word editor cannot identify
 * it yet. */
static HWND window_dialog(HWND root, BOOL draft)
{
    HWND frame=NULL;
    while ((frame=FindWindowExW(root,frame,L"AfxWndW",NULL))) {
        if (!IsWindowVisible(frame)) continue;
        HWND view=visible_child(frame,L"AfxWndW");
        HWND dialog=visible_child(view,L"#32770");
        if (dialog && composing(dialog)==draft) return dialog;
    }
    return NULL;
}

static HWND draft_dialog(HWND root)
{
    return window_dialog(root,TRUE);
}

/* Probe only the Send button. If it is black, repaint the header controls
 * separately and request a small present in Word. A full invalidation of
 * the Inspector can stall both Word surfaces. */
static void refresh_draft(HWND send)
{
    HWND dialog=GetParent(send), child=NULL;
    if (!composing(dialog)) return;
    HWND frame=visible_child(dialog,L"AfxWndA");
    while ((child=FindWindowExW(dialog,child,NULL,NULL))) {
        if (child!=frame && IsWindowVisible(child))
            RedrawWindow(child,NULL,NULL,RDW_NOCHILDREN|RDW_INVALIDATE|RDW_ERASE);
    }
    HWND word=visible_child(frame,L"_WwB");
    HWND body=visible_child(word,L"_WwG");
    RECT corner={1,1,3,3};
    if (body)
        RedrawWindow(body,&corner,NULL,RDW_NOCHILDREN|RDW_INVALIDATE);
}

static BOOL compose_body(HWND body)
{
    WCHAR name[32];
    if (!GetClassNameW(body,name,32) || lstrcmpW(name,L"_WwG")) return FALSE;
    HWND word=GetParent(body);
    if (!GetClassNameW(word,name,32) || lstrcmpW(name,L"_WwB")) return FALSE;
    HWND frame=GetParent(word);
    if (!GetClassNameW(frame,name,32) || lstrcmpW(name,L"AfxWndA")) return FALSE;
    return composing(GetParent(frame));
}

/* The X11 copy can show the previous Direct2D frame until the next caret
 * blink. Request one small paint after movement settles. No input hook,
 * text inspection, synchronous painting or full editor invalidation. */
struct caret_state {
    HWND body;
    POINT point;
    BOOL pending;
};
static struct caret_state caret;

static BOOL follow_caret(HWND body, POINT pt)
{
    if (body!=caret.body) {
        caret=(struct caret_state){.body=body,.point=pt};
        return FALSE;
    }
    if (!body) return FALSE;
    if (pt.x!=caret.point.x || pt.y!=caret.point.y) {
        caret.point=pt;
        caret.pending=TRUE;
        return FALSE;
    }
    if (!caret.pending) return FALSE;
    caret.pending=FALSE;
    RECT rect;
    if (!GetClientRect(body,&rect) || !PtInRect(&rect,pt) ||
        !IsWindowVisible(body) || !compose_body(body)) return FALSE;
    RECT dirty={pt.x,pt.y,pt.x+2,pt.y+2};
    return RedrawWindow(body,&dirty,NULL,RDW_NOCHILDREN|RDW_INVALIDATE);
}

static void check_caret(void)
{
    GUITHREADINFO g={.cbSize=sizeof(g)};
    HWND root=GetForegroundWindow();
    DWORD pid;
    DWORD thread=root ? GetWindowThreadProcessId(root,&pid) : 0;
    if (!thread || pid!=target || !GetGUIThreadInfo(thread,&g) ||
        g.hwndActive!=root || !g.hwndCaret || g.hwndFocus!=g.hwndCaret ||
        g.hwndCapture || g.hwndMoveSize || IsIconic(root)) {
        caret=(struct caret_state){0};
        return;
    }
    follow_caret(g.hwndCaret,(POINT){g.rcCaret.left,g.rcCaret.top});
}

/* NUIScrollbar exposes the position through SBM_GETSCROLLINFO, including
 * when scrolling with keys or dragging the thumb. No input hook needed. */
struct reader {
    HWND root, body, bar;
    SCROLLINFO last;
    BOOL ready;
};
static struct reader reader;

static void track_reader(HWND root, HWND dialog)
{
    HWND frame=dialog && IsWindowVisible(dialog) && !composing(dialog) ?
        visible_child(dialog,L"AfxWndA") : NULL;
    HWND word=visible_child(frame,L"_WwB");
    HWND body=visible_child(word,L"_WwG");
    HWND bar=visible_child(word,L"NUIScrollbar");
    if (!body || !bar) {
        if (reader.root==root) reader=(struct reader){0};
        return;
    }
    if (reader.root!=root || reader.body!=body || reader.bar!=bar)
        reader=(struct reader){.root=root, .body=body, .bar=bar};
}

/* Coalesce wheel bursts, but don't wait until scrolling ends. A new
 * document or a size change sets a baseline without forcing a repaint. */
static BOOL refresh_scroll(void)
{
    if (!reader.bar) return FALSE;
    SCROLLINFO current={.cbSize=sizeof(current), .fMask=SIF_POS|SIF_RANGE|SIF_PAGE};
    DWORD_PTR ok=0;
    if (!IsWindowVisible(reader.bar) || !IsWindowVisible(reader.body) ||
        IsIconic(reader.root) || !IsWindowEnabled(reader.root) ||
        !SendMessageTimeoutW(reader.bar,SBM_GETSCROLLINFO,0,(LPARAM)&current,
                             SMTO_ABORTIFHUNG|SMTO_BLOCK,25,&ok) || !ok) {
        reader.ready=FALSE;
        return FALSE;
    }
    BOOL moved=reader.ready && current.nMin==reader.last.nMin &&
        current.nMax==reader.last.nMax && current.nPage==reader.last.nPage &&
        current.nPos!=reader.last.nPos;
    reader.last=current;
    reader.ready=TRUE;
    if (!moved || GetAncestor(reader.body,GA_ROOT)!=reader.root ||
        GetParent(reader.body)!=GetParent(reader.bar)) return FALSE;
    /* Outlook can reuse the reader for a reply between discovery passes.
     * Leave the editor's paint scheduling to the typing helper. */
    if (compose_body(reader.body)) {
        reader=(struct reader){0};
        return FALSE;
    }
    return RedrawWindow(reader.body,NULL,NULL,RDW_NOCHILDREN|RDW_INVALIDATE);
}

static HWND ribbon(HWND root)
{
    HWND dock=NULL;
    while ((dock=FindWindowExW(root,dock,L"MsoCommandBarDock",NULL))) {
        RECT r;
        if (!IsWindowVisible(dock) || !GetClientRect(dock,&r) || r.right<240 || r.bottom<32) continue;
        HWND bar=FindWindowExW(dock,NULL,L"MsoCommandBar",NULL);
        HWND work=bar ? FindWindowExW(bar,NULL,L"MsoWorkPane",NULL) : NULL;
        HWND pane=work ? FindWindowExW(work,NULL,L"NUIPane",NULL) : NULL;
        HWND ui=pane ? FindWindowExW(pane,NULL,L"NetUIHWND",NULL) : NULL;
        if (ui && IsWindowVisible(ui)) return ui;
    }
    return NULL;
}

/* NetUI can ignore WM_PAINT on a black strip until its hover state changes.
 * Only notify that control. Do not move the cursor, click or steal capture. */
static BOOL refresh_hover(HWND ui)
{
    POINT pt;
    RECT r;
    if (!GetCursorPos(&pt) || !GetWindowRect(ui,&r) || PtInRect(&r,pt) ||
        (GetAsyncKeyState(VK_LBUTTON)&0x8000) || (GetAsyncKeyState(VK_RBUTTON)&0x8000))
        return FALSE;
    if (!PostMessageW(ui,WM_MOUSEMOVE,0,MAKELPARAM(28,20))) return FALSE;
    PostMessageW(ui,WM_MOUSELEAVE,0,0);
    return TRUE;
}

enum { HEADER, RAIL, FOLDERS, ATTACHMENT, MEETING, DRAFT, RIBBON, MAIN_RIBBON, SCROLLBAR };
static unsigned repairs[SCROLLBAR+1];
struct limit { HWND ui; unsigned attempts; ULONGLONG resume; };
static struct limit limits[32];

static void check_pane(HWND ui, int kind)
{
    if (!ui || !IsWindowVisible(ui)) return;
    struct limit *limit=NULL;
    for (unsigned i=0;i<sizeof limits/sizeof *limits;i++) {
        if (limits[i].ui==ui) { limit=&limits[i]; break; }
        if (!limit && (!limits[i].ui || !IsWindow(limits[i].ui))) limit=&limits[i];
    }
    if (!limit) return;
    if (limit->ui!=ui) *limit=(struct limit){.ui=ui};
    ULONGLONG now=GetTickCount64();
    if (now<limit->resume) return;
    BOOL black; /* or white, for a scrollbar */
    if (kind==HEADER) {
        RECT r;
        if (!GetClientRect(ui,&r)) return;
        HDC dc=GetDC(ui);
        if (!dc) return;
        black=black_band(dc,r.right,r.bottom);
        ReleaseDC(ui,dc);
        checked++;
    } else if (kind==DRAFT) {
        black=black_control(ui,32);
        details_checked++;
    } else if (kind==SCROLLBAR) {
        /* The dark theme can leave it white until the first repaint. */
        black=white_bar(ui);
        details_checked++;
    } else if (kind==MEETING) {
        /* Calendar grid lines are black too. Require a solid rectangle. */
        black=black_surface(ui) || black_box(ui);
        details_checked++;
    } else if (kind==ATTACHMENT || kind==RIBBON || kind==MAIN_RIBBON) {
        black=black_surface(ui);
        details_checked++;
    } else {
        black=black_box(ui);
        side_checked++;
    }
    if (!black) {
        limit->attempts=0;
        return;
    }
    UINT flags=RDW_INVALIDATE|RDW_ALLCHILDREN;
    unsigned before=repaired+side_repaired+details_repaired;
    if (kind==HEADER) flags|=RDW_ERASE;
    /* Avoid erasing a valid surface while Outlook is building adjacent
     * controls. A second black sample can require a NetUI hover update. */
    if (kind==ATTACHMENT) {
        if (!refresh_hover(ui)) return;
        details_repaired++;
    } else if (kind==DRAFT) {
        refresh_draft(ui);
        details_repaired++;
    } else if (kind==MEETING) {
        /* WM_PAINT alone leaves a black DayViewWnd under Wine. */
        if (RedrawWindow(ui,NULL,NULL,RDW_INVALIDATE|RDW_ERASE|RDW_NOCHILDREN)) details_repaired++;
    } else if (kind==RIBBON) {
        if (RedrawWindow(GetAncestor(ui,GA_ROOT),NULL,NULL,flags|RDW_ERASE)) details_repaired++;
    } else if (kind==MAIN_RIBBON || kind==SCROLLBAR) {
        if (RedrawWindow(ui,NULL,NULL,flags)) details_repaired++;
    } else if ((limit->attempts && refresh_hover(ui)) || RedrawWindow(ui,NULL,NULL,flags)) {
        if (kind==HEADER) repaired++;
        else side_repaired++;
    }
    repairs[kind]+=repaired+side_repaired+details_repaired-before;
    if (kind==MEETING && ++limit->attempts<5) {
        /* Outlook can present another black frame while the calendar loads. */
        limit->resume=now+(80u<<limit->attempts);
    } else if (kind==MEETING || ++limit->attempts>=2) {
        limit->resume=now+15000;
        limit->attempts=0;
    }
}

/* Redrawing an entire Inspector while typing can leave both Word windows
 * permanently invalid. Check update regions, never keystrokes or text. */
static struct {
    HWND root, editor;
    RECT client;
    unsigned samples;
    ULONGLONG next;
} editor_state;

static BOOL fully_invalid(HWND window)
{
    RECT client, dirty;
    return GetClientRect(window, &client) && !IsRectEmpty(&client) &&
           GetUpdateRect(window, &dirty, FALSE) && EqualRect(&client, &dirty);
}

static BOOL editor_stalled(HWND root, HWND editor, ULONGLONG now)
{
    RECT r;
    if (!editor || !GetClientRect(root, &r) || r.right < 320 || r.bottom < 160 ||
        !fully_invalid(editor) || !fully_invalid(GetParent(editor))) {
        editor_state.samples = 0;
        return FALSE;
    }
    if (editor_state.root != root || editor_state.editor != editor ||
        !EqualRect(&r, &editor_state.client)) {
        editor_state.root = root;
        editor_state.editor = editor;
        editor_state.client = r;
        editor_state.samples = 0;
        editor_state.next = 0;
    }
    if (now < editor_state.next) return FALSE;
    editor_state.next = now + 250;
    if (++editor_state.samples < 3) return FALSE;
    editor_state.samples = 0;
    editor_state.next = now + 15000;
    return TRUE;
}

static BOOL request_layout(HWND root, const RECT *r)
{
    /* A repeated size is ignored. Recompute the layout without moving
     * the desktop window or taking focus from a recipient field. */
    UINT state=IsZoomed(root) ? SIZE_MAXIMIZED : SIZE_RESTORED;
    return PostMessageW(root,WM_SIZE,state,MAKELPARAM(r->right-1,r->bottom)) &&
           PostMessageW(root,WM_SIZE,state,MAKELPARAM(r->right,r->bottom));
}

/* A new Inspector can alternate between complete and fully invalid frames
 * while focus is still in To. Consecutive slow samples miss that pattern.
 * Check briefly at the caret timer cadence, with a cooldown per draft. */
struct draft_probe {
    HWND root, body;
    RECT size;
    unsigned remaining, hits;
    ULONGLONG resume;
};
static struct draft_probe drafts[16];

static BOOL defer_draft_paint(HWND root, HWND dialog, ULONGLONG now)
{
    HWND frame=visible_child(dialog,L"AfxWndA");
    HWND word=visible_child(frame,L"_WwB");
    HWND body=visible_child(word,L"_WwG");
    RECT size;
    if (!body || !GetClientRect(root,&size) ||
        size.right<320 || size.bottom<160) return FALSE;
    struct draft_probe *slot=NULL;
    for (unsigned i=0;i<sizeof drafts/sizeof *drafts;i++) {
        if (drafts[i].root==root) { slot=&drafts[i]; break; }
        if (!slot && (!drafts[i].root || !IsWindow(drafts[i].root))) slot=&drafts[i];
    }
    if (!slot) return FALSE;
    if (slot->body==body && slot->root==root) {
        if (slot->remaining) return TRUE;
        if (!fully_invalid(body) && !fully_invalid(word) && !fully_invalid(dialog)) return FALSE;
        if (now<slot->resume) return TRUE;
    }
    *slot=(struct draft_probe){.root=root,.body=body,.size=size,.remaining=12};
    return TRUE;
}

static void sample_drafts(ULONGLONG now)
{
    for (unsigned i=0;i<sizeof drafts/sizeof *drafts;i++) {
        struct draft_probe *d=&drafts[i];
        if (!d->remaining) continue;
        HWND h=d->root;
        RECT size;
        if (!IsWindowVisible(d->body) || !IsWindowEnabled(h) || IsIconic(h) ||
            !GetClientRect(h,&size) || !EqualRect(&size,&d->size)) {
            d->remaining=0;
            continue;
        }
        if (fully_invalid(d->body) && fully_invalid(GetParent(d->body))) d->hits++;
        if (--d->remaining || d->hits<4) continue;
        GUITHREADINFO g={.cbSize=sizeof(g)};
        DWORD thread=GetWindowThreadProcessId(h,NULL);
        if (!thread || !GetGUIThreadInfo(thread,&g) || g.hwndCapture || g.hwndMoveSize ||
            !outlook(h) || !compose_body(d->body) || GetAncestor(d->body,GA_ROOT)!=h) continue;
        if (request_layout(h,&size)) d->resume=now+15000;
    }
}

static BOOL check_editor(HWND root)
{
    DWORD thread = GetWindowThreadProcessId(root, NULL);
    GUITHREADINFO g = {.cbSize = sizeof(g)};
    WCHAR name[32];
    if (!thread || !GetGUIThreadInfo(thread, &g) || g.hwndActive != root ||
        g.hwndMoveSize || g.hwndCapture || !g.hwndFocus ||
        GetAncestor(g.hwndFocus, GA_ROOT) != root ||
        !GetClassNameW(g.hwndFocus, name, 32) || lstrcmpW(name, L"_WwG") ||
        !GetClassNameW(GetParent(g.hwndFocus), name, 32) || lstrcmpW(name, L"_WwB")) {
        if (editor_state.root == root) editor_state.samples = 0;
        return FALSE;
    }
    if (editor_stalled(root,g.hwndFocus,GetTickCount64()))
        request_layout(root,&editor_state.client);
    return TRUE;
}

/* A second Inspector can appear while the mail list is still settling.
 * Each window gets three independent checks on the existing 20 ms tick. */
struct restore {
    HWND root;
    ULONGLONG due;
    unsigned pass;
    struct restore *next;
};
static struct restore *restores;

static struct restore **restore_for(HWND root)
{
    struct restore **link=&restores;
    while (*link && (*link)->root!=root) link=&(*link)->next;
    return link;
}

static void cancel_restore(HWND root)
{
    struct restore **link=restore_for(root);
    struct restore *item=*link;
    if (!item) return;
    *link=item->next;
    free(item);
}

/* After an RDP output switch Wine may still consider an entirely off-screen
 * Explorer visible and foreground. Negative coordinates alone are valid on
 * multi-monitor desktops. Only intervene if no real monitor intersects it. */
struct displaced {
    HWND window;
    RECT rect, work;
    ULONGLONG since, last;
};
static struct displaced displaced[8];

static BOOL recover_position(HWND h, BOOL explicit_launch, ULONGLONG now)
{
    RECT r;
    MONITORINFO mi={.cbSize=sizeof(mi)};
    if (!IsWindowVisible(h) || IsIconic(h) || !GetWindowRect(h,&r) || IsRectEmpty(&r) ||
        MonitorFromRect(&r,MONITOR_DEFAULTTONULL)) return FALSE;
    HMONITOR monitor=MonitorFromRect(&r,MONITOR_DEFAULTTONEAREST);
    if (!monitor || !GetMonitorInfoW(monitor,&mi) || IsRectEmpty(&mi.rcWork)) return FALSE;

    if (!explicit_launch) {
        /* Wait for the new layout to settle. Don't fight a move or follow
         * a transient placeholder monitor while KDE rebuilds its outputs. */
        struct displaced *slot=NULL;
        for (unsigned i=0;i<sizeof displaced/sizeof *displaced;i++) {
            if (displaced[i].window==h) { slot=&displaced[i]; break; }
            if (!slot && (!displaced[i].window || now-displaced[i].last>1200)) slot=&displaced[i];
        }
        if (!slot) return FALSE;
        if (slot->window!=h || now-slot->last>1200 || !EqualRect(&slot->rect,&r) ||
            !EqualRect(&slot->work,&mi.rcWork))
            *slot=(struct displaced){h,r,mi.rcWork,now,now};
        slot->last=now;
        if (now-slot->since<1500) return FALSE;
        slot->since=now;
        GUITHREADINFO g={.cbSize=sizeof(g)};
        DWORD thread=GetWindowThreadProcessId(h,NULL);
        if (!thread || !GetGUIThreadInfo(thread,&g) || g.hwndMoveSize || g.hwndCapture ||
            (GetAsyncKeyState(VK_LBUTTON)&0x8000)) return FALSE;
    }

    int work_width=mi.rcWork.right-mi.rcWork.left, work_height=mi.rcWork.bottom-mi.rcWork.top;
    int width=min(work_width,r.right-r.left), height=min(work_height,r.bottom-r.top);
    if (IsZoomed(h)) { width=work_width; height=work_height; }
    return SetWindowPos(h,NULL,mi.rcWork.left+(work_width-width)/2,mi.rcWork.top+(work_height-height)/2,
                        width,height,SWP_NOACTIVATE|SWP_NOZORDER|SWP_NOOWNERZORDER|
                        SWP_ASYNCWINDOWPOS|SWP_SHOWWINDOW);
}

static BOOL CALLBACK check_header(HWND root, LPARAM scheduled)
{
    if (!outlook(root) || !IsWindowVisible(root) || IsIconic(root)) return TRUE;
    if (!scheduled && *restore_for(root)) return TRUE;
    HWND grid=FindWindowExW(root,NULL,L"OutlookGrid",NULL);
    RECT g,r;
    if (!grid) {
        HWND draft=draft_dialog(root);
        if (draft && defer_draft_paint(root,draft,GetTickCount64())) return TRUE;
        BOOL editing=draft || check_editor(root);
        check_pane(ribbon(root), editing ? MAIN_RIBBON : RIBBON);
        HWND dialog=draft ? draft : window_dialog(root,FALSE);
        check_pane(body_scrollbar(dialog),SCROLLBAR);
        if (draft) check_pane(GetDlgItem(draft,4256),DRAFT);
        else check_pane(meeting_preview(dialog),MEETING);
        return TRUE;
    }
    if (!scheduled) recover_position(root,FALSE,GetTickCount64());
    if (!IsWindowVisible(grid) || !GetWindowRect(grid,&g)) return TRUE;
    check_pane(ribbon(root),MAIN_RIBBON);
    HWND dialog=message_dialog(root);
    track_reader(root,dialog);
    check_pane(attachment_bar(dialog),ATTACHMENT);
    check_pane(meeting_preview(dialog),MEETING);
    check_pane(body_scrollbar(dialog),SCROLLBAR);
    check_pane(list_header(root),HEADER);
    HWND host=NULL;
    while ((host=FindWindowExW(root,host,L"NetUINativeHWNDHost",NULL))) {
        if (!IsWindowVisible(host) || !GetWindowRect(host,&r) || r.right>g.left ||
            r.top>g.top || r.bottom<g.bottom-4 || r.right-r.left<24) continue;
        HWND ui=FindWindowExW(host,NULL,L"NetUIHWND",NULL);
        check_pane(ui,r.right-r.left<80 ? RAIL : FOLDERS);
    }
    return TRUE;
}

static void probe_headers(void)
{
    EnumWindows(check_header,0);
}

/* A full repaint during restore can blacken controls that were already
 * drawn. Let the initial layout settle, then recheck only the affected
 * window. Give its controls a new retry budget on each restore. */
static void schedule(HWND h)
{
    struct restore **link=restore_for(h);
    if (!*link) {
        *link=calloc(1,sizeof **link);
        if (!*link) return;
    }
    (*link)->root=h;
    (*link)->pass=0;
    (*link)->due=GetTickCount64()+(FindWindowExW(h,NULL,L"OutlookGrid",NULL) ? 300 : 100);
    for (unsigned i = 0; i < sizeof limits / sizeof *limits; ++i)
        if (limits[i].ui && GetAncestor(limits[i].ui, GA_ROOT) == h)
            limits[i] = (struct limit){0};
}

static void check_restores(ULONGLONG now)
{
    for (;;) {
        struct restore *item=restores;
        while (item && now<item->due) item=item->next;
        if (!item) return;
        HWND h=item->root;
        BOOL visible=outlook(h) && IsWindowVisible(h) && !IsIconic(h);
        if (!visible || ++item->pass==3) cancel_restore(h);
        else item->due=now+350;
        if (visible) check_header(h,TRUE);
    }
}

/* The preview can turn black after a successful initial paint. Check
 * briefly after SHOW, then fall back to the normal low-frequency probe. */
static HWND new_preview;
static UINT_PTR preview_timer;
static unsigned preview_ticks;

static void check_new_preview(void)
{
    if (!preview_ticks) return;
    if (!--preview_ticks) {
        KillTimer(NULL,preview_timer);
        preview_timer=0;
    }
    HWND root=GetAncestor(new_preview,GA_ROOT);
    if (!root || !outlook(root) || IsIconic(root)) return;
    BOOL list=FindWindowExW(root,NULL,L"OutlookGrid",NULL)!=NULL;
    HWND day=meeting_preview(list ? message_dialog(root) : window_dialog(root,FALSE));
    if (day==new_preview) check_pane(day,MEETING);
}

/* The short timers follow the caret and the wheel. Behind other windows they
 * only cost battery, for this process, Outlook and the Wine server. */
static UINT_PTR typing_timer, scroll_timer;
static BOOL scroll_fast;

static BOOL in_front(void)
{
    DWORD pid=0;
    HWND front=GetForegroundWindow();
    return front && GetWindowThreadProcessId(front,&pid) && pid==target;
}

static BOOL pointer_over_reader(void)
{
    POINT pt;
    RECT r;
    return reader.bar && IsWindowVisible(reader.body) && !IsIconic(reader.root) &&
        GetWindowRect(reader.body,&r) && GetCursorPos(&pt) && PtInRect(&r,pt);
}

static BOOL set_pace(void)
{
    BOOL front=in_front(), work=front || restores!=NULL;
    for (unsigned i=0;i<sizeof drafts/sizeof *drafts && !work;i++) work=drafts[i].remaining!=0;
    if (work && !typing_timer) typing_timer=SetTimer(NULL,0,20,NULL);
    else if (!work && typing_timer) {
        KillTimer(NULL,typing_timer);
        typing_timer=0;
        caret=(struct caret_state){0};
    }
    BOOL fast=front || pointer_over_reader();
    if (!scroll_timer || fast!=scroll_fast) {
        if (scroll_timer) KillTimer(NULL,scroll_timer);
        scroll_timer=SetTimer(NULL,0,fast ? 80 : 250,NULL);
        scroll_fast=fast;
    }
    return scroll_timer && (typing_timer || !work);
}

static void CALLBACK on_event(HWINEVENTHOOK hook, DWORD event, HWND h, LONG object,
                              LONG child, DWORD thread, DWORD time)
{
    /* Child focus, selection and visibility notifications are frequent
     * during message loading. Never invalidate the entire window for them. */
    if (event==EVENT_SYSTEM_FOREGROUND) {
        set_pace();
        return;
    }
    if (!h || object!=OBJID_WINDOW || child) return;
    if (event==EVENT_OBJECT_SHOW) {
        WCHAR name[32];
        if (GetClassNameW(h,name,32) && !lstrcmpW(name,L"DayViewWnd")) {
            new_preview=h;
            /* Outlook reuses the control for the next message. */
            for (unsigned i=0;i<sizeof limits/sizeof *limits;i++)
                if (limits[i].ui==h) limits[i]=(struct limit){0};
            if (!preview_timer) preview_timer=SetTimer(NULL,0,40,NULL);
            preview_ticks=preview_timer ? 40 : 0;
            return;
        }
    }
    if (!outlook(h) || GetAncestor(h,GA_ROOT)!=h) return;
    if (event==EVENT_OBJECT_HIDE) {
        /* Outlook reuses both the Inspector and its Word child. A new
         * message must not inherit the previous draft's 15 s cooldown. */
        cancel_restore(h);
        for (unsigned i=0;i<sizeof drafts/sizeof *drafts;i++)
            if (drafts[i].root==h) drafts[i]=(struct draft_probe){0};
        if (editor_state.root==h) editor_state.root=NULL;
        if (reader.root==h) reader=(struct reader){0};
    } else if (event==EVENT_SYSTEM_MINIMIZEEND || event==EVENT_OBJECT_SHOW) {
        schedule(h);
        set_pace();
    }
}

/* Windows sends WM_DISPLAYCHANGE to every top-level window when a monitor is
 * added, removed or resized. Wine does not when the change comes from the host.
 * The Microsoft GDI+ inside Outlook then keeps the old screen size and fills
 * nothing beyond it: borders and buttons stay white there, and a repaint does
 * not help. Tell Outlook once the layout has settled, then repaint. */
struct screen { int width, height, x, y, all_width, all_height; };
enum { DISPLAY_SAME, DISPLAY_TELL, DISPLAY_REPAINT };

static struct screen read_screen(void)
{
    return (struct screen){GetSystemMetrics(SM_CXSCREEN),GetSystemMetrics(SM_CYSCREEN),
                           GetSystemMetrics(SM_XVIRTUALSCREEN),GetSystemMetrics(SM_YVIRTUALSCREEN),
                           GetSystemMetrics(SM_CXVIRTUALSCREEN),GetSystemMetrics(SM_CYVIRTUALSCREEN)};
}

/* The first call has nothing to compare with. Outlook may have started before
 * the last change, so tell it then as well. */
static int display_step(struct screen now)
{
    static struct screen seen, told;
    static BOOL repaint;
    BOOL settled=!memcmp(&seen,&now,sizeof now);
    seen=now;
    /* Outlook may read a placeholder layout while the message is still queued.
     * Tell it again even if the previous layout returns. */
    if (repaint && memcmp(&told,&now,sizeof now)) told=(struct screen){0};
    if (!settled || now.width<=0 || now.height<=0) return DISPLAY_SAME;
    if (memcmp(&told,&now,sizeof now)) {
        told=now;
        repaint=TRUE;
        return DISPLAY_TELL;
    }
    if (!repaint) return DISPLAY_SAME;
    repaint=FALSE;
    return DISPLAY_REPAINT;
}

static BOOL CALLBACK tell_display(HWND h, LPARAM size)
{
    DWORD pid;
    if (GetWindowThreadProcessId(h,&pid) && pid==target)
        SendNotifyMessageW(h,WM_DISPLAYCHANGE,32,size);
    return TRUE;
}

static BOOL CALLBACK leave_out_text(HWND h, LPARAM region)
{
    WCHAR name[32];
    RECT r;
    if (!IsWindowVisible(h) || !GetClassNameW(h,name,32) || lstrcmpW(name,L"_WwB") ||
        !GetWindowRect(h,&r)) return TRUE;
    MapWindowPoints(NULL,GetAncestor(h,GA_ROOT),(POINT *)&r,2);
    HRGN text=CreateRectRgnIndirect(&r);
    if (text) {
        CombineRgn((HRGN)region,(HRGN)region,text,RGN_DIFF);
        DeleteObject(text);
    }
    return TRUE;
}

/* A full invalidation can stall Word while someone is typing, in a separate
 * window as well as in an inline reply. The text does not need the repaint. */
static BOOL CALLBACK repaint_display(HWND h, LPARAM unused)
{
    RECT r;
    if (!outlook(h) || !IsWindowVisible(h) || IsIconic(h) || !GetClientRect(h,&r)) return TRUE;
    HRGN region=CreateRectRgnIndirect(&r);
    if (!region) return TRUE;
    EnumChildWindows(h,leave_out_text,(LPARAM)region);
    if (RedrawWindow(h,NULL,region,RDW_INVALIDATE|RDW_ALLCHILDREN)) paints++;
    DeleteObject(region);
    return TRUE;
}

static void follow_display(struct screen now)
{
    int step=display_step(now);
    if (step==DISPLAY_TELL) EnumWindows(tell_display,MAKELPARAM(now.width,now.height));
    else if (step==DISPLAY_REPAINT) EnumWindows(repaint_display,0);
}

static BOOL CALLBACK find_grid_window(HWND h, LPARAM unused)
{
    if (!outlook(h) || !IsWindowVisible(h) || IsIconic(h) || !IsWindowEnabled(h) ||
        !FindWindowExW(h, NULL, L"OutlookGrid", NULL)) return TRUE;
    pending = h;
    GetWindowThreadProcessId(h, &target);
    return FALSE;
}

/* Explicit benchmark only. No selection, focus change or message access. */
static int benchmark(void)
{
    LARGE_INTEGER freq, start, end;
    double duration[10];
    RECT rect;
    EnumWindows(find_grid_window, 0);
    if (!pending || !GetClientRect(pending, &rect)) {
        puts("Outlook benchmark needs a visible mail list.");
        return 1;
    }
    QueryPerformanceFrequency(&freq);
    for (int i = 0; i < 10; ++i) {
        DWORD_PTR result;
        RECT current;
        if (!outlook(pending) || !IsWindowEnabled(pending) || IsIconic(pending) ||
            !GetClientRect(pending, &current) || !EqualRect(&rect, &current) ||
            !SendMessageTimeoutW(pending, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &result))
            return 2;
        QueryPerformanceCounter(&start);
        if (!RedrawWindow(pending, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW) ||
            !SendMessageTimeoutW(pending, WM_NULL, 0, 0, SMTO_ABORTIFHUNG | SMTO_BLOCK, 500, &result))
            return 3;
        QueryPerformanceCounter(&end);
        double value = 1000.0 * (end.QuadPart - start.QuadPart) / freq.QuadPart;
        int j = i;
        while (j && duration[j-1] > value) {
            duration[j] = duration[j-1];
            --j;
        }
        duration[j] = value;
        Sleep(400);
    }
    printf("Outlook repaint %ldx%ld (10 samples): median %.1f ms, range %.1f to %.1f ms\n",
            rect.right, rect.bottom, (duration[4] + duration[5]) / 2, duration[0], duration[9]);
    return 0;
}

/* Reuse Outlook without a second Click-to-Run startup while the package
 * is locked. Prefer the Explorer and honor its modal dialog, if any. */
static BOOL CALLBACK find_explorer(HWND h, LPARAM unused)
{
    if (!outlook(h) || !IsWindowVisible(h)) return TRUE;
    if (!pending) pending=h;
    if (!FindWindowExW(h,NULL,L"OutlookGrid",NULL)) return TRUE;
    pending=h;
    return FALSE;
}

static void restore_for_launch(HWND h)
{
    if (IsIconic(h) && ShowWindowAsync(h,SW_RESTORE)) {
        /* Do not position the minimized icon. Bound the wait for Outlook
         * to expose the restored coordinates on its own UI thread. */
        for (int i=0;i<15 && IsIconic(h);i++) Sleep(20);
    }
    recover_position(h,TRUE,0);
}

static HANDLE open_outlook(void)
{
    PROCESSENTRY32W entry={.dwSize=sizeof entry};
    HANDLE process=NULL, list=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);
    if (list==INVALID_HANDLE_VALUE) return NULL;
    for (BOOL more=Process32FirstW(list,&entry);more && !process;more=Process32NextW(list,&entry))
        if (!lstrcmpiW(entry.szExeFile,L"OUTLOOK.EXE"))
            process=OpenProcess(SYNCHRONIZE,FALSE,entry.th32ProcessID);
    CloseHandle(list);
    return process;
}

/* Without a window, Outlook is still starting or already closing. Wait up to a
 * minute to find out. Return 10 if it has ended, so that it can start again.
 * Return 11 if it has a window but does not respond for ten seconds. */
static int activate(void)
{
    HANDLE process=NULL;
    pending=NULL;
    for (int i=0;i<120;i++) {
        EnumWindows(find_explorer,0);
        if (pending) break;
        if (!process && !(process=open_outlook())) return 10;
        if (WaitForSingleObject(process,500)!=WAIT_TIMEOUT) return 10;
    }
    if (!pending) return 0;
    DWORD_PTR result;
    SetLastError(0);
    if (!SendMessageTimeoutW(pending,WM_NULL,0,0,SMTO_NORMAL,10000,&result) &&
        GetLastError()==ERROR_TIMEOUT) return 11;
    restore_for_launch(pending);
    HWND h=GetLastActivePopup(pending);
    if (!h || !IsWindowVisible(h) || IsWindowEnabled(pending)) h=pending;
    if (h!=pending) restore_for_launch(h);
    SetForegroundWindow(h);
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !lstrcmpA(argv[1], "activate")) return activate();
    if (argc == 2 && !lstrcmpA(argv[1], "benchmark")) return benchmark();
    if (argc == 1) {
        EnumWindows(find_window, TRUE);
        printf("Outlook redraw: %u\n", paints);
        return paints ? 0 : 1;
    }
    if (argc == 2 && !lstrcmpA(argv[1], "check")) {
        probe_headers();
        printf("Outlook headers checked: %u, redraws requested: %u\n", checked, repaired);
        printf("Outlook side panes checked: %u, redraws requested: %u\n",side_checked,side_repaired);
        printf("Outlook message controls checked: %u, refreshes requested: %u\n",details_checked,details_repaired);
        return (checked || side_checked || details_checked) ? 0 : 1;
    }
    if (argc != 2 || lstrcmpA(argv[1], "watch")) return 2;
    HANDLE mutex = CreateMutexW(NULL, FALSE, L"Local\\MS365OutlookRedraw");
    if (!mutex) return 3;
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    /* A question about safe mode or a sign-in can hold back the main window for minutes. */
    for (int i = 0; EnumWindows(find_window, FALSE), !target; i++) {
        if (i >= 80) {
            HANDLE running = open_outlook();
            if (!running) return 4;
            CloseHandle(running);
        }
        Sleep(500);
    }
    /* A launch of its own would take another container while Outlook is loading. */
    if (GetEnvironmentVariableW(L"MS365_START_CHAT", NULL, 0)) {
        WCHAR command[] = L"C:\\windows\\system32\\ms365-chat.exe --watch";
        STARTUPINFOW info = {.cb = sizeof info};
        PROCESS_INFORMATION chat;
        if (CreateProcessW(NULL, command, NULL, NULL, FALSE, 0, NULL, NULL, &info, &chat)) {
            CloseHandle(chat.hThread);
            CloseHandle(chat.hProcess);
        }
    }
    HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, target);
    if (!process) return 5;
    const DWORD events[] = {EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_MINIMIZEEND, EVENT_OBJECT_SHOW, EVENT_OBJECT_HIDE};
    for (unsigned i = 0; i < sizeof events / sizeof *events; i++)
        if (!SetWinEventHook(events[i], events[i], NULL, on_event, target, 0,
                             WINEVENT_OUTOFCONTEXT)) return 6;
    UINT_PTR probe = SetTimer(NULL, 0, 750, NULL);
    if (!probe) return 7;
    probe_headers();
    if (!set_pace()) return 7;
    MSG msg;
    while (MsgWaitForMultipleObjects(1, &process, FALSE, INFINITE, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) return 0;
            if (msg.message == WM_TIMER && preview_timer && msg.wParam == preview_timer) {
                check_new_preview();
                continue;
            }
            if (msg.message == WM_TIMER && typing_timer && msg.wParam == typing_timer) {
                ULONGLONG now=GetTickCount64();
                check_restores(now);
                sample_drafts(now);
                check_caret();
                continue;
            }
            if (msg.message == WM_TIMER && msg.wParam == scroll_timer) {
                if (scroll_fast) refresh_scroll();
                else set_pace();
                continue;
            }
            if (msg.message == WM_TIMER && msg.wParam == probe) {
                follow_display(read_screen());
                probe_headers();
                set_pace();
                continue;
            }
            DispatchMessageW(&msg);
        }
    }
    while (restores) cancel_restore(restores->root);
    DWORD status;
    if (GetExitCodeProcess(process, &status) && status != STILL_ACTIVE)
        printf("Outlook exit status: 0x%08lx\n", status);
    CloseHandle(process);
    printf("Outlook repairs: header %u, rail %u, folders %u, attachments %u, meeting %u, draft %u, "
           "ribbon %u, main ribbon %u, scrollbar %u, display %u\n",
           repairs[HEADER], repairs[RAIL], repairs[FOLDERS], repairs[ATTACHMENT], repairs[MEETING], repairs[DRAFT],
           repairs[RIBBON], repairs[MAIN_RIBBON], repairs[SCROLLBAR], paints);
    return 0;
}
