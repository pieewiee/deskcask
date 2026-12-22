/* Check the Teams meeting add-in with synthetic appointments. Starts neither
 * Outlook nor Teams and changes no registry keys. */
#define COBJMACROS
#define INITGUID
#include <windows.h>
static int boxes;
static const WCHAR *said;
static int WINAPI box(HWND h, const WCHAR *text, const WCHAR *title, UINT type) { boxes++; said=text; return IDYES; }
#define MessageBoxW box
static WCHAR opened[9000]; /* The link for Teams. */
static HINSTANCE WINAPI run(HWND h, const WCHAR *verb, const WCHAR *exe, const WCHAR *args, const WCHAR *dir, int show) { wcscpy(opened,args); return (HINSTANCE)33; }
#undef ShellExecuteW
#define ShellExecuteW run
#include "../tools/outlook-teams.c"
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "test: failed line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

struct field { const WCHAR *name; VARIANT value; };
struct fake { IDispatch disp; struct field *fields; UINT count; };

static WCHAR typed[8000]; /* What a fake cursor wrote. A link is [label|address]. */
static int deleted, next;

static HRESULT WINAPI fake_query(IDispatch *d, REFIID iid, void **out) { *out=NULL; if (!IsEqualGUID(iid,&IID_IDispatch)) return E_NOINTERFACE; *out=d; return S_OK; }
static ULONG WINAPI fake_ref(IDispatch *d) { return 1; }
static HRESULT WINAPI fake_typecount(IDispatch *d, UINT *n) { *n=0; return S_OK; }
static HRESULT WINAPI fake_typeinfo(IDispatch *d, UINT i, LCID l, ITypeInfo **t) { return E_NOTIMPL; }
static HRESULT WINAPI fake_names(IDispatch *d, REFIID iid, LPOLESTR *names, UINT n, LCID l, DISPID *ids)
{
    struct fake *f=(struct fake *)d;
    for (UINT i=0;i<f->count;i++) if (!_wcsicmp(names[0],f->fields[i].name)) { ids[0]=i; return S_OK; }
    return DISP_E_UNKNOWNNAME;
}
static void type(const WCHAR *s) { CHECK(wcslen(typed)+wcslen(s)<ARRAYSIZE(typed)); wcscat(typed,s); }
static HRESULT WINAPI fake_invoke(IDispatch *d, DISPID id, REFIID iid, LCID l, WORD flags, DISPPARAMS *p, VARIANT *r, EXCEPINFO *x, UINT *bad)
{
    struct fake *f=(struct fake *)d;
    const WCHAR *name=f->fields[id].name;
    VARIANT *a=p->rgvarg;
    if (flags==DISPATCH_PROPERTYPUT && !wcscmp(name,L"Bold")) type(V_I4(&a[0]) ? L"<b>" : L"</b>");
    if (flags==DISPATCH_PROPERTYPUT) return VariantCopy(&f->fields[id].value,&a[0]);
    if (!wcscmp(name,L"TypeText")) type(V_BSTR(&a[0]));
    else if (!wcscmp(name,L"TypeParagraph")) type(L"\n");
    else if (!wcscmp(name,L"Add")) { CHECK(p->cArgs==5); type(L"["); type(V_BSTR(&a[0])); type(L"|"); type(V_BSTR(&a[3])); type(L"]"); }
    else if (!wcscmp(name,L"SetRange")) { CHECK(V_I4(&a[1])==3 && V_I4(&a[0])==5); type(L"<back>"); }
    else if (!wcscmp(name,L"Delete")) deleted++;
    else if (!wcscmp(name,L"GetFirst")) next=id;
    else if (!wcscmp(name,L"GetNext")) { if (++next>=(int)f->count) return S_OK; return VariantCopy(r,&f->fields[next].value); }
    else if (!wcscmp(name,L"GetProperty") || !wcscmp(name,L"SetProperty")) {
        BOOL set=name[0]=='S';
        for (UINT i=0;i<f->count;i++) {
            WCHAR tag[200];
            swprintf(tag,200,STRING_PROPERTY L"%ls/0x0000001F",f->fields[i].name);
            if (!wcscmp(tag,V_BSTR(&a[p->cArgs-1]))) return set ? VariantCopy(&f->fields[i].value,&a[0]) : VariantCopy(r,&f->fields[i].value);
        }
        return DISP_E_EXCEPTION;
    }
    return r ? VariantCopy(r,&f->fields[id].value) : S_OK;
}
static IDispatchVtbl fake_vtbl={fake_query,fake_ref,fake_ref,fake_typecount,fake_typeinfo,fake_names,fake_invoke};

