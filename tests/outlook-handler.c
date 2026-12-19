/* Exercise the shell activation proxy across COM apartments. Do not start a viewer. */
#define COBJMACROS
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <shobjidl.h>
#include <stdio.h>
#include <wchar.h>

static LONG calls;
static HRESULT WINAPI query(IHandlerActivationHost *host, REFIID iid, void **out)
{
    *out = NULL;
    if (!IsEqualIID(iid, &IID_IUnknown) && !IsEqualIID(iid, &IID_IHandlerActivationHost))
        return E_NOINTERFACE;
    *out = host;
    IHandlerActivationHost_AddRef(host);
    return S_OK;
}

/* Static object for the lifetime of the test process. */
static ULONG WINAPI retain(IHandlerActivationHost *host) { return 2; }
static ULONG WINAPI release(IHandlerActivationHost *host) { return 1; }

static HRESULT WINAPI before_instance(IHandlerActivationHost *host, REFCLSID clsid,
        IShellItemArray *items, IHandlerInfo *info)
{
    return E_NOTIMPL;
}

static HRESULT WINAPI before_process(IHandlerActivationHost *host, LPCWSTR path,
        LPCWSTR command, IHandlerInfo *info)
{
    if (!path || !command || wcscmp(path, L"test.exe") || wcscmp(command, L"test.pdf"))
        return E_INVALIDARG;
    InterlockedIncrement(&calls);
    return E_ACCESSDENIED;
}

static DWORD WINAPI worker(void *arg)
{
    IHandlerActivationHost *proxy;
    if (FAILED(CoInitializeEx(NULL, COINIT_APARTMENTTHREADED))) return 1;
    HRESULT hr = CoGetInterfaceAndReleaseStream(arg, &IID_IHandlerActivationHost, (void **)&proxy);
    if (FAILED(hr)) return 2;
    hr = IHandlerActivationHost_BeforeCreateProcess(proxy, L"test.exe", L"test.pdf", NULL);
    IHandlerActivationHost_Release(proxy);
    CoUninitialize();
    return hr == E_ACCESSDENIED ? 0 : 3;
}

int main(void)
{
    static IHandlerActivationHostVtbl vtbl = {query, retain, release, before_instance, before_process};
    IHandlerActivationHost host = {&vtbl};
    IStream *stream;
    DWORD result;
    CLSID clsid;
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) return 1;
    if (FAILED(CoGetPSClsid(&IID_IHandlerInfo, &clsid))) return 2;
    if (FAILED(CoMarshalInterThreadInterfaceInStream(&IID_IHandlerActivationHost,
            (IUnknown *)&host, &stream))) return 3;
    HANDLE thread = CreateThread(NULL, 0, worker, stream, 0, NULL);
    if (!thread || WaitForSingleObject(thread, 10000) != WAIT_OBJECT_0) return 4;
    if (!GetExitCodeThread(thread, &result) || result || calls != 1) return 5;
    CloseHandle(thread);
    CoUninitialize();
    puts("test: shell activation callback and denial propagated across apartments");
    return 0;
}
