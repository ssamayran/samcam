#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <objbase.h>
#include <cguid.h>
#include <initguid.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfobjects.h>
#include <mferror.h>
#include <strsafe.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>

#include "../include/samcam_vcam_shm.h"

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mf.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")

// {8E2A91B4-5C12-4F7A-9E08-2C4B7A19D402}
DEFINE_GUID(CLSID_SamcamMfVirtualCameraSource,
    0x8e2a91b4, 0x5c12, 0x4f7a, 0x9e, 0x08, 0x2c, 0x4b, 0x7a, 0x19, 0xd4, 0x02);

namespace {

HINSTANCE g_hInst = nullptr;
std::atomic<LONG> g_refCount{0};
constexpr wchar_t kMfClsidStr[] = L"{8E2A91B4-5C12-4F7A-9E08-2C4B7A19D402}";
constexpr wchar_t kFriendlyName[] = L"SAMCAM Virtual Camera";

struct MfResolution { uint32_t w, h, fps; };
const MfResolution kMfResolutions[] = {
    {1920, 1080, 30},
    {1920, 1080, 60},
    {1280, 720,  30},
    {1280, 720,  60},
    {2560, 1440, 30},
    {3840, 2160, 30},
};
constexpr DWORD kNumMfResolutions = static_cast<DWORD>(sizeof(kMfResolutions) / sizeof(kMfResolutions[0]));

HRESULT CreateNv12MediaType(uint32_t w, uint32_t h, uint32_t fps, IMFMediaType** ppType) {
    IMFMediaType* pType = nullptr;
    HRESULT hr = MFCreateMediaType(&pType);
    if (FAILED(hr)) return hr;
    hr = pType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = pType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    if (SUCCEEDED(hr)) hr = MFSetAttributeSize(pType, MF_MT_FRAME_SIZE, w, h);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(pType, MF_MT_FRAME_RATE, fps, 1);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(pType, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    if (SUCCEEDED(hr)) hr = pType->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (SUCCEEDED(hr)) hr = pType->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    if (SUCCEEDED(hr)) hr = pType->SetUINT32(MF_MT_DEFAULT_STRIDE, w);
    if (SUCCEEDED(hr)) hr = pType->SetUINT32(MF_MT_SAMPLE_SIZE, w * h * 3 / 2);
    if (SUCCEEDED(hr)) {
        *ppType = pType;
    } else {
        pType->Release();
    }
    return hr;
}

class CSamcamMfSource;

class CSamcamMfStream final : public IMFMediaStream {
public:
    CSamcamMfStream(IMFMediaSource* parent, IMFStreamDescriptor* sd)
        : m_ref(1), m_parent(parent), m_sd(sd) {
        if (m_parent) m_parent->AddRef();
        if (m_sd) m_sd->AddRef();
        InitializeCriticalSection(&m_cs);
        MFCreateEventQueue(&m_eventQueue);
        g_refCount.fetch_add(1);
    }
    ~CSamcamMfStream() {
        Shutdown();
        if (m_sd) m_sd->Release();
        if (m_parent) m_parent->Release();
        DeleteCriticalSection(&m_cs);
        g_refCount.fetch_sub(1);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IMFMediaEventGenerator || riid == IID_IMFMediaStream) {
            *ppv = static_cast<IMFMediaStream*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    // IMFMediaEventGenerator
    HRESULT STDMETHODCALLTYPE GetEvent(DWORD dwFlags, IMFMediaEvent** ppEvent) override {
        EnterCriticalSection(&m_cs);
        IMFMediaEventQueue* q = m_eventQueue;
        if (q) q->AddRef();
        LeaveCriticalSection(&m_cs);
        if (!q) return MF_E_SHUTDOWN;
        HRESULT hr = q->GetEvent(dwFlags, ppEvent);
        q->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE BeginGetEvent(IMFAsyncCallback* pCallback, IUnknown* punkState) override {
        EnterCriticalSection(&m_cs);
        HRESULT hr = m_eventQueue ? m_eventQueue->BeginGetEvent(pCallback, punkState) : MF_E_SHUTDOWN;
        LeaveCriticalSection(&m_cs);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE EndGetEvent(IMFAsyncResult* pResult, IMFMediaEvent** ppEvent) override {
        EnterCriticalSection(&m_cs);
        HRESULT hr = m_eventQueue ? m_eventQueue->EndGetEvent(pResult, ppEvent) : MF_E_SHUTDOWN;
        LeaveCriticalSection(&m_cs);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE QueueEvent(MediaEventType met, REFGUID guidExtendedType, HRESULT hrStatus, const PROPVARIANT* pvValue) override {
        EnterCriticalSection(&m_cs);
        HRESULT hr = m_eventQueue ? m_eventQueue->QueueEventParamVar(met, guidExtendedType, hrStatus, pvValue) : MF_E_SHUTDOWN;
        LeaveCriticalSection(&m_cs);
        return hr;
    }

    // IMFMediaStream
    HRESULT STDMETHODCALLTYPE GetMediaSource(IMFMediaSource** ppMediaSource) override {
        if (!ppMediaSource) return E_POINTER;
        EnterCriticalSection(&m_cs);
        if (m_shutdown || !m_parent) {
            LeaveCriticalSection(&m_cs);
            return MF_E_SHUTDOWN;
        }
        *ppMediaSource = m_parent;
        (*ppMediaSource)->AddRef();
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetStreamDescriptor(IMFStreamDescriptor** ppStreamDescriptor) override {
        if (!ppStreamDescriptor) return E_POINTER;
        EnterCriticalSection(&m_cs);
        if (m_shutdown || !m_sd) {
            LeaveCriticalSection(&m_cs);
            return MF_E_SHUTDOWN;
        }
        *ppStreamDescriptor = m_sd;
        (*ppStreamDescriptor)->AddRef();
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE RequestSample(IUnknown* pToken) override {
        EnterCriticalSection(&m_cs);
        if (m_shutdown || !m_eventQueue) {
            LeaveCriticalSection(&m_cs);
            return MF_E_SHUTDOWN;
        }

        uint32_t w = 1920, h = 1080, fps = 30;
        IMFMediaTypeHandler* pHandler = nullptr;
        if (SUCCEEDED(m_sd->GetMediaTypeHandler(&pHandler)) && pHandler) {
            IMFMediaType* pCurr = nullptr;
            if (SUCCEEDED(pHandler->GetCurrentMediaType(&pCurr)) && pCurr) {
                MFGetAttributeSize(pCurr, MF_MT_FRAME_SIZE, &w, &h);
                UINT32 num = 30, den = 1;
                if (SUCCEEDED(MFGetAttributeRatio(pCurr, MF_MT_FRAME_RATE, &num, &den)) && den > 0) {
                    fps = num / den;
                }
                pCurr->Release();
            }
            pHandler->Release();
        }
        if (w == 0) w = 1920;
        if (h == 0) h = 1080;
        if (fps == 0) fps = 30;

        const DWORD bufSize = w * h * 3 / 2;
        IMFMediaBuffer* pBuffer = nullptr;
        HRESULT hr = MFCreateMemoryBuffer(bufSize, &pBuffer);
        if (FAILED(hr)) {
            LeaveCriticalSection(&m_cs);
            return hr;
        }
        BYTE* pData = nullptr;
        if (SUCCEEDED(pBuffer->Lock(&pData, nullptr, nullptr)) && pData) {
            FillNv12Frame(pData, w, h);
            pBuffer->Unlock();
            pBuffer->SetCurrentLength(bufSize);
        }

        IMFSample* pSample = nullptr;
        hr = MFCreateSample(&pSample);
        if (SUCCEEDED(hr)) {
            pSample->AddBuffer(pBuffer);
            const LONGLONG dur = 10000000LL / fps;
            pSample->SetSampleTime(m_sampleTime);
            pSample->SetSampleDuration(dur);
            m_sampleTime += dur;
            if (pToken) {
                pSample->SetUnknown(MFSampleExtension_Token, pToken);
            }
            hr = m_eventQueue->QueueEventParamUnk(MEMediaSample, GUID_NULL, S_OK, pSample);
            pSample->Release();
        }
        pBuffer->Release();
        LeaveCriticalSection(&m_cs);
        return hr;
    }

    HRESULT Start(const PROPVARIANT* pvarStartPos) {
        EnterCriticalSection(&m_cs);
        HRESULT hr = m_eventQueue ? m_eventQueue->QueueEventParamVar(MEStreamStarted, GUID_NULL, S_OK, pvarStartPos) : MF_E_SHUTDOWN;
        LeaveCriticalSection(&m_cs);
        return hr;
    }
    HRESULT Stop() {
        EnterCriticalSection(&m_cs);
        HRESULT hr = m_eventQueue ? m_eventQueue->QueueEventParamVar(MEStreamStopped, GUID_NULL, S_OK, nullptr) : MF_E_SHUTDOWN;
        LeaveCriticalSection(&m_cs);
        return hr;
    }
    void Shutdown() {
        EnterCriticalSection(&m_cs);
        m_shutdown = true;
        if (m_eventQueue) {
            m_eventQueue->Shutdown();
            m_eventQueue->Release();
            m_eventQueue = nullptr;
        }
        if (m_shmView) { UnmapViewOfFile(m_shmView); m_shmView = nullptr; }
        if (m_hShm) { CloseHandle(m_hShm); m_hShm = nullptr; }
        LeaveCriticalSection(&m_cs);
    }

private:
    void FillNv12Frame(uint8_t* dst, uint32_t dw, uint32_t dh) {
        uint64_t nowMs = GetTickCount64();
        if (!m_shmView) {
            m_hShm = OpenFileMappingW(FILE_MAP_READ, FALSE, samcam::SHM_NAME);
            if (m_hShm) m_shmView = MapViewOfFile(m_hShm, FILE_MAP_READ, 0, 0, samcam::SHM_TOTAL_SIZE);
        }
        const size_t nv12Bytes = static_cast<size_t>(dw) * dh * 3u / 2u;
        if (m_shmView) {
            const auto* hdr = reinterpret_cast<const samcam::SamcamShmHeader*>(m_shmView);
            if (hdr->magic == samcam::SHM_MAGIC && hdr->version == samcam::SHM_VERSION) {
                bool alive = (hdr->active == 1) && ((nowMs >= hdr->heartbeat_ms) ? ((nowMs - hdr->heartbeat_ms) < 6000) : true);
                if (!alive) {
                    m_hasCached = false;
                    m_lastSeq = -1;
                } else {
                    for (int attempt = 0; attempt < 16; ++attempt) {
                        int64_t seq1 = hdr->frame_seq;
                        if (seq1 & 1LL) {
                            Sleep(0);
                            continue;
                        }
                        if (m_hasCached && seq1 == m_lastSeq && m_cachedNv12.size() == nv12Bytes) {
                            std::memcpy(dst, m_cachedNv12.data(), nv12Bytes);
                            return;
                        }
                        uint32_t sw = hdr->width, sh = hdr->height, slot = hdr->active_slot;
                        if (sw > 0 && sh > 0 && sw <= samcam::SHM_MAX_WIDTH && sh <= samcam::SHM_MAX_HEIGHT) {
                            const uint8_t* srcSlot = samcam::GetSlotPtrConst(m_shmView, slot);
                            if (hdr->pixel_format == samcam::SAMCAM_FMT_BGRA32) {
                                m_scratch.resize(static_cast<size_t>(sw) * sh * 4u);
                                std::memcpy(m_scratch.data(), srcSlot, m_scratch.size());
                                MemoryBarrier();
                                if (seq1 == hdr->frame_seq) {
                                    m_cachedNv12.resize(nv12Bytes);
                                    samcam::ConvertBGRA32ToTarget(m_scratch.data(), sw, sh, m_cachedNv12.data(), dw, dh, 0);
                                    m_hasCached = true;
                                    m_lastSeq = seq1;
                                    std::memcpy(dst, m_cachedNv12.data(), nv12Bytes);
                                    return;
                                }
                            } else if (hdr->pixel_format == samcam::SAMCAM_FMT_NV12 && sw == dw && sh == dh) {
                                m_cachedNv12.resize(nv12Bytes);
                                std::memcpy(m_cachedNv12.data(), srcSlot, nv12Bytes);
                                MemoryBarrier();
                                if (seq1 == hdr->frame_seq) {
                                    m_hasCached = true;
                                    m_lastSeq = seq1;
                                    std::memcpy(dst, m_cachedNv12.data(), nv12Bytes);
                                    return;
                                }
                            }
                        }
                        Sleep(0);
                    }
                    if (m_hasCached && m_cachedNv12.size() == nv12Bytes) {
                        std::memcpy(dst, m_cachedNv12.data(), nv12Bytes);
                        return;
                    }
                }
            }
        }
        m_hasCached = false;
        m_lastSeq = -1;
        m_standby.resize(640u * 360u * 4u);
        samcam::RenderStandbyBGRA32(m_standby.data(), 640, 360, nowMs);
        samcam::ConvertBGRA32ToTarget(m_standby.data(), 640, 360, dst, dw, dh, 0);
    }

    LONG m_ref;
    CRITICAL_SECTION m_cs{};
    IMFMediaSource* m_parent;
    IMFStreamDescriptor* m_sd;
    IMFMediaEventQueue* m_eventQueue = nullptr;
    bool m_shutdown = false;
    LONGLONG m_sampleTime = 0;
    HANDLE m_hShm = nullptr;
    const void* m_shmView = nullptr;
    std::vector<uint8_t> m_scratch;
    std::vector<uint8_t> m_cachedNv12;
    std::vector<uint8_t> m_standby;
    bool m_hasCached = false;
    int64_t m_lastSeq = -1;
};

class CSamcamMfSource final : public IMFMediaSource, public IMFActivate {
public:
    CSamcamMfSource() : m_ref(1) {
        InitializeCriticalSection(&m_cs);
        MFCreateEventQueue(&m_eventQueue);
        MFCreateAttributes(&m_attrs, 4);
        BuildDescriptors();
        g_refCount.fetch_add(1);
    }
    ~CSamcamMfSource() {
        Shutdown();
        if (m_attrs) m_attrs->Release();
        if (m_pd) m_pd->Release();
        DeleteCriticalSection(&m_cs);
        g_refCount.fetch_sub(1);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IMFMediaEventGenerator || riid == IID_IMFMediaSource) {
            *ppv = static_cast<IMFMediaSource*>(this);
        } else if (riid == IID_IMFActivate || riid == IID_IMFAttributes) {
            *ppv = static_cast<IMFActivate*>(this);
        } else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    // IMFMediaEventGenerator
    HRESULT STDMETHODCALLTYPE GetEvent(DWORD dwFlags, IMFMediaEvent** ppEvent) override {
        return m_eventQueue ? m_eventQueue->GetEvent(dwFlags, ppEvent) : MF_E_SHUTDOWN;
    }
    HRESULT STDMETHODCALLTYPE BeginGetEvent(IMFAsyncCallback* cb, IUnknown* st) override {
        return m_eventQueue ? m_eventQueue->BeginGetEvent(cb, st) : MF_E_SHUTDOWN;
    }
    HRESULT STDMETHODCALLTYPE EndGetEvent(IMFAsyncResult* res, IMFMediaEvent** ppEvent) override {
        return m_eventQueue ? m_eventQueue->EndGetEvent(res, ppEvent) : MF_E_SHUTDOWN;
    }
    HRESULT STDMETHODCALLTYPE QueueEvent(MediaEventType met, REFGUID ext, HRESULT hrStatus, const PROPVARIANT* pv) override {
        return m_eventQueue ? m_eventQueue->QueueEventParamVar(met, ext, hrStatus, pv) : MF_E_SHUTDOWN;
    }

    // IMFMediaSource
    HRESULT STDMETHODCALLTYPE GetCharacteristics(DWORD* pdwCharacteristics) override {
        if (!pdwCharacteristics) return E_POINTER;
        *pdwCharacteristics = MFMEDIASOURCE_IS_LIVE;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE CreatePresentationDescriptor(IMFPresentationDescriptor** ppPD) override {
        if (!ppPD) return E_POINTER;
        EnterCriticalSection(&m_cs);
        HRESULT hr = m_pd ? m_pd->Clone(ppPD) : MF_E_SHUTDOWN;
        LeaveCriticalSection(&m_cs);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE Start(IMFPresentationDescriptor* pPD, const GUID*, const PROPVARIANT* pvarStartPos) override {
        if (!pPD) return E_POINTER;
        EnterCriticalSection(&m_cs);
        if (m_shutdown) { LeaveCriticalSection(&m_cs); return MF_E_SHUTDOWN; }
        if (m_stream && m_eventQueue) {
            m_eventQueue->QueueEventParamUnk(MENewStream, GUID_NULL, S_OK, m_stream);
            m_stream->Start(pvarStartPos);
            m_eventQueue->QueueEventParamVar(MESourceStarted, GUID_NULL, S_OK, pvarStartPos);
        }
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Stop() override {
        EnterCriticalSection(&m_cs);
        if (m_stream) m_stream->Stop();
        if (m_eventQueue) m_eventQueue->QueueEventParamVar(MESourceStopped, GUID_NULL, S_OK, nullptr);
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Pause() override { return MF_E_INVALID_STATE_TRANSITION; }
    HRESULT STDMETHODCALLTYPE Shutdown() override {
        EnterCriticalSection(&m_cs);
        if (!m_shutdown) {
            m_shutdown = true;
            if (m_stream) { m_stream->Shutdown(); m_stream->Release(); m_stream = nullptr; }
            if (m_eventQueue) { m_eventQueue->Shutdown(); m_eventQueue->Release(); m_eventQueue = nullptr; }
        }
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }

    // IMFActivate
    HRESULT STDMETHODCALLTYPE ActivateObject(REFIID riid, void** ppv) override {
        return QueryInterface(riid, ppv);
    }
    HRESULT STDMETHODCALLTYPE ShutdownObject() override { return Shutdown(); }
    HRESULT STDMETHODCALLTYPE DetachObject() override { return S_OK; }

    // IMFAttributes forwarded to m_attrs
    HRESULT STDMETHODCALLTYPE GetItem(REFGUID k, PROPVARIANT* v) override { return m_attrs->GetItem(k, v); }
    HRESULT STDMETHODCALLTYPE GetItemType(REFGUID k, MF_ATTRIBUTE_TYPE* t) override { return m_attrs->GetItemType(k, t); }
    HRESULT STDMETHODCALLTYPE CompareItem(REFGUID k, REFPROPVARIANT v, BOOL* r) override { return m_attrs->CompareItem(k, v, r); }
    HRESULT STDMETHODCALLTYPE Compare(IMFAttributes* p, MF_ATTRIBUTES_MATCH_TYPE m, BOOL* r) override { return m_attrs->Compare(p, m, r); }
    HRESULT STDMETHODCALLTYPE GetUINT32(REFGUID k, UINT32* v) override { return m_attrs->GetUINT32(k, v); }
    HRESULT STDMETHODCALLTYPE GetUINT64(REFGUID k, UINT64* v) override { return m_attrs->GetUINT64(k, v); }
    HRESULT STDMETHODCALLTYPE GetDouble(REFGUID k, double* v) override { return m_attrs->GetDouble(k, v); }
    HRESULT STDMETHODCALLTYPE GetGUID(REFGUID k, GUID* v) override { return m_attrs->GetGUID(k, v); }
    HRESULT STDMETHODCALLTYPE GetStringLength(REFGUID k, UINT32* v) override { return m_attrs->GetStringLength(k, v); }
    HRESULT STDMETHODCALLTYPE GetString(REFGUID k, LPWSTR s, UINT32 c, UINT32* l) override { return m_attrs->GetString(k, s, c, l); }
    HRESULT STDMETHODCALLTYPE GetAllocatedString(REFGUID k, LPWSTR* s, UINT32* l) override { return m_attrs->GetAllocatedString(k, s, l); }
    HRESULT STDMETHODCALLTYPE GetBlobSize(REFGUID k, UINT32* l) override { return m_attrs->GetBlobSize(k, l); }
    HRESULT STDMETHODCALLTYPE GetBlob(REFGUID k, UINT8* b, UINT32 s, UINT32* l) override { return m_attrs->GetBlob(k, b, s, l); }
    HRESULT STDMETHODCALLTYPE GetAllocatedBlob(REFGUID k, UINT8** b, UINT32* l) override { return m_attrs->GetAllocatedBlob(k, b, l); }
    HRESULT STDMETHODCALLTYPE GetUnknown(REFGUID k, REFIID r, LPVOID* p) override { return m_attrs->GetUnknown(k, r, p); }
    HRESULT STDMETHODCALLTYPE SetItem(REFGUID k, REFPROPVARIANT v) override { return m_attrs->SetItem(k, v); }
    HRESULT STDMETHODCALLTYPE DeleteItem(REFGUID k) override { return m_attrs->DeleteItem(k); }
    HRESULT STDMETHODCALLTYPE DeleteAllItems() override { return m_attrs->DeleteAllItems(); }
    HRESULT STDMETHODCALLTYPE SetUINT32(REFGUID k, UINT32 v) override { return m_attrs->SetUINT32(k, v); }
    HRESULT STDMETHODCALLTYPE SetUINT64(REFGUID k, UINT64 v) override { return m_attrs->SetUINT64(k, v); }
    HRESULT STDMETHODCALLTYPE SetDouble(REFGUID k, double v) override { return m_attrs->SetDouble(k, v); }
    HRESULT STDMETHODCALLTYPE SetGUID(REFGUID k, REFGUID v) override { return m_attrs->SetGUID(k, v); }
    HRESULT STDMETHODCALLTYPE SetString(REFGUID k, LPCWSTR v) override { return m_attrs->SetString(k, v); }
    HRESULT STDMETHODCALLTYPE SetBlob(REFGUID k, const UINT8* b, UINT32 s) override { return m_attrs->SetBlob(k, b, s); }
    HRESULT STDMETHODCALLTYPE SetUnknown(REFGUID k, IUnknown* p) override { return m_attrs->SetUnknown(k, p); }
    HRESULT STDMETHODCALLTYPE LockStore() override { return m_attrs->LockStore(); }
    HRESULT STDMETHODCALLTYPE UnlockStore() override { return m_attrs->UnlockStore(); }
    HRESULT STDMETHODCALLTYPE GetCount(UINT32* c) override { return m_attrs->GetCount(c); }
    HRESULT STDMETHODCALLTYPE GetItemByIndex(UINT32 i, GUID* k, PROPVARIANT* v) override { return m_attrs->GetItemByIndex(i, k, v); }
    HRESULT STDMETHODCALLTYPE CopyAllItems(IMFAttributes* d) override { return m_attrs->CopyAllItems(d); }

private:
    void BuildDescriptors() {
        std::vector<IMFMediaType*> types(kNumMfResolutions, nullptr);
        DWORD count = 0;
        for (DWORD i = 0; i < kNumMfResolutions; ++i) {
            if (SUCCEEDED(CreateNv12MediaType(kMfResolutions[i].w, kMfResolutions[i].h, kMfResolutions[i].fps, &types[count]))) {
                count++;
            }
        }
        IMFStreamDescriptor* sd = nullptr;
        if (count > 0 && SUCCEEDED(MFCreateStreamDescriptor(0, count, types.data(), &sd))) {
            IMFMediaTypeHandler* handler = nullptr;
            if (SUCCEEDED(sd->GetMediaTypeHandler(&handler))) {
                handler->SetCurrentMediaType(types[0]);
                handler->Release();
            }
            if (SUCCEEDED(MFCreatePresentationDescriptor(1, &sd, &m_pd))) {
                m_pd->SelectStream(0);
            }
            m_stream = new CSamcamMfStream(this, sd);
            sd->Release();
        }
        for (DWORD i = 0; i < count; ++i) {
            if (types[i]) types[i]->Release();
        }
    }

    LONG m_ref;
    CRITICAL_SECTION m_cs{};
    IMFMediaEventQueue* m_eventQueue = nullptr;
    IMFAttributes* m_attrs = nullptr;
    IMFPresentationDescriptor* m_pd = nullptr;
    CSamcamMfStream* m_stream = nullptr;
    bool m_shutdown = false;
};

class CSamcamMfClassFactory final : public IClassFactory {
public:
    CSamcamMfClassFactory() : m_ref(1) { g_refCount.fetch_add(1); }
    ~CSamcamMfClassFactory() { g_refCount.fetch_sub(1); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IClassFactory) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return static_cast<ULONG>(InterlockedIncrement(&m_ref)); }
    ULONG STDMETHODCALLTYPE Release() override {
        LONG r = InterlockedDecrement(&m_ref);
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* outer, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* src = new CSamcamMfSource();
        HRESULT hr = src->QueryInterface(riid, ppv);
        src->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
        if (fLock) g_refCount.fetch_add(1); else g_refCount.fetch_sub(1);
        return S_OK;
    }
private:
    LONG m_ref;
};

LSTATUS SetRegSz(HKEY root, const std::wstring& key, const wchar_t* name, const std::wstring& val) {
    HKEY hKey = nullptr;
    LSTATUS st = RegCreateKeyExW(root, key.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS) return st;
    st = RegSetValueExW(hKey, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(val.c_str()),
                        static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
    return st;
}

} // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hinst;
        DisableThreadLibraryCalls(hinst);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (rclsid == CLSID_SamcamMfVirtualCameraSource) {
        auto* cf = new CSamcamMfClassFactory();
        HRESULT hr = cf->QueryInterface(riid, ppv);
        cf->Release();
        return hr;
    }
    *ppv = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() {
    return (g_refCount.load() == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(g_hInst, path, MAX_PATH);
    std::wstring base = std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + kMfClsidStr;
    LSTATUS st = SetRegSz(HKEY_LOCAL_MACHINE, base, nullptr, kFriendlyName);
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);
    st = SetRegSz(HKEY_LOCAL_MACHINE, base + L"\\InprocServer32", nullptr, path);
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);
    st = SetRegSz(HKEY_LOCAL_MACHINE, base + L"\\InprocServer32", L"ThreadingModel", L"Both");
    return HRESULT_FROM_WIN32(st);
}

STDAPI DllUnregisterServer() {
    std::wstring base = std::wstring(L"SOFTWARE\\Classes\\CLSID\\") + kMfClsidStr;
    RegDeleteTreeW(HKEY_LOCAL_MACHINE, base.c_str());
    return S_OK;
}
