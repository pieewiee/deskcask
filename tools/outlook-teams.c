/* Outlook add-in: a "Teams meeting" button in the appointment window.
 *
 * Microsoft's own add-in needs the Windows Teams client. This one lets the
 * Linux Teams app create the meeting:
 *  1. It opens a "new meeting" link with subject and time, without attendees.
 *  2. Teams saves the entry. Teams Companion does that in the background and
 *     shows no window. In any other app the user clicks Save. Exchange syncs
 *     the entry to Outlook.
 *  3. The add-in copies join link and invitation text from that entry into the
 *     open appointment and deletes the entry.
 * The user sends the invitation from Outlook. Nothing is sent from here. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ole2.h>
#include <cguid.h>
#include <olectl.h>
#include <oleacc.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>

DEFINE_GUID(CLSID_TeamsMeeting,0x3b0d1c52,0x6f0a,0x4a57,0x9b,0x1e,0x52,0xd4,0x7e,0x36,0x50,0x11);
DEFINE_GUID(IID_Extensibility,0xb65ad801,0xabaf,0x11d0,0xbb,0x8b,0x00,0xa0,0xc9,0x0f,0x27,0x44);
DEFINE_GUID(IID_Ribbon,0x000c0396,0x0000,0x0000,0xc0,0x00,0x00,0x00,0x00,0x00,0x00,0x46);

#define CLSID_TEXT L"{3B0D1C52-6F0A-4A57-9B1E-52D47E365011}"
#define PROGID L"ms365.TeamsMeeting"
#define NEW_MEETING L"msteams://teams.microsoft.com/l/meeting/new?"
#define LINK_MAX 8000
#define STRING_PROPERTY L"http://schemas.microsoft.com/mapi/string/{00020329-0000-0000-C000-000000000046}/"
enum { DISPID_TEAMS=1000, DISPID_LOADED, DISPID_LABEL };

static HINSTANCE module;
static LONG objects;

/* ---------------------------------------------------------------- link text */

struct link { WCHAR text[LINK_MAX+48]; size_t len; BOOL full; };

static void add_raw(struct link *l, const WCHAR *s)
{
    size_t n=wcslen(s);
    if (l->full || l->len+n>=LINK_MAX) { l->full=TRUE; return; }
    memcpy(l->text+l->len,s,(n+1)*sizeof *s);
    l->len+=n;
}

/* Percent-encode everything except RFC 3986 unreserved characters. */
static void add_value(struct link *l, const WCHAR *s)
{
    int size=WideCharToMultiByte(CP_UTF8,0,s,-1,NULL,0,NULL,NULL);
    char *utf8=size>0 ? malloc(size) : NULL;
    if (!utf8) { l->full=TRUE; return; }
    WideCharToMultiByte(CP_UTF8,0,s,-1,utf8,size,NULL,NULL);
    for (const unsigned char *p=(unsigned char *)utf8;*p && !l->full;p++) {
        WCHAR out[4]={*p};
        if (!((*p>='a' && *p<='z') || (*p>='A' && *p<='Z') || (*p>='0' && *p<='9') || strchr("-._~",*p)))
            swprintf(out,4,L"%%%02X",*p);
        add_raw(l,out);
    }
    free(utf8);
}

/* A parameter that does not fit is left out as a whole. */
static BOOL add_param(struct link *l, const WCHAR *name, const WCHAR *value)
{
    size_t start=l->len;
    if (!value || !*value) return TRUE;
    if (l->text[l->len-1]!='?') add_raw(l,L"&");
    add_raw(l,name);
    add_raw(l,L"=");
    add_value(l,value);
    if (!l->full) return TRUE;
    l->len=start;
    l->text[start]=0;
    l->full=FALSE;
    return FALSE;
}

static BOOL utc_text(DATE date, WCHAR out[32])
{
    SYSTEMTIME t;
    if (!VariantTimeToSystemTime(date,&t)) return FALSE;
    swprintf(out,32,L"%04u-%02u-%02uT%02u:%02u:00+00:00",t.wYear,t.wMonth,t.wDay,t.wHour,t.wMinute);
    return TRUE;
}

/* Arguments are in reverse order, as in DISPPARAMS. */
static HRESULT call_args(IDispatch *d, const WCHAR *name, WORD flags, VARIANT *args, UINT count, VARIANT *result)
{
    DISPID id, put=DISPID_PROPERTYPUT;
    DISPPARAMS params={args,NULL,count,0};
    HRESULT hr;
    if (result) VariantInit(result);
    if (!d) return E_POINTER;
    if (flags==DISPATCH_PROPERTYPUT) { params.rgdispidNamedArgs=&put; params.cNamedArgs=1; }
    hr=IDispatch_GetIDsOfNames(d,&IID_NULL,(LPOLESTR *)&name,1,LOCALE_USER_DEFAULT,&id);
    if (SUCCEEDED(hr)) hr=IDispatch_Invoke(d,id,&IID_NULL,LOCALE_USER_DEFAULT,flags,&params,result,NULL,NULL);
    return hr;
}

static HRESULT call(IDispatch *d, const WCHAR *name, WORD flags, VARIANT *arg, VARIANT *result)
{
    return call_args(d,name,flags,arg,arg ? 1 : 0,result);
}

static VARIANT number_arg(long n) { VARIANT v; V_VT(&v)=VT_I4; V_I4(&v)=n; return v; }
static VARIANT text_arg(BSTR s) { VARIANT v; V_VT(&v)=VT_BSTR; V_BSTR(&v)=s; return v; }

static IDispatch *get_object(IDispatch *d, const WCHAR *name, VARIANT *arg)
{
    VARIANT v;
    if (SUCCEEDED(call(d,name,DISPATCH_PROPERTYGET|DISPATCH_METHOD,arg,&v)) && V_VT(&v)==VT_DISPATCH) return V_DISPATCH(&v);
    VariantClear(&v);
    return NULL;
}

static BSTR get_text(IDispatch *d, const WCHAR *name, VARIANT *arg)
{
    VARIANT v;
    if (SUCCEEDED(call(d,name,DISPATCH_PROPERTYGET|DISPATCH_METHOD,arg,&v)) && V_VT(&v)==VT_BSTR) return V_BSTR(&v);
    VariantClear(&v);
    return NULL;
}

static long get_number(IDispatch *d, const WCHAR *name)
{
    VARIANT v;
    long n=0;
    if (SUCCEEDED(call(d,name,DISPATCH_PROPERTYGET,NULL,&v)) && SUCCEEDED(VariantChangeType(&v,&v,0,VT_I4))) n=V_I4(&v);
    VariantClear(&v);
    return n;
}

static BOOL get_date(IDispatch *d, const WCHAR *name, DATE *date)
{
    VARIANT v;
    BOOL ok=SUCCEEDED(call(d,name,DISPATCH_PROPERTYGET,NULL,&v)) && V_VT(&v)==VT_DATE;
    if (ok) *date=V_DATE(&v);
    VariantClear(&v);
    return ok;
}

