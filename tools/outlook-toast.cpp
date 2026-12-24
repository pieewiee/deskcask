// Windows.UI.Notifications and Windows.Data.Xml.Dom for Outlook's new mail alerts.
// Wine has neither. Outlook builds a small XML document, and this library shows it as
// a desktop notification with notify-send. Only what Outlook calls is implemented.
#include "winrt-object.h"
#include <msxml6.h>
#include <oleauto.h>
#include <stdio.h>
#include <string.h>

#ifdef TOAST_TRACE   // names of the called functions only, never their arguments
static void note(const char *what, const IID *id = nullptr) {
    WCHAR text[40] = L"";
    if (id) StringFromGUID2(*id, text, 40);
    if (FILE *f = fopen("C:\\toast.log", "a")) { fprintf(f, "%lu %s %ls\n", GetCurrentThreadId(), what, text); fclose(f); }
}
#else
#define note(...) ((void)0)
#endif

// Functions Outlook does not call. The caller cleans the stack on x64, so arguments don't matter.
#define UNUSED(name) virtual HRESULT name() { note("unused " #name); return E_NOTIMPL; }

static const GUID iid_activation = {0x35, 0, 0, {0xc0, 0, 0, 0, 0, 0, 0, 0x46}};
static const GUID iid_manager = {0x50ac103f, 0xd235, 0x4598, {0xbb, 0xef, 0x98, 0xfe, 0x4d, 0x1a, 0x3a, 0xd4}};
static const GUID iid_manager2 = {0x7ab93c52, 0x0e48, 0x4750, {0xba, 0x9d, 0x1a, 0x41, 0x13, 0x98, 0x18, 0x47}};
static const GUID iid_history = {0x5caddc63, 0x01d3, 0x4c97, {0x98, 0x6f, 0x05, 0x33, 0x48, 0x3f, 0xee, 0x14}};
static const GUID iid_notifier = {0x75927b93, 0x03f3, 0x41ec, {0x91, 0xd3, 0x6e, 0x5b, 0xac, 0x1b, 0x38, 0xe7}};
static const GUID iid_toast_factory = {0x04124b20, 0x82c6, 0x4229, {0xb1, 0x09, 0xfd, 0x9e, 0xd4, 0x66, 0x2b, 0x53}};
static const GUID iid_toast = {0x997e2675, 0x059e, 0x4e60, {0x8b, 0x06, 0x17, 0x60, 0x91, 0x7c, 0x8b, 0x80}};
static const GUID iid_toast2 = {0x9dfb9fd1, 0x143a, 0x490e, {0x90, 0xbf, 0xb9, 0xfb, 0xa7, 0x13, 0x2d, 0xe7}};
static const GUID iid_arguments = {0xe3bf92f3, 0xc197, 0x436f, {0x82, 0x65, 0x06, 0x25, 0x82, 0x4f, 0x8d, 0xac}};
static const GUID iid_dismissed = {0x3f89d935, 0xd9cb, 0x4538, {0xa0, 0xf0, 0xff, 0xe7, 0x65, 0x99, 0x38, 0xf8}};
extern "C" const GUID IID_INotificationActivationCallback = {0x53e31837, 0x6600, 0x4a81, {0x93, 0x95, 0x75, 0xcf, 0xfe, 0x74, 0x6f, 0x94}};   // the generated proxy needs it too
static const GUID iid_node = {0x1c741d59, 0x2122, 0x47d5, {0xa8, 0x56, 0x83, 0xf3, 0xd4, 0x21, 0x48, 0x75}};
static const GUID iid_serializer = {0x5cc5b382, 0xe6dd, 0x4991, {0xab, 0xef, 0x06, 0xd8, 0xd2, 0xe7, 0xbd, 0x0c}};
static const GUID iid_selector = {0x63dbba8b, 0xd0db, 0x4fe1, {0xb7, 0x45, 0xf9, 0x43, 0x3a, 0xfd, 0xc2, 0x5b}};
static const GUID iid_element = {0x2dfb8a1f, 0x6b10, 0x4ef8, {0x9f, 0x83, 0xef, 0xcc, 0xe8, 0xfa, 0xec, 0x37}};
static const GUID iid_node_list = {0x8c60ad77, 0x83a4, 0x4ec1, {0x9c, 0x54, 0x7b, 0xa4, 0x29, 0xe1, 0x3d, 0xa6}};
static const GUID iid_attribute = {0xac144aa4, 0xb4f1, 0x4db6, {0xb2, 0x06, 0x8a, 0x22, 0xc3, 0x08, 0xdb, 0x0a}};
static const GUID iid_node_map = {0xb3a69eb0, 0xaab0, 0x4b82, {0xa6, 0xfa, 0xb1, 0x45, 0x3f, 0x7c, 0x02, 0x1b}};
static const GUID iid_text = {0xf931a4cb, 0x308d, 0x4760, {0xa1, 0xd5, 0x43, 0xb6, 0x74, 0x50, 0xac, 0x7e}};
static const GUID iid_document = {0xf7f3a506, 0x1e87, 0x42d6, {0xbc, 0xfb, 0xb8, 0xc8, 0x09, 0xfa, 0x54, 0x94}};
static const GUID iid_document_io = {0x6cd0e74e, 0xee65, 0x4489, {0x9e, 0xbf, 0xca, 0x43, 0xe8, 0x7b, 0xa6, 0x37}};