static VARIANT text(const WCHAR *s) { VARIANT v; V_VT(&v)=VT_BSTR; V_BSTR(&v)=SysAllocString(s); return v; }
static VARIANT number(long n) { VARIANT v; V_VT(&v)=VT_I4; V_I4(&v)=n; return v; }
static VARIANT object(struct fake *f) { VARIANT v; V_VT(&v)=VT_DISPATCH; V_DISPATCH(&v)=&f->disp; return v; }
static VARIANT when(WORD y, WORD m, WORD d, WORD h, WORD min)
{
    SYSTEMTIME t={.wYear=y,.wMonth=m,.wDay=d,.wHour=h,.wMinute=min};
    VARIANT v;
    V_VT(&v)=VT_DATE;
    CHECK(SystemTimeToVariantTime(&t,&V_DATE(&v)));
    return v;
}
#define FAKE(...) {{&fake_vtbl},(struct field[]){__VA_ARGS__},sizeof((struct field[]){__VA_ARGS__})/sizeof(struct field)}

#define NOTHING number(0)
#define JOIN L"https://teams.microsoft.com/meet/123?p=abc"

static void check_line(const WCHAR *in, const WCHAR *out)
{
    struct fake links=FAKE({L"Add",NOTHING}), range=FAKE({L"Text",NOTHING});
    struct fake cursor=FAKE({L"TypeText",NOTHING},{L"EndKey",NOTHING},{L"Hyperlinks",object(&links)},{L"Range",object(&range)});
    typed[0]=0;
    CHECK(type_line(&cursor.disp,in,in+wcslen(in)));
    if (wcscmp(typed,out)) { fprintf(stderr,"test: got %ls\n",typed); exit(1); }
}

static int count_files(const WCHAR *folder)
{
    WCHAR all[MAX_PATH*2];
    WIN32_FIND_DATAW f;
    int n=0;
    swprintf(all,ARRAYSIZE(all),L"%ls*",folder);
    HANDLE h=FindFirstFileW(all,&f);
    if (h==INVALID_HANDLE_VALUE) return 0;
    do n+=!(f.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY); while (FindNextFileW(h,&f));
    FindClose(h);
    return n;
}

/* A click with a real folder. Teams must open only with a request that Teams
 * Companion can read, because any other link shows its form. */
static void check_requests(const WCHAR *folder)
{
    struct fake draft=FAKE({L"Subject",text(L"Plan")},{L"MeetingStatus",number(1)},{L"StartUTC",when(2027,1,5,8,30)},{L"EndUTC",when(2027,1,5,9,0)});
    struct fake none=FAKE({L"Other",number(0)});
    WCHAR ready[MAX_PATH*2];
    swprintf(ready,ARRAYSIZE(ready),L"%lsready",folder);
    for (int is_ready=0;is_ready<2;is_ready++) {
        if (is_ready) fclose(_wfopen(ready,L"wb"));
        job.item=&draft.disp; job.window=&none.disp; job.app=&none.disp;
        opened[0]=boxes=0;
        ask_teams();
        CHECK(boxes==!is_ready && !*opened==!is_ready && !job.item==!is_ready && count_files(folder)==2*is_ready);
        if (!is_ready) CHECK(wcsstr(said,L"restart"));
    }
    CHECK(wcsstr(opened,L"#ms365=") && !wcscmp(wcsrchr(job.request,'\\')+1,wcsstr(opened,L"#ms365=")+7));
    /* Nobody took the request: withdraw it, so that it can't open a form later. */
    KillTimer(NULL,job.timer);
    job.timer=7;
    look_for_entry(NULL,0,7,0);
    CHECK(job.item && !boxes && count_files(folder)==2);
    job.pickup=0;
    look_for_entry(NULL,0,7,0);
    CHECK(!job.item && boxes==1 && wcsstr(said,L"did not respond") && count_files(folder)==1);
    CHECK(DeleteFileW(ready));
    objects=0;
}

