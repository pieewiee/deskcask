/* Pause, resume and packet order of a generated MP4 in Wine's Media Foundation. */
#define COBJMACROS
#include <initguid.h>
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {printf("test: failure at line %d\n", __LINE__); return 1;} } while(0)
#define OK(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) {printf("test: failure %08lx at line %d\n", \
        (unsigned long)hr_, __LINE__); return 1;} } while(0)

enum { ROUNDS = 200, MAX_LOST = 10, PACKETS = 300, TIMEOUT = 2000 };

static const WCHAR *path;
static const GUID none;

static double now_ms(void)
{
    LARGE_INTEGER t, freq;
    QueryPerformanceCounter(&t);
    QueryPerformanceFrequency(&freq);
    return t.QuadPart * 1000.0 / freq.QuadPart;
}

/* Skip other events. Return NULL if the expected one does not arrive in time. */
static IMFMediaEvent *wait_event(void *object, MediaEventType expected)
{
    IMFMediaEventGenerator *events = object;
    double end = now_ms() + TIMEOUT;
    for (;;) {
        IMFMediaEvent *event;
        MediaEventType type = MEUnknown;
        HRESULT hr = IMFMediaEventGenerator_GetEvent(events, MF_EVENT_FLAG_NO_WAIT, &event);
        if (hr == MF_E_NO_EVENTS_AVAILABLE) {
            if (now_ms() > end) return NULL;
            Sleep(1);
            continue;
        }
        if (FAILED(hr)) return NULL;
        IMFMediaEvent_GetType(event, &type);
        if (type == expected) return event;
        IMFMediaEvent_Release(event);
        if (type == MEError) return NULL;
    }
}

static int skip_event(void *object, MediaEventType expected)
{
    IMFMediaEvent *event = wait_event(object, expected);
    if (event) IMFMediaEvent_Release(event);
    return event != NULL;
}

static int open_source(IMFMediaSource **source, IMFPresentationDescriptor **pd)
{
    IMFSourceResolver *resolver;
    MF_OBJECT_TYPE type;
    IUnknown *object;
    OK(MFCreateSourceResolver(&resolver));
    OK(IMFSourceResolver_CreateObjectFromURL(resolver, path, MF_RESOLUTION_MEDIASOURCE, NULL, &type, &object));
    OK(IUnknown_QueryInterface(object, &IID_IMFMediaSource, (void **)source));
    IUnknown_Release(object);
    IMFSourceResolver_Release(resolver);
    CHECK(GetModuleHandleW(L"mfmp4srcsnk.dll"));  /* The library under test. */
    OK(IMFMediaSource_CreatePresentationDescriptor(*source, pd));
    OK(IMFPresentationDescriptor_SelectStream(*pd, 0));
    return 0;
}

static int start_source(IMFMediaSource **source, IMFPresentationDescriptor **pd, IMFMediaStream **stream)
{
    PROPVARIANT start = {.vt = VT_I8}, value;
    IMFMediaEvent *event;
    if (open_source(source, pd)) return 1;
    OK(IMFMediaSource_Start(*source, *pd, NULL, &start));
    CHECK(event = wait_event(*source, MENewStream));
    OK(IMFMediaEvent_GetValue(event, &value));
    CHECK(value.vt == VT_UNKNOWN);
    OK(IUnknown_QueryInterface(value.punkVal, &IID_IMFMediaStream, (void **)stream));
    PropVariantClear(&value);
    IMFMediaEvent_Release(event);
    CHECK(skip_event(*source, MESourceStarted));
    return 0;
}

static void close_source(IMFMediaSource *source, IMFPresentationDescriptor *pd, IMFMediaStream *stream)
{
    IMFMediaSource_Shutdown(source);
    if (stream) IMFMediaStream_Release(stream);
    IMFPresentationDescriptor_Release(pd);
    IMFMediaSource_Release(source);
}

