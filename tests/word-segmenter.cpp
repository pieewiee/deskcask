// Exercise the registered DLL through Wine's real WinRT activation path.
#include "../tools/word-segmenter.h"
#include <roapi.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(test) do { if (!(test)) { fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #test); exit(1); } } while (0)

struct Receiver final : Handler {
    bool called = false;
    HRESULT QueryInterface(REFIID, void **) override { return E_NOINTERFACE; }
    ULONG AddRef() override { return 2; }
    ULONG Release() override { return 1; }
    HRESULT Invoke(Iterable *before, Iterable *after) override {
        Iterable *groups[] = {before, after};
        for (auto *seq : groups) {
            Iterator *it;
            CHECK(seq->First(&it) == S_OK);
            UINT32 got;
            IInspectable *items[5];
            CHECK(it->GetMany(5, items, &got) == S_OK);
            CHECK(got == (seq == before ? 1u : 3u));
            for (UINT32 i = 0; i < got; ++i) items[i]->Release();
            boolean current;
            CHECK(it->HasCurrent(&current) == S_OK && !current);
            it->Release();
        }
        called = true;
        return S_OK;
    }
};

static HSTRING str(const WCHAR *s) {
    HSTRING result;
    CHECK(WindowsCreateString(s, lstrlenW(s), &result) == S_OK);
    return result;
}

int main() {
    CHECK(SUCCEEDED(RoInitialize(RO_INIT_MULTITHREADED)));
    HSTRING id = str(name), lang = str(L"de-DE");
    Factory *f;
    HRESULT hr = RoGetActivationFactory(id, factory, reinterpret_cast<void **>(&f));
    if (FAILED(hr)) fprintf(stderr, "Activation failed: 0x%08lx\n", hr);
    CHECK(hr == S_OK);
    IInspectable *obj;
    CHECK(f->CreateWithLanguage(lang, &obj) == S_OK);
    f->Release();
    WindowsDeleteString(lang);
    WindowsDeleteString(id);
    Segmenter *b;
    CHECK(obj->QueryInterface(segmenter, reinterpret_cast<void **>(&b)) == S_OK);
    obj->Release();
    HSTRING value;
    CHECK(b->ResolvedLanguage(&value) == S_OK);
    CHECK(!wcscmp(WindowsGetStringRawBuffer(value, nullptr), L"de-DE"));
    WindowsDeleteString(value);
    View *v;
    UINT32 n;
    CHECK(b->GetTokens(nullptr, &v) == S_OK && v->Size(&n) == S_OK && n == 0);
    v->Release();
    HSTRING input = str(L"Große \U0001F600 Grüße, Cafe\u0301 42!");
    CHECK(b->GetTokens(input, &v) == S_OK && v->Size(&n) == S_OK && n == 4);
    CHECK(v->GetAt(4, &obj) == E_BOUNDS && !obj);
    CHECK(v->GetAt(1, &obj) == S_OK);
    v->Release();
    auto *token = static_cast<Segment *>(obj);
    Range r;
    CHECK(token->SourceTextSegment(&r) == S_OK && r.start == 9 && r.length == 5);
    CHECK(token->Text(&value) == S_OK && !wcscmp(WindowsGetStringRawBuffer(value, nullptr), L"Grüße"));
    WindowsDeleteString(value);
    CHECK(token->AlternateForms(&v) == S_OK && v->Size(&n) == S_OK && n == 0);
    v->Release();
    token->Release();
    CHECK(b->GetTokenAt(input, 14, &obj) == S_OK && !obj);
    CHECK(b->GetTokenAt(input, 20, &obj) == S_OK && obj);
    CHECK(static_cast<Segment *>(obj)->SourceTextSegment(&r) == S_OK && r.start == 16 && r.length == 5);
    obj->Release();
    Receiver receiver;
    CHECK(b->Tokenize(input, 9, &receiver) == S_OK && receiver.called);
    CHECK(b->Tokenize(input, 100, &receiver) == E_INVALIDARG);
    WindowsDeleteString(input);
    b->Release();
    RoUninitialize();
    puts("Word segmentation passed");
    return 0;
}