static void check_link(void)
{
    static struct link l;
    struct meeting m={SysAllocString(L"Größe & Plan? 100%"),0,0,0};
    VARIANT start=when(2027,1,5,8,30), end=when(2027,1,5,9,0);
    m.start=V_DATE(&start);
    m.end=V_DATE(&end);
    CHECK(meeting_link(&m,&l));
    CHECK(!wcscmp(l.text,NEW_MEETING L"subject=Gr%C3%B6%C3%9Fe%20%26%20Plan%3F%20100%25"
        L"&startTime=2027-01-05T08%3A30%3A00%2B00%3A00&endTime=2027-01-05T09%3A00%3A00%2B00%3A00"));
    /* A subject cannot add parameters or attendees, or leave the Teams host. */
    m.subject=SysAllocString(L"x&attendees=evil@example.invalid\" \\ /../#");
    CHECK(meeting_link(&m,&l) && !wcsstr(l.text,L"attendees=") && !wcsncmp(l.text+wcslen(NEW_MEETING),L"subject=x%26attendees%3Devil%40example.invalid%22%20%5C%20%2F..%2F%23&startTime=",80));
    WCHAR *huge=malloc(20001*sizeof *huge);
    wmemset(huge,'b',20000);
    huge[20000]=0;
    m.subject=SysAllocString(huge);
    CHECK(!meeting_link(&m,&l));
    free(huge);

    /* The request holds exactly the link that Teams gets. */
    WCHAR folder[MAX_PATH*2], file[MAX_PATH*2], was[LINK_MAX+48];
    char bytes[2000]={0};
    m.subject=SysAllocString(L"S");
    CHECK(meeting_link(&m,&l));
    wcscpy(was,l.text);
    add_request(&l,L"C:\\no such folder\\");
    CHECK(!wcscmp(l.text,was));
    CHECK(GetTempPathW(MAX_PATH,folder));
    add_request(&l,folder);
    CHECK(!wcsncmp(l.text,was,wcslen(was)) && !wcsncmp(l.text+wcslen(was),L"#ms365=",7) && wcslen(l.text)==wcslen(was)+39);
    CHECK(wcsspn(l.text+wcslen(was)+7,L"0123456789abcdef")==32);
    wcscpy(file,folder);
    wcscat(file,l.text+wcslen(was)+7);
    FILE *f=_wfopen(file,L"rb");
    CHECK(f && fread(bytes,1,sizeof bytes-1,f)==wcslen(was));
    fclose(f);
    CHECK(DeleteFileW(file));
    for (size_t i=0;i<wcslen(was);i++) CHECK((WCHAR)bytes[i]==was[i]);

    SetEnvironmentVariableW(L"WINEHOMEDIR",L"\\??\\Z:\\home\\me");
    CHECK(request_folder(folder,ARRAYSIZE(folder)) && !wcscmp(folder,L"\\\\?\\Z:\\home\\me\\.local\\state\\teams-companion\\meetings\\"));
    CHECK(!request_folder(folder,40));
    CHECK(find_companion(folder,ARRAYSIZE(folder))==NO_COMPANION); /* another Teams app */
    SetEnvironmentVariableW(L"WINEHOMEDIR",NULL);
    CHECK(!request_folder(folder,ARRAYSIZE(folder)));
    CHECK(find_companion(folder,ARRAYSIZE(folder))==NO_COMPANION);

    /* Teams Companion counts as ready only after it has left its mark. */
    WCHAR home[MAX_PATH], part[MAX_PATH*2];
    CHECK(GetTempPathW(MAX_PATH,home) && wcscat(home,L"ms365-teams-home") && CreateDirectoryW(home,NULL));
    static const WCHAR *parts[]={L"\\.local",L"\\.local\\state",L"\\.local\\state\\teams-companion",L"\\.local\\state\\teams-companion\\meetings"};
    SetEnvironmentVariableW(L"WINEHOMEDIR",home);
    for (UINT i=0;i<ARRAYSIZE(parts);i++) {
        CHECK(find_companion(folder,ARRAYSIZE(folder))==NO_COMPANION);
        swprintf(part,ARRAYSIZE(part),L"%ls%ls",home,parts[i]);
        CHECK(CreateDirectoryW(part,NULL));
    }
    CHECK(find_companion(folder,ARRAYSIZE(folder))==NOT_READY);
    check_requests(folder);
    for (int i=ARRAYSIZE(parts)-1;i>=0;i--) {
        swprintf(part,ARRAYSIZE(part),L"%ls%ls",home,parts[i]);
        CHECK(RemoveDirectoryW(part));
    }
    CHECK(RemoveDirectoryW(home));
    SetEnvironmentVariableW(L"WINEHOMEDIR",NULL);
}