/* Request one packet per round. Every request must survive a pause and resume. */
static int test_resume(void)
{
    static const char *const names[] = {"request then pause", "short delay before pause",
            "request while paused", "short delay before resume"};
    int lost[ARRAYSIZE(names)] = {0}, total = 0, rounds;
    IMFPresentationDescriptor *pd;
    IMFMediaSource *source;
    IMFMediaStream *stream;
    double slowest = 0;
    LONGLONG last = -1;

    if (start_source(&source, &pd, &stream)) return 1;
    for (rounds = 0; rounds < ROUNDS && total < MAX_LOST; rounds++) {
        int kind = rounds % 4;
        double delay = rounds / 4 % 25 * 0.02, began;  /* 0 to 0.48 ms */
        PROPVARIANT resume = {.vt = VT_EMPTY}, value;
        IMFMediaEvent *event;
        IMFAttributes *token;
        IUnknown *returned;
        LONGLONG time;

        OK(MFCreateAttributes(&token, 1));
        if (kind < 2) OK(IMFMediaStream_RequestSample(stream, (IUnknown *)token));
        if (kind == 1) for (began = now_ms(); now_ms() - began < delay;) YieldProcessor();
        OK(IMFMediaSource_Pause(source));
        CHECK(skip_event(source, MESourcePaused));
        if (kind >= 2) OK(IMFMediaStream_RequestSample(stream, (IUnknown *)token));
        if (kind == 3) for (began = now_ms(); now_ms() - began < delay;) YieldProcessor();
        began = now_ms();
        OK(IMFMediaSource_Start(source, pd, NULL, &resume));
        CHECK(skip_event(source, MESourceStarted));

        if (!(event = wait_event(stream, MEMediaSample))) {
            lost[kind]++;
            total++;
            close_source(source, pd, stream);
            IMFAttributes_Release(token);
            if (start_source(&source, &pd, &stream)) return 1;
            last = -1;
            continue;
        }
        if (now_ms() - began > slowest) slowest = now_ms() - began;
        OK(IMFMediaEvent_GetValue(event, &value));
        OK(IMFSample_GetUnknown((IMFSample *)value.punkVal, &MFSampleExtension_Token, &IID_IUnknown, (void **)&returned));
        CHECK(returned == (IUnknown *)token);
        OK(IMFSample_GetSampleTime((IMFSample *)value.punkVal, &time));
        CHECK(time > last);
        last = time;
        IUnknown_Release(returned);
        PropVariantClear(&value);
        IMFMediaEvent_Release(event);
        IMFAttributes_Release(token);
    }
    close_source(source, pd, stream);
    for (int i = 0; i < ARRAYSIZE(names); i++)
        if (lost[i]) printf("test: %d lost, %s\n", lost[i], names[i]);
    printf("test: %d of %d requests lost after resume, slowest sample %.1f ms\n", total, rounds, slowest);
    return total != 0;
}

/* Stand-ins for the decoder and video renderer, so the test needs no display. The
 * decoder collects four packets, then refuses input until all of them have been taken
 * out again unchanged. The renderer asks for one sample at a time and, like Wine's own,
 * reports free samples to the session, which then requests further packets early.
 * All objects are static, so reference counts do not matter. */
static struct {
    IMFTransform transform;
    IMFStreamSink stream;
    IMFMediaSink sink;
    IMFClockStateSink clock_sink;
    IMFGetService service;
    IMFVideoSampleAllocator allocator;
    IMFVideoSampleAllocatorCallback allocator_cb;
    IMFVideoSampleAllocatorNotify *notify;
    IMFMediaEventQueue *queue;
    IMFMediaTypeHandler *handler;
    CRITICAL_SECTION cs;
    IMFSample *packets[4];
    unsigned int count, taken, accepted, refusals, swapped;
    LONGLONG last;
    HANDLE done;
} fake;

static HRESULT WINAPI fake_QueryInterface(void *iface, REFIID iid, void **out)
{
    *out = NULL;
    if (IsEqualIID(iid, &IID_IUnknown)) *out = iface;
    else if (iface == &fake.transform) {
        if (IsEqualIID(iid, &IID_IMFTransform)) *out = iface;
    } else if (IsEqualIID(iid, &IID_IMFStreamSink)) *out = &fake.stream;
    else if (IsEqualIID(iid, &IID_IMFMediaSink)) *out = &fake.sink;
    else if (IsEqualIID(iid, &IID_IMFClockStateSink)) *out = &fake.clock_sink;
    else if (IsEqualIID(iid, &IID_IMFGetService)) *out = &fake.service;
    else if (IsEqualIID(iid, &IID_IMFVideoSampleAllocator)) *out = &fake.allocator;
    else if (IsEqualIID(iid, &IID_IMFVideoSampleAllocatorCallback)) *out = &fake.allocator_cb;
    else if (iface == &fake.stream && IsEqualIID(iid, &IID_IMFMediaEventGenerator)) *out = iface;
    return *out ? S_OK : E_NOINTERFACE;
}
static ULONG WINAPI fake_AddRef(void *iface) {return 2;}
static ULONG WINAPI fake_Release(void *iface) {return 1;}
#define UNKNOWN .QueryInterface = (void *)fake_QueryInterface, .AddRef = (void *)fake_AddRef, .Release = (void *)fake_Release

