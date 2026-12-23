/* Translate a single Outlook chat target to a Teams deep link.
 * No contact lookup, browser history, clipboard or message body is needed. */
#define COBJMACROS
#define UNICODE
#include <windows.h>
#include <shellapi.h>
#include <oleacc.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#ifndef CHAT_SCHEME
#define CHAT_SCHEME "msteams"
#endif
#define CALL_PREFIX CHAT_SCHEME "://teams.microsoft.com/l/call/0/0?users="
#define CHAT_PREFIX CHAT_SCHEME "://teams.microsoft.com/l/chat/0/0?users="

static int hexval(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static BOOL teams_link(const char *url, BOOL call, char output[1024])
{
    const char *chat_prefixes[] = {"ms-sfb://chat?id=", "sip:", "im:", CHAT_PREFIX, NULL};
    const char *call_prefixes[] = {"ms-sfb://call?id=", CALL_PREFIX, "sip:", NULL};
    const char **prefixes = call ? call_prefixes : chat_prefixes;
    unsigned i;
    for (i = 0; prefixes[i]; i++)
        if (!_strnicmp(url, prefixes[i], strlen(prefixes[i]))) break;
    if (!prefixes[i]) return FALSE;
    url += strlen(prefixes[i]);
    char address[264];
    size_t n = 0;
    while (*url) {
        if (n == sizeof(address)-1) return FALSE;
        unsigned char c = *url++;
        if (c == '%') {
            if (!url[0] || !url[1]) return FALSE;
            int a = hexval(url[0]), b = hexval(url[1]);
            if (a < 0 || b < 0) return FALSE;
            c = (unsigned char)(a*16+b);
            url += 2;
        }
        if (c < 33 || c > 126) return FALSE;
        address[n++] = c;
    }
    address[n] = 0;
    const char *user = !_strnicmp(address, "sip:", 4) ? address+4 : address;
    const char *at = strchr(user, '@');
    if (!at || at == user || at-user > 64 || !at[1] || !strchr(at+1, '.') ||
        strlen(user)>254 || user[0]=='.' || at[-1]=='.' || strstr(user, "..")) return FALSE;
    strcpy(output, call ? CALL_PREFIX : CHAT_PREFIX);
    char *dest = output + strlen(output);
    const char *hex = "0123456789ABCDEF";
    for (const char *p = user; *p; ++p) {
        unsigned char c = *p;
        if ((c>='a' && c<='z') || (c>='A' && c<='Z') || (c>='0' && c<='9') ||
            c=='.' || c=='-' || (p<at && c=='_')) {
            if (p>at && (c=='.' || c=='-') && (p==at+1 || !p[1] || p[-1]=='.' || p[1]=='.')) return FALSE;
            *dest++ = c;
        } else if (p==at || (p<at && (c=='+' || c=='\''))) {
            *dest++ = '%'; *dest++ = hex[c>>4]; *dest++ = hex[c&15];
        } else return FALSE;
    }
    *dest = 0;
    return TRUE;
}

/* Only add missing associations in the current Wine prefix. Wine does not show classes of the
 * current user under HKEY_CLASSES_ROOT, so programs only find those of the machine. */
static int register_chat(HKEY classes, HKEY root, BOOL remove)
{
    const char *names[] = {"ms-sfb", "sip", "im", "msteams", NULL};
    for (unsigned i=0;names[i];++i) {
        char path[128];
        const char *name = names[i];
        const char *cmd = !strcmp(name,"msteams")
            ? "\"C:\\windows\\system32\\winebrowser.exe\" \"%1\""
            : "\"C:\\windows\\system32\\ms365-chat.exe\" \"%1\"";
        const char title[] = "URL:Teams Companion";
        snprintf(path,sizeof path,"Software\\Classes\\%s",name);
        if (remove) {
            char command[256], subkey[160];
            DWORD size=sizeof command;
            snprintf(subkey,sizeof subkey,"%s\\shell\\open\\command",path);
            if (RegGetValueA(root,subkey,NULL,RRF_RT_REG_SZ,NULL,command,&size)
                || strcmp(command,cmd)) continue;
            size=sizeof command;
            if (RegGetValueA(root,path,NULL,RRF_RT_REG_SZ,NULL,command,&size)
                || strcmp(command,title)) continue;
            if (RegDeleteTreeA(root,path)) return 9;
            printf("Removed chat protocol: %s\n",name);
            continue;
        }
        HKEY key;
        LSTATUS rc = RegOpenKeyExA(classes, name, 0, KEY_QUERY_VALUE, &key);
        if (rc == ERROR_SUCCESS) {
            RegCloseKey(key);
            printf("Existing protocol preserved: %s\n",name);
            continue;
        }
        if (rc != ERROR_FILE_NOT_FOUND) return 6;
        DWORD disposition;
        if (RegCreateKeyExA(root, path, 0, NULL, 0, KEY_WRITE, NULL, &key,
                            &disposition) != ERROR_SUCCESS) return 7;
        if (disposition != REG_CREATED_NEW_KEY) {RegCloseKey(key); continue;}
        rc = RegSetValueExA(key,NULL,0,REG_SZ,(const BYTE *)title,sizeof title);
        if (!rc) rc = RegSetValueExA(key,"URL Protocol",0,REG_SZ,(const BYTE *)"",1);
        if (!rc) rc = RegSetKeyValueA(key,"shell\\open\\command",NULL,REG_SZ,cmd,strlen(cmd)+1);
        RegCloseKey(key);
        if (rc) { RegDeleteTreeA(root,path); return 8; }
        snprintf(path,sizeof path,"%s\\shell\\open\\command",name);
        if (RegGetValueA(classes,path,NULL,RRF_RT_REG_SZ,NULL,NULL,NULL)) return 10;
        printf("Registered chat protocol: %s\n",name);
    }
    return 0;
}

#include "outlook-card.h"

static BOOL open_teams(const char *link)
{
    WCHAR exe[MAX_PATH], args[1024];
    UINT len = GetSystemDirectoryW(exe, MAX_PATH);
    if (!len || len + 17 >= MAX_PATH) return FALSE;
    wcscat(exe, L"\\winebrowser.exe");
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, link, -1, args, 1024)) return FALSE;
    return (INT_PTR)ShellExecuteW(NULL, L"open", exe, args, NULL, SW_SHOWNORMAL) > 32;
}

int main(int argc, char **argv)
{
    BOOL remove=argc == 2 && !strcmp(argv[1],"--unregister");
    if (remove || (argc == 2 && !strcmp(argv[1],"--register"))) {
        /* Earlier versions registered for the current user. */
        int rc=register_chat(HKEY_CLASSES_ROOT,HKEY_CURRENT_USER,TRUE);
        return rc ? rc : register_chat(HKEY_CLASSES_ROOT,HKEY_LOCAL_MACHINE,remove);
    }
    if (argc == 2 && !strcmp(argv[1],"--watch")) return watch_cards();
    char link[1024];
    if (argc != 2) return 2;
    BOOL call=!_strnicmp(argv[1],"ms-sfb://call?",14) ||
              !_strnicmp(argv[1],CALL_PREFIX,strlen(CALL_PREFIX));
    if (!teams_link(argv[1],call,link)) return 2;
    return open_teams(link) ? 0 : 5;
}
