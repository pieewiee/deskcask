/* A window that starts a drag of two files, as Outlook does for attachments. For tests/office-drag.py. */
#define COBJMACROS
#define UNICODE
#define INITGUID
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>
#include <stdio.h>

static FILE *out;   /* The output of a Windows program does not reach the terminal. */
static CLIPFORMAT names, contents;
static const char first[] = "first file", second[] = "second file";

static HRESULT WINAPI query(IDataObject *o, REFIID id, void **out)
{
    *out = IsEqualIID(id, &IID_IUnknown) || IsEqualIID(id, &IID_IDataObject) ? o : NULL;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI ref(IDataObject *o) { (void)o; return 1; }
static HRESULT WINAPI get(IDataObject *o, FORMATETC *f, STGMEDIUM *m)
{
    memset(m, 0, sizeof(*m));
    if (f->cfFormat == names) {
        FILEGROUPDESCRIPTORW *g;
        m->tymed = TYMED_HGLOBAL;
        m->hGlobal = GlobalAlloc(GHND, sizeof(*g) + sizeof(FILEDESCRIPTORW));
        g = GlobalLock(m->hGlobal);
        g->cItems = 2;
        g->fgd[0].dwFlags = FD_FILESIZE;   /* The memory block can be larger than the file. */
        g->fgd[0].nFileSizeLow = sizeof(first) - 1;
        lstrcpyW(g->fgd[0].cFileName, L"M\x00e4rz 100%.txt");
        lstrcpyW(g->fgd[1].cFileName, L"..\\..\\outside.txt");
        GlobalUnlock(m->hGlobal);
        return S_OK;
    }
    if (f->cfFormat != contents || f->lindex < 0 || f->lindex > 1) return DV_E_FORMATETC;
    HGLOBAL h = GlobalAlloc(GHND, f->lindex ? sizeof(second) - 1 : 4096);
    memcpy(GlobalLock(h), f->lindex ? second : first, f->lindex ? sizeof(second) - 1 : sizeof(first) - 1);
    GlobalUnlock(h);
    if (!f->lindex) { m->tymed = TYMED_HGLOBAL; m->hGlobal = h; return S_OK; }
    m->tymed = TYMED_ISTREAM;
    HRESULT hr = CreateStreamOnHGlobal(h, TRUE, &m->pstm);
    ULARGE_INTEGER size = {{sizeof(second) - 1}};
    return SUCCEEDED(hr) ? IStream_SetSize(m->pstm, size) : hr;
}
static HRESULT WINAPI here(IDataObject *o, FORMATETC *f, STGMEDIUM *m) { return E_NOTIMPL; }
static HRESULT WINAPI has(IDataObject *o, FORMATETC *f) { return f->cfFormat == names || f->cfFormat == contents ? S_OK : DV_E_FORMATETC; }
static HRESULT WINAPI canon(IDataObject *o, FORMATETC *f, FORMATETC *g) { return E_NOTIMPL; }
static HRESULT WINAPI set(IDataObject *o, FORMATETC *f, STGMEDIUM *m, BOOL b) { return E_NOTIMPL; }
static HRESULT WINAPI formats(IDataObject *o, DWORD d, IEnumFORMATETC **e) { return E_NOTIMPL; }
static HRESULT WINAPI advise(IDataObject *o, FORMATETC *f, DWORD d, IAdviseSink *s, DWORD *c) { return E_NOTIMPL; }
static HRESULT WINAPI unadvise(IDataObject *o, DWORD c) { return E_NOTIMPL; }
static HRESULT WINAPI advises(IDataObject *o, IEnumSTATDATA **e) { return E_NOTIMPL; }
static IDataObjectVtbl data_vtbl = {query, ref, ref, get, here, has, canon, set, formats, advise, unadvise, advises};
static IDataObject data = {&data_vtbl};

static HRESULT WINAPI s_query(IDropSource *o, REFIID id, void **out) { *out = o; return S_OK; }
static ULONG WINAPI s_ref(IDropSource *o) { return 1; }
static HRESULT WINAPI more(IDropSource *o, BOOL escape, DWORD keys)
{
    return escape ? DRAGDROP_S_CANCEL : keys & MK_LBUTTON ? S_OK : DRAGDROP_S_DROP;
}
static HRESULT WINAPI feedback(IDropSource *o, DWORD e) { return DRAGDROP_S_USEDEFAULTCURSORS; }
static IDropSourceVtbl source_vtbl = {s_query, s_ref, s_ref, more, feedback};
static IDropSource source = {&source_vtbl};

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b)
{
    if (m == WM_LBUTTONDOWN) {
        DWORD effect = 0;
        HRESULT hr = DoDragDrop(&data, &source, DROPEFFECT_COPY, &effect);
        fprintf(out, "drag %lx\n", hr);
        fflush(out);
    }
    return DefWindowProcW(w, m, a, b);
}

int main(int count, char **args)
{
    WNDCLASSW c = {.lpfnWndProc = proc, .lpszClassName = L"ms365.drag", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1)};
    MSG m;
    if (count != 2 || !(out = fopen(args[1], "w"))) return 1;
    OleInitialize(NULL);
    names = RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    contents = RegisterClipboardFormatW(CFSTR_FILECONTENTS);
    RegisterClassW(&c);
    CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, c.lpszClassName, L"drag", WS_POPUP | WS_VISIBLE, 0, 0, 300, 300, 0, 0, 0, 0);
    SetTimer(NULL, 0, 45000, NULL);
    fprintf(out, "ready\n");
    fflush(out);
    while (GetMessageW(&m, 0, 0, 0) && !(m.message == WM_TIMER && !m.hwnd)) DispatchMessageW(&m);
    return 0;
}
