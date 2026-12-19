/* Timed headless Direct2D device creation, using the same D2D override as Outlook. */
#define COBJMACROS
#include <windows.h>
#include <d3d11.h>
#include <d2d1_1.h>
#include <stdio.h>
#include <string.h>

typedef HRESULT (WINAPI *create_device_fn)(IDXGIDevice *, const void *, ID2D1Device **);

typedef HRESULT (WINAPI *compile_fn)(const void *, SIZE_T, const char *, const D3D_SHADER_MACRO *,
        ID3DInclude *, const char *, const char *, UINT, UINT, ID3DBlob **, ID3DBlob **);

static int check_blobs(void)
{
    static const char a[] = "float4 main():SV_Target{return float4(1,0,0,1);}";
    static const char b[] = "float4 main():SV_Target{return float4(0,1,0,1);}";
    ID3DBlob *blobs[4];
    compile_fn compile = (compile_fn)GetProcAddress(LoadLibraryW(L"d3dcompiler_47.dll"), "D3DCompile");
    if (!compile) return 5;
    for (int i = 0; i < 4; ++i) {
        const char *src = i == 2 ? b : a;
        if (FAILED(compile(src, strlen(src), "ps", NULL, NULL, "main", "ps_4_0",
                0, 0, &blobs[i], NULL))) return 6;
        if (i == 0) memset(ID3D10Blob_GetBufferPointer(blobs[i]), 0, ID3D10Blob_GetBufferSize(blobs[i]));
    }
    SIZE_T size = ID3D10Blob_GetBufferSize(blobs[1]);
    const void *bytes = ID3D10Blob_GetBufferPointer(blobs[1]);
    if (size < 4 || memcmp(bytes, "DXBC", 4) || size != ID3D10Blob_GetBufferSize(blobs[3])
            || memcmp(bytes, ID3D10Blob_GetBufferPointer(blobs[3]), size)) return 7;
    if (size == ID3D10Blob_GetBufferSize(blobs[2])
            && !memcmp(bytes, ID3D10Blob_GetBufferPointer(blobs[2]), size)) return 8;
    for (int i = 0; i < 4; ++i) ID3D10Blob_Release(blobs[i]);
    puts("test: independent blobs and same-name shader source changes passed");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "blobs")) return check_blobs();
    ID3D11Device *d3d;
    IDXGIDevice *dxgi;
    LARGE_INTEGER start, end, freq;
    HRESULT hr;
    create_device_fn create_device = (create_device_fn)GetProcAddress(LoadLibraryW(L"d2d1.dll"), "D2D1CreateDevice");
    if (!create_device) return 4;
    hr = D3D11CreateDevice(NULL, D3D_DRIVER_TYPE_HARDWARE, NULL,
            D3D11_CREATE_DEVICE_BGRA_SUPPORT, NULL, 0, D3D11_SDK_VERSION, &d3d, NULL, NULL);
    if (FAILED(hr)) return 1;
    hr = ID3D11Device_QueryInterface(d3d, &IID_IDXGIDevice, (void **)&dxgi);
    if (FAILED(hr)) return 2;
    QueryPerformanceFrequency(&freq);
    for (int i = 0; i < 13; ++i) {
        ID2D1Device *device;
        if (i == 1) QueryPerformanceCounter(&start);
        if (FAILED(hr = create_device(dxgi, NULL, &device))) {
            printf("test: device failed %08lx\n", (unsigned long)hr);
            return 3;
        }
        IUnknown_Release((IUnknown *)device);
    }
    QueryPerformanceCounter(&end);
    printf("test: Direct2D creation after warmup %.3f ms/device (12 iterations)\n",
            (end.QuadPart - start.QuadPart) * 1000.0 / (12 * freq.QuadPart));
    IDXGIDevice_Release(dxgi);
    ID3D11Device_Release(d3d);
    return 0;
}
