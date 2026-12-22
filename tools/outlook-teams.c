/* Outlook add-in: a "Teams meeting" button in the appointment window.
 *
 * Microsoft's own add-in needs the Windows Teams client. This one reads the
 * open appointment and passes it to the Linux Teams app as a "new meeting"
 * link. Teams creates the join link when the user sends the invitation there.
 * Nothing is sent from here, and the add-in stores nothing. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
#include <ole2.h>
#include <cguid.h>
#include <olectl.h>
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
#define DISPID_TEAMS 1000

static HINSTANCE module;
static LONG objects;

/* ---------------------------------------------------------------- link text */

struct link { WCHAR text[LINK_MAX]; size_t len; BOOL full; };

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

static BOOL smtp_address(const WCHAR *s)
{
    const WCHAR *at=wcschr(s,'@');
    return at && at!=s && at[1] && !wcschr(at+1,'@') && !wcspbrk(s,L" ,;<>\"\r\n\t");
}

/* --------------------------------------------------------- Outlook's objects */

/* Property get or method call with up to one argument. */
static HRESULT call(IDispatch *d, const WCHAR *name, WORD flags, VARIANT *arg, VARIANT *result)
{
    DISPID id;
    DISPPARAMS params={arg,NULL,arg ? 1 : 0,0};
    HRESULT hr;
    VariantInit(result);
    if (!d) return E_POINTER;
    hr=IDispatch_GetIDsOfNames(d,&IID_NULL,(LPOLESTR *)&name,1,LOCALE_USER_DEFAULT,&id);
    if (SUCCEEDED(hr)) hr=IDispatch_Invoke(d,id,&IID_NULL,LOCALE_USER_DEFAULT,flags,&params,result,NULL,NULL);
    return hr;
}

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

static void add_time(struct link *l, IDispatch *item, const WCHAR *name, const WCHAR *param)
{
    VARIANT v;
    WCHAR text[32];
    if (SUCCEEDED(call(item,name,DISPATCH_PROPERTYGET,NULL,&v)) && V_VT(&v)==VT_DATE && utc_text(V_DATE(&v),text))
        add_param(l,param,text);
    VariantClear(&v);
}

static void release(IDispatch *d) { if (d) IDispatch_Release(d); }

static BSTR recipient_address(IDispatch *recipient)
{
    VARIANT tag;
    IDispatch *access=get_object(recipient,L"PropertyAccessor",NULL);
    V_VT(&tag)=VT_BSTR;
    V_BSTR(&tag)=SysAllocString(L"http://schemas.microsoft.com/mapi/proptag/0x39FE001F");
    BSTR address=get_text(access,L"GetProperty",&tag);
    release(access);
    SysFreeString(V_BSTR(&tag));
    if (address && smtp_address(address)) return address;
    SysFreeString(address);
    address=get_text(recipient,L"Address",NULL);
    if (address && smtp_address(address)) return address;
    SysFreeString(address);
    return NULL;
}

/* Returns the number of recipients that could not be passed on. */
static int add_attendees(struct link *l, IDispatch *item)
{
    IDispatch *list=get_object(item,L"Recipients",NULL);
    long count=get_number(list,L"Count");
    WCHAR *all=calloc(LINK_MAX,sizeof *all);
    int missing=0;
    size_t len=0;
    for (long i=1;i<=count && all;i++) {
        VARIANT index;
        V_VT(&index)=VT_I4;
        V_I4(&index)=i;
        IDispatch *recipient=get_object(list,L"Item",&index);
        long type=get_number(recipient,L"Type");
        /* 0 is the organizer, 3 a room or other resource. */
        if (type==1 || type==2 || type==3) {
            BSTR address=recipient_address(recipient);
            size_t n=address ? wcslen(address) : 0;
            if (n && len+n+2<LINK_MAX) {
                if (len) all[len++]=',';
                wcscpy(all+len,address);
                len+=n;
            } else missing++;
            SysFreeString(address);
        }
        release(recipient);
    }
    if (all && len && !add_param(l,L"attendees",all)) missing=count;
    free(all);
    release(list);
    return missing;
}

enum { LOST_PEOPLE=1, LOST_BODY=2, LOST_SERIES=4, LOST_PLACE=8 };

