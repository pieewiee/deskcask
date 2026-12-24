#pragma once
// Shared base for the small Windows Runtime classes of this project.
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <initguid.h>
#include <inspectable.h>
#include <winstring.h>
#include <stdlib.h>
inline void *operator new(size_t, void *p) noexcept { return p; }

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