struct XmlNode;
struct XmlNamedNodeMap : IInspectable {
    virtual HRESULT Length(UINT32 *) = 0;
    virtual HRESULT Item(UINT32, XmlNode **) = 0;
    virtual HRESULT GetNamedItem(HSTRING, XmlNode **) = 0;
    virtual HRESULT SetNamedItem(XmlNode *, XmlNode **) = 0;
    UNUSED(RemoveNamedItem) UNUSED(GetNamedItemNS) UNUSED(RemoveNamedItemNS) UNUSED(SetNamedItemNS)
};
struct XmlNode : IInspectable {
    UNUSED(GetNodeValue) UNUSED(PutNodeValue) UNUSED(NodeType) UNUSED(NodeName) UNUSED(ParentNode)
    UNUSED(ChildNodes) UNUSED(FirstChild) UNUSED(LastChild) UNUSED(PreviousSibling) UNUSED(NextSibling)
    virtual HRESULT Attributes(XmlNamedNodeMap **) = 0;
    UNUSED(HasChildNodes) UNUSED(OwnerDocument) UNUSED(InsertBefore) UNUSED(ReplaceChild)
    UNUSED(RemoveChild)
    virtual HRESULT AppendChild(XmlNode *, XmlNode **) = 0;
};
struct XmlSerializer : IInspectable {
    virtual HRESULT GetXml(HSTRING *) = 0;
    virtual HRESULT GetInnerText(HSTRING *) = 0;
    virtual HRESULT PutInnerText(HSTRING) = 0;
};
struct XmlSelector : IInspectable {
    virtual HRESULT SelectSingleNode(HSTRING, XmlNode **) = 0;
    UNUSED(SelectNodes) UNUSED(SelectSingleNodeNS) UNUSED(SelectNodesNS)
};
struct XmlAttribute : IInspectable {
    virtual HRESULT Name(HSTRING *) = 0;
    UNUSED(Specified)
    virtual HRESULT GetValue(HSTRING *) = 0;
    virtual HRESULT PutValue(HSTRING) = 0;
};
struct XmlElement : IInspectable {
    UNUSED(TagName)
    virtual HRESULT GetAttribute(HSTRING, HSTRING *) = 0;
    virtual HRESULT SetAttribute(HSTRING, HSTRING) = 0;
    UNUSED(RemoveAttribute) UNUSED(GetAttributeNode)
    virtual HRESULT SetAttributeNode(XmlAttribute *, XmlAttribute **) = 0;
    UNUSED(RemoveAttributeNode)
    UNUSED(GetElementsByTagName) UNUSED(SetAttributeNS) UNUSED(GetAttributeNS) UNUSED(RemoveAttributeNS)
    UNUSED(SetAttributeNodeNS) UNUSED(GetAttributeNodeNS)
};
struct XmlNodeList : IInspectable {
    virtual HRESULT Length(UINT32 *) = 0;
    virtual HRESULT Item(UINT32, XmlNode **) = 0;
};
struct XmlText : IInspectable { UNUSED(SplitText) };
struct XmlDocument : IInspectable {
    UNUSED(Doctype) UNUSED(Implementation)
    virtual HRESULT DocumentElement(XmlElement **) = 0;
    virtual HRESULT CreateElement(HSTRING, XmlElement **) = 0;
    UNUSED(CreateDocumentFragment)
    virtual HRESULT CreateTextNode(HSTRING, XmlText **) = 0;
    UNUSED(CreateComment) UNUSED(CreateProcessingInstruction) 
    virtual HRESULT CreateAttribute(HSTRING, XmlAttribute **) = 0;
    UNUSED(CreateEntityReference)
    virtual HRESULT GetElementsByTagName(HSTRING, XmlNodeList **) = 0;
    UNUSED(CreateCDataSection) UNUSED(DocumentUri) UNUSED(CreateAttributeNS)
    UNUSED(CreateElementNS) UNUSED(GetElementById) UNUSED(ImportNode)
};
struct XmlDocumentIO : IInspectable {
    virtual HRESULT LoadXml(HSTRING) = 0;
    UNUSED(LoadXmlWithSettings) UNUSED(SaveToFileAsync)
};

struct Text {   // BSTR for MSXML
    BSTR s = nullptr;
    Text() {}
    explicit Text(HSTRING h) {
        UINT32 n;
        const WCHAR *p = WindowsGetStringRawBuffer(h, &n);
        s = SysAllocStringLen(p, n);
    }
    ~Text() { SysFreeString(s); }
    HRESULT give(HSTRING *out) { return WindowsCreateString(s, SysStringLen(s), out); }
};