static void check_entry(void)
{
    struct fake nobody=FAKE({L"Count",number(0)}), people=FAKE({L"Count",number(1)});
    struct fake linked=FAKE({L"GetProperty",NOTHING},{L"SkypeTeamsMeetingUrl",text(L"https://teams.microsoft.com/l/meetup-join/19%3ameeting")});
    struct fake foreign=FAKE({L"GetProperty",NOTHING},{L"SkypeTeamsMeetingUrl",text(L"https://teams.microsoft.com.example.invalid/meet/1")});
    struct fake bare=FAKE({L"GetProperty",NOTHING});
    VARIANT start=when(2027,1,5,8,30), end=when(2027,1,5,9,0), clicked=when(2026,12,22,12,0);
    struct meeting m={SysAllocString(L"Plan"),V_DATE(&start),V_DATE(&end),V_DATE(&clicked)};
#define ENTRY(subject,begin,created,who,data,class) FAKE({L"Delete",NOTHING},{L"EntryID",text(L"id")},{L"Class",number(class)},{L"CreationTime",created},{L"StartUTC",begin},{L"EndUTC",end}, \
        {L"Subject",text(subject)},{L"Recipients",object(who)},{L"PropertyAccessor",object(data)})
    VARIANT soon=when(2026,12,22,12,1), old=when(2026,12,22,11,50), other=when(2027,1,5,8,0);
    struct fake right=ENTRY(L" Plan ",start,soon,&nobody,&linked,26);
    struct fake wrong[]={ENTRY(L"Plan B",start,soon,&nobody,&linked,26),ENTRY(L"Plan",other,soon,&nobody,&linked,26),
        ENTRY(L"Plan",start,old,&nobody,&linked,26),ENTRY(L"Plan",start,soon,&people,&linked,26),
        ENTRY(L"Plan",start,soon,&nobody,&bare,26),ENTRY(L"Plan",start,soon,&nobody,&foreign,26),ENTRY(L"Plan",start,soon,&nobody,&linked,53)};
    CHECK(is_entry(&right.disp,&m));
    for (UINT i=0;i<ARRAYSIZE(wrong);i++) CHECK(!is_entry(&wrong[i].disp,&m));

    struct fake items=FAKE({L"Sort",NOTHING},{L"GetNext",NOTHING},{L"GetFirst",object(&wrong[0])},{L"-",object(&wrong[3])},{L"-",object(&right)});
    struct fake folder=FAKE({L"Items",object(&items)}), session=FAKE({L"GetDefaultFolder",object(&folder)}), app=FAKE({L"GetNamespace",object(&session)});
    CHECK(find_entry(&app.disp,&m,FALSE)==&right.disp);
    items.count=4;
    CHECK(!find_entry(&app.disp,&m,FALSE));
    items.count=5;

    /* The helper entry goes only if the link arrived or the window is gone. */
    struct fake gone=FAKE({L"CurrentItem",NOTHING}), draft=FAKE({L"EntryID",text(L"")}), other_item=FAKE({L"EntryID",text(L"b")}), unsaved=FAKE({L"EntryID",text(L"")});
    struct fake shows=FAKE({L"CurrentItem",object(&draft)}), moved=FAKE({L"CurrentItem",object(&other_item)}), again=FAKE({L"CurrentItem",object(&unsaved)});
    struct { struct fake *window; int deletes; const WCHAR *text; } cases[]={{&shows,0,L"new calendar entry"},{&again,0,L"new calendar entry"},{&gone,1,L"closed"},{&moved,1,L"another appointment"}};
    for (UINT i=0;i<ARRAYSIZE(cases);i++) {
        job.item=&draft.disp; job.window=&cases[i].window->disp; job.app=&app.disp; job.meeting=m; job.timer=7; job.until=1;
        job.meeting.subject=SysAllocString(L"Plan");
        deleted=boxes=0;
        look_for_entry(NULL,0,8,0);
        CHECK(job.item && !boxes);
        look_for_entry(NULL,0,7,0);
        CHECK(!job.item && deleted==cases[i].deletes && boxes==1 && wcsstr(said,cases[i].text));
    }
    /* What matched before the click is not the helper entry. */
    CHECK(!find_entry(&app.disp,&m,TRUE) && m.known_count==1);
    CHECK(!find_entry(&app.disp,&m,FALSE));
    job.item=&draft.disp; job.window=&shows.disp; job.app=&app.disp; job.meeting=m; job.timer=7; job.until=1;
    job.meeting.subject=SysAllocString(L"Plan");
    deleted=boxes=0;
    look_for_entry(NULL,0,7,0);
    CHECK(!job.item && !deleted && boxes==1 && wcsstr(said,L"opened a form"));
    /* Teams Companion took the request, but nothing came. It showed no form. */
    m.known[0]=SysAllocString(L"id"); /* the job above freed it */
    job.item=&draft.disp; job.window=&shows.disp; job.app=&app.disp; job.meeting=m; job.timer=7; job.until=1;
    job.meeting.subject=SysAllocString(L"Plan");
    wcscpy(job.request,L"C:\\no such folder\\request");
    boxes=0;
    look_for_entry(NULL,0,7,0);
    CHECK(!job.item && !deleted && boxes==1 && wcsstr(said,L"still appears"));
    /* Teams Companion refused, first during a call, then for another reason. */
    for (int failed=0;failed<2;failed++) {
    m.known[0]=SysAllocString(L"id"); /* the job above freed it */
    job.item=&draft.disp; job.window=&shows.disp; job.app=&app.disp; job.meeting=m; job.timer=7; job.until=GetTickCount64()+60000;
    job.meeting.subject=SysAllocString(L"Plan");
    boxes=0;
    WCHAR answer[MAX_PATH*2];
    CHECK(GetTempPathW(MAX_PATH,job.request) && wcscat(job.request,L"ms365-refusal"));
    swprintf(answer,ARRAYSIZE(answer),L"%ls.no",job.request);
    job.pickup=GetTickCount64()+60000;
    look_for_entry(NULL,0,7,0);
    CHECK(job.item && !boxes);
    FILE *no=_wfopen(answer,L"wb");
    if (failed) fputs("failed",no);
    fclose(no);
    look_for_entry(NULL,0,7,0);
    CHECK(!job.item && !deleted && boxes==1 && wcsstr(said,failed ? L"signed in" : L"during a Teams call"));
    CHECK(GetFileAttributesW(answer)==INVALID_FILE_ATTRIBUTES);
    }
    objects=0;
}