static void release(IDispatch *d) { if (d) IDispatch_Release(d); }

/* Outlook and Teams keep the meeting data in named string properties. */
static BSTR get_property(IDispatch *item, const WCHAR *name)
{
    WCHAR tag[200];
    IDispatch *access=get_object(item,L"PropertyAccessor",NULL);
    swprintf(tag,200,STRING_PROPERTY L"%ls/0x0000001F",name);
    VARIANT arg=text_arg(SysAllocString(tag));
    BSTR value=get_text(access,L"GetProperty",&arg);
    SysFreeString(V_BSTR(&arg));
    release(access);
    if (value && !*value) { SysFreeString(value); value=NULL; }
    return value;
}

static BOOL set_property(IDispatch *item, const WCHAR *name, BSTR value)
{
    WCHAR tag[200];
    IDispatch *access=get_object(item,L"PropertyAccessor",NULL);
    swprintf(tag,200,STRING_PROPERTY L"%ls/0x0000001F",name);
    VARIANT args[2]={text_arg(value),text_arg(SysAllocString(tag))};
    HRESULT hr=call_args(access,L"SetProperty",DISPATCH_METHOD,args,2,NULL);
    SysFreeString(V_BSTR(&args[1]));
    release(access);
    return SUCCEEDED(hr);
}

static BOOL join_link(const WCHAR *url)
{
    static const WCHAR *start[]={L"https://teams.microsoft.com/l/meetup-join/",L"https://teams.microsoft.com/meet/",
        L"https://teams.cloud.microsoft/l/meetup-join/",L"https://teams.cloud.microsoft/meet/"};
    for (UINT i=0;url && i<ARRAYSIZE(start);i++) if (!wcsncmp(url,start[i],wcslen(start[i])) && url[wcslen(start[i])]) return TRUE;
    return FALSE;
}

/* ------------------------------------------------- the request to the app */

enum { NEWEST=8 };
struct meeting { BSTR subject; DATE start, end, clicked; BSTR known[NEWEST]; UINT known_count; };

static BOOL meeting_link(const struct meeting *m, struct link *l)
{
    WCHAR start[32], end[32];
    l->len=0;
    l->full=FALSE;
    add_raw(l,NEW_MEETING);
    return utc_text(m->start,start) && utc_text(m->end,end) && add_param(l,L"subject",m->subject) &&
        add_param(l,L"startTime",start) && add_param(l,L"endTime",end);
}

/* Teams Companion provides this private folder. A one-time file in it proves
 * that the link comes from here and not from a web page or a message. */
static BOOL request_folder(WCHAR *path, UINT size)
{
    static const WCHAR tail[]=L"\\.local\\state\\teams-companion\\meetings\\";
    DWORD len=GetEnvironmentVariableW(L"WINEHOMEDIR",path,size);
    if (!len || len+ARRAYSIZE(tail)+33>size) return FALSE;
    if (!wcsncmp(path,L"\\??\\",4)) path[1]='\\';
    wcscat(path,tail);
    return TRUE;
}

static BOOL exists(const WCHAR *folder, const WCHAR *name)
{
    WCHAR path[MAX_PATH*2];
    if (wcslen(folder)+wcslen(name)>=ARRAYSIZE(path)) return FALSE;
    wcscpy(path,folder);
    wcscat(path,name);
    if (!*name) path[wcslen(path)-1]=0;
    return GetFileAttributesW(path)!=INVALID_FILE_ATTRIBUTES;
}

/* READY: this Teams Companion saves meetings in the background. NOT_READY: it
 * still runs an older version, which would open the form instead. */
enum companion { NO_COMPANION, NOT_READY, READY };
static enum companion find_companion(WCHAR *folder, UINT size)
{
    if (!request_folder(folder,size) || !exists(folder,L"")) return NO_COMPANION;
    return exists(folder,L"ready") ? READY : NOT_READY;
}

static void add_request(struct link *l, const WCHAR *folder)
{
    WCHAR file[MAX_PATH*2], id[33];
    char text[LINK_MAX];
    GUID g;
    DWORD done;
    if (wcslen(folder)+33>ARRAYSIZE(file) || FAILED(CoCreateGuid(&g))) return;
    swprintf(id,33,L"%08x%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x",g.Data1,g.Data2,g.Data3,g.Data4[0],g.Data4[1],
        g.Data4[2],g.Data4[3],g.Data4[4],g.Data4[5],g.Data4[6],g.Data4[7]);
    wcscpy(file,folder);
    wcscat(file,id);
    int len=WideCharToMultiByte(CP_UTF8,0,l->text,l->len,text,sizeof text,NULL,NULL);
    HANDLE h=CreateFileW(file,GENERIC_WRITE,0,NULL,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,NULL);
    if (h==INVALID_HANDLE_VALUE) return;
    BOOL ok=len>0 && WriteFile(h,text,len,&done,NULL) && done==(DWORD)len;
    CloseHandle(h);
    if (!ok) { DeleteFileW(file); return; }
    wcscat(l->text,L"#ms365=");
    wcscat(l->text,id);
}

/* ------------------------------------------- the entry created by Teams */

static BOOL near_time(DATE a, DATE b, double minutes) { return a-b<minutes/1440 && b-a<minutes/1440; }

static void trim(WCHAR *s)
{
    if (!s) return;
    size_t start=wcsspn(s,L" \t\r\n"), len=wcslen(s);
    while (len>start && wcschr(L" \t\r\n",s[len-1])) len--;
    memmove(s,s+start,(len-start)*sizeof *s);
    s[len-start]=0;
}

/* Created since the click, same subject and time, nobody invited, with a link.
 * The two minutes allow for a server clock that differs. */
static BOOL is_entry(IDispatch *item, const struct meeting *m)
{
    DATE start, end, created;
    if (get_number(item,L"Class")!=26 || !get_date(item,L"CreationTime",&created) || created<m->clicked-2.0/1440 ||
        !get_date(item,L"StartUTC",&start) || !near_time(start,m->start,1) || !get_date(item,L"EndUTC",&end) || !near_time(end,m->end,1)) return FALSE;
    BSTR subject=get_text(item,L"Subject",NULL);
    trim(subject);
    BOOL same=subject && !wcscmp(subject,m->subject);
    SysFreeString(subject);
    if (!same) return FALSE;
    IDispatch *people=get_object(item,L"Recipients",NULL);
    BOOL alone=people && !get_number(people,L"Count");
    release(people);
    if (!alone) return FALSE;
    BSTR url=get_property(item,L"SkypeTeamsMeetingUrl");
    BOOL ok=join_link(url);
    SysFreeString(url);
    return ok;
}