static HRESULT WINAPI mft_GetStreamCount(IMFTransform *i, DWORD *in, DWORD *out) {*in = *out = 1; return S_OK;}
static HRESULT WINAPI mft_GetOutputStreamInfo(IMFTransform *i, DWORD id, MFT_OUTPUT_STREAM_INFO *info)
{memset(info, 0, sizeof(*info)); info->dwFlags = MFT_OUTPUT_STREAM_PROVIDES_SAMPLES; return S_OK;}
static HRESULT WINAPI mft_GetAttributes(IMFTransform *i, IMFAttributes **out) {*out = NULL; return E_NOTIMPL;}
static HRESULT WINAPI mft_GetCurrentType(IMFTransform *i, DWORD id, IMFMediaType **out)
{return IMFMediaTypeHandler_GetCurrentMediaType(fake.handler, out);}
static HRESULT WINAPI mft_ProcessMessage(IMFTransform *i, MFT_MESSAGE_TYPE message, ULONG_PTR param) {return S_OK;}

static HRESULT WINAPI mft_ProcessInput(IMFTransform *i, DWORD id, IMFSample *sample, DWORD flags)
{
    HRESULT hr = S_OK;
    LONGLONG time = 0;
    EnterCriticalSection(&fake.cs);
    if (fake.count == ARRAYSIZE(fake.packets)) {
        fake.refusals++;
        hr = MF_E_NOTACCEPTING;
    } else {
        IMFSample_GetSampleTime(sample, &time);
        if (time <= fake.last) fake.swapped++;
        else fake.last = time;
        if (++fake.accepted == PACKETS) SetEvent(fake.done);
        IMFSample_AddRef(sample);
        fake.packets[fake.count++] = sample;
        if (fake.notify) IMFVideoSampleAllocatorNotify_NotifyRelease(fake.notify);
    }
    LeaveCriticalSection(&fake.cs);
    return hr;
}

static HRESULT WINAPI mft_ProcessOutput(IMFTransform *i, DWORD flags, DWORD count,
        MFT_OUTPUT_DATA_BUFFER *buffers, DWORD *status)
{
    HRESULT hr = MF_E_TRANSFORM_NEED_MORE_INPUT;
    EnterCriticalSection(&fake.cs);
    if (fake.count == ARRAYSIZE(fake.packets)) {
        buffers[0].pSample = fake.packets[fake.taken++];
        if (fake.taken == ARRAYSIZE(fake.packets)) fake.count = fake.taken = 0;
        hr = S_OK;
    }
    LeaveCriticalSection(&fake.cs);
    return hr;
}

static IMFTransformVtbl mft_vtbl = {
    UNKNOWN, .GetStreamCount = mft_GetStreamCount, .GetOutputStreamInfo = mft_GetOutputStreamInfo,
    .GetAttributes = mft_GetAttributes, .GetInputCurrentType = mft_GetCurrentType,
    .GetOutputCurrentType = mft_GetCurrentType, .ProcessMessage = mft_ProcessMessage,
    .ProcessInput = mft_ProcessInput, .ProcessOutput = mft_ProcessOutput,
};

static HRESULT stream_event(MediaEventType type)
{return IMFMediaEventQueue_QueueEventParamVar(fake.queue, type, &none, S_OK, NULL);}
static HRESULT WINAPI stream_GetEvent(IMFStreamSink *i, DWORD flags, IMFMediaEvent **event)
{return IMFMediaEventQueue_GetEvent(fake.queue, flags, event);}
static HRESULT WINAPI stream_BeginGetEvent(IMFStreamSink *i, IMFAsyncCallback *callback, IUnknown *state)
{return IMFMediaEventQueue_BeginGetEvent(fake.queue, callback, state);}
static HRESULT WINAPI stream_EndGetEvent(IMFStreamSink *i, IMFAsyncResult *result, IMFMediaEvent **event)
{return IMFMediaEventQueue_EndGetEvent(fake.queue, result, event);}
static HRESULT WINAPI stream_QueueEvent(IMFStreamSink *i, MediaEventType type, REFGUID ext, HRESULT hr,
        const PROPVARIANT *value) {return IMFMediaEventQueue_QueueEventParamVar(fake.queue, type, ext, hr, value);}
