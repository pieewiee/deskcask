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
    return registry_test();
}