// One class for documents, elements and text, on top of MSXML.
struct Node final : Object<Node, XmlNode> {
    IXMLDOMNode *dom = nullptr;
    struct Serializer : Delegate<Node, XmlSerializer> {
        using Delegate::Delegate;
        HRESULT GetXml(HSTRING *out) override {
            note("GetXml");
            Text t;
            HRESULT hr = owner->dom->get_xml(&t.s);
            return FAILED(hr) ? hr : t.give(out);
        }
        HRESULT GetInnerText(HSTRING *out) override {
            note("GetInnerText");
            Text t;
            HRESULT hr = owner->dom->get_text(&t.s);
            return FAILED(hr) ? hr : t.give(out);
        }
        HRESULT PutInnerText(HSTRING s) override { note("PutInnerText"); return owner->dom->put_text(Text(s).s); }
    } serializer{this};
    struct Selector : Delegate<Node, XmlSelector> {
        using Delegate::Delegate;
        HRESULT SelectSingleNode(HSTRING path, XmlNode **out) override {
            note("SelectSingleNode");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMNode *found = nullptr;
            HRESULT hr = owner->dom->selectSingleNode(Text(path).s, &found);
            return hr == S_OK ? wrap(found, out) : hr;
        }
    } selector{this};
    struct Attribute : Delegate<Node, XmlAttribute> {
        using Delegate::Delegate;
        HRESULT Name(HSTRING *out) override {
            note("attribute Name");
            Text t;
            HRESULT hr = owner->dom->get_nodeName(&t.s);
            return FAILED(hr) ? hr : t.give(out);
        }
        HRESULT GetValue(HSTRING *out) override { note("attribute GetValue"); return owner->serializer.GetInnerText(out); }
        HRESULT PutValue(HSTRING s) override { note("attribute PutValue"); return owner->serializer.PutInnerText(s); }
    } attribute{this};
    struct Element : Delegate<Node, XmlElement> {
        using Delegate::Delegate;
        // A node from a list is a different object than its element. A cast would call the wrong function.
        HRESULT set(BSTR name, BSTR value) {
            IXMLDOMElement *e;
            HRESULT hr = owner->dom->QueryInterface(IID_IXMLDOMElement, reinterpret_cast<void **>(&e));
            if (FAILED(hr)) return hr;
            VARIANT v;
            v.vt = VT_BSTR;
            v.bstrVal = value;
            hr = e->setAttribute(name, v);
            e->Release();
            return hr;
        }
        HRESULT GetAttribute(HSTRING name, HSTRING *out) override {
            note("GetAttribute");
            if (!out) return E_POINTER;
            *out = nullptr;
            VARIANT v;
            VariantInit(&v);
            IXMLDOMElement *e;
            HRESULT hr = owner->dom->QueryInterface(IID_IXMLDOMElement, reinterpret_cast<void **>(&e));
            if (FAILED(hr)) return hr;
            hr = e->getAttribute(Text(name).s, &v);
            e->Release();
            if (hr == S_OK && v.vt == VT_BSTR) hr = WindowsCreateString(v.bstrVal, SysStringLen(v.bstrVal), out);
            VariantClear(&v);
            return FAILED(hr) ? hr : S_OK;
        }
        HRESULT SetAttribute(HSTRING name, HSTRING value) override {
            note("SetAttribute");
            return set(Text(name).s, Text(value).s);
        }
        HRESULT SetAttributeNode(XmlAttribute *attribute, XmlAttribute **previous) override {
            note("SetAttributeNode");
            if (!attribute || !previous) return E_POINTER;
            *previous = nullptr;
            // Wine's setAttributeNode refuses an attribute without a value. Outlook sets the value later by name.
            Node *node = static_cast<Attribute *>(attribute)->owner;
            Text name, value;
            HRESULT hr = node->dom->get_nodeName(&name.s);
            if (SUCCEEDED(hr)) hr = node->dom->get_text(&value.s);
            if (FAILED(hr)) return hr;
            return set(name.s, value.s);
        }
    } element{this};
    struct TextNode : Delegate<Node, XmlText> { using Delegate::Delegate; } text{this};
    struct List final : Object<List, XmlNodeList> {
        IXMLDOMNodeList *dom = nullptr;
        List() : Object(iid_node_list, L"Windows.Data.Xml.Dom.XmlNodeList") {}
        ~List() { if (dom) dom->Release(); }
        HRESULT Length(UINT32 *out) override {
            note("Length");
            return out ? dom->get_length(reinterpret_cast<long *>(out)) : E_POINTER;
        }
        HRESULT Item(UINT32 index, XmlNode **out) override {
            note("Item");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMNode *found = nullptr;
            HRESULT hr = dom->get_item(index, &found);
            return hr == S_OK ? wrap(found, out) : FAILED(hr) ? hr : E_BOUNDS;
        }
    };

