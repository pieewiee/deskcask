/* A Teams action for Outlook's compact NetUI card on Wine.
 * Inspect only the geometry until the user clicks our button. */
typedef struct {
    HWND card;
    RECT rect;
    unsigned header, details;
    HWND fields[12];
} Card;

static BOOL named(HWND w, const WCHAR *name)
{
    WCHAR cls[96];
    return GetClassNameW(w,cls,96) && !lstrcmpiW(cls,name);
}

static BOOL CALLBACK card_field(HWND w, LPARAM context)
{
    Card *c=(Card *)context;
    RECT r;
    if (!IsWindowVisible(w) || !named(w,L"RICHEDIT60W") ||
        !named(GetParent(w),L"NetUICtrlNotifySink") || !GetWindowRect(w,&r)) return TRUE;
    int width=c->rect.right-c->rect.left;
    if (r.right-r.left < width/2 || r.bottom-r.top > width/9) return TRUE;
    int y=r.top-c->rect.top;
    if (y<width/3) c->header++;
    if (y>width*2/5) {
        if (c->details<ARRAYSIZE(c->fields)) c->fields[c->details]=w;
        c->details++;
    }
    return TRUE;
}

static BOOL compact_card(HWND w, DWORD pid, Card *c)
{
    DWORD owner=0;
    *c=(Card){.card=w};
    if (!w || !GetWindowThreadProcessId(w,&owner) || owner!=pid || !IsWindowVisible(w) ||
        !named(w,L"Net UI Tool Window Layered") ||
        !FindWindowExW(w,NULL,L"NetUIHWND",NULL) || !GetWindowRect(w,&c->rect)) return FALSE;
    int width=c->rect.right-c->rect.left, height=c->rect.bottom-c->rect.top;
    if (width<260 || width>900 || height<width/2 || height>width*3) return FALSE;
    EnumChildWindows(w,card_field,(LPARAM)c);
    return c->header && c->details && c->details<=ARRAYSIZE(c->fields);
}

/* No guessing when several distinct addresses are visible. */
static BOOL card_recipient(const Card *c, char link[1024])
{
    link[0]=0;
    for (unsigned i=0; i<c->details; ++i) {
        WCHAR value[280]={0};
        DWORD_PTR length=0;
        if (!IsWindowVisible(c->fields[i]) || !IsChild(c->card,c->fields[i]) ||
            !SendMessageTimeoutW(c->fields[i],WM_GETTEXT,ARRAYSIZE(value),(LPARAM)value,
                                 SMTO_ABORTIFHUNG|SMTO_BLOCK,100,&length)) return FALSE;
        if (length>=ARRAYSIZE(value)-1) return FALSE;
        if (!length) continue;
        char input[300]="sip:", next[1024];
        if (!WideCharToMultiByte(CP_UTF8,0,value,-1,input+4,sizeof(input)-4,NULL,NULL) ||
            !strchr(input,'@')) continue;
        if (strchr(input,'%') || !chat_link(input,next)) return FALSE;
        if (*link && _stricmp(link,next)) return FALSE;
        strcpy(link,next);
    }
    return *link!=0;
}

/* Ask NetUI once when a card appears. Use the exact position of a disabled
 * chat control only. Leave enabled Office actions and other controls alone. */
static BOOL chat_slot(const Card *c, RECT *slot)
{
    HWND ui=FindWindowExW(c->card,NULL,L"NetUIHWND",NULL);
    IAccessible *root=NULL;
    if (!ui || FAILED(AccessibleObjectFromWindow(ui,OBJID_CLIENT,&IID_IAccessible,(void **)&root))
        || !root) return FALSE;
    VARIANT children[32]={0};
    LONG count=0;
    BOOL found=FALSE;
    AccessibleChildren(root,0,ARRAYSIZE(children),children,&count);
    for (LONG i=0;i<count;++i) {
        IAccessible *item=NULL;
        VARIANT id={.vt=VT_I4},role={0},state={0};
        if (children[i].vt==VT_DISPATCH && children[i].pdispVal)
            IDispatch_QueryInterface(children[i].pdispVal,&IID_IAccessible,(void **)&item);
        else if (children[i].vt==VT_I4) id=children[i];
        IAccessible *node=item?item:root;
        if (!found && SUCCEEDED(IAccessible_get_accRole(node,id,&role)) && role.vt==VT_I4 &&
            role.lVal==ROLE_SYSTEM_PUSHBUTTON && SUCCEEDED(IAccessible_get_accState(node,id,&state)) &&
            state.vt==VT_I4 && (state.lVal&STATE_SYSTEM_UNAVAILABLE) &&
            !(state.lVal&(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN))) {
            LONG x,y,w,h;
            BSTR label=NULL;
            if (SUCCEEDED(IAccessible_accLocation(node,&x,&y,&w,&h,id)) &&
                w>=20 && w<=64 && h==w && x>=c->rect.left && x+w<=c->rect.right &&
                y>=c->rect.top && y+h<=c->rect.bottom &&
                SUCCEEDED(IAccessible_get_accName(node,id,&label)) && label) {
                CharLowerBuffW(label,SysStringLen(label));
                if (wcsstr(label,L"chat") || wcsstr(label,L"sofortnachricht")) {
                    SetRect(slot,x-c->rect.left,y-c->rect.top,x-c->rect.left+w,y-c->rect.top+h);
                    found=TRUE;
                }
            }
            SysFreeString(label);
        }
        VariantClear(&role);
        VariantClear(&state);
        if (item) IAccessible_Release(item);
        VariantClear(&children[i]);
    }
    IAccessible_Release(root);
    return found;
}