static void check_copy(void)
{
    check_line(L"Join: " JOIN,L"Join: [" JOIN L"|" JOIN L"]");
    check_line(L"Need help? <https://aka.ms/a>  | System reference <https://b.example.invalid/x?y=%7b> ",
        L"[Need help?|https://aka.ms/a] | [System reference|https://b.example.invalid/x?y=%7b] ");
    check_line(L"For organizers: Meeting options <https://a.example.invalid/>",L"For organizers: [Meeting options|https://a.example.invalid/]");
    check_line(L"+43 1 23,,45# <tel:+43123,,45#>  Austria",L"[+43 1 23,,45#|tel:+43123,,45%23] Austria");
    check_line(L"<https://a.example.invalid/>",L"[https://a.example.invalid/|https://a.example.invalid/]");
    /* Only web and phone addresses become links. Broken ones stay text. */
    check_line(L"a <file:///c:/x> <javascript:x> <https://> hotel:1 <https://open",L"a <file:///c:/x> <javascript:x> <https://> hotel:1 <[https://open|https://open]");
    check_line(L"",L"");

    struct fake links=FAKE({L"Add",NOTHING}), range=FAKE({L"Text",NOTHING});
    struct fake font=FAKE({L"Bold",NOTHING}), spacing=FAKE({L"SpaceBefore",number(12)},{L"SpaceAfter",number(8)});
    struct fake cursor=FAKE({L"Font",object(&font)},{L"ParagraphFormat",object(&spacing)},{L"TypeText",NOTHING},{L"TypeParagraph",NOTHING},{L"EndKey",NOTHING},{L"Hyperlinks",object(&links)},{L"Range",object(&range)},
        {L"Start",number(3)},{L"End",number(5)},{L"SetRange",NOTHING});
    struct fake from=FAKE({L"GetProperty",NOTHING},{L"SkypeTeamsMeetingUrl",text(L"https://teams.microsoft.com/l/meetup-join/19%3a")},{L"SkypeTeamsProperties",text(L"{}")});
    struct fake to=FAKE({L"SetProperty",NOTHING},{L"SkypeTeamsMeetingUrl",text(L"")},{L"SkypeTeamsProperties",text(L"")});
    struct fake entry=FAKE({L"PropertyAccessor",object(&from)},{L"Location",text(L"Microsoft Teams Meeting")},
        {L"Body",text(L"\r\n \r\n____\r\nMicrosoft Teams meeting \r\nJoin: " JOIN L" \r\n\r\nOrg help <https://a.example.invalid/> \r\n____\r\n")});
#define DRAFT(place) FAKE({L"PropertyAccessor",object(&to)},{L"Location",text(place)},{L"MeetingStatus",number(0)},{L"Body",NOTHING})
    struct fake item=DRAFT(L"Raum 1");
    /* The text did not arrive: report it and change nothing else. */
    typed[0]=0;
    item.fields[3].value=text(L"mein Text");
    CHECK(!copy_meeting(&cursor.disp,&item.disp,&entry.disp));
    CHECK(!V_I4(&item.fields[2].value) && !*V_BSTR(&to.fields[1].value));
    CHECK(!wcscmp(typed,L"\n\n____\n<b>Microsoft Teams meeting</b>\nJoin: [" JOIN L"|" JOIN L"]\n\n[Org help|https://a.example.invalid/]\n____<back>"));
    CHECK(!V_I4(&spacing.fields[0].value) && !V_I4(&spacing.fields[1].value));
    CHECK(!copy_meeting(NULL,&item.disp,&entry.disp));

    item.fields[3].value=text(L"mein Text\r\nJoin: " JOIN);
    CHECK(copy_meeting(&cursor.disp,&item.disp,&entry.disp));
    CHECK(V_I4(&item.fields[2].value)==1 && !wcscmp(V_BSTR(&item.fields[1].value),L"Raum 1"));
    CHECK(!wcscmp(V_BSTR(&to.fields[1].value),V_BSTR(&from.fields[1].value)) && !wcscmp(V_BSTR(&to.fields[2].value),L"{}"));
    struct fake open=DRAFT(L"");
    open.fields[3]=item.fields[3];
    CHECK(copy_meeting(&cursor.disp,&open.disp,&entry.disp) && !wcscmp(V_BSTR(&open.fields[1].value),L"Microsoft Teams Meeting"));

    /* No invitation text: at least the link. */
    typed[0]=0;
    entry.fields[2].value=text(L"Agenda");
    open.fields[3].value=text(L"https://teams.microsoft.com/l/meetup-join/19%3a");
    CHECK(copy_meeting(&cursor.disp,&open.disp,&entry.disp));
    CHECK(!wcscmp(typed,L"\n[https://teams.microsoft.com/l/meetup-join/19%3a|https://teams.microsoft.com/l/meetup-join/19%3a]<back>"));
    /* The user removed the text: the address of the meeting is enough. */
    typed[0]=0;
    CHECK(insert_text(&cursor.disp,&open.disp,NULL,L"https://teams.microsoft.com/l/meetup-join/19%3a") && wcsstr(typed,L"[https://teams"));
    WCHAR padded[]=L" \t a b\r\n", blank[]=L"  ";
    trim(padded);
    trim(blank);
    CHECK(!wcscmp(padded,L"a b") && !*blank);
    CHECK(!text_cursor(NULL) && !text_cursor(&item.disp));
}