    struct Map final : Object<Map, XmlNamedNodeMap> {
        IXMLDOMNamedNodeMap *dom = nullptr;
        Map() : Object(iid_node_map, L"Windows.Data.Xml.Dom.XmlNamedNodeMap") {}
        ~Map() { if (dom) dom->Release(); }
        HRESULT Length(UINT32 *out) override {
            note("map Length");
            return out ? dom->get_length(reinterpret_cast<long *>(out)) : E_POINTER;
        }
        HRESULT Item(UINT32 index, XmlNode **out) override {
            note("map Item");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMNode *found = nullptr;
            HRESULT hr = dom->get_item(index, &found);
            return hr == S_OK ? wrap(found, out) : FAILED(hr) ? hr : E_BOUNDS;
        }
        HRESULT GetNamedItem(HSTRING name, XmlNode **out) override {
            note("GetNamedItem");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMNode *found = nullptr;
            HRESULT hr = dom->getNamedItem(Text(name).s, &found);
            return hr == S_OK ? wrap(found, out) : FAILED(hr) ? hr : S_OK;
        }
        HRESULT SetNamedItem(XmlNode *node, XmlNode **out) override {
            note("SetNamedItem");
            if (!node || !out) return E_POINTER;
            *out = nullptr;
            IXMLDOMNode *set = nullptr;
            HRESULT hr = dom->setNamedItem(static_cast<Node *>(node)->dom, &set);
            if (set) set->Release();   // the result is the previous attribute, which is always missing here
            return hr;
        }
    };
    struct Document : Delegate<Node, XmlDocument> {
        using Delegate::Delegate;
        IXMLDOMDocument *doc() { return static_cast<IXMLDOMDocument *>(owner->dom); }
        HRESULT DocumentElement(XmlElement **out) override {
            note("DocumentElement");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMElement *found = nullptr;
            HRESULT hr = doc()->get_documentElement(&found);
            Node *node;
            if (hr != S_OK || FAILED(hr = make(found, &node))) return hr;
            *out = &node->element;
            return S_OK;
        }
        HRESULT CreateElement(HSTRING name, XmlElement **out) override {
            note("CreateElement");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMElement *created = nullptr;
            HRESULT hr = doc()->createElement(Text(name).s, &created);
            Node *node;
            if (FAILED(hr) || FAILED(hr = make(created, &node))) return hr;
            *out = &node->element;
            return S_OK;
        }
        HRESULT CreateTextNode(HSTRING value, XmlText **out) override {
            note("CreateTextNode");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMText *created = nullptr;
            HRESULT hr = doc()->createTextNode(Text(value).s, &created);
            Node *node;
            if (FAILED(hr) || FAILED(hr = make(created, &node))) return hr;
            *out = &node->text;
            return S_OK;
        }
        HRESULT CreateAttribute(HSTRING name, XmlAttribute **out) override {
            note("CreateAttribute");
            if (!out) return E_POINTER;
            *out = nullptr;
            IXMLDOMAttribute *created = nullptr;
            HRESULT hr = doc()->createAttribute(Text(name).s, &created);
            Node *node;
            if (FAILED(hr) || FAILED(hr = make(created, &node))) return hr;
            *out = &node->attribute;
            return S_OK;
        }
        HRESULT GetElementsByTagName(HSTRING name, XmlNodeList **out) override {
            note("GetElementsByTagName");
            if (!out) return E_POINTER;
            *out = nullptr;
            auto *list = allocate<List>();
            if (!list) return E_OUTOFMEMORY;
            HRESULT hr = doc()->getElementsByTagName(Text(name).s, &list->dom);
            if (FAILED(hr)) list->Release();
            else *out = list;
            return hr;
        }
    } document{this};
    struct IO : Delegate<Node, XmlDocumentIO> {
        using Delegate::Delegate;
        HRESULT LoadXml(HSTRING xml) override {
            note("LoadXml");
            VARIANT_BOOL ok = VARIANT_FALSE;
            HRESULT hr = static_cast<IXMLDOMDocument *>(owner->dom)->loadXML(Text(xml).s, &ok);
            return FAILED(hr) ? hr : ok ? S_OK : E_INVALIDARG;
        }
    } io{this};

