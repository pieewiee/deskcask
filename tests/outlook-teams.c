/* Check the Teams meeting add-in with synthetic appointments. Starts neither
 * Outlook nor Teams and changes no registry keys. */
#include "../tools/outlook-teams.c"
#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "test: failed line %d: %s\n", __LINE__, #expr); exit(1); } } while (0)

struct field { const WCHAR *name; VARIANT value; };
struct fake { IDispatch disp; struct field *fields; UINT count; };

static HRESULT WINAPI fake_query(IDispatch *d, REFIID iid, void **out) { *out=d; return S_OK; }
static ULONG WINAPI fake_ref(IDispatch *d) { return 1; }
static HRESULT WINAPI fake_typecount(IDispatch *d, UINT *n) { *n=0; return S_OK; }
static HRESULT WINAPI fake_typeinfo(IDispatch *d, UINT i, LCID l, ITypeInfo **t) { return E_NOTIMPL; }
static HRESULT WINAPI fake_names(IDispatch *d, REFIID iid, LPOLESTR *names, UINT n, LCID l, DISPID *ids)
{
    struct fake *f=(struct fake *)d;
    for (UINT i=0;i<f->count;i++) if (!_wcsicmp(names[0],f->fields[i].name)) { ids[0]=i; return S_OK; }
    return DISP_E_UNKNOWNNAME;
}
static HRESULT WINAPI fake_invoke(IDispatch *d, DISPID id, REFIID iid, LCID l, WORD flags, DISPPARAMS *p, VARIANT *r, EXCEPINFO *x, UINT *bad)
{
    struct fake *f=(struct fake *)d;
    if (!wcscmp(f->fields[id].name,L"Item")) id+=V_I4(&p->rgvarg[0])-1; /* Items follow each other. */
    return VariantCopy(r,&f->fields[id].value);
}
static IDispatchVtbl fake_vtbl={fake_query,fake_ref,fake_ref,fake_typecount,fake_typeinfo,fake_names,fake_invoke};

static VARIANT text(const WCHAR *s) { VARIANT v; V_VT(&v)=VT_BSTR; V_BSTR(&v)=SysAllocString(s); return v; }
static VARIANT number(long n) { VARIANT v; V_VT(&v)=VT_I4; V_I4(&v)=n; return v; }
static VARIANT flag(BOOL b) { VARIANT v; V_VT(&v)=VT_BOOL; V_BOOL(&v)=b ? VARIANT_TRUE : VARIANT_FALSE; return v; }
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

int main(void)
{
    static struct link l;
    /* An Exchange address has no @. The SMTP property has the usable one. */
    struct fake smtp=FAKE({L"GetProperty",text(L"anna.muster@example.invalid")});
    struct fake none=FAKE({L"Other",number(0)});
    struct fake organizer=FAKE({L"Type",number(0)},{L"PropertyAccessor",object(&none)},{L"Address",text(L"me@example.invalid")});
    struct fake exchange=FAKE({L"Type",number(1)},{L"PropertyAccessor",object(&smtp)},{L"Address",text(L"/o=Org/cn=Recipients/cn=anna")});
    struct fake external=FAKE({L"Type",number(2)},{L"PropertyAccessor",object(&none)},{L"Address",text(L"bob+x@example.invalid")});
    struct fake unknown=FAKE({L"Type",number(1)},{L"PropertyAccessor",object(&none)},{L"Address",text(L"Someone")});
    struct fake people=FAKE({L"Count",number(3)},{L"Item",object(&organizer)},{L"-",object(&exchange)},{L"-",object(&external)});
    struct fake partly=FAKE({L"Count",number(2)},{L"Item",object(&unknown)},{L"-",object(&external)});
    struct fake nobody=FAKE({L"Count",number(0)});

    struct fake meeting=FAKE({L"Subject",text(L"Größe & Plan? 100%")},{L"StartUTC",when(2027,1,5,8,30)},{L"EndUTC",when(2027,1,5,9,0)},
        {L"Recipients",object(&people)},{L"Body",text(L"Zeile 1\r\nZeile 2 #3")},{L"IsRecurring",flag(FALSE)});
    CHECK(!meeting_link(&meeting.disp,&l));
    CHECK(!wcscmp(l.text,NEW_MEETING L"subject=Gr%C3%B6%C3%9Fe%20%26%20Plan%3F%20100%25"
        L"&startTime=2027-01-05T08%3A30%3A00%2B00%3A00&endTime=2027-01-05T09%3A00%3A00%2B00%3A00"
        L"&attendees=anna.muster%40example.invalid%2Cbob%2Bx%40example.invalid&content=Zeile%201%0D%0AZeile%202%20%233"));

    /* Text from the appointment cannot add parameters or leave the Teams host. */
    struct fake hostile=FAKE({L"Subject",text(L"x&attendees=evil@example.invalid\" \\ /../#")},{L"Recipients",object(&nobody)},{L"Body",text(L" \r\n ")});
    CHECK(!meeting_link(&hostile.disp,&l));
    CHECK(!wcscmp(l.text,NEW_MEETING L"subject=x%26attendees%3Devil%40example.invalid%22%20%5C%20%2F..%2F%23"));

    WCHAR *body=malloc(20001*sizeof *body);
    wmemset(body,'b',20000);
    body[20000]=0;
    struct fake large=FAKE({L"Subject",text(L"S")},{L"Recipients",object(&partly)},{L"Body",text(body)},{L"Location",text(L"Raum 1")},{L"IsRecurring",flag(TRUE)});
    CHECK(meeting_link(&large.disp,&l)==(LOST_PEOPLE|LOST_BODY|LOST_SERIES|LOST_PLACE));
    CHECK(!wcscmp(l.text,NEW_MEETING L"subject=S&attendees=bob%2Bx%40example.invalid"));
    struct fake empty=FAKE({L"Subject",text(L"")});
    CHECK(!meeting_link(&empty.disp,&l) && !wcscmp(l.text,NEW_MEETING));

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
    for (int de=0;de<2;de++) CHECK(wcsstr(ribbon_xml(de),L"</customUI>"));
    LPOLESTR name=(LPOLESTR)L"TeamsMeeting", other=(LPOLESTR)L"Other";
    DISPID id;
    CHECK(!ribbon->vtbl->GetIDsOfNames(ribbon,&IID_NULL,&name,1,0,&id) && id==DISPID_TEAMS);
    CHECK(ribbon->vtbl->GetIDsOfNames(ribbon,&IID_NULL,&other,1,0,&id)==DISP_E_UNKNOWNNAME);
    CHECK(!ribbon->vtbl->QueryInterface(ribbon,&IID_IDispatch,(void **)&again));
    again->vtbl->Release(again);
    CHECK(!ext->vtbl->OnDisconnection(ext,0,NULL));
    ribbon->vtbl->Release(ribbon);
    CHECK(!ext->vtbl->Release(ext) && DllCanUnloadNow()==S_OK);
    puts("test: Teams meeting link, encoding, attendees, limits and add-in object passed");
    return 0;
}
