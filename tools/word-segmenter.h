#pragma once
// Minimal Windows.Data.Text implementation for OneNote's local search index.
// All offsets and lengths are UTF-16 code units. Nothing is written to disk.
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <initguid.h>
#include <inspectable.h>
#include <winstring.h>
#include <stdint.h>
static constexpr WCHAR name[] = L"Windows.Data.Text.WordsSegmenter";
// WinRT interface IDs and UUIDv5 parameterized collection IDs for WordSegment
// and AlternateWordForm. The collection ABI is shared by both reference types.
static const GUID activation = {0x35, 0x0, 0x0, {0xc0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x46}};
static const GUID factory = {0xe6977274, 0xfc35, 0x455c, {0x8b, 0xfb, 0x6d, 0x7f, 0x46, 0x53, 0xca, 0x97}};
static const GUID segmenter = {0x86b4d4d1, 0xb2fe, 0x4e34, {0xa8, 0x1d, 0x66, 0x64, 0x3, 0x0, 0x45, 0x4f}};
static const GUID word = {0xd2d4ba6d, 0x987c, 0x4cc0, {0xb6, 0xbd, 0xd4, 0x9a, 0x11, 0xb3, 0x8f, 0x9a}};
static const GUID words_view = {0xc706749a, 0xe11d, 0x5e07, {0x85, 0x34, 0x2b, 0xd2, 0x3e, 0xc2, 0x10, 0xf9}};
static const GUID words_iterable = {0xd14dc94a, 0xa311, 0x5ddc, {0xbf, 0x8b, 0xd5, 0x87, 0x95, 0xd8, 0x7d, 0x6d}};
static const GUID words_iterator = {0xaeb846b3, 0x664b, 0x545e, {0xab, 0x93, 0xf5, 0xfc, 0x66, 0xd2, 0x4e, 0x32}};
static const GUID forms_view = {0x6b742ff2, 0x746a, 0x5545, {0xa6, 0xed, 0x3b, 0xba, 0x45, 0x3c, 0xf5, 0xd9}};
static const GUID forms_iterable = {0xae838c29, 0x60c1, 0x5093, {0xae, 0x61, 0xe, 0xd2, 0x28, 0x57, 0xdb, 0x5}};
static const GUID forms_iterator = {0x7f463f8a, 0xe08f, 0x516e, {0xb4, 0xb8, 0x81, 0xb5, 0x41, 0x7b, 0xfb, 0x58}};

struct Range { UINT32 start, length; };
struct Activation : IInspectable { virtual HRESULT ActivateInstance(IInspectable **) = 0; };
struct Factory : IInspectable { virtual HRESULT CreateWithLanguage(HSTRING, IInspectable **) = 0; };
struct Iterator : IInspectable {
    virtual HRESULT Current(IInspectable **) = 0;
    virtual HRESULT HasCurrent(boolean *) = 0;
    virtual HRESULT MoveNext(boolean *) = 0;
    virtual HRESULT GetMany(UINT32, IInspectable **, UINT32 *) = 0;
};
struct Iterable : IInspectable { virtual HRESULT First(Iterator **) = 0; };
struct View : IInspectable {
    virtual HRESULT GetAt(UINT32, IInspectable **) = 0;
    virtual HRESULT Size(UINT32 *) = 0;
    virtual HRESULT IndexOf(IInspectable *, UINT32 *, boolean *) = 0;
    virtual HRESULT GetMany(UINT32, UINT32, IInspectable **, UINT32 *) = 0;
};
struct Segment : IInspectable {
    virtual HRESULT Text(HSTRING *) = 0;
    virtual HRESULT SourceTextSegment(Range *) = 0;
    virtual HRESULT AlternateForms(View **) = 0;
};
struct Handler : IUnknown { virtual HRESULT Invoke(Iterable *, Iterable *) = 0; };
struct Segmenter : IInspectable {
    virtual HRESULT ResolvedLanguage(HSTRING *) = 0;
    virtual HRESULT GetTokenAt(HSTRING, UINT32, IInspectable **) = 0;
    virtual HRESULT GetTokens(HSTRING, View **) = 0;
    virtual HRESULT Tokenize(HSTRING, UINT32, Handler *) = 0;
};