/* An entry that matched before the request belongs to the user. */
static BOOL is_known(IDispatch *item, struct meeting *m, BOOL remember)
{
    BSTR id=get_text(item,L"EntryID",NULL);
    BOOL known=FALSE;
    for (UINT i=0;id && i<m->known_count;i++) known|=!wcscmp(id,m->known[i]);
    if (remember && id && !known && m->known_count<NEWEST) m->known[m->known_count++]=id;
    else SysFreeString(id);
    return known || remember;
}

static IDispatch *find_entry(IDispatch *app, struct meeting *m, BOOL remember)
{
    VARIANT arg=text_arg(SysAllocString(L"MAPI"));
    IDispatch *session=get_object(app,L"GetNamespace",&arg), *found=NULL;
    SysFreeString(V_BSTR(&arg));
    arg=number_arg(9); /* olFolderCalendar */
    IDispatch *folder=get_object(session,L"GetDefaultFolder",&arg), *items=get_object(folder,L"Items",NULL);
    VARIANT sort[2]={{},text_arg(SysAllocString(L"[CreationTime]"))};
    V_VT(&sort[0])=VT_BOOL;
    V_BOOL(&sort[0])=VARIANT_TRUE; /* newest first */
    if (SUCCEEDED(call_args(items,L"Sort",DISPATCH_METHOD,sort,2,NULL))) {
        IDispatch *item=get_object(items,L"GetFirst",NULL);
        for (int i=0;item && i<NEWEST;i++) {
            if (is_entry(item,m) && !is_known(item,m,remember)) { found=item; break; }
            release(item);
            item=i<NEWEST-1 ? get_object(items,L"GetNext",NULL) : NULL;
        }
    }
    SysFreeString(V_BSTR(&sort[1]));
    release(items);
    release(folder);
    release(session);
    return found;
}

/* ------------------------------------------------ copying into the draft */

static HWND form_window(IDispatch *window)
{
    IOleWindow *ole=NULL;
    HWND top=NULL;
    if (!window || FAILED(IDispatch_QueryInterface(window,&IID_IOleWindow,(void **)&ole)) || !ole) return NULL;
    if (FAILED(IOleWindow_GetWindow(ole,&top))) top=NULL;
    IOleWindow_Release(ole);
    return top;
}

static BOOL CALLBACK find_editor(HWND h, LPARAM found)
{
    WCHAR name[8];
    if (!GetClassNameW(h,name,8) || wcscmp(name,L"_WwG")) return TRUE;
    *(HWND *)found=h;
    return !IsWindowVisible(h);
}

/* Word's selection in the text field. Under Wine, Inspector.WordEditor and
 * Window.Document fail. InsertFile reports success but inserts nothing.
 * Typing through the selection works. */
static IDispatch *text_cursor(IDispatch *window)
{
    HWND top=form_window(window), editor=NULL;
    IDispatch *view=NULL, *cursor;
    if (top) EnumChildWindows(top,find_editor,(LPARAM)&editor);
    if (!editor || FAILED(AccessibleObjectFromWindow(editor,OBJID_NATIVEOM,&IID_IDispatch,(void **)&view))) return NULL;
    cursor=get_object(view,L"Selection",NULL);
    release(view);
    return cursor;
}

static BOOL type_text(IDispatch *cursor, const WCHAR *s, size_t len)
{
    if (!len) return TRUE;
    VARIANT arg=text_arg(SysAllocStringLen(s,len));
    HRESULT hr=call(cursor,L"TypeText",DISPATCH_METHOD,&arg,NULL);
    SysFreeString(V_BSTR(&arg));
    return SUCCEEDED(hr);
}

static BOOL to_end(IDispatch *cursor)
{
    VARIANT story=number_arg(6); /* wdStory */
    return SUCCEEDED(call(cursor,L"EndKey",DISPATCH_METHOD,&story,NULL));
}

/* Word cuts an address at #. In a phone number that is the key after the
 * conference ID, so it has to be encoded. */
static BSTR link_target(const WCHAR *url, size_t len)
{
    if (len<5 || wcsncmp(url,L"tel:",4) || url[len-1]!='#') return SysAllocStringLen(url,len);
    BSTR s=SysAllocStringLen(NULL,len+2);
    if (s) { memcpy(s,url,(len-1)*sizeof *s); memcpy(s+len-1,L"%23",4*sizeof *s); }
    return s;
}

static BOOL type_link(IDispatch *cursor, const WCHAR *label, size_t label_len, const WCHAR *url, size_t url_len)
{
    IDispatch *links=get_object(cursor,L"Hyperlinks",NULL), *range=get_object(cursor,L"Range",NULL);
    VARIANT args[5]={text_arg(SysAllocStringLen(label,label_len)),{},{},text_arg(link_target(url,url_len)),{}}, link;
    V_VT(&args[1])=V_VT(&args[2])=VT_ERROR; /* no tip, no place in the page */
    V_ERROR(&args[1])=V_ERROR(&args[2])=DISP_E_PARAMNOTFOUND;
    V_VT(&args[4])=VT_DISPATCH;
    V_DISPATCH(&args[4])=range;
    BOOL ok=links && range && SUCCEEDED(call_args(links,L"Add",DISPATCH_METHOD,args,5,&link));
    if (ok) VariantClear(&link);
    SysFreeString(V_BSTR(&args[0]));
    SysFreeString(V_BSTR(&args[3]));
    release(range);
    release(links);
    return ok && to_end(cursor);
}

/* Length of the address at s, or 0. */
static size_t address(const WCHAR *s, const WCHAR *end, BOOL phone)
{
    const WCHAR *p=s;
    if ((size_t)(end-s)>8 && !wcsncmp(s,L"https://",8)) p+=8;
    else if (phone && end-s>4 && !wcsncmp(s,L"tel:",4)) p+=4;
    else return 0;
    const WCHAR *first=p;
    while (p<end && *p>' ' && !wcschr(L"<>\"\u00a0",*p)) p++;
    return p>first ? (size_t)(p-s) : 0;
}

/* Outlook writes a link in plain text as: label <address> */
static BOOL type_line(IDispatch *cursor, const WCHAR *s, const WCHAR *end)
{
    const WCHAR *p=s;
    BOOL ok=TRUE;
    while (ok && p<end) {
        size_t len;
        if (*p=='<' && (len=address(p+1,end,TRUE)) && p+1+len<end && p[1+len]=='>') {
            const WCHAR *stop=p, *label;
            while (stop>s && stop[-1]==' ') stop--;
            for (label=stop;label>s && label[-1]!='|' && !(label[-1]==' ' && label-1>s && label[-2]==':');) label--;
            while (label<stop && *label==' ') label++;
            ok=type_text(cursor,s,label-s) &&
                (label<stop ? type_link(cursor,label,stop-label,p+1,len) : type_link(cursor,p+1,len,p+1,len));
            p+=len+2;
            if (p+1<end && *p==' ' && p[1]==' ') p++;
            s=p;
        } else if ((len=address(p,end,FALSE))) {
            ok=type_text(cursor,s,p-s) && type_link(cursor,p,len,p,len);
            s=p+=len;
        } else p++;
    }
    return ok && type_text(cursor,s,end-s);
}

