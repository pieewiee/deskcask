// Build and show a notification the way Outlook does, through Wine's real activation path.
// The argument says what the caller does with it: "click", "wait" for the dismissal, or "leave" it open.
#include "../tools/outlook-toast.cpp"
#include <roapi.h>
#include <wchar.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

static HSTRING str(const WCHAR *s) {
    HSTRING result;
    CHECK(WindowsCreateString(s, lstrlenW(s), &result) == S_OK);
    return result;
}

static HANDLE done;
struct Receiver final : Handler {
    bool click;
    explicit Receiver(bool c) : click(c) {}
    HRESULT QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    ULONG AddRef() override { return 2; }
    ULONG Release() override { return 1; }
    HRESULT Invoke(IInspectable *, IInspectable *args) override {
        if (click) {
            ToastArguments *clicked;
            HSTRING launch;
            CHECK(args->QueryInterface(iid_arguments, reinterpret_cast<void **>(&clicked)) == S_OK);
            CHECK(clicked->Arguments(&launch) == S_OK);
            CHECK(!wcscmp(WindowsGetStringRawBuffer(launch, nullptr), L"open=1&x=\"2\""));
            clicked->Release();
            WindowsDeleteString(launch);
        }
        wprintf(L"%ls\n", click ? L"clicked" : L"dismissed");
        SetEvent(done);
        return S_OK;
    }
};

