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
static BOOL card_recipient(const Card *c, BOOL call, char link[1024])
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
        if (strchr(input,'%') || !teams_link(input,call,next)) return FALSE;
        if (*link && _stricmp(link,next)) return FALSE;
        strcpy(link,next);
    }
    return *link!=0;
}

typedef struct {
    HWND window;
    RECT slot;
    BOOL in_row, pressed, failed;
} Action;
enum { CHAT, CALL, ACTIONS };
static Action actions[ACTIONS];

/* Ask NetUI once when a card appears. Use a disabled chat or call control
 * if present. Otherwise place Call beyond the last visible action. */
static void assign_slot(RECT pos, const WCHAR *label)
{
    if (wcsstr(label,L"chat") || wcsstr(label,L"sofortnachricht"))
        actions[CHAT].slot=pos;
    else if (!wcsstr(label,L"video") && (wcsstr(label,L"anruf") || wcsstr(label,L"call") ||
             wcsstr(label,L"telefon") || wcsstr(label,L"phone"))) {
        /* Outlook also uses a small 16px phone icon in the action row. */
        if (pos.right-pos.left==16) InflateRect(&pos,4,4);
        actions[CALL].slot=pos;
    }
}

/* NetUI reports the small phone icon and the full chat button at the
 * same top coordinate. Keep the larger hit area centered horizontally
 * but align both visible buttons to the chat row. */
static void align_actions(RECT chat, RECT *call)
{
    if (IsRectEmpty(&chat) || IsRectEmpty(call)) return;
    int side=chat.bottom-chat.top;
    if (abs(call->top-chat.top)>side/2) return;
    int left=(call->left+call->right-side)/2;
    SetRect(call,left,chat.top,left+side,chat.bottom);
}

static void action_slots(const Card *c)
{
    HWND ui=FindWindowExW(c->card,NULL,L"NetUIHWND",NULL);
    IAccessible *root=NULL;
    if (!ui || FAILED(AccessibleObjectFromWindow(ui,OBJID_CLIENT,&IID_IAccessible,(void **)&root))
        || !root) return;
    VARIANT children[32]={0};
    LONG count=0;
    RECT visible[32];
    int used=0;
    AccessibleChildren(root,0,ARRAYSIZE(children),children,&count);
    for (LONG i=0;i<count;++i) {
        IAccessible *item=NULL;
        VARIANT id={.vt=VT_I4},role={0},state={0};
        if (children[i].vt==VT_DISPATCH && children[i].pdispVal)
            IDispatch_QueryInterface(children[i].pdispVal,&IID_IAccessible,(void **)&item);
        else if (children[i].vt==VT_I4) id=children[i];
        IAccessible *node=item?item:root;
        LONG x,y,w,h;
        if (SUCCEEDED(IAccessible_accLocation(node,&x,&y,&w,&h,id)) &&
            w>0 && h>0 && x>=c->rect.left && x+w<=c->rect.right &&
            y>=c->rect.top && y+h<=c->rect.bottom) {
            RECT *pos=&visible[used++];
            SetRect(pos,x-c->rect.left,y-c->rect.top,x-c->rect.left+w,y-c->rect.top+h);
            if (w>=16 && w<=64 && h==w &&
                SUCCEEDED(IAccessible_get_accRole(node,id,&role)) && role.vt==VT_I4 &&
                (role.lVal==ROLE_SYSTEM_PUSHBUTTON || role.lVal==ROLE_SYSTEM_BUTTONDROPDOWN) &&
                SUCCEEDED(IAccessible_get_accState(node,id,&state)) && state.vt==VT_I4 &&
                (state.lVal&STATE_SYSTEM_UNAVAILABLE) &&
                !(state.lVal&(STATE_SYSTEM_INVISIBLE|STATE_SYSTEM_OFFSCREEN))) {
                BSTR label=NULL;
                if (SUCCEEDED(IAccessible_get_accName(node,id,&label)) && label) {
                    CharLowerBuffW(label,SysStringLen(label));
                    assign_slot(*pos,label);
                }
                SysFreeString(label);
            }
        }
        VariantClear(&role);
        VariantClear(&state);
        if (item) IAccessible_Release(item);
        VariantClear(&children[i]);
    }
    IAccessible_Release(root);
    RECT chat=actions[CHAT].slot;
    if (!IsRectEmpty(&chat) && IsRectEmpty(&actions[CALL].slot)) {
        int end=chat.right;
        for (int i=0;i<used;i++)
            if (visible[i].top<chat.bottom && visible[i].bottom>chat.top)
                end=max(end,visible[i].right);
        int width=chat.right-chat.left;
        if (end+width+12<=c->rect.right-c->rect.left)
            SetRect(&actions[CALL].slot,end+4,chat.top,end+4+width,chat.bottom);
    }
    align_actions(chat,&actions[CALL].slot);
    for (int i=0;i<ACTIONS;i++) actions[i].in_row=!IsRectEmpty(&actions[i].slot);
}