static BOOL new_line(IDispatch *cursor) { return SUCCEEDED(call(cursor,L"TypeParagraph",DISPATCH_METHOD,NULL,NULL)); }

/* Looks only, so errors do not matter. */
static void set_format(IDispatch *cursor, const WCHAR *group, const WCHAR *name, long value)
{
    IDispatch *format=get_object(cursor,group,NULL);
    VARIANT arg=number_arg(value);
    call(format,name,DISPATCH_PROPERTYPUT,&arg,NULL);
    release(format);
}

/* The join link in the text, which can be shorter than the one in the properties. */
static BSTR link_in_text(const WCHAR *text)
{
    const WCHAR *end=text+(text ? wcslen(text) : 0);
    for (const WCHAR *p=text;p<end;p++) {
        size_t len=address(p,end,FALSE);
        if (!len) continue;
        BSTR url=SysAllocStringLen(p,len);
        if (join_link(url)) return url;
        SysFreeString(url);
        p+=len-1;
    }
    return NULL;
}

/* Adds Microsoft's invitation text, in the language and with the footer of the
 * tenant, below the user's text. Without such a text only the link is added. */
static BOOL insert_text(IDispatch *cursor, IDispatch *item, BSTR text, BSTR url)
{
    long from=get_number(cursor,L"Start"), to=get_number(cursor,L"End");
    BSTR wanted=link_in_text(text);
    BOOL ok=to_end(cursor) && new_line(cursor);
    if (wanted) {
        const WCHAR *first=text+wcsspn(text,L" \r\n"), *line=first, *end=text+wcslen(text);
        BOOL titled=FALSE;
        while (end>line && wcschr(L" \r\n",end[-1])) end--;
        while (ok && line<=end) {
            const WCHAR *stop=line, *next;
            while (stop<end && *stop!='\r' && *stop!='\n') stop++;
            next=stop+(stop+1<end && stop[0]=='\r' && stop[1]=='\n' ? 2 : 1);
            while (stop>line && stop[-1]==' ') stop--;
            ok=new_line(cursor);
            if (line==first) { /* Later lines inherit this. */
                static const WCHAR *spacing[]={L"SpaceBeforeAuto",L"SpaceAfterAuto",L"SpaceBefore",L"SpaceAfter"};
                for (UINT i=0;i<ARRAYSIZE(spacing);i++) set_format(cursor,L"ParagraphFormat",spacing[i],0);
            }
            BOOL title=!titled && stop>line && *line!='_';
            if (title) { titled=TRUE; set_format(cursor,L"Font",L"Bold",1); }
            ok=ok && type_line(cursor,line,stop);
            if (title) set_format(cursor,L"Font",L"Bold",0);
            line=next;
        }
    } else {
        wanted=SysAllocString(url);
        ok=ok && type_link(cursor,url,wcslen(url),url,wcslen(url));
    }
    VARIANT back[2]={number_arg(to),number_arg(from)};
    call_args(cursor,L"SetRange",DISPATCH_METHOD,back,2,NULL);
    /* Word reports success even for calls that do nothing. */
    BSTR now=get_text(item,L"Body",NULL);
    ok=ok && now && wcsstr(now,wanted);
    SysFreeString(now);
    SysFreeString(wanted);
    return ok;
}

static BOOL copy_meeting(IDispatch *cursor, IDispatch *item, IDispatch *entry)
{
    static const WCHAR *names[]={L"SkypeTeamsMeetingUrl",L"SkypeTeamsProperties",L"SchedulingServiceUpdateUrl",
        L"SchedulingServiceMeetingOptionsUrl",L"OnlineMeetingConfLink",L"OnlineMeetingInformation",L"OnlineMeetingTollNumber",L"ConferenceTelURI"};
    BSTR url=get_property(entry,names[0]), text=get_text(entry,L"Body",NULL);
    BOOL ok=cursor && url && insert_text(cursor,item,text,url);
    SysFreeString(text);
    for (UINT i=0;ok && i<ARRAYSIZE(names);i++) {
        BSTR value=get_property(entry,names[i]);
        /* Without these, recipients still have the link in the text. */
        if (value) set_property(item,names[i],value);
        SysFreeString(value);
    }
    if (ok) {
        BSTR place=get_text(item,L"Location",NULL), teams=get_text(entry,L"Location",NULL);
        VARIANT arg=text_arg(teams);
        if ((!place || !*place) && teams && *teams) call(item,L"Location",DISPATCH_PROPERTYPUT,&arg,NULL);
        SysFreeString(place);
        SysFreeString(teams);
        arg=number_arg(1); /* olMeeting: show the fields for attendees */
        if (!get_number(item,L"MeetingStatus")) call(item,L"MeetingStatus",DISPATCH_PROPERTYPUT,&arg,NULL);
    }
    SysFreeString(url);
    return ok;
}

/* --------------------------------------------------------------- the button */

static BOOL german(IDispatch *app)
{
    LANGID id=GetUserDefaultUILanguage();
    IDispatch *settings=get_object(app,L"LanguageSettings",NULL);
    VARIANT ui;
    V_VT(&ui)=VT_I4;
    V_I4(&ui)=2; /* msoLanguageIDUI */
    if (settings) {
        VARIANT v;
        if (SUCCEEDED(call(settings,L"LanguageID",DISPATCH_PROPERTYGET,&ui,&v)) && V_VT(&v)==VT_I4) id=(LANGID)V_I4(&v);
        VariantClear(&v);
        release(settings);
    }
    return PRIMARYLANGID(id)==LANG_GERMAN;
}

static BOOL open_link(const WCHAR *link)
{
    WCHAR exe[MAX_PATH], args[LINK_MAX+2];
    UINT len=GetSystemDirectoryW(exe,MAX_PATH);
    if (!len || len+17>=MAX_PATH) return FALSE;
    wcscat(exe,L"\\winebrowser.exe");
    swprintf(args,LINK_MAX+2,L"%ls",link);
    return (INT_PTR)ShellExecuteW(NULL,L"open",exe,args,NULL,SW_SHOWNORMAL)>32;
}

/* The form stores a field when the focus leaves it. The ribbon does not take
 * the focus, so the subject would still miss what the user just typed. */
