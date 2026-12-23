#define main handler_main
#include "../tools/outlook-chat.c"
#undef main
/* Use a private test key even if a real IM client is already installed. */
static int registry_test(void)
{
    char path[128], value[256];
    snprintf(path,sizeof path,"Software\\MS365Test-%lu-%llu",GetCurrentProcessId(),GetTickCount64());
    HKEY test, classes;
    DWORD created;
    if (RegCreateKeyExA(HKEY_CURRENT_USER,path,0,NULL,0,KEY_ALL_ACCESS,NULL,&test,&created) ||
        created!=REG_CREATED_NEW_KEY) return 3;
    int result=4;
    if (RegCreateKeyA(test,"Software\\Classes",&classes)) goto done;
    if (RegSetKeyValueA(classes,"sip",NULL,REG_SZ,"other",6) ||
        register_chat(classes,test,FALSE) || register_chat(classes,test,FALSE)) goto close;
    DWORD size=sizeof value;
    if (RegGetValueA(classes,"ms-sfb\\shell\\open\\command",NULL,RRF_RT_REG_SZ,NULL,value,&size)
        || strcmp(value,"\"C:\\windows\\system32\\ms365-chat.exe\" \"%1\"")) goto close;
    if (RegSetKeyValueA(classes,"im\\shell\\open\\command",NULL,REG_SZ,"changed",8) ||
        register_chat(classes,test,TRUE) || register_chat(classes,test,TRUE)) goto close;
    size=sizeof value;
    if (RegGetValueA(classes,"sip",NULL,RRF_RT_REG_SZ,NULL,value,&size) || strcmp(value,"other")) goto close;
    size=sizeof value;
    if (RegGetValueA(classes,"im\\shell\\open\\command",NULL,RRF_RT_REG_SZ,NULL,value,&size)
        || strcmp(value,"changed")) goto close;
    if (RegGetValueA(classes,"ms-sfb",NULL,RRF_RT_REG_SZ,NULL,NULL,NULL)!=ERROR_FILE_NOT_FOUND) goto close;
    /* Notice a registration that programs cannot see under the root they search. */
    HKEY hidden;
    if (RegCreateKeyA(test,"Other",&hidden)) goto close;
    int unseen=register_chat(classes,hidden,FALSE);
    RegCloseKey(hidden);
    if (unseen!=10) goto close;
    result=0;
close:
    RegCloseKey(classes);
done:
    RegCloseKey(test);
    RegDeleteTreeA(HKEY_CURRENT_USER,path);
    if (!result) puts("test: chat registration, preservation and removal passed");
    return result;
}
static HWND fake_window(HWND parent, const WCHAR *name, const WCHAR *value, int x, int y, int w, int h)
{
    WNDCLASSW cls={.lpfnWndProc=DefWindowProcW,.hInstance=GetModuleHandleW(NULL),.lpszClassName=name};
    RegisterClassW(&cls);
    HWND window=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOOLWINDOW,name,value,
       parent?WS_CHILD|WS_VISIBLE:WS_POPUP,x,y,w,h,parent,NULL,cls.hInstance,NULL);
    if (!parent) ShowWindow(window,SW_SHOWNOACTIVATE);
    return window;
}

static HWND fake_field(HWND parent,int y,const WCHAR *text)
{
    HWND sink=fake_window(parent,L"NetUICtrlNotifySink",L"",48,y,269,17);
    return fake_window(sink,L"RICHEDIT60W",text,0,0,269,17);
}

static int launch_count;
static BOOL fake_launch(const char *link)
{
    launch_count++;
    return !strcmp(link,launch_count==1 ? CHAT_PREFIX "alice%2Btest%40example.invalid" :
                                        CALL_PREFIX "alice%2Btest%40example.invalid");
}

