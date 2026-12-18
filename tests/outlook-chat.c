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
    return !strcmp(link,CHAT_PREFIX "alice%2Btest%40example.invalid");
}

static int card_test(void)
{
    HWND card=fake_window(NULL,L"Net UI Tool Window Layered",L"",-9000,-9000,356,517);
    HWND ui=fake_window(card,L"NetUIHWND",L"",0,0,356,517);
    DWORD pid=GetCurrentProcessId();
    Card c;
    char link[1024];
    if (!ui || compact_card(card,pid,&c)) return 10;
    fake_field(ui,50,L"Example");
    fake_field(ui,181,L"Information");
    if (compact_card(card,pid+1,&c) || !compact_card(card,pid,&c) || card_recipient(&c,link)) return 11;
    fake_field(ui,204,L"alice+test@example.invalid");
    HWND extra=fake_field(ui,227,L"sip:alice+test@example.invalid");
    if (!compact_card(card,pid,&c) || !card_recipient(&c,link) ||
        strcmp(link,CHAT_PREFIX "alice%2Btest%40example.invalid")) return 12;
    HWND action=fake_window(card,L"TestAction",L"Teams Chat",169,99,24,24);
    current=card;
    outlook_pid=pid;
    launch_chat=fake_launch;
    action_proc(action,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count) return 15;
    action_proc(action,WM_LBUTTONDOWN,0,MAKELPARAM(12,12));
    action_proc(action,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count!=1 || failed) return 16;
    SetWindowTextW(extra,L"bob@example.invalid");
    action_proc(action,WM_LBUTTONDOWN,0,MAKELPARAM(12,12));
    action_proc(action,WM_LBUTTONUP,0,MAKELPARAM(12,12));
    if (launch_count!=1 || !failed) return 17;
    if (card_recipient(&c,link)) return 13;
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
        if (!chat_link(inputs[i],link) || strcmp(link,CHAT_PREFIX "alice%2Btest%40example.invalid")) return 1;
    for (unsigned i=0; reject[i]; ++i) if (chat_link(reject[i],link)) return 2;
    puts("test: chat link normalization and rejection passed");
    int status=card_test();
    return status ? status : registry_test();
}