static BOOL store_field(void)
{
    HWND focus=GetFocus(), field=focus, form;
    WCHAR name[16];
    if (!focus || (GetClassNameW(focus,name,16) && !wcscmp(name,L"_WwG"))) return FALSE;
    for (;(form=GetAncestor(field,GA_PARENT));field=form) if (GetClassNameW(form,name,16) && !wcscmp(name,L"#32770")) break;
    HWND next=form ? GetNextDlgTabItem(form,field,FALSE) : NULL;
    if (!next || next==field) return FALSE;
    SetFocus(next);
    SetFocus(focus);
    return TRUE;
}

/* One meeting at a time. */
static struct {
    IDispatch *app, *window, *item, *ribbon;
    struct meeting meeting;
    ULONGLONG until, pickup;
    UINT_PTR timer;
    BOOL de, closed, stored, cancelled;
    WCHAR request[MAX_PATH*2]; /* Teams Companion removes this file when it starts. */
} job;
static BOOL busy; /* Outlook can pump messages while look_for_entry calls it. */

static void refresh_button(void)
{
    VARIANT id=text_arg(SysAllocString(L"ms365TeamsMeeting"));
    call(job.ribbon,L"InvalidateControl",DISPATCH_METHOD,&id,NULL);
    SysFreeString(V_BSTR(&id));
}

static void finish(const WCHAR *german_text, const WCHAR *english_text)
{
    BOOL de=job.de;
    if (!job.item) return;
    if (job.timer) KillTimer(NULL,job.timer);
    release(job.item);
    release(job.window);
    release(job.app);
    SysFreeString(job.meeting.subject);
    for (UINT i=0;i<job.meeting.known_count;i++) SysFreeString(job.meeting.known[i]);
    IDispatch *ribbon=job.ribbon;
    memset(&job,0,sizeof job);
    job.ribbon=ribbon;
    refresh_button();
    if (german_text) MessageBoxW(GetActiveWindow(),de ? german_text : english_text,de ? L"Teams-Besprechung" : L"Teams meeting",MB_OK|MB_ICONINFORMATION);
    InterlockedDecrement(&objects);
}

/* The window can also move on to the next appointment. */
static BOOL window_open(void)
{
    IDispatch *item=get_object(job.window,L"CurrentItem",NULL);
    BOOL same=item==job.item;
    if (item && !same) {
        BSTR now=get_text(item,L"EntryID",NULL), then=get_text(job.item,L"EntryID",NULL);
        same=!wcscmp(now ? now : L"",then ? then : L"");
        SysFreeString(now);
        SysFreeString(then);
    }
    release(item);
    return same;
}

/* Teams Companion leaves <request>.no if nothing will come. The file is empty
 * during a call and holds a word after any other failure. */
enum refusal { NOT_REFUSED, IN_CALL, FAILED_THERE };
static enum refusal take_refusal(const WCHAR *request)
{
    WCHAR path[MAX_PATH*2+3];
    WIN32_FILE_ATTRIBUTE_DATA data;
    swprintf(path,ARRAYSIZE(path),L"%ls.no",request);
    if (!GetFileAttributesExW(path,GetFileExInfoStandard,&data) || !DeleteFileW(path)) return NOT_REFUSED;
    return data.nFileSizeLow ? FAILED_THERE : IN_CALL;
}

static void CALLBACK look_for_entry(HWND h, UINT msg, UINT_PTR timer, DWORD time)
{
    if (busy || !job.item || timer!=job.timer) return;
    HWND form=form_window(job.window);
    if (form && !IsWindowEnabled(GetAncestor(form,GA_ROOT))) return; /* A dialog is open. Try again later. */
    enum refusal refusal=*job.request ? take_refusal(job.request) : NOT_REFUSED;
    if (refusal==FAILED_THERE) {
        finish(L"Teams konnte den Link nicht erstellen. Öffnen Sie Teams und prüfen Sie, ob Sie angemeldet sind. Klicken Sie danach noch einmal auf den Knopf.",
            L"Teams could not create the link. Open Teams and check that you are signed in. Then click the button again.");
        return;
    }
    /* Withdrawn before Teams Companion would call it too old. */
    if (*job.request && GetTickCount64()>job.pickup && DeleteFileW(job.request)) {
        finish(L"Teams hat nicht reagiert. Beenden Sie Teams über das Symbol in der Leiste, öffnen Sie es wieder und klicken Sie noch einmal auf den Knopf.",
            L"Teams did not respond. Quit Teams from its tray icon, open it again and click the button once more.");
        return;
    }
    if (refusal==IN_CALL) {
        finish(L"Während eines Teams-Gesprächs kann kein Teams-Link erstellt werden. Klicken Sie nach dem Gespräch noch einmal auf den Knopf.",
            L"Can't create a Teams link during a Teams call. Click the button again after the call.");
        return;
    }
    busy=TRUE;
    if (!job.closed) job.closed=!window_open();
    BOOL copied=FALSE, again=FALSE;
    IDispatch *entry=find_entry(job.app,&job.meeting,FALSE);
    if (entry && !job.closed && !job.cancelled) {
        /* What the user is typing, such as a room, has to reach the appointment first. */
        if (!job.stored) { job.stored=TRUE; again=form && IsChild(form,GetFocus()) && store_field(); }
        if (!again) {
            job.closed=!window_open();
            IDispatch *cursor=job.closed ? NULL : text_cursor(job.window);
            copied=cursor && copy_meeting(cursor,job.item,entry);
            release(cursor);
        }
    }
    BOOL found=entry && !again;
    if (found && (copied || job.closed)) call(entry,L"Delete",DISPATCH_METHOD,NULL,NULL); /* To Deleted Items. The meeting stays valid. */
    release(entry);
    busy=FALSE;
    if (job.cancelled || copied) finish(NULL,NULL);
    else if (found && job.closed) finish(L"Das Terminfenster wurde geschlossen oder zeigt einen anderen Termin, bevor der Teams-Link da war. Es wurde kein Link eingefügt.",
        L"The appointment window was closed or shows another appointment before the Teams link arrived. No link was added.");
    else if (found) finish(L"Der Teams-Link konnte nicht eingefügt werden. Er steht in dem neuen Kalendereintrag mit demselben Betreff.",
        L"Could not insert the Teams link. You can find it in the new calendar entry with the same subject.");
    else if (!again && GetTickCount64()>job.until && *job.request)
        finish(L"Von Teams kam kein Link. Falls noch ein Kalendereintrag mit demselben Betreff erscheint, nehmen Sie den Link daraus. Prüfen Sie sonst, ob Sie in Teams angemeldet sind.",
            L"No link arrived from Teams. If a calendar entry with the same subject still appears, take the link from there. Otherwise check that you are signed in to Teams.");
    else if (!again && GetTickCount64()>job.until)
        finish(L"Von Teams kam kein Link. Falls Teams ein Formular geöffnet hat, klicken Sie dort auf Speichern und nehmen Sie den Link aus dem neuen Kalendereintrag. Prüfen Sie sonst, ob die Teams-App angemeldet ist.",
            L"No link arrived from Teams. If Teams opened a form, click Save there and take the link from the new calendar entry. Otherwise check that the Teams app is signed in.");
}