static int card_test(void)
{
    HDC dc=CreateCompatibleDC(NULL);
    HBITMAP image=CreateBitmap(24,24,1,1,NULL);
    HGDIOBJ old=SelectObject(dc,image);
    PatBlt(dc,0,0,24,24,BLACKNESS);
    draw_handset(dc,(RECT){0,0,24,24});
    BOOL drawn=GetPixel(dc,7,7)==RGB(255,255,255) && GetPixel(dc,17,17)==RGB(255,255,255)
             && GetPixel(dc,18,6)==RGB(0,0,0);
    SelectObject(dc,old);
    DeleteObject(image);
    DeleteDC(dc);
    if (!drawn) return 21;
    RECT phone={101,99,117,115}, expected={97,95,121,119};
    assign_slot(phone,L"videoanruf");
    if (!IsRectEmpty(&actions[CALL].slot)) return 22;
    assign_slot(phone,L"telefon");
    if (!EqualRect(&actions[CALL].slot,&expected)) return 23;
    RECT chat={169,99,193,123}, aligned={97,99,121,123};
    align_actions(chat,&actions[CALL].slot);
    if (!EqualRect(&actions[CALL].slot,&aligned)) return 24;
    HWND card=fake_window(NULL,L"Net UI Tool Window Layered",L"",-9000,-9000,356,517);
    HWND ui=fake_window(card,L"NetUIHWND",L"",0,0,356,517);
    DWORD pid=GetCurrentProcessId();
    Card c;
    char link[1024];
    if (!ui || compact_card(card,pid,&c)) return 10;
    fake_field(ui,50,L"Example");
    fake_field(ui,181,L"Information");
    if (compact_card(card,pid+1,&c) || !compact_card(card,pid,&c) || card_recipient(&c,FALSE,link)) return 11;
    fake_field(ui,204,L"alice+test@example.invalid");
    HWND extra=fake_field(ui,227,L"sip:alice+test@example.invalid");
    if (!compact_card(card,pid,&c) || !card_recipient(&c,FALSE,link) ||
        strcmp(link,CHAT_PREFIX "alice%2Btest%40example.invalid")) return 12;
    HWND action=fake_window(card,L"TestAction",L"Teams Chat",169,99,24,24);
    current=card;
    outlook_pid=pid;
    launch_teams=fake_launch;
    action_proc(action,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count) return 15;
    action_proc(action,WM_LBUTTONDOWN,0,MAKELPARAM(12,12));
    action_proc(action,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count!=1 || actions[CHAT].failed) return 16;
    HWND call=fake_window(card,L"TestAction",L"Teams Call",225,99,24,24);
    actions[CALL].window=call;
    action_proc(call,WM_LBUTTONDOWN,0,MAKELPARAM(12,12));
    action_proc(call,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count!=2 || actions[CALL].failed) return 18;
    SetWindowTextW(extra,L"bob@example.invalid");
    action_proc(call,WM_LBUTTONDOWN,0,MAKELPARAM(12,12));
    action_proc(call,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count!=2 || !actions[CALL].failed) return 19;
    action_proc(action,WM_LBUTTONDOWN,0,MAKELPARAM(12,12));
    action_proc(action,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count!=2 || !actions[CHAT].failed) return 17;
    if (card_recipient(&c,FALSE,link)) return 13;
    ShowWindow(card,SW_HIDE);
    if (compact_card(card,pid,&c)) return 14;
    DestroyWindow(card);
    puts("test: compact card detection, click handling and recipient selection passed");
    return 0;
}

int main(void)
{
    char link[1024];
    const char *inputs[] = {"ms-sfb://chat?id=sip%3Aalice%2Btest%40example.invalid",
        "sip:alice+test@example.invalid", "im:sip:alice+test@example.invalid",
        "MS-SFB://CHAT?ID=alice+test@example.invalid", CHAT_PREFIX "alice%2Btest%40example.invalid", NULL};
    const char *reject[] = {"ms-sfb://call?id=alice@example.invalid", "sip:", "sip:bad%00@example.org",
        "sip:a@example.org?message=test", "sip:a@example.org%26message=bad", "sip:a@example.org,b@example.org",
        "im:user@@example.org", "sip:foo@bar.", "sip:x@y..com", "sip:user%0a@example.org", "im:%",
        "ms-sfb://chat?id=a@example.org&users=b@example.org","https://example.org",NULL};
    for (unsigned i=0; inputs[i]; ++i)
        if (!teams_link(inputs[i],FALSE,link) || strcmp(link,CHAT_PREFIX "alice%2Btest%40example.invalid")) return 1;
    for (unsigned i=0; reject[i]; ++i) if (teams_link(reject[i],FALSE,link)) return 2;
    if (!teams_link("ms-sfb://call?id=sip%3Aalice%2Btest%40example.invalid",TRUE,link) ||
        strcmp(link,CALL_PREFIX "alice%2Btest%40example.invalid") ||
        teams_link("ms-sfb://chat?id=a@example.org",TRUE,link) ||
        teams_link("ms-sfb://call?id=a@example.org&withVideo=true",TRUE,link) ||
        teams_link("ms-sfb://call?id=a@example.org,b@example.org",TRUE,link)) return 20;
    puts("test: chat and call link normalization and rejection passed");
    int status=card_test();
    return status ? status : registry_test();
}