    Node() : Object(iid_node, L"Windows.Data.Xml.Dom.XmlDocument") {}
    ~Node() { if (dom) dom->Release(); }
    // Takes over the reference to dom.
    static HRESULT make(IXMLDOMNode *dom, Node **out) {
        *out = allocate<Node>();
        if (!*out) { dom->Release(); return E_OUTOFMEMORY; }
        (*out)->dom = dom;
        return S_OK;
    }
    static HRESULT wrap(IXMLDOMNode *dom, XmlNode **out) {
        Node *node;
        HRESULT hr = make(dom, &node);
        if (SUCCEEDED(hr)) *out = node;
        return hr;
    }
    static HRESULT create(Node **out) {
        IXMLDOMDocument *doc = nullptr;
        // Free threaded, because Outlook may use it on another thread than the one that made it.
        HRESULT hr = CoCreateInstance(CLSID_FreeThreadedDOMDocument60, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_IXMLDOMDocument, reinterpret_cast<void **>(&doc));
        if (FAILED(hr)) { note("no MSXML"); return hr; }
        doc->put_async(VARIANT_FALSE);
        doc->put_resolveExternals(VARIANT_FALSE);
        return make(doc, out);
    }
    IInspectable *extra(REFIID id) {
        DOMNodeType type;
        if (FAILED(dom->get_nodeType(&type))) return nullptr;
        if (id == iid_serializer) return &serializer;
        if (id == iid_selector) return &selector;
        if (id == iid_element && type == NODE_ELEMENT) return &element;
        if (id == iid_attribute && type == NODE_ATTRIBUTE) return &attribute;
        if (id == iid_text && type == NODE_TEXT) return &text;
        if (id == iid_document && type == NODE_DOCUMENT) return &document;
        if (id == iid_document_io && type == NODE_DOCUMENT) return &io;
        note("node lacks", &id);
        return nullptr;
    }
    HRESULT Attributes(XmlNamedNodeMap **out) override {
        note("Attributes");
        if (!out) return E_POINTER;
        *out = nullptr;
        auto *map = allocate<Map>();
        if (!map) return E_OUTOFMEMORY;
        HRESULT hr = dom->get_attributes(&map->dom);
        if (hr == S_OK) *out = map;
        else map->Release();
        return FAILED(hr) ? hr : S_OK;
    }
    HRESULT AppendChild(XmlNode *child, XmlNode **out) override {
        note("AppendChild");
        if (!child || !out) return E_POINTER;
        *out = nullptr;
        IXMLDOMNode *added = nullptr;
        HRESULT hr = dom->appendChild(static_cast<Node *>(child)->dom, &added);
        return FAILED(hr) ? hr : wrap(added, out);
    }
};

struct Handler : IUnknown { virtual HRESULT Invoke(IInspectable *, IInspectable *) = 0; };
struct ActivationCallback : IUnknown {   // INotificationActivationCallback
    virtual HRESULT Activate(const WCHAR *app, const WCHAR *arguments, const void *inputs, ULONG count) = 0;
};
struct ToastNotification : IInspectable {
    UNUSED(Content) 
    virtual HRESULT PutExpirationTime(IInspectable *) = 0;
    UNUSED(GetExpirationTime)
    virtual HRESULT AddDismissed(Handler *, INT64 *) = 0;
    virtual HRESULT RemoveDismissed(INT64) = 0;
    virtual HRESULT AddActivated(Handler *, INT64 *) = 0;
    virtual HRESULT RemoveActivated(INT64) = 0;
    virtual HRESULT AddFailed(Handler *, INT64 *) = 0;
    virtual HRESULT RemoveFailed(INT64) = 0;
};
struct ToastNotification2 : IInspectable {
    virtual HRESULT PutTag(HSTRING) = 0;
    virtual HRESULT GetTag(HSTRING *) = 0;
    virtual HRESULT PutGroup(HSTRING) = 0;
    virtual HRESULT GetGroup(HSTRING *) = 0;
    virtual HRESULT PutSuppressPopup(boolean) = 0;
    virtual HRESULT GetSuppressPopup(boolean *) = 0;
};
struct ToastNotifier : IInspectable {
    virtual HRESULT Show(ToastNotification *) = 0;
    virtual HRESULT Hide(ToastNotification *) = 0;
    virtual HRESULT Setting(int *) = 0;
    UNUSED(AddToSchedule) UNUSED(RemoveFromSchedule) UNUSED(GetScheduled)
};
struct ToastHistory : IInspectable {
    UNUSED(RemoveGroup) UNUSED(RemoveGroupWithId) UNUSED(RemoveGroupedTagWithId) UNUSED(RemoveGroupedTag)
    UNUSED(Remove) UNUSED(Clear) UNUSED(ClearWithId)
};
struct Activation : IInspectable { virtual HRESULT ActivateInstance(IInspectable **) = 0; };
struct ToastFactory : IInspectable { virtual HRESULT CreateToast(XmlDocument *, ToastNotification **) = 0; };
struct Manager : IInspectable {
    virtual HRESULT CreateToastNotifier(ToastNotifier **) = 0;
    virtual HRESULT CreateToastNotifierWithId(HSTRING, ToastNotifier **) = 0;
    virtual HRESULT GetTemplateContent(int, XmlDocument **) = 0;
};
struct Manager2 : IInspectable { virtual HRESULT History(ToastHistory **) = 0; };

struct ToastArguments : IInspectable { virtual HRESULT Arguments(HSTRING *) = 0; };
struct ToastDismissed : IInspectable { virtual HRESULT Reason(int *) = 0; };