/* The appointment has a meeting, but the user removed the text with its link. */
static BOOL add_missing_link(BSTR url)
{
    BSTR text=get_text(job.item,L"Body",NULL), link=link_in_text(text);
    BOOL there=link!=NULL;
    SysFreeString(link);
    SysFreeString(text);
    if (there || !join_link(url)) return FALSE;
    IDispatch *cursor=text_cursor(job.window);
    BOOL ok=cursor && insert_text(cursor,job.item,NULL,url);
    release(cursor);
    if (ok) finish(NULL,NULL);
    else finish(L"Der Teams-Link konnte nicht eingefügt werden.",L"Could not insert the Teams link.");
    return TRUE;
}

static void ask_teams(void)
{
    static struct link link;
    WCHAR folder[MAX_PATH*2];
    struct meeting *m=&job.meeting;
    if (get_number(job.item,L"MeetingStatus")==3) { /* olMeetingReceived */
        finish(L"Nur wer einlädt, kann einen Teams-Link hinzufügen.",L"Only the organizer can add a Teams link.");
        return;
    }
    BSTR url=get_property(job.item,L"SkypeTeamsMeetingUrl");
    if (url) {
        if (!add_missing_link(url)) finish(L"Dieser Termin hat schon einen Teams-Link.",L"This appointment already has a Teams link.");
        SysFreeString(url);
        return;
    }
    m->subject=get_text(job.item,L"Subject",NULL);
    trim(m->subject);
    if (!m->subject || !*m->subject) {
        SysFreeString(m->subject);
        m->subject=SysAllocString(job.de ? L"Teams-Besprechung" : L"Teams meeting");
    }
    SYSTEMTIME now;
    GetLocalTime(&now);
    SystemTimeToVariantTime(&now,&m->clicked);
    if (!get_date(job.item,L"StartUTC",&m->start) || !get_date(job.item,L"EndUTC",&m->end) || !meeting_link(m,&link)) {
        finish(L"Der Termin konnte nicht gelesen werden.",L"Could not read the appointment.");
        return;
    }
    enum companion companion=find_companion(folder,ARRAYSIZE(folder));
    if (companion==NOT_READY) {
        finish(L"Teams muss einmal neu gestartet werden, damit es Besprechungen für Outlook anlegen kann. Beenden Sie Teams über das Symbol in der Leiste, öffnen Sie es wieder und klicken Sie noch einmal auf den Knopf.",
            L"Teams needs one restart before it can create meetings for Outlook. Quit Teams from its tray icon, open it again and click the button once more.");
        return;
    }
    release(find_entry(job.app,m,TRUE));
    if (companion==READY) {
        add_request(&link,folder);
        const WCHAR *id=wcsstr(link.text,L"#ms365=");
        /* Without the request Teams would open its form. */
        if (!id) { finish(L"Der Auftrag an Teams konnte nicht gespeichert werden.",L"Could not save the request for Teams."); return; }
        swprintf(job.request,ARRAYSIZE(job.request),L"%ls%ls",folder,id+7);
        job.pickup=GetTickCount64()+45*1000;
    }
    if (!open_link(link.text)) { finish(L"Teams konnte nicht geöffnet werden.",L"Could not open Teams."); return; }
    job.until=GetTickCount64()+(*job.request ? 3 : 10)*60*1000; /* Longer if the user has to save a form. */
    job.timer=SetTimer(NULL,0,1000,look_for_entry);
    if (!job.timer) finish(L"Der Teams-Link konnte nicht abgeholt werden.",L"Could not wait for the Teams link.");
}

static void CALLBACK read_item(HWND h, UINT msg, UINT_PTR timer, DWORD time)
{
    KillTimer(NULL,timer);
    if (!job.item || timer!=job.timer) return;
    job.timer=0;
    ask_teams();
}

static void clicked(IDispatch *app, IDispatch *control)
{
    if (job.item) {
        if (!job.until || busy || MessageBoxW(GetActiveWindow(),job.de ?
            L"Teams erstellt den Link noch. Nicht länger warten?\n\nTeams legt dann trotzdem einen Kalendereintrag mit demselben Betreff an. Löschen Sie ihn von Hand." :
            L"Teams is still creating the link. Stop waiting?\n\nTeams will still add a calendar entry with the same subject. Delete it by hand.",
            job.de ? L"Teams-Besprechung" : L"Teams meeting",MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2)!=IDYES) return;
        finish(NULL,NULL);
        return;
    }
    job.window=get_object(control,L"Context",NULL);
    job.item=get_object(job.window,L"CurrentItem",NULL);
    if (!job.item) { release(job.window); job.window=NULL; return; }
    job.app=app;
    if (app) IDispatch_AddRef(app);
    job.de=german(app);
    InterlockedIncrement(&objects);
    store_field();
    refresh_button();
    /* Outlook takes over the field a moment after the focus change. */
    job.timer=SetTimer(NULL,0,200,read_item);
    if (!job.timer) ask_teams();
}

static const WCHAR ribbon_format[]=
    L"<customUI xmlns=\"http://schemas.microsoft.com/office/2009/07/customui\" onLoad=\"TeamsLoaded\"><ribbon><tabs>"
    L"<tab idMso=\"TabAppointment\"><group id=\"ms365TeamsGroup\" label=\"Teams\">"
    L"<button id=\"ms365TeamsMeeting\" size=\"large\" imageMso=\"NewMeetingRequest\" onAction=\"TeamsMeeting\" "
    L"getLabel=\"TeamsLabel\" screentip=\"%ls\" supertip=\"%ls\"/></group></tab></tabs></ribbon></customUI>";

static const WCHAR *button_label(BOOL de)
{
    if (job.item) return de ? L"Teams-Link wird erstellt …" : L"Creating Teams link …";
    return de ? L"Teams-Besprechung" : L"Teams meeting";
}

static BSTR ribbon_xml(BOOL de, BOOL form)
{
    WCHAR xml[1600], tip[600];
    swprintf(tip,600,de ? L"Fügt den Teams-Link in diese Einladung ein. Das dauert meist unter einer halben Minute. Lassen Sie das Fenster so lange offen.%ls Senden Sie die Einladung danach wie gewohnt."
        : L"Adds the Teams link to this invitation. This usually takes less than half a minute. Keep the window open until then.%ls Then send the invitation as usual.",
        !form ? L"" : de ? L" Teams öffnet dazu ein Formular. Klicken Sie dort auf Speichern." : L" Teams opens a form for this. Click Save there.");
    swprintf(xml,1600,ribbon_format,de ? L"Teams-Besprechung" : L"Teams meeting",tip);
    return SysAllocString(xml);
}

