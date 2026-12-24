/* Lets attachments and messages be dragged from Office to Linux programs.
 *
 * Wine takes drops from the desktop, but offers nothing to it. This wraps DoDragDrop for data that
 * Windows would drop as files. tools/office-drag.py offers the drag to the desktop and leaves a file
 * "out" while the pointer is over another program. Only then the contents are written to disk. "up" says
 * that the button was released there, and "end" from here that Office is done with the drag.
 * Both sides share one directory for each drag. Part of the ole32.dll that Office loads. */
#define COBJMACROS
#define UNICODE
#include <windows.h>
#include <ole2.h>
#include <shlobj.h>

typedef struct {
    IDropSource IDropSource_iface;
    LONG ref;
    IDropSource *real;
    IDataObject *data;
    WCHAR dir[MAX_PATH];
    BOOL written;
} Drag;

static CLIPFORMAT names_format, contents_format;
/* This is ole32.dll itself, so the real functions come from Wine's renamed copy. */
static HRESULT (WINAPI *real_drag)(IDataObject *, IDropSource *, DWORD, DWORD *);
static HRESULT (WINAPI *create_docfile)(const WCHAR *, DWORD, DWORD, IStorage **);
static void (WINAPI *release_medium)(STGMEDIUM *);

static BOOL present(const Drag *d, const WCHAR *name)
{
    WCHAR path[MAX_PATH + 16];
    lstrcpyW(path, d->dir); lstrcatW(path, name);
    return GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
}

static void mark(const Drag *d, const WCHAR *name)
{
    WCHAR path[MAX_PATH + 16];
    lstrcpyW(path, d->dir); lstrcatW(path, name);
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
}

static BOOL save_stream(IStream *in, HANDLE out)
{
    BYTE buffer[65536];
    LARGE_INTEGER zero = {{0}};
    ULONG n;
    DWORD done;
    HRESULT hr;
    IStream_Seek(in, zero, STREAM_SEEK_SET, NULL);
    do {
        n = 0;
        hr = IStream_Read(in, buffer, sizeof(buffer), &n);
        if (FAILED(hr) || (n && !WriteFile(out, buffer, n, &done, NULL))) return FALSE;
    } while (n);
    return TRUE;
}

static BOOL save(IDataObject *data, LONG index, const FILEDESCRIPTORW *file, const WCHAR *path)
{
    FORMATETC format = {contents_format, NULL, DVASPECT_CONTENT, index, TYMED_ISTREAM | TYMED_HGLOBAL | TYMED_ISTORAGE};
    STGMEDIUM medium = {0};
    BOOL ok = FALSE;
    if (FAILED(IDataObject_GetData(data, &format, &medium))) return FALSE;
    if (medium.tymed == TYMED_ISTORAGE) {   /* A message */
        IStorage *out;
        if (SUCCEEDED(create_docfile(path, STGM_CREATE | STGM_READWRITE | STGM_SHARE_EXCLUSIVE, 0, &out))) {
            ok = SUCCEEDED(IStorage_CopyTo(medium.pstg, 0, NULL, NULL, out)) && SUCCEEDED(IStorage_Commit(out, STGC_DEFAULT));
            IStorage_Release(out);
        }
    } else {
        HANDLE out = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (out != INVALID_HANDLE_VALUE) {
            if (medium.tymed == TYMED_ISTREAM) ok = save_stream(medium.pstm, out);
            else if (medium.tymed == TYMED_HGLOBAL) {
                SIZE_T size = GlobalSize(medium.hGlobal);
                DWORD done;
                void *p = GlobalLock(medium.hGlobal);
                if ((file->dwFlags & FD_FILESIZE) && !file->nFileSizeHigh && file->nFileSizeLow < size) size = file->nFileSizeLow;
                ok = p && WriteFile(out, p, (DWORD)size, &done, NULL);
                GlobalUnlock(medium.hGlobal);
            }
            CloseHandle(out);
        }
    }
    release_medium(&medium);
    if (!ok) DeleteFileW(path);
    return ok;
}

/* The names come from the sender of a message. Keep each one a plain name in our directory. */
static void clean(WCHAR *name)
{
    int n = 0;
    for (WCHAR *c = name; *c; ++c, ++n) if (*c < 32 || wcschr(L"\\/:*?\"<>|", *c)) *c = '_';
    while (n && (name[n - 1] == '.' || name[n - 1] == ' ')) name[--n] = 0;
    if (!n) lstrcpyW(name, L"file");
}