static DWORD outlook_pid;
static HWND current;
static BOOL open_teams(const char *link);
static BOOL (*launch_teams)(const char *)=open_teams;

/* The default Wine GUI font lacks the telephone glyph. */
static void draw_handset(HDC dc, RECT r)
{
    POINT shape[]={{5,4},{9,4},{10,9},{8,11},{10,14},{13,16},{15,14},
                   {20,15},{20,19},{19,20},{16,20},{12,19},{8,16},{5,12},{4,8},{4,5}};
    for (unsigned i=0;i<ARRAYSIZE(shape);i++) {
        shape[i].x=MulDiv(shape[i].x,r.right,24);
        shape[i].y=MulDiv(shape[i].y,r.bottom,24);
    }
    HGDIOBJ pen=SelectObject(dc,GetStockObject(NULL_PEN));
    HGDIOBJ brush=SelectObject(dc,GetStockObject(WHITE_BRUSH));
    Polygon(dc,shape,ARRAYSIZE(shape));
    SelectObject(dc,brush);
    SelectObject(dc,pen);
}

static LRESULT CALLBACK action_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp)
{
    BOOL call=w==actions[CALL].window;
    Action *action=&actions[call?CALL:CHAT];
    switch (msg) {
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_LBUTTONDOWN:
        action->pressed=TRUE;
        SetCapture(w);
        InvalidateRect(w,NULL,FALSE);
        return 0;
    case WM_LBUTTONUP: {
        BOOL clicked=action->pressed;
        action->pressed=FALSE;
        if (GetCapture()==w) ReleaseCapture();
        RECT r;
        GetClientRect(w,&r);
        POINT point={(SHORT)LOWORD(lp),(SHORT)HIWORD(lp)};
        Card c;
        if (clicked && PtInRect(&r,point) && compact_card(current,outlook_pid,&c)) {
            char link[1024];
            action->failed=!card_recipient(&c,call,link) || !IsWindowVisible(current) || !launch_teams(link);
        }
        InvalidateRect(w,NULL,FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        action->pressed=FALSE;
        InvalidateRect(w,NULL,FALSE);
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(w,&ps);
        RECT r;
        GetClientRect(w,&r);
        SetDCBrushColor(dc,action->pressed?RGB(64,68,143):RGB(82,88,176));
        FillRect(dc,&r,GetStockObject(DC_BRUSH));
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,RGB(255,255,255));
        SelectObject(dc,GetStockObject(DEFAULT_GUI_FONT));
        if (action->in_row && call && !action->failed) draw_handset(dc,r);
        else {
            const WCHAR *text=action->in_row?L"T":(call?L"Teams Call":L"Teams Chat");
            if (action->failed) text=action->in_row?L"!":L"Unavailable";
            DrawTextW(dc,text,-1,&r,DT_SINGLELINE|DT_CENTER|DT_VCENTER);
        }
        EndPaint(w,&ps);
        return 0;
    }
    }
    return DefWindowProcW(w,msg,wp,lp);
}

static void position_action(HWND w, Card c, int id)
{
    Action *action=&actions[id];
    if (!action->window) {
        action->window=CreateWindowExW(WS_EX_TOOLWINDOW|WS_EX_NOACTIVATE,L"MS365TeamsAction",
            id==CALL?L"Teams Call":L"Teams Chat",WS_POPUP,0,0,0,0,w,NULL,GetModuleHandleW(NULL),NULL);
        if (!action->window) return;
    }
    HWND button=action->window;
    MONITORINFO m={.cbSize=sizeof m};
    if (!GetMonitorInfoW(MonitorFromWindow(w,MONITOR_DEFAULTTONEAREST),&m)) return;
    /* A separate edge button is the fallback for other NetUI versions. */
    int width=116, height=32, x=c.rect.right, y=c.rect.top+(c.rect.right-c.rect.left)/3;
    if (action->in_row) {
        RECT slot=action->slot;
        x=c.rect.left+slot.left;
        y=c.rect.top+slot.top;
        width=slot.right-slot.left;
        height=slot.bottom-slot.top;
    } else {
        if (x+width>m.rcWork.right) x=c.rect.left-width;
        if (id==CALL) y+=height+2;
    }
    if (x<m.rcWork.left || y<m.rcWork.top || y+height>m.rcWork.bottom) {
        ShowWindow(button,SW_HIDE);
        return;
    }
    RECT old;
    if (!IsWindowVisible(button) || !GetWindowRect(button,&old) || old.left!=x || old.top!=y)
        SetWindowPos(button,HWND_TOP,x,y,width,height,SWP_NOACTIVATE|SWP_SHOWWINDOW);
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
    if (w!=current) {
        for (int i=0;i<ACTIONS;i++) {
            if (actions[i].window && IsWindow(actions[i].window)) DestroyWindow(actions[i].window);
            actions[i]=(Action){0};
        }
        current=w;
        if (w) action_slots(&c);
    }
    if (!w || !IsWindowVisible(w)) return;
    for (int i=0;i<ACTIONS;i++) position_action(w,c,i);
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