/* -------------------------------------------------------------- COM plumbing */

typedef struct Extensibility Extensibility;
typedef struct {
    HRESULT (WINAPI *QueryInterface)(Extensibility *,REFIID,void **);
    ULONG (WINAPI *AddRef)(Extensibility *);
    ULONG (WINAPI *Release)(Extensibility *);
    HRESULT (WINAPI *GetTypeInfoCount)(Extensibility *,UINT *);
    HRESULT (WINAPI *GetTypeInfo)(Extensibility *,UINT,LCID,ITypeInfo **);
    HRESULT (WINAPI *GetIDsOfNames)(Extensibility *,REFIID,LPOLESTR *,UINT,LCID,DISPID *);
    HRESULT (WINAPI *Invoke)(Extensibility *,DISPID,REFIID,LCID,WORD,DISPPARAMS *,VARIANT *,EXCEPINFO *,UINT *);
    HRESULT (WINAPI *OnConnection)(Extensibility *,IDispatch *,int,IDispatch *,SAFEARRAY **);
    HRESULT (WINAPI *OnDisconnection)(Extensibility *,int,SAFEARRAY **);
    HRESULT (WINAPI *OnAddInsUpdate)(Extensibility *,SAFEARRAY **);
    HRESULT (WINAPI *OnStartupComplete)(Extensibility *,SAFEARRAY **);
    HRESULT (WINAPI *OnBeginShutdown)(Extensibility *,SAFEARRAY **);
} ExtensibilityVtbl;
typedef struct Ribbon Ribbon;
typedef struct {
    HRESULT (WINAPI *QueryInterface)(Ribbon *,REFIID,void **);
    ULONG (WINAPI *AddRef)(Ribbon *);
    ULONG (WINAPI *Release)(Ribbon *);
    HRESULT (WINAPI *GetTypeInfoCount)(Ribbon *,UINT *);
    HRESULT (WINAPI *GetTypeInfo)(Ribbon *,UINT,LCID,ITypeInfo **);
    HRESULT (WINAPI *GetIDsOfNames)(Ribbon *,REFIID,LPOLESTR *,UINT,LCID,DISPID *);
    HRESULT (WINAPI *Invoke)(Ribbon *,DISPID,REFIID,LCID,WORD,DISPPARAMS *,VARIANT *,EXCEPINFO *,UINT *);
    HRESULT (WINAPI *GetCustomUI)(Ribbon *,BSTR,BSTR *);
} RibbonVtbl;
struct Extensibility { const ExtensibilityVtbl *vtbl; };
struct Ribbon { const RibbonVtbl *vtbl; };
struct addin { Extensibility ext; Ribbon ribbon; LONG refs; IDispatch *app; };

static struct addin *from_ribbon(Ribbon *r) { return CONTAINING_RECORD(r,struct addin,ribbon); }

static HRESULT WINAPI ext_query(Extensibility *e, REFIID iid, void **out)
{
    struct addin *a=(struct addin *)e;
    if (!out) return E_POINTER;
    if (IsEqualGUID(iid,&IID_IUnknown) || IsEqualGUID(iid,&IID_IDispatch) || IsEqualGUID(iid,&IID_Extensibility)) *out=&a->ext;
    else if (IsEqualGUID(iid,&IID_Ribbon)) *out=&a->ribbon;
    else { *out=NULL; return E_NOINTERFACE; }
    InterlockedIncrement(&a->refs);
    return S_OK;
}
static ULONG WINAPI ext_addref(Extensibility *e) { return InterlockedIncrement(&((struct addin *)e)->refs); }
static ULONG WINAPI ext_release(Extensibility *e)
{
    struct addin *a=(struct addin *)e;
    ULONG refs=InterlockedDecrement(&a->refs);
    if (!refs) { release(a->app); free(a); InterlockedDecrement(&objects); }
    return refs;
}
static HRESULT WINAPI ext_typecount(Extensibility *e, UINT *n) { *n=0; return S_OK; }
static HRESULT WINAPI ext_typeinfo(Extensibility *e, UINT i, LCID l, ITypeInfo **t) { *t=NULL; return DISP_E_BADINDEX; }
static HRESULT WINAPI ext_names(Extensibility *e, REFIID iid, LPOLESTR *names, UINT n, LCID l, DISPID *ids)
{
    for (UINT i=0;i<n;i++) ids[i]=DISPID_UNKNOWN;
    static const WCHAR *known[]={L"TeamsMeeting",L"TeamsLoaded",L"TeamsLabel"};
    UINT found=0;
    while (n && found<ARRAYSIZE(known) && _wcsicmp(names[0],known[found])) found++;
    if (!n || found==ARRAYSIZE(known)) return DISP_E_UNKNOWNNAME;
    ids[0]=DISPID_TEAMS+found;
    return n==1 ? S_OK : DISP_E_UNKNOWNNAME;
}
static HRESULT WINAPI ext_connect(Extensibility *e, IDispatch *app, int mode, IDispatch *self, SAFEARRAY **custom)
{
    struct addin *a=(struct addin *)e;
    if (app) IDispatch_AddRef(app);
    release(a->app);
    a->app=app;
    return S_OK;
}
static HRESULT WINAPI ext_disconnect(Extensibility *e, int mode, SAFEARRAY **custom)
{
    struct addin *a=(struct addin *)e;
    if (busy) job.cancelled=TRUE;
    else finish(NULL,NULL);
    release(job.ribbon);
    job.ribbon=NULL;
    release(a->app);
    a->app=NULL;
    return S_OK;
}
static HRESULT WINAPI ext_nothing(Extensibility *e, SAFEARRAY **custom) { return S_OK; }
static HRESULT WINAPI ext_invoke(Extensibility *e, DISPID id, REFIID iid, LCID l, WORD flags, DISPPARAMS *p, VARIANT *r, EXCEPINFO *x, UINT *bad)
{
    struct addin *a=(struct addin *)e;
    if (r) VariantInit(r);
    if (id>=1 && id<=5) return S_OK; /* The host calls these through the vtable. */
    if (id!=DISPID_TEAMS && id!=DISPID_LOADED && id!=DISPID_LABEL) return DISP_E_MEMBERNOTFOUND;
    if (!p || p->cArgs!=1 || V_VT(&p->rgvarg[0])!=VT_DISPATCH) return DISP_E_BADPARAMCOUNT;
    IDispatch *arg=V_DISPATCH(&p->rgvarg[0]);
    if (id==DISPID_LABEL) {
        if (r) *r=text_arg(SysAllocString(button_label(german(a->app))));
    } else if (id==DISPID_LOADED) {
        if (arg) IDispatch_AddRef(arg);
        release(job.ribbon);
        job.ribbon=arg;
    } else clicked(a->app,arg);
    return S_OK;
}
static const ExtensibilityVtbl ext_vtbl={ext_query,ext_addref,ext_release,ext_typecount,ext_typeinfo,ext_names,ext_invoke,
    ext_connect,ext_disconnect,ext_nothing,ext_nothing,ext_nothing};