static HRESULT WINAPI stream_GetMediaSink(IMFStreamSink *i, IMFMediaSink **out) {*out = &fake.sink; return S_OK;}
static HRESULT WINAPI stream_GetIdentifier(IMFStreamSink *i, DWORD *id) {*id = 0; return S_OK;}
static HRESULT WINAPI stream_GetMediaTypeHandler(IMFStreamSink *i, IMFMediaTypeHandler **out)
{IMFMediaTypeHandler_AddRef(*out = fake.handler); return S_OK;}
static HRESULT WINAPI stream_ProcessSample(IMFStreamSink *i, IMFSample *sample) {return stream_event(MEStreamSinkRequestSample);}
static HRESULT WINAPI stream_PlaceMarker(IMFStreamSink *i, MFSTREAMSINK_MARKER_TYPE type, const PROPVARIANT *value,
        const PROPVARIANT *context) {return S_OK;}
static HRESULT WINAPI stream_Flush(IMFStreamSink *i) {return S_OK;}
static IMFStreamSinkVtbl stream_vtbl = {
    UNKNOWN, .GetEvent = stream_GetEvent, .BeginGetEvent = stream_BeginGetEvent, .EndGetEvent = stream_EndGetEvent,
    .QueueEvent = stream_QueueEvent, .GetMediaSink = stream_GetMediaSink, .GetIdentifier = stream_GetIdentifier,
    .GetMediaTypeHandler = stream_GetMediaTypeHandler, .ProcessSample = stream_ProcessSample,
    .PlaceMarker = stream_PlaceMarker, .Flush = stream_Flush,
};

static HRESULT WINAPI sink_GetCharacteristics(IMFMediaSink *i, DWORD *flags) {*flags = MEDIASINK_FIXED_STREAMS; return S_OK;}
static HRESULT WINAPI sink_GetStreamSinkCount(IMFMediaSink *i, DWORD *count) {*count = 1; return S_OK;}
static HRESULT WINAPI sink_GetStreamSink(IMFMediaSink *i, DWORD index, IMFStreamSink **out) {*out = &fake.stream; return S_OK;}
static HRESULT WINAPI sink_SetPresentationClock(IMFMediaSink *i, IMFPresentationClock *clock)
{return clock ? IMFPresentationClock_AddClockStateSink(clock, &fake.clock_sink) : S_OK;}
static HRESULT WINAPI sink_GetPresentationClock(IMFMediaSink *i, IMFPresentationClock **clock) {return MF_E_NO_CLOCK;}
static HRESULT WINAPI sink_Shutdown(IMFMediaSink *i) {return S_OK;}
static IMFMediaSinkVtbl sink_vtbl = {
    UNKNOWN, .GetCharacteristics = sink_GetCharacteristics, .GetStreamSinkCount = sink_GetStreamSinkCount,
    .GetStreamSinkByIndex = sink_GetStreamSink, .GetStreamSinkById = sink_GetStreamSink,
    .SetPresentationClock = sink_SetPresentationClock, .GetPresentationClock = sink_GetPresentationClock,
    .Shutdown = sink_Shutdown,
};

static HRESULT WINAPI clock_Start(IMFClockStateSink *i, MFTIME time, LONGLONG offset)
{stream_event(MEStreamSinkStarted); return stream_event(MEStreamSinkRequestSample);}
static HRESULT WINAPI clock_Other(IMFClockStateSink *i, MFTIME time) {return S_OK;}
static HRESULT WINAPI clock_SetRate(IMFClockStateSink *i, MFTIME time, float rate) {return S_OK;}
static IMFClockStateSinkVtbl clock_vtbl = {
    UNKNOWN, .OnClockStart = clock_Start, .OnClockStop = clock_Other, .OnClockPause = clock_Other,
    .OnClockRestart = clock_Other, .OnClockSetRate = clock_SetRate,
};

static HRESULT WINAPI service_GetService(IMFGetService *i, REFGUID service, REFIID iid, void **out)
{return fake_QueryInterface(i, iid, out);}
static IMFGetServiceVtbl service_vtbl = {UNKNOWN, .GetService = service_GetService};

static HRESULT WINAPI allocator_Initialize(IMFVideoSampleAllocator *i, DWORD count, IMFMediaType *type) {return S_OK;}
static HRESULT WINAPI allocator_Uninitialize(IMFVideoSampleAllocator *i) {return S_OK;}
static IMFVideoSampleAllocatorVtbl allocator_vtbl = {
    UNKNOWN, .InitializeSampleAllocator = allocator_Initialize, .UninitializeSampleAllocator = allocator_Uninitialize,
};
static HRESULT WINAPI allocator_SetCallback(IMFVideoSampleAllocatorCallback *i, IMFVideoSampleAllocatorNotify *notify)
{fake.notify = notify; return S_OK;}
static IMFVideoSampleAllocatorCallbackVtbl allocator_cb_vtbl = {UNKNOWN, .SetCallback = allocator_SetCallback};