int main(void)
{
    struct fake none=FAKE({L"Other",number(0)});
    check_link();
    check_entry();
    check_copy();

    /* The object as Outlook uses it. */
    IClassFactory *made;
    Extensibility *ext;
    Ribbon *ribbon, *again;
    IUnknown *unk;
    CHECK(DllGetClassObject(&IID_Ribbon,&IID_IClassFactory,(void **)&made)==CLASS_E_CLASSNOTAVAILABLE);
    CHECK(!DllGetClassObject(&CLSID_TeamsMeeting,&IID_IClassFactory,(void **)&made) && DllCanUnloadNow()==S_OK);
    CHECK(!IClassFactory_CreateInstance(made,NULL,&IID_Extensibility,(void **)&ext) && DllCanUnloadNow()==S_FALSE);
    CHECK(!ext->vtbl->OnConnection(ext,&none.disp,0,NULL,NULL));
    CHECK(!ext->vtbl->QueryInterface(ext,&IID_Ribbon,(void **)&ribbon));
    CHECK(ribbon->vtbl->QueryInterface(ribbon,&IID_IStream,(void **)&unk)==E_NOINTERFACE && !unk);
    BSTR xml, mail=SysAllocString(L"Microsoft.Outlook.Mail.Compose"), appointment=SysAllocString(L"Microsoft.Outlook.Appointment");
    CHECK(!ribbon->vtbl->GetCustomUI(ribbon,mail,&xml) && !xml);
    CHECK(!ribbon->vtbl->GetCustomUI(ribbon,appointment,&xml) && wcsstr(xml,L"onAction=\"TeamsMeeting\"") && wcsstr(xml,L"</customUI>"));
    for (int de=0;de<2;de++) for (int form=0;form<2;form++)
        CHECK(wcsstr(ribbon_xml(de,form),L"</customUI>") && !wcsstr(ribbon_xml(de,form),de ? L"Formular" : L"form")==!form);
    LPOLESTR name=(LPOLESTR)L"TeamsMeeting", other=(LPOLESTR)L"Other";
    DISPID id;
    CHECK(!ribbon->vtbl->GetIDsOfNames(ribbon,&IID_NULL,&name,1,0,&id) && id==DISPID_TEAMS);
    LPOLESTR loaded=(LPOLESTR)L"TeamsLoaded", label=(LPOLESTR)L"TeamsLabel";
    CHECK(!ribbon->vtbl->GetIDsOfNames(ribbon,&IID_NULL,&loaded,1,0,&id) && id==DISPID_LOADED);
    CHECK(!ribbon->vtbl->GetIDsOfNames(ribbon,&IID_NULL,&label,1,0,&id) && id==DISPID_LABEL);
    VARIANT arg=object(&none), result;
    DISPPARAMS params={&arg,NULL,1,0};
    CHECK(!ribbon->vtbl->Invoke(ribbon,DISPID_LABEL,&IID_NULL,0,DISPATCH_METHOD,&params,&result,NULL,NULL) && wcsstr(V_BSTR(&result),L"Teams"));
    /* A control without an appointment does nothing. */
    CHECK(!ribbon->vtbl->Invoke(ribbon,DISPID_TEAMS,&IID_NULL,0,DISPATCH_METHOD,&params,NULL,NULL,NULL) && !job.item);
    CHECK(ribbon->vtbl->GetIDsOfNames(ribbon,&IID_NULL,&other,1,0,&id)==DISP_E_UNKNOWNNAME);
    CHECK(!ribbon->vtbl->QueryInterface(ribbon,&IID_IDispatch,(void **)&again));
    again->vtbl->Release(again);
    CHECK(!ext->vtbl->OnDisconnection(ext,0,NULL));
    ribbon->vtbl->Release(ribbon);
    CHECK(!ext->vtbl->Release(ext) && DllCanUnloadNow()==S_OK);
    puts("test: Teams meeting link, request file, matching entry, clean-up, invitation text and add-in object passed");
    return 0;
}
