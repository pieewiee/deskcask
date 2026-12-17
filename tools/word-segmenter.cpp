#include "word-segmenter.h"
inline void *operator new(size_t, void *p) noexcept { return p; }
#include <stdlib.h>

template<class T> T *allocate() {
    void *p = calloc(1, sizeof(T));
    return p ? new(p) T : nullptr;
}

// The second interface delegates identity and lifetime to the first.
template<class T, class I> struct Delegate : I {
    T *owner;
    explicit Delegate(T *o) : owner(o) {}
    HRESULT QueryInterface(REFIID id, void **p) override { return owner->QueryInterface(id, p); }
    ULONG AddRef() override { return owner->AddRef(); }
    ULONG Release() override { return owner->Release(); }
    HRESULT GetIids(ULONG *n, IID **ids) override { return owner->GetIids(n, ids); }
    HRESULT GetRuntimeClassName(HSTRING *s) override { return owner->GetRuntimeClassName(s); }
    HRESULT GetTrustLevel(TrustLevel *t) override { return owner->GetTrustLevel(t); }
};

template<class T, class I> struct Object : I {
    volatile LONG refs = 1;
    const IID *id;
    const WCHAR *type;
    Object(const IID &iid, const WCHAR *label) : id(&iid), type(label) {}
    IInspectable *extra(REFIID) { return nullptr; }
    HRESULT QueryInterface(REFIID iid, void **out) override {
        if (!out) return E_POINTER;
        *out = (iid == IID_IUnknown || iid == IID_IInspectable || iid == IID_IAgileObject || iid == *id)
            ? static_cast<IInspectable *>(this) : static_cast<T *>(this)->extra(iid);
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG AddRef() override { return InterlockedIncrement(&refs); }
    ULONG Release() override {
        ULONG left = InterlockedDecrement(&refs);
        if (!left) {
            auto *self = static_cast<T *>(this);
            self->~T();
            free(self);
        }
        return left;
    }
    HRESULT GetIids(ULONG *n, IID **ids) override {
        if (!n || !ids) return E_POINTER;
        *n = 0;
        *ids = static_cast<IID *>(CoTaskMemAlloc(sizeof(IID)));
        if (!*ids) return E_OUTOFMEMORY;
        **ids = *id;
        *n = 1;
        return S_OK;
    }
    HRESULT GetRuntimeClassName(HSTRING *s) override { return WindowsCreateString(type, lstrlenW(type), s); }
    HRESULT GetTrustLevel(TrustLevel *t) override {
        if (!t) return E_POINTER;
        *t = BaseTrust;
        return S_OK;
    }
};

struct List final : Object<List, View> {
    struct Sequence : Delegate<List, Iterable> {
        using Delegate::Delegate;
        HRESULT First(Iterator **) override;
    } seq{this};
    IInspectable **items = nullptr;
    UINT32 count = 0, capacity = 0;
    List() : Object(words_view, L"Windows.Foundation.Collections.IVectorView") {}
    ~List() {
        for (UINT32 i = 0; i < count; ++i) items[i]->Release();
        free(items);
    }
    IInspectable *extra(REFIID iid) {
        return iid == (id == &words_view ? words_iterable : forms_iterable) ? &seq : nullptr;
    }
    HRESULT append(IInspectable *item) {
        if (count == capacity) {
            if (capacity > UINT32_MAX / 2) return E_OUTOFMEMORY;
            UINT32 next = capacity ? capacity * 2 : 16;
            void *p = realloc(items, next * sizeof(*items));
            if (!p) return E_OUTOFMEMORY;
            items = static_cast<IInspectable **>(p);
            capacity = next;
        }
        items[count++] = item;
        item->AddRef();
        return S_OK;
    }
    HRESULT GetAt(UINT32 i, IInspectable **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (i >= count) return E_BOUNDS;
        *out = items[i];
        (*out)->AddRef();
        return S_OK;
    }
    HRESULT Size(UINT32 *n) override {
        if (!n) return E_POINTER;
        *n = count;
        return S_OK;
    }
    HRESULT IndexOf(IInspectable *item, UINT32 *idx, boolean *found) override {
        if (!idx || !found) return E_POINTER;
        *idx = 0;
        *found = false;
        for (UINT32 i = 0; i < count; ++i)
            if (items[i] == item) { *idx = i; *found = true; break; }
        return S_OK;
    }
    HRESULT GetMany(UINT32 start, UINT32 cap, IInspectable **out, UINT32 *got) override {
        if (!got || (!out && cap)) return E_POINTER;
        *got = 0;
        if (start > count) return E_BOUNDS;
        while (*got < cap && start < count) {
            items[start]->AddRef();
            out[(*got)++] = items[start++];
        }
        return S_OK;
    }
};

struct Cursor final : Object<Cursor, Iterator> {
    List *list = nullptr;
    UINT32 index = 0;
    Cursor() : Object(words_iterator, L"Windows.Foundation.Collections.IIterator") {}
    ~Cursor() { list->Release(); }
    HRESULT Current(IInspectable **v) override { return list->GetAt(index, v); }
    HRESULT HasCurrent(boolean *v) override {
        if (!v) return E_POINTER;
        *v = index < list->count;
        return S_OK;
    }
    HRESULT MoveNext(boolean *v) override {
        if (index < list->count) ++index;
        return HasCurrent(v);
    }
    HRESULT GetMany(UINT32 cap, IInspectable **out, UINT32 *got) override {
        HRESULT hr = list->GetMany(index, cap, out, got);
        if (SUCCEEDED(hr)) index += *got;
        return hr;
    }
};

HRESULT List::Sequence::First(Iterator **out) {
    if (!out) return E_POINTER;
    auto *it = allocate<Cursor>();
    *out = it;
    if (!it) return E_OUTOFMEMORY;
    owner->AddRef();
    it->list = owner;
    if (owner->id == &forms_view) it->id = &forms_iterator;
    return S_OK;
}

struct Token final : Object<Token, Segment> {
    HSTRING text = nullptr;
    Range range{};
    Token() : Object(word, L"Windows.Data.Text.WordSegment") {}
    ~Token() { WindowsDeleteString(text); }
    HRESULT Text(HSTRING *out) override { return WindowsDuplicateString(text, out); }
    HRESULT SourceTextSegment(Range *out) override {
        if (!out) return E_POINTER;
        *out = range;
        return S_OK;
    }
    HRESULT AlternateForms(View **out) override {
        if (!out) return E_POINTER;
        auto *list = allocate<List>();
        *out = list;
        if (!list) return E_OUTOFMEMORY;
        list->id = &forms_view;
        return S_OK;
    }
};

// Provide basic word boundaries for search without keeping the source string.
// UTF-16 indices refer to the original input, including skipped punctuation.
static HRESULT split(HSTRING input, UINT32 start, List *before, List *after) {
    UINT32 n;
    const WCHAR *s = WindowsGetStringRawBuffer(input, &n);
    if (start > n || n > INT_MAX) return E_INVALIDARG;
    if (!n) return S_OK;
    auto *types = static_cast<WORD *>(malloc(2ull * n * sizeof(WORD)));
    if (!types) return E_OUTOFMEMORY;
    WORD *marks = types + n;
    HRESULT hr = S_OK;
    if (!GetStringTypeW(CT_CTYPE1, s, n, types) || !GetStringTypeW(CT_CTYPE3, s, n, marks))
        hr = E_FAIL;
    auto letter = [&](UINT32 i) { return (types[i] & (C1_ALPHA | C1_DIGIT)) || s[i] == L'_'; };
    for (UINT32 i = 0; SUCCEEDED(hr) && i < n;) {
        if (!letter(i)) { ++i; continue; }
        UINT32 first = i++;
        while (i < n) {
            if (marks[i] & (C3_NONSPACING | C3_DIACRITIC)) { ++i; continue; }
            if ((marks[first] | marks[i]) & C3_IDEOGRAPH) break;
            if (!letter(i) && !((s[i] == L'\'' || s[i] == 0x2019) && i+1 < n && letter(i+1))) break;
            ++i;
        }
        auto *token = allocate<Token>();
        if (!token) { hr = E_OUTOFMEMORY; break; }
        token->range = {first, i - first};
        hr = WindowsCreateString(s + first, i - first, &token->text);
        if (SUCCEEDED(hr)) hr = (i <= start ? before : after)->append(token);
        token->Release();
    }
    free(types);
    return hr;
}

struct Breaker final : Object<Breaker, Segmenter> {
    HSTRING language = nullptr;
    Breaker() : Object(segmenter, name) {}
    ~Breaker() { WindowsDeleteString(language); }
    HRESULT ResolvedLanguage(HSTRING *out) override { return WindowsDuplicateString(language, out); }
    HRESULT GetTokenAt(HSTRING input, UINT32 pos, IInspectable **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (pos >= WindowsGetStringLen(input)) return E_BOUNDS;
        View *v;
        HRESULT hr = GetTokens(input, &v);
        if (FAILED(hr)) return hr;
        auto *list = static_cast<List *>(v);
        for (UINT32 i = 0; i < list->count; ++i) {
            Range r = static_cast<Token *>(list->items[i])->range;
            if (r.start > pos) break;
            if (pos < r.start + r.length) { hr = list->GetAt(i, out); break; }
        }
        list->Release();
        return hr;
    }
    HRESULT GetTokens(HSTRING input, View **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        auto *list = allocate<List>();
        if (!list) return E_OUTOFMEMORY;
        HRESULT hr = split(input, 0, list, list);
        if (FAILED(hr)) list->Release();
        else *out = list;
        return hr;
    }
    HRESULT Tokenize(HSTRING input, UINT32 pos, Handler *handler) override {
        if (!handler) return E_POINTER;
        auto *before = allocate<List>();
        auto *after = allocate<List>();
        HRESULT hr = E_OUTOFMEMORY;
        if (before && after) {
            hr = split(input, pos, before, after);
            if (SUCCEEDED(hr)) hr = handler->Invoke(&before->seq, &after->seq);
        }
        if (before) before->Release();
        if (after) after->Release();
        return hr;
    }
};

struct FactoryImpl final : Object<FactoryImpl, Activation> {
    struct Creator : Delegate<FactoryImpl, Factory> {
        using Delegate::Delegate;
        HRESULT CreateWithLanguage(HSTRING lang, IInspectable **out) override {
            if (!out) return E_POINTER;
            *out = nullptr;
            auto *instance = allocate<Breaker>();
            if (!instance) return E_OUTOFMEMORY;
            HRESULT hr = WindowsDuplicateString(lang, &instance->language);
            if (FAILED(hr)) instance->Release();
            else *out = instance;
            return hr;
        }
    } creator{this};
    FactoryImpl() : Object(activation, name) {}
    IInspectable *extra(REFIID id) { return id == factory ? &creator : nullptr; }
    HRESULT ActivateInstance(IInspectable **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        return E_NOTIMPL; // WordsSegmenter requires a language argument.
    }
};

extern "C" __declspec(dllexport) HRESULT WINAPI DllGetActivationFactory(HSTRING type, Activation **out) {
    if (!out) return E_POINTER;
    *out = nullptr;
    if (WindowsGetStringLen(type) != ARRAYSIZE(name) - 1 ||
        wcscmp(WindowsGetStringRawBuffer(type, nullptr), name)) return CLASS_E_CLASSNOTAVAILABLE;
    *out = allocate<FactoryImpl>();
    return *out ? S_OK : E_OUTOFMEMORY;
}