static HRESULT WINAPI rib_query(Ribbon *r, REFIID iid, void **out)
{
    if (out && IsEqualGUID(iid,&IID_IDispatch)) { InterlockedIncrement(&from_ribbon(r)->refs); *out=r; return S_OK; }
    return ext_query(&from_ribbon(r)->ext,iid,out);
}
static ULONG WINAPI rib_addref(Ribbon *r) { return ext_addref(&from_ribbon(r)->ext); }
static ULONG WINAPI rib_release(Ribbon *r) { return ext_release(&from_ribbon(r)->ext); }
static HRESULT WINAPI rib_typecount(Ribbon *r, UINT *n) { *n=0; return S_OK; }
static HRESULT WINAPI rib_typeinfo(Ribbon *r, UINT i, LCID l, ITypeInfo **t) { *t=NULL; return DISP_E_BADINDEX; }
static HRESULT WINAPI rib_names(Ribbon *r, REFIID iid, LPOLESTR *names, UINT n, LCID l, DISPID *ids)
{
    return ext_names(&from_ribbon(r)->ext,iid,names,n,l,ids);
}
static HRESULT WINAPI rib_invoke(Ribbon *r, DISPID id, REFIID iid, LCID l, WORD f, DISPPARAMS *p, VARIANT *v, EXCEPINFO *x, UINT *bad)
{
    return ext_invoke(&from_ribbon(r)->ext,id,iid,l,f,p,v,x,bad);
}
static HRESULT WINAPI rib_custom(Ribbon *r, BSTR id, BSTR *xml)
{
    if (!xml) return E_POINTER;
    *xml=NULL;
    WCHAR folder[MAX_PATH*2];
    if (id && !wcscmp(id,L"Microsoft.Outlook.Appointment"))
        *xml=ribbon_xml(german(from_ribbon(r)->app),find_companion(folder,ARRAYSIZE(folder))==NO_COMPANION);
    return S_OK;
}
static const RibbonVtbl rib_vtbl={rib_query,rib_addref,rib_release,rib_typecount,rib_typeinfo,rib_names,rib_invoke,rib_custom};

static HRESULT WINAPI fac_query(IClassFactory *f, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out=IsEqualGUID(iid,&IID_IUnknown) || IsEqualGUID(iid,&IID_IClassFactory) ? f : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI fac_ref(IClassFactory *f) { return 1; }
static HRESULT WINAPI fac_create(IClassFactory *f, IUnknown *outer, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out=NULL;
    if (outer) return CLASS_E_NOAGGREGATION;
    struct addin *a=calloc(1,sizeof *a);
    if (!a) return E_OUTOFMEMORY;
    a->ext.vtbl=&ext_vtbl;
    a->ribbon.vtbl=&rib_vtbl;
    a->refs=1;
    InterlockedIncrement(&objects);
    HRESULT hr=ext_query(&a->ext,iid,out);
    ext_release(&a->ext);
    return hr;
}
static HRESULT WINAPI fac_lock(IClassFactory *f, BOOL lock)
{
    if (lock) InterlockedIncrement(&objects); else InterlockedDecrement(&objects);
    return S_OK;
}
static IClassFactoryVtbl fac_vtbl={fac_query,fac_ref,fac_ref,fac_create,fac_lock};
static IClassFactory factory={&fac_vtbl};

__declspec(dllexport) STDAPI DllGetClassObject(REFCLSID clsid, REFIID iid, void **out)
{
    if (!out) return E_POINTER;
    *out=NULL;
    return IsEqualGUID(clsid,&CLSID_TeamsMeeting) ? fac_query(&factory,iid,out) : CLASS_E_CLASSNOTAVAILABLE;
}
__declspec(dllexport) STDAPI DllCanUnloadNow(void) { return objects ? S_FALSE : S_OK; }

/* ------------------------------------------------------------- registration */

/* Outlook reads the class through HKEY_CLASSES_ROOT. Wine maps that to the
 * machine key alone, so a class under HKEY_CURRENT_USER stays invisible. */

#define CLASS_KEY L"Software\\Classes\\CLSID\\" CLSID_TEXT
#define PROGID_KEY L"Software\\Classes\\" PROGID
#define ADDIN_KEY L"Software\\Microsoft\\Office\\Outlook\\Addins\\" PROGID

static LSTATUS set_text(HKEY root, const WCHAR *key, const WCHAR *name, const WCHAR *value)
{
    return RegSetKeyValueW(root,key,name,REG_SZ,value,(wcslen(value)+1)*sizeof *value);
}

__declspec(dllexport) STDAPI DllUnregisterServer(void)
{
    RegDeleteTreeW(HKEY_CURRENT_USER,ADDIN_KEY);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE,PROGID_KEY);
    RegDeleteTreeW(HKEY_LOCAL_MACHINE,CLASS_KEY);
    return S_OK;
}

__declspec(dllexport) STDAPI DllRegisterServer(void)
{
    WCHAR path[MAX_PATH];
    DWORD load=3; /* Load at startup. */
    DWORD len=GetModuleFileNameW(module,path,MAX_PATH);
    if (!len || len==MAX_PATH) return SELFREG_E_CLASS;
    if (set_text(HKEY_LOCAL_MACHINE,CLASS_KEY,NULL,L"Teams meeting for Outlook") || set_text(HKEY_LOCAL_MACHINE,CLASS_KEY L"\\InprocServer32",NULL,path) ||
        set_text(HKEY_LOCAL_MACHINE,CLASS_KEY L"\\InprocServer32",L"ThreadingModel",L"Apartment") || set_text(HKEY_LOCAL_MACHINE,CLASS_KEY L"\\ProgID",NULL,PROGID) ||
        set_text(HKEY_LOCAL_MACHINE,PROGID_KEY,NULL,L"Teams meeting for Outlook") || set_text(HKEY_LOCAL_MACHINE,PROGID_KEY L"\\CLSID",NULL,CLSID_TEXT) ||
        set_text(HKEY_CURRENT_USER,ADDIN_KEY,L"FriendlyName",L"Teams meeting (Linux)") ||
        set_text(HKEY_CURRENT_USER,ADDIN_KEY,L"Description",L"Adds a Teams link to the open appointment with the Linux Teams app") ||
        RegSetKeyValueW(HKEY_CURRENT_USER,ADDIN_KEY,L"LoadBehavior",REG_DWORD,&load,sizeof load)) {
        DllUnregisterServer();
        return SELFREG_E_CLASS;
    }
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, void *reserved)
{
    if (reason==DLL_PROCESS_ATTACH) { module=instance; DisableThreadLibraryCalls(instance); }
    return TRUE;
}