struct Clicked final : Object<Clicked, ToastArguments> {
    HSTRING launch = nullptr;
    Clicked() : Object(iid_arguments, L"Windows.UI.Notifications.ToastActivatedEventArgs") {}
    ~Clicked() { WindowsDeleteString(launch); }
    IInspectable *extra(REFIID id) { note("click lacks", &id); return nullptr; }
    HRESULT Arguments(HSTRING *out) override { note("Arguments"); return out ? WindowsDuplicateString(launch, out) : E_POINTER; }
};
struct Dismissed final : Object<Dismissed, ToastDismissed> {
    Dismissed() : Object(iid_dismissed, L"Windows.UI.Notifications.ToastDismissedEventArgs") {}
    IInspectable *extra(REFIID id) { note("dismissed lacks", &id); return nullptr; }
    HRESULT Reason(int *out) override { note("Reason"); if (!out) return E_POINTER; *out = 2; return S_OK; }   // timed out
};

struct Toast final : Object<Toast, ToastNotification> {
    Node *content = nullptr;
    HSTRING app = nullptr;
    boolean quiet = false;
    Handler *dismissed = nullptr, *activated = nullptr;
    struct More : Delegate<Toast, ToastNotification2> {
        using Delegate::Delegate;
        HRESULT PutTag(HSTRING) override { note("PutTag"); return S_OK; }
        HRESULT GetTag(HSTRING *s) override { note("GetTag"); *s = nullptr; return S_OK; }
        HRESULT PutGroup(HSTRING) override { note("PutGroup"); return S_OK; }
        HRESULT GetGroup(HSTRING *s) override { note("GetGroup"); *s = nullptr; return S_OK; }
        HRESULT PutSuppressPopup(boolean b) override { note("PutSuppressPopup"); owner->quiet = b; return S_OK; }
        HRESULT GetSuppressPopup(boolean *b) override { note("GetSuppressPopup"); *b = owner->quiet; return S_OK; }
    } more{this};
    Toast() : Object(iid_toast, L"Windows.UI.Notifications.ToastNotification") {}
    ~Toast() {
        WindowsDeleteString(app);
        if (content) content->Release();
        if (dismissed) dismissed->Release();
        if (activated) activated->Release();
    }
    IInspectable *extra(REFIID id) { if (id == iid_toast2) return &more; note("toast lacks", &id); return nullptr; }
    // Exchange a handler. The caller releases the returned one.
    Handler *swap(Handler *&slot, Handler *handler) {
        if (handler) handler->AddRef();
        return static_cast<Handler *>(InterlockedExchangePointer(reinterpret_cast<void **>(&slot), handler));
    }
    HRESULT set(Handler *&slot, Handler *handler) {
        if (Handler *old = swap(slot, handler)) old->Release();
        return S_OK;
    }
    HRESULT PutExpirationTime(IInspectable *) override { note("PutExpirationTime"); return S_OK; }
    HRESULT AddDismissed(Handler *h, INT64 *t) override { note("AddDismissed"); *t = 1; return set(dismissed, h); }
    HRESULT RemoveDismissed(INT64) override { note("RemoveDismissed"); return set(dismissed, nullptr); }
    HRESULT AddActivated(Handler *h, INT64 *t) override { note("AddActivated"); *t = 1; return set(activated, h); }
    HRESULT RemoveActivated(INT64) override { note("RemoveActivated"); return set(activated, nullptr); }
    HRESULT AddFailed(Handler *, INT64 *t) override { note("AddFailed"); *t = 1; return S_OK; }
    HRESULT RemoveFailed(INT64) override { note("RemoveFailed"); return S_OK; }

    // The value of the first match, or an empty string.
    BSTR find(const WCHAR *path) {
        BSTR query = SysAllocString(path), value = nullptr;
        IXMLDOMNode *found = nullptr;
        if (content->dom->selectSingleNode(query, &found) == S_OK) {
            found->get_text(&value);
            found->Release();
        }
        SysFreeString(query);
        return value;
    }
    // Outlook names a class for clicks in the registry instead of adding a handler here.
    void activate(const WCHAR *launch) {
        WCHAR path[200], id[40];
        DWORD size = sizeof(id);
        const WCHAR *name = WindowsGetStringRawBuffer(app, nullptr);
        CLSID clsid;
        ActivationCallback *callback;
        swprintf(path, ARRAYSIZE(path), L"AppUserModelId\\%.150ls", name);
        if (RegGetValueW(HKEY_CLASSES_ROOT, path, L"CustomActivator", RRF_RT_REG_SZ, nullptr, id, &size) ||
            FAILED(CLSIDFromString(id, &clsid))) { note("no activator"); return; }
        HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_LOCAL_SERVER, IID_INotificationActivationCallback, reinterpret_cast<void **>(&callback));
        note(SUCCEEDED(hr) ? "activator" : hr == E_NOINTERFACE ? "activator: no interface" : "activator failed");
        if (FAILED(hr)) return;
        hr = callback->Activate(name, launch ? launch : L"", nullptr, 0);
        note(SUCCEEDED(hr) ? "activated" : "activation failed");
        callback->Release();
    }
    void fire(bool clicked) {
        Handler *handler = swap(clicked ? activated : dismissed, nullptr);
        if (clicked) {
            BSTR launch = find(L"/toast/@launch");
            auto *args = handler ? allocate<Clicked>() : nullptr;
            if (args) {
                WindowsCreateString(launch, SysStringLen(launch), &args->launch);
                handler->Invoke(this, args);
                args->Release();
            }
            activate(launch);
            SysFreeString(launch);
        } else if (auto *args = handler ? allocate<Dismissed>() : nullptr) {
            handler->Invoke(this, args);
            args->Release();
        }
        if (handler) handler->Release();
    }
    static DWORD WINAPI show(void *);
};