// Outlook takes clicks in a COM class that belongs to its window thread.
static const WCHAR app[] = L"ms365.test", app_key[] = L"AppUserModelId\\ms365.test";
static const CLSID activator_class = {0x6d733336, 0x3574, 0x6f61, {0x73, 0x74, 0x2d, 0x74, 0x65, 0x73, 0x74, 0x31}};
static HANDLE activated, registered;
struct Activator final : ActivationCallback, IClassFactory {
    HRESULT QueryInterface(REFIID id, void **out) override {
        if (id == IID_IClassFactory) *out = static_cast<IClassFactory *>(this);
        else if (id == IID_IUnknown || id == IID_INotificationActivationCallback) *out = static_cast<ActivationCallback *>(this);
        else { *out = nullptr; return E_NOINTERFACE; }
        return S_OK;
    }
    ULONG AddRef() override { return 2; }
    ULONG Release() override { return 1; }
    HRESULT CreateInstance(IUnknown *, REFIID id, void **out) override { return QueryInterface(id, out); }
    HRESULT LockServer(BOOL) override { return S_OK; }
    HRESULT Activate(const WCHAR *id, const WCHAR *arguments, const void *inputs, ULONG count) override {
        CHECK(!wcscmp(id, app) && !wcscmp(arguments, L"open=1&x=\"2\"") && !inputs && !count);
        SetEvent(activated);
        return S_OK;
    }
};
static DWORD WINAPI window_thread(void *) {
    Activator activator;
    DWORD cookie;
    MSG msg;
    CHECK(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    CHECK(CoRegisterClassObject(activator_class, static_cast<IClassFactory *>(&activator), CLSCTX_LOCAL_SERVER,
                                REGCLS_MULTIPLEUSE, &cookie) == S_OK);
    SetEvent(registered);
    while (GetMessageW(&msg, nullptr, 0, 0)) DispatchMessageW(&msg);
    return 0;
}

template<class T> static T *get(const WCHAR *type, const GUID &id) {
    T *factory;
    CHECK(RoGetActivationFactory(str(type), id, reinterpret_cast<void **>(&factory)) == S_OK);
    return factory;
}

int wmain(int argc, WCHAR **argv) {
    CHECK(argc == 2 && SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)));
    done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    activated = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    registered = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    const WCHAR id[] = L"{6D733336-3574-6F61-7374-2D7465737431}";
    CHECK(!RegSetKeyValueW(HKEY_CLASSES_ROOT, app_key, L"CustomActivator", REG_SZ, id, sizeof(id)));
    CHECK(CreateThread(nullptr, 0, window_thread, nullptr, 0, nullptr));
    CHECK(WaitForSingleObject(registered, 10000) == WAIT_OBJECT_0);
    auto *manager = get<Manager>(names[0], iid_manager);
    ToastNotifier *notifier;
    int setting;
    CHECK(manager->CreateToastNotifierWithId(str(app), &notifier) == S_OK);
    CHECK(notifier->Setting(&setting) == S_OK && setting == 0);

    // The template with a picture and three lines
    XmlDocument *doc;
    XmlNodeList *list;
    XmlNode *node, *added;
    CHECK(manager->GetTemplateContent(3, &doc) == S_OK);
    const WCHAR *lines[] = {L"Tëst & <Absender>", L"Betreff <b>1</b> & C:\\neu", L"-Vorschau"};
    CHECK(doc->GetElementsByTagName(str(L"text"), &list) == S_OK);
    UINT32 count;
    CHECK(list->Length(&count) == S_OK && count == 3);
    for (UINT32 i = 0; i < count; ++i) {
        XmlText *text;
        CHECK(list->Item(i, &node) == S_OK && doc->CreateTextNode(str(lines[i]), &text) == S_OK);
        XmlNode *child;
        CHECK(text->QueryInterface(iid_node, reinterpret_cast<void **>(&child)) == S_OK);
        CHECK(node->AppendChild(child, &added) == S_OK);
        CHECK(added->Release() == 0 && child->Release() == 1 && text->Release() == 0 && node->Release() == 0);
    }
    CHECK(list->Release() == 0);

    // The picture of the sender is a file in the prefix.
    WCHAR file[MAX_PATH + 8] = L"file:///";
    XmlElement *image;
    DWORD written;
    CHECK(GetTempPathW(MAX_PATH - 20, file + 8) && wcscat(file, L"ms365-toast.png"));
    HANDLE handle = CreateFileW(file + 8, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    CHECK(WriteFile(handle, "picture", 7, &written, nullptr) && CloseHandle(handle));
    CHECK(doc->GetElementsByTagName(str(L"image"), &list) == S_OK && list->Item(0, &node) == S_OK);
    CHECK(node->QueryInterface(iid_element, reinterpret_cast<void **>(&image)) == S_OK);
    CHECK(image->SetAttribute(str(L"src"), str(file)) == S_OK);
    CHECK(image->SetAttribute(str(L"placement"), str(L"AppLogoOverride")) == S_OK);

    // Attributes: first an empty node, then the value by name
    XmlElement *root, *audio;
    XmlAttribute *attribute, *previous;
    HSTRING value;
    // Outlook takes the root from a list. In MSXML that is another object than the document's root element.
    CHECK(doc->GetElementsByTagName(str(L"toast"), &list) == S_OK && list->Item(0, &node) == S_OK);
    CHECK(node->QueryInterface(iid_element, reinterpret_cast<void **>(&root)) == S_OK);
    CHECK(doc->CreateAttribute(str(L"launch"), &attribute) == S_OK);
    CHECK(root->SetAttributeNode(attribute, &previous) == S_OK && !previous);
    CHECK(root->SetAttribute(str(L"launch"), str(L"open=1&x=\"2\"")) == S_OK);
    CHECK(root->GetAttribute(str(L"launch"), &value) == S_OK);
    CHECK(!wcscmp(WindowsGetStringRawBuffer(value, nullptr), L"open=1&x=\"2\""));
    CHECK(doc->CreateElement(str(L"audio"), &audio) == S_OK && audio->SetAttribute(str(L"silent"), str(L"true")) == S_OK);
    XmlNode *parent, *child;
    CHECK(root->QueryInterface(iid_node, reinterpret_cast<void **>(&parent)) == S_OK);
    CHECK(audio->QueryInterface(iid_node, reinterpret_cast<void **>(&child)) == S_OK);
    CHECK(parent->AppendChild(child, &added) == S_OK);
    void *none;
    CHECK(root->QueryInterface(iid_document, &none) == E_NOINTERFACE);

    // A document from text
    auto *activation = get<Activation>(names[2], iid_activation);
    IInspectable *empty;
    XmlDocumentIO *io;
    CHECK(activation->ActivateInstance(&empty) == S_OK);
    CHECK(empty->QueryInterface(iid_document_io, reinterpret_cast<void **>(&io)) == S_OK);
    CHECK(io->LoadXml(str(L"<toast/>")) == S_OK && FAILED(io->LoadXml(str(L"<toast>"))));

    auto *factory = get<ToastFactory>(names[1], iid_toast_factory);
    ToastNotification *toast;
    INT64 token;
    bool click = !wcscmp(argv[1], L"click");
    Receiver clicked(true), dismissed(false);
    CHECK(factory->CreateToast(doc, &toast) == S_OK);
    CHECK(toast->AddActivated(&clicked, &token) == S_OK && toast->AddDismissed(&dismissed, &token) == S_OK);
    CHECK(notifier->Show(toast) == S_OK);
    if (!wcscmp(argv[1], L"leave")) Sleep(3000);
    else {
        CHECK(WaitForSingleObject(done, 30000) == WAIT_OBJECT_0);
        CHECK(click == !static_cast<Toast *>(toast)->activated);
        CHECK(!click || WaitForSingleObject(activated, 10000) == WAIT_OBJECT_0);
    }
    RegDeleteKeyW(HKEY_CLASSES_ROOT, app_key);
    DeleteFileW(file + 8);
    return 0;
}