/* Builds the link. Reports what Teams will not get. */
static int meeting_link(IDispatch *item, struct link *l)
{
    int lost=0;
    l->len=0;
    l->full=FALSE;
    add_raw(l,NEW_MEETING);
    BSTR text=get_text(item,L"Subject",NULL);
    add_param(l,L"subject",text);
    SysFreeString(text);
    add_time(l,item,L"StartUTC",L"startTime");
    add_time(l,item,L"EndUTC",L"endTime");
    if (add_attendees(l,item)) lost|=LOST_PEOPLE;
    text=get_text(item,L"Body",NULL);
    if (text && wcsspn(text,L" \r\n\t")<wcslen(text) && !add_param(l,L"content",text)) lost|=LOST_BODY;
    SysFreeString(text);
    text=get_text(item,L"Location",NULL);
    if (text && *text) lost|=LOST_PLACE; /* Teams has no parameter for it. */
    SysFreeString(text);
    if (get_number(item,L"IsRecurring")) lost|=LOST_SERIES;
    return lost;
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
static void store_field(void)
{
    HWND field=GetFocus(), form=field ? GetParent(field) : NULL;
    WCHAR name[16];
    if (!form || !GetClassNameW(form,name,16) || wcscmp(name,L"#32770")) return;
    HWND next=GetNextDlgTabItem(form,field,FALSE);
    if (!next || next==field) return;
    SetFocus(next);
    SetFocus(field);
}

static IDispatch *pending;
static BOOL pending_german;

static void pass_on(IDispatch *item, BOOL de)
{
    static struct link link;
    WCHAR message[600]=L"";
    if (!item) wcscpy(message,de ? L"Der Termin konnte nicht gelesen werden." : L"Could not read the appointment.");
    else {
        int lost=meeting_link(item,&link);
        if (!open_link(link.text)) wcscpy(message,de ? L"Teams konnte nicht geöffnet werden." : L"Could not open Teams.");
        else if (lost) {
            wcscpy(message,de ? L"Teams öffnet die Besprechung. Bitte dort noch ergänzen:\n"
                              : L"Teams is opening the meeting. Please add there:\n");
            if (lost&LOST_PEOPLE) wcscat(message,de ? L"\n• Teilnehmer ohne auflösbare E-Mail-Adresse" : L"\n• Attendees without a resolved e-mail address");
            if (lost&LOST_PLACE) wcscat(message,de ? L"\n• Ort" : L"\n• Location");
            if (lost&LOST_BODY) wcscat(message,de ? L"\n• Beschreibung (zu lang für die Übergabe)" : L"\n• Description (too long to pass on)");
            if (lost&LOST_SERIES) wcscat(message,de ? L"\n• Serie: Teams bekommt nur einen einzelnen Termin" : L"\n• Recurrence: Teams gets a single meeting");
        }
    }
    if (*message) MessageBoxW(GetActiveWindow(),message,de ? L"Teams-Besprechung" : L"Teams meeting",MB_OK|MB_ICONINFORMATION);
}

static void CALLBACK read_item(HWND h, UINT msg, UINT_PTR timer, DWORD time)
{
    IDispatch *item=pending;
    KillTimer(NULL,timer);
    pending=NULL;
    pass_on(item,pending_german);
    release(item);
    InterlockedDecrement(&objects);
}

/* Outlook takes over the field a moment after the focus change. */
static void clicked(IDispatch *app, IDispatch *control)
{
    if (pending) return;
    IDispatch *window=get_object(control,L"Context",NULL);
    pending=get_object(window,L"CurrentItem",NULL);
    release(window);
    pending_german=german(app);
    store_field();
    InterlockedIncrement(&objects);
    if (!pending || !SetTimer(NULL,0,200,read_item)) {
        IDispatch *item=pending;
        pending=NULL;
        pass_on(item,pending_german);
        release(item);
        InterlockedDecrement(&objects);
    }
}

static const WCHAR ribbon_format[]=
    L"<customUI xmlns=\"http://schemas.microsoft.com/office/2009/07/customui\"><ribbon><tabs>"
    L"<tab idMso=\"TabAppointment\"><group id=\"ms365TeamsGroup\" label=\"Teams\">"
    L"<button id=\"ms365TeamsMeeting\" size=\"large\" imageMso=\"NewMeetingRequest\" onAction=\"TeamsMeeting\" "
    L"label=\"%ls\" screentip=\"%ls\" supertip=\"%ls\"/></group></tab></tabs></ribbon></customUI>";

static BSTR ribbon_xml(BOOL de)
{
    WCHAR xml[1600];
    swprintf(xml,1600,ribbon_format,
        de ? L"Teams-Besprechung" : L"Teams meeting",
        de ? L"In Teams als Besprechung öffnen" : L"Open in Teams as a meeting",
        de ? L"Übergibt Betreff, Zeit, Teilnehmer und Text an Teams. Senden Sie die Einladung dort, dann enthält sie den Teams-Link. Schließen Sie diesen Entwurf danach, ohne ihn zu senden."
           : L"Passes subject, time, attendees and text to Teams. Send the invitation there to include the Teams link. Then close this draft without sending it.");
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
    if (!n || _wcsicmp(names[0],L"TeamsMeeting")) return DISP_E_UNKNOWNNAME;
    ids[0]=DISPID_TEAMS;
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
    if (id!=DISPID_TEAMS) return DISP_E_MEMBERNOTFOUND;
    if (!p || p->cArgs!=1 || V_VT(&p->rgvarg[0])!=VT_DISPATCH) return DISP_E_BADPARAMCOUNT;
    clicked(a->app,V_DISPATCH(&p->rgvarg[0]));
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
    if (id && !wcscmp(id,L"Microsoft.Outlook.Appointment")) *xml=ribbon_xml(german(from_ribbon(r)->app));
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
        set_text(HKEY_CURRENT_USER,ADDIN_KEY,L"Description",L"Opens the current appointment as a new meeting in the Linux Teams app") ||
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