/* Play through a media session. The packets must reach the decoder in file order. */
static int test_order(void)
{
    IMFTopologyNode *source_node, *decoder_node, *sink_node;
    PROPVARIANT start = {.vt = VT_EMPTY};
    IMFPresentationDescriptor *pd;
    IMFStreamDescriptor *sd;
    IMFMediaSession *session;
    IMFTopology *topology;
    IMFMediaSource *source;
    BOOL selected;

    if (open_source(&source, &pd)) return 1;
    OK(IMFPresentationDescriptor_GetStreamDescriptorByIndex(pd, 0, &selected, &sd));
    OK(IMFStreamDescriptor_GetMediaTypeHandler(sd, &fake.handler));

    fake.transform.lpVtbl = &mft_vtbl;
    fake.stream.lpVtbl = &stream_vtbl;
    fake.sink.lpVtbl = &sink_vtbl;
    fake.clock_sink.lpVtbl = &clock_vtbl;
    fake.service.lpVtbl = &service_vtbl;
    fake.allocator.lpVtbl = &allocator_vtbl;
    fake.allocator_cb.lpVtbl = &allocator_cb_vtbl;
    fake.last = -1;
    InitializeCriticalSection(&fake.cs);
    CHECK(fake.done = CreateEventW(NULL, TRUE, FALSE, NULL));
    OK(MFCreateEventQueue(&fake.queue));

    OK(MFCreateTopologyNode(MF_TOPOLOGY_SOURCESTREAM_NODE, &source_node));
    OK(IMFTopologyNode_SetUnknown(source_node, &MF_TOPONODE_SOURCE, (IUnknown *)source));
    OK(IMFTopologyNode_SetUnknown(source_node, &MF_TOPONODE_PRESENTATION_DESCRIPTOR, (IUnknown *)pd));
    OK(IMFTopologyNode_SetUnknown(source_node, &MF_TOPONODE_STREAM_DESCRIPTOR, (IUnknown *)sd));
    OK(MFCreateTopologyNode(MF_TOPOLOGY_TRANSFORM_NODE, &decoder_node));
    OK(IMFTopologyNode_SetObject(decoder_node, (IUnknown *)&fake.transform));
    OK(MFCreateTopologyNode(MF_TOPOLOGY_OUTPUT_NODE, &sink_node));
    OK(IMFTopologyNode_SetObject(sink_node, (IUnknown *)&fake.stream));
    OK(MFCreateTopology(&topology));
    OK(IMFTopology_AddNode(topology, source_node));
    OK(IMFTopology_AddNode(topology, decoder_node));
    OK(IMFTopology_AddNode(topology, sink_node));
    OK(IMFTopologyNode_ConnectOutput(source_node, 0, decoder_node, 0));
    OK(IMFTopologyNode_ConnectOutput(decoder_node, 0, sink_node, 0));

    OK(MFCreateMediaSession(NULL, &session));
    OK(IMFMediaSession_SetTopology(session, MFSESSION_SETTOPOLOGY_NORESOLUTION, topology));
    OK(IMFMediaSession_Start(session, &none, &start));
    DWORD result = WaitForSingleObject(fake.done, 20000);
    EnterCriticalSection(&fake.cs);
    unsigned int accepted = fake.accepted, refusals = fake.refusals, swapped = fake.swapped;
    LeaveCriticalSection(&fake.cs);
    /* The process ends after this test, so the session needs no orderly shutdown. */
    printf("test: %u of %u packets out of order, %u refusals\n", swapped, accepted, refusals);
    CHECK(result == WAIT_OBJECT_0 && refusals);
    return swapped != 0;
}

int wmain(int argc, WCHAR **argv)
{
    int failed;
    setvbuf(stdout, NULL, _IONBF, 0);
    CHECK(argc == 2);
    path = argv[1];
    OK(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    OK(MFStartup(MF_VERSION, MFSTARTUP_FULL));
    failed = test_resume();
    failed |= test_order();
    puts(failed ? "test: video failed" : "test: video passed");
    fflush(stdout);
    ExitProcess(failed);
}