static DWORD outlook_pid;
static RECT slot;
static BOOL in_row;
static HWND current,button;
static BOOL pressed, failed;
static BOOL open_chat(const char *link);
static BOOL (*launch_chat)(const char *)=open_chat;

static LRESULT CALLBACK action_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
        pressed=TRUE;
        SetCapture(w);
        InvalidateRect(w,NULL,FALSE);
        return 0;
    case WM_LBUTTONUP: {
        BOOL clicked=pressed;
        pressed=FALSE;
        if (GetCapture()==w) ReleaseCapture();
        RECT r;
        GetClientRect(w,&r);
        POINT point={(SHORT)LOWORD(lp),(SHORT)HIWORD(lp)};
        Card c;
        if (clicked && PtInRect(&r,point) && compact_card(current,outlook_pid,&c)) {
            char link[1024];
            failed=!card_recipient(&c,link) || !IsWindowVisible(current) || !launch_chat(link);
        }
        InvalidateRect(w,NULL,FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        pressed=FALSE;
        InvalidateRect(w,NULL,FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(w,&ps);
        RECT r;
        GetClientRect(w,&r);
        SetDCBrushColor(dc,pressed?RGB(64,68,143):RGB(82,88,176));
        FillRect(dc,&r,GetStockObject(DC_BRUSH));
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(255,255,255));
        SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
        const WCHAR *text=in_row?(failed?L"!":L"T"):(failed?L"Chat unavailable":L"Teams Chat");
        DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        EndPaint(w,&ps);
        return 0;
    }
    }
    return DefWindowProcW(w,msg,wp,lp);
}

static void track_card(void)
{
    DWORD pid=0;
    HWND fg=GetForegroundWindow(), w=NULL;
    Card c;
    GetWindowThreadProcessId(fg,&pid);
    if (pid==outlook_pid) {
        while ((w=FindWindowExW(NULL,w,L"Net UI Tool Window Layered",NULL)))
            if (compact_card(w,outlook_pid,&c)) break;
    }
    if (w!=current || (button && !IsWindow(button))) {
        if (button && IsWindow(button)) DestroyWindow(button);
        current=w;
        button=NULL;
        failed=pressed=FALSE;
    }
    if (!w) return;
    if (!button) {
        in_row=chat_slot(&c,&slot);
        if (!IsWindowVisible(w)) return;
        button=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"MS365TeamsAction",L"Teams Chat",
            WS_POPUP,0,0,0,0,w,NULL,GetModuleHandleW(NULL),NULL);
        if (!button) return;
    }
    MONITORINFO m={.cbSize=sizeof m};
    if (!GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&m)) return;
    /* A separate edge button is the fallback for other NetUI versions. */
    int width=116, height=32, x=c.rect.right, y=c.rect.top+(c.rect.right-c.rect.left)/3;
    if (in_row) {
        x=c.rect.left+slot.left;
        y=c.rect.top+slot.top;
        width=slot.right-slot.left;
        height=slot.bottom-slot.top;
    } else if (x+width>m.rcWork.right) x=c.rect.left-width;
    if (x<m.rcWork.left || y<m.rcWork.top || y+height>m.rcWork.bottom) {
        ShowWindow(button,SW_HIDE);
        return;
    }
    RECT old;
    if (!IsWindowVisible(button) || !GetWindowRect(button,&old) || old.left!=x || old.top!=y)
        SetWindowPos(button,HWND_TOP,x,y,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
}

static int watch_cards(void)
{
    HANDLE mutex=CreateMutexW(NULL,FALSE,L"Local\\MS365TeamsAction");
    if (!mutex) return 6;
    if (GetLastError()==ERROR_ALREADY_EXISTS) return 0;
    HWND main=NULL;
    for (int i=0; i<120 && !main; i++) {
        main=FindWindowW(L"rctrl_renwnd32",NULL);
        if (!main) Sleep(500);
    }
    if (!main || !GetWindowThreadProcessId(main,&outlook_pid)) return 7;
    HANDLE process=OpenProcess(SYNCHRONIZE|PROCESS_QUERY_LIMITED_INFORMATION,FALSE,outlook_pid);
    WCHAR path[MAX_PATH];
    DWORD size=ARRAYSIZE(path);
    if (!process || !QueryFullProcessImageNameW(process,0,path,&size) ||
        !wcsrchr(path,L'\\') || lstrcmpiW(wcsrchr(path,L'\\'),L"\\OUTLOOK.EXE")) return 8;
    if (FAILED(CoInitialize(NULL))) return 9;
    WNDCLASSW cls={.lpfnWndProc=action_proc,.hInstance=GetModuleHandleW(NULL),
                   .hCursor=LoadCursorW(NULL,IDC_HAND),.lpszClassName=L"MS365TeamsAction"};
    if (!RegisterClassW(&cls)) return 9;
    UINT_PTR tick=SetTimer(NULL,0,300,NULL);
    if (!tick) return 10;
    MSG msg;
    while (MsgWaitForMultipleObjects(1,&process,FALSE,INFINITE,QS_ALLINPUT)==WAIT_OBJECT_0+1) {
        while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
            if (msg.message==WM_TIMER && msg.wParam==tick) track_card();
            else DispatchMessageW(&msg);
        }
    }
    return 0;
}