// UTF-8 for a Linux program. The body of a notification is markup, and notify-send reads \ as an escape.
static char *utf8(const WCHAR *first, const WCHAR *second = nullptr, bool markup = false) {
    const WCHAR *parts[] = {first, second};
    int size = 2;
    for (auto *s : parts) if (s) size += lstrlenW(s) * 5 + 1;
    auto *wide = static_cast<WCHAR *>(malloc(size * sizeof(WCHAR)));
    auto *text = static_cast<char *>(malloc(size * 3));
    if (wide && text) {
        WCHAR *out = wide;
        for (auto *s : parts) {
            if (!s || !*s) continue;
            if (out != wide) *out++ = '\n';
            for (; *s; ++s) {
                const WCHAR *entity = !markup ? nullptr : *s == '&' ? L"&amp;" : *s == '<' ? L"&lt;" : *s == '>' ? L"&gt;"
                    : *s == '\\' ? L"\\\\" : nullptr;
                if (entity) while (*entity) *out++ = *entity++;
                else *out++ = *s;
            }
        }
        *out = 0;
        if (!WideCharToMultiByte(CP_UTF8, 0, wide, -1, text, size * 3, nullptr, nullptr)) *text = 0;
    }
    free(wide);
    return text;
}

// The sender's picture, or an empty string. Outlook writes it to its temporary folder.
static char *picture(BSTR uri) {
    if (!uri || _wcsnicmp(uri, L"file:///", 8) || !uri[8]) return nullptr;
    uri[8] = towlower(uri[8]);
    for (WCHAR *c = uri; *c; ++c) if (*c == '\\') *c = '/';
    return utf8(uri + 8);
}

DWORD WINAPI Toast::show(void *param) {
    auto *toast = static_cast<Toast *>(param);
    const auto spawn = reinterpret_cast<LONG(WINAPI *)(const char *const *, int)>(
        GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "__wine_unix_spawnvp"));
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    BSTR title = toast->find(L"//text[1]"), line1 = toast->find(L"(//text)[2]"), line2 = toast->find(L"(//text)[3]");
    BSTR image = toast->find(L"//image[@placement]/@src"), silent = toast->find(L"//audio/@silent");
    char *summary = utf8(title), *body = utf8(line1, line2, true), *icon = picture(image);
    bool mute = silent && !wcscmp(silent, L"true");
    BSTR used[] = {title, line1, line2, image, silent};
    for (BSTR s : used) SysFreeString(s);
    bool clicked = false;
    if (spawn && summary && body) {
        // notify-send waits until the notification is closed, and prints the action after a click.
        // It needs the libraries of the system, not those of Proton. When Outlook ends, it closes the notification.
        const char *args[] = {"/usr/bin/setpriv", "--pdeathsig", "TERM", "/bin/sh", "-c",
            "[ -z \"$1\" ] || image=$WINEPREFIX/dosdevices/$1\nshift\n"
            "export LD_LIBRARY_PATH=\"$ORIG_LD_LIBRARY_PATH\"\n"
            "[ \"$(setpriv --pdeathsig INT timeout 3600 /usr/bin/notify-send "
            "${image:+--hint=\"string:image-path:$image\"} \"$@\" 2>/dev/null)\" = default ]",
            "ms365-toast", icon ? icon : "",
            "--app-name=Outlook", "--action=default=Open", "--hint=string:desktop-entry:ms365-outlook",
            mute ? "--hint=boolean:suppress-sound:true" : "--hint=string:sound-name:message-new-email",
            "--hint=string:category:email.arrived", "--", summary, body, nullptr};
        note("spawn");
        LONG result = spawn(args, TRUE);
        note(result == 0 ? "clicked" : result == 1 ? "closed" : "failed");
        clicked = result == 0;
    }
    free(summary); free(body); free(icon);
    toast->fire(clicked);
    toast->Release();
    if (SUCCEEDED(com)) CoUninitialize();
    return 0;
}

struct Notifier final : Object<Notifier, ToastNotifier> {
    HSTRING app = nullptr;
    Notifier() : Object(iid_notifier, L"Windows.UI.Notifications.ToastNotifier") {}
    ~Notifier() { WindowsDeleteString(app); }
    IInspectable *extra(REFIID id) { note("notifier lacks", &id); return nullptr; }
    HRESULT Show(ToastNotification *notification) override {
        note("Show");
        if (!notification) return E_INVALIDARG;
        auto *toast = static_cast<Toast *>(notification);
        if (toast->quiet) return S_OK;
        WindowsDeleteString(toast->app);
        WindowsDuplicateString(app, &toast->app);
        toast->AddRef();
        HANDLE thread = CreateThread(nullptr, 0, Toast::show, toast, 0, nullptr);
        if (!thread) { toast->Release(); return HRESULT_FROM_WIN32(GetLastError()); }
        CloseHandle(thread);
        return S_OK;
    }
    // ponytail: a shown notification stays until the desktop closes it. Closing it needs its number from notify-send.
    HRESULT Hide(ToastNotification *) override { note("Hide"); return S_OK; }
    HRESULT Setting(int *value) override { note("Setting"); if (!value) return E_POINTER; *value = 0; return S_OK; }
};