static void write_files(Drag *d)
{
    FORMATETC format = {names_format, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium = {0};
    d->written = TRUE;
    if (FAILED(IDataObject_GetData(d->data, &format, &medium))) return;
    const FILEGROUPDESCRIPTORW *group = GlobalLock(medium.hGlobal);
    if (group && medium.tymed == TYMED_HGLOBAL) {
        for (UINT i = 0; i < group->cItems; ++i) {
            /* A directory for each file keeps equal names apart. */
            WCHAR path[2 * MAX_PATH], name[MAX_PATH];
            lstrcpynW(name, group->fgd[i].cFileName, MAX_PATH);
            clean(name);
            wsprintfW(path, L"%s\\%04u", d->dir, i);
            CreateDirectoryW(path, NULL);
            lstrcatW(path, L"\\"); lstrcatW(path, name);
            if (!(group->fgd[i].dwFlags & FD_ATTRIBUTES) || !(group->fgd[i].dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
                save(d->data, i, &group->fgd[i], path);
        }
        mark(d, L"\\ready");
    }
    GlobalUnlock(medium.hGlobal);
    release_medium(&medium);
}

static Drag *impl(IDropSource *iface) { return CONTAINING_RECORD(iface, Drag, IDropSource_iface); }

static HRESULT WINAPI drag_QueryInterface(IDropSource *iface, REFIID id, void **out)
{
    if (!IsEqualIID(id, &IID_IUnknown) && !IsEqualIID(id, &IID_IDropSource))
        return IDropSource_QueryInterface(impl(iface)->real, id, out);
    *out = iface;
    IDropSource_AddRef(iface);
    return S_OK;
}
static ULONG WINAPI drag_AddRef(IDropSource *iface) { return InterlockedIncrement(&impl(iface)->ref); }
static ULONG WINAPI drag_Release(IDropSource *iface)
{
    Drag *d = impl(iface);
    ULONG ref = InterlockedDecrement(&d->ref);
    if (!ref) {
        IDropSource_Release(d->real);
        IDataObject_Release(d->data);
        HeapFree(GetProcessHeap(), 0, d);
    }
    return ref;
}
static HRESULT WINAPI drag_QueryContinueDrag(IDropSource *iface, BOOL escape, DWORD keys)
{
    Drag *d = impl(iface);
    HRESULT hr = IDropSource_QueryContinueDrag(d->real, escape, keys);
    if (hr != S_OK && hr != DRAGDROP_S_DROP) return hr;
    if (!present(d, L"\\out")) return hr;
    if (!d->written) write_files(d);
    if (hr == S_OK && !present(d, L"\\up")) return S_OK;
    /* Wine is not told of a release over a Wayland program. */
    if (GetAsyncKeyState(VK_LBUTTON) & 0x8000) mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    /* It does not know that a program covers its window here either. Keep it from dropping there too. */
    return DRAGDROP_S_CANCEL;
}
static HRESULT WINAPI drag_GiveFeedback(IDropSource *iface, DWORD effect)
{
    Drag *d = impl(iface);
    if (!present(d, L"\\out")) return IDropSource_GiveFeedback(d->real, effect);
    SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_ARROW));
    return S_OK;
}
static IDropSourceVtbl drag_vtbl = {drag_QueryInterface, drag_AddRef, drag_Release, drag_QueryContinueDrag, drag_GiveFeedback};

static Drag *offer(IDataObject *data, IDropSource *source, DWORD effects)
{
    LONG (WINAPI *spawn)(const char *const *, int) = (void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "__wine_unix_spawnvp");
    if (!data || !source || !spawn || !(effects & DROPEFFECT_COPY) || !GetEnvironmentVariableW(L"MS365_DRAG", NULL, 0)) return NULL;
    names_format = RegisterClipboardFormatW(CFSTR_FILEDESCRIPTORW);
    contents_format = RegisterClipboardFormatW(CFSTR_FILECONTENTS);
    FORMATETC format = {names_format, NULL, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    if (IDataObject_QueryGetData(data, &format) != S_OK) return NULL;

    Drag *d = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(*d));
    if (!d) return NULL;
    DWORD n = GetTempPathW(MAX_PATH - 40, d->dir);
    char dir[3 * MAX_PATH];
    wsprintfW(d->dir + n, L"ms365-drag-%lx-%lx", GetCurrentProcessId(), GetTickCount());
    if (!n || n > MAX_PATH - 40 || !CreateDirectoryW(d->dir, NULL) ||
        !WideCharToMultiByte(CP_UTF8, 0, d->dir, -1, dir, sizeof(dir), NULL, NULL)) {
        HeapFree(GetProcessHeap(), 0, d);
        return NULL;
    }
    const char *args[] = {"/bin/sh", "-c", "exec /usr/bin/python3 -I \"$MS365_DRAG\" \"$1\"", "ms365-drag", dir, NULL};
    spawn(args, FALSE);
    d->IDropSource_iface.lpVtbl = &drag_vtbl;
    d->ref = 1;
    IDropSource_AddRef(d->real = source);
    IDataObject_AddRef(d->data = data);
    return d;
}

__declspec(dllexport) HRESULT WINAPI DoDragDrop(IDataObject *data, IDropSource *source, DWORD effects, DWORD *effect)
{
    HMODULE wine = LoadLibraryW(L"ole32_wine.dll");
    real_drag = (void *)GetProcAddress(wine, "DoDragDrop");
    create_docfile = (void *)GetProcAddress(wine, "StgCreateDocfile");
    release_medium = (void *)GetProcAddress(wine, "ReleaseStgMedium");
    if (!real_drag || !create_docfile || !release_medium) return E_NOTIMPL;
    Drag *d = offer(data, source, effects);
    HRESULT hr = real_drag(data, d ? &d->IDropSource_iface : source, effects, effect);
    if (d) {
        mark(d, L"\\end");
        IDropSource_Release(&d->IDropSource_iface);
    }
    return hr;
}