struct History final : Object<History, ToastHistory> {
    History() : Object(iid_history, L"Windows.UI.Notifications.ToastNotificationHistory") {}
};

static const WCHAR *const names[] = {L"Windows.UI.Notifications.ToastNotificationManager",
    L"Windows.UI.Notifications.ToastNotification", L"Windows.Data.Xml.Dom.XmlDocument"};

struct Factory final : Object<Factory, Activation> {
    int kind = 0;
    struct Managing : Delegate<Factory, Manager> {
        using Delegate::Delegate;
        HRESULT CreateToastNotifier(ToastNotifier **out) override { return CreateToastNotifierWithId(nullptr, out); }
        HRESULT CreateToastNotifierWithId(HSTRING id, ToastNotifier **out) override {
            note("CreateToastNotifierWithId");
            if (!out) return E_POINTER;
            auto *notifier = allocate<Notifier>();
            *out = notifier;
            return notifier ? WindowsDuplicateString(id, &notifier->app) : E_OUTOFMEMORY;
        }
        HRESULT GetTemplateContent(int type, XmlDocument **out) override {
            note("GetTemplateContent");
            if (!out) return E_POINTER;
            *out = nullptr;
            if (type < 0 || type > 7) return E_INVALIDARG;
            // ToastImageAndText01 to 04, then ToastText01 to 04 without the picture.
            bool image = type < 4;
            int variant = type % 4;
            WCHAR xml[400];
            swprintf(xml, 400, L"<toast><visual><binding template=\"Toast%lsText0%d\">%ls<text id=\"1\"></text>%ls%ls"
                     L"</binding></visual></toast>", image ? L"ImageAnd" : L"", variant + 1,
                     image ? L"<image id=\"1\" src=\"\"/>" : L"", variant ? L"<text id=\"2\"></text>" : L"",
                     variant == 3 ? L"<text id=\"3\"></text>" : L"");
            Node *node;
            HRESULT hr = Node::create(&node);
            if (FAILED(hr)) return hr;
            VARIANT_BOOL ok;
            BSTR text = SysAllocString(xml);
            hr = static_cast<IXMLDOMDocument *>(node->dom)->loadXML(text, &ok);
            SysFreeString(text);
            if (hr != S_OK) { node->Release(); return FAILED(hr) ? hr : E_FAIL; }
            *out = &node->document;
            return S_OK;
        }
    } manager{this};
    struct Managing2 : Delegate<Factory, Manager2> {
        using Delegate::Delegate;
        HRESULT History(ToastHistory **out) override {
            note("History");
            if (!out) return E_POINTER;
            *out = allocate<struct History>();
            return *out ? S_OK : E_OUTOFMEMORY;
        }
    } manager2{this};
    struct Creating : Delegate<Factory, ToastFactory> {
        using Delegate::Delegate;
        HRESULT CreateToast(XmlDocument *xml, ToastNotification **out) override {
            note("CreateToast");
            if (!xml || !out) return E_POINTER;
            auto *toast = allocate<Toast>();
            *out = toast;
            if (!toast) return E_OUTOFMEMORY;
            toast->content = static_cast<Node::Document *>(xml)->owner;
            toast->content->AddRef();
            return S_OK;
        }
    } creating{this};
    Factory() : Object(iid_activation, L"") {}
    IInspectable *extra(REFIID id) {
        if (kind == 0 && id == iid_manager) return &manager;
        if (kind == 0 && id == iid_manager2) return &manager2;
        if (kind == 1 && id == iid_toast_factory) return &creating;
        note("factory lacks", &id);
        return nullptr;
    }
    HRESULT ActivateInstance(IInspectable **out) override {
        note("ActivateInstance");
        if (!out) return E_POINTER;
        *out = nullptr;
        if (kind != 2) return E_NOTIMPL;
        Node *node;
        HRESULT hr = Node::create(&node);
        if (SUCCEEDED(hr)) *out = node;
        return hr;
    }
};

extern "C" __declspec(dllexport) HRESULT WINAPI DllGetActivationFactory(HSTRING type, Activation **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    for (int i = 0; i < 3; ++i) {
        if (wcscmp(WindowsGetStringRawBuffer(type, nullptr), names[i])) continue;
        note("factory");
        auto *factory = allocate<Factory>();
        if (!factory) return E_OUTOFMEMORY;
        factory->kind = i;
        *out = factory;
        return S_OK;
    }
    return CLASS_E_CLASSNOTAVAILABLE;
}
