#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <windows.h>
#include <objbase.h>
#include <olectl.h>
#include <initguid.h>
#include <dshow.h>
#include <dvdmedia.h>
#include <ks.h>
#include <ksmedia.h>
#include <timeapi.h>

#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>
#include <string>
#include <algorithm>

#include "../include/samcam_vcam_shm.h"

#pragma comment(lib, "strmiids.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "uuid.lib")
#pragma comment(lib, "winmm.lib")

// {7D8F3A1E-4C2B-4E91-9A62-8F03D4C1E201}
DEFINE_GUID(CLSID_SamcamVirtualCamera,
    0x7d8f3a1e, 0x4c2b, 0x4e91, 0x9a, 0x62, 0x8f, 0x03, 0xd4, 0xc1, 0xe2, 0x01);

#ifndef MEDIASUBTYPE_I420
DEFINE_GUID(MEDIASUBTYPE_I420,
    0x30323449, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);
#endif

namespace {

HINSTANCE g_hInstance = nullptr;
std::atomic<LONG> g_dllRefCount{0};

constexpr wchar_t kFriendlyName[] = L"SAMCAM Virtual Camera";
constexpr wchar_t kFilterClsidStr[] = L"{7D8F3A1E-4C2B-4E91-9A62-8F03D4C1E201}";
constexpr wchar_t kVideoCatClsidStr[] = L"{860BB310-5D01-11D0-BD3B-00A0C911CE86}";

struct FormatPreset {
    uint32_t width;
    uint32_t height;
    uint32_t fps;
    int fmt; // 0 = NV12, 1 = YUY2, 2 = RGB32, 3 = I420
};

// Advertise standard formats in priority order (NV12 first for OBS, then YUY2, I420, RGB32)
const FormatPreset kPresets[] = {
    // 1080p
    {1920, 1080, 30, 0},
    {1920, 1080, 30, 1},
    {1920, 1080, 30, 3},
    {1920, 1080, 30, 2},
    // 720p
    {1280, 720,  30, 0},
    {1280, 720,  30, 1},
    {1280, 720,  30, 3},
    {1280, 720,  30, 2},
    // 1440p
    {2560, 1440, 30, 0},
    {2560, 1440, 30, 1},
    {2560, 1440, 30, 2},
    // 4K
    {3840, 2160, 30, 0},
    {3840, 2160, 30, 1},
    {3840, 2160, 30, 2},
    // 480p
    {854,  480,  30, 0},
    {640,  480,  30, 0},
    {640,  480,  30, 1},
    {640,  480,  30, 2},
};
constexpr int kNumPresets = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));

uint32_t CalcFrameSize(uint32_t w, uint32_t h, int fmt) {
    if (fmt == 0 || fmt == 3) return w * h * 3 / 2; // NV12 / I420
    if (fmt == 1) return w * h * 2;                 // YUY2
    return w * h * 4;                               // RGB32
}

void FreeMediaTypeFields(AM_MEDIA_TYPE& mt) {
    if (mt.cbFormat != 0 && mt.pbFormat != nullptr) {
        CoTaskMemFree(mt.pbFormat);
        mt.cbFormat = 0;
        mt.pbFormat = nullptr;
    }
    if (mt.pUnk != nullptr) {
        mt.pUnk->Release();
        mt.pUnk = nullptr;
    }
}

void DeleteMediaTypePtr(AM_MEDIA_TYPE* pmt) {
    if (pmt) {
        FreeMediaTypeFields(*pmt);
        CoTaskMemFree(pmt);
    }
}

HRESULT CopyMediaTypeData(AM_MEDIA_TYPE* dst, const AM_MEDIA_TYPE* src) {
    if (!dst || !src) return E_POINTER;
    *dst = *src;
    if (src->cbFormat && src->pbFormat) {
        dst->pbFormat = static_cast<BYTE*>(CoTaskMemAlloc(src->cbFormat));
        if (!dst->pbFormat) {
            dst->cbFormat = 0;
            return E_OUTOFMEMORY;
        }
        std::memcpy(dst->pbFormat, src->pbFormat, src->cbFormat);
    } else {
        dst->cbFormat = 0;
        dst->pbFormat = nullptr;
    }
    if (dst->pUnk) dst->pUnk->AddRef();
    return S_OK;
}

HRESULT BuildPresetMediaType(const FormatPreset& preset, AM_MEDIA_TYPE* pmt) {
    if (!pmt) return E_POINTER;
    std::memset(pmt, 0, sizeof(AM_MEDIA_TYPE));

    VIDEOINFOHEADER* vih = static_cast<VIDEOINFOHEADER*>(CoTaskMemAlloc(sizeof(VIDEOINFOHEADER)));
    if (!vih) return E_OUTOFMEMORY;
    std::memset(vih, 0, sizeof(VIDEOINFOHEADER));

    const uint32_t sampleSize = CalcFrameSize(preset.width, preset.height, preset.fmt);
    const REFERENCE_TIME frameTime = 10000000LL / static_cast<REFERENCE_TIME>(preset.fps);

    vih->rcSource = {0, 0, static_cast<LONG>(preset.width), static_cast<LONG>(preset.height)};
    vih->rcTarget = {0, 0, static_cast<LONG>(preset.width), static_cast<LONG>(preset.height)};
    vih->dwBitRate = static_cast<DWORD>(static_cast<uint64_t>(sampleSize) * 8ULL * preset.fps);
    vih->AvgTimePerFrame = frameTime;

    BITMAPINFOHEADER& bmi = vih->bmiHeader;
    bmi.biSize = sizeof(BITMAPINFOHEADER);
    bmi.biWidth = static_cast<LONG>(preset.width);
    bmi.biHeight = static_cast<LONG>(preset.height);
    bmi.biPlanes = 1;
    bmi.biSizeImage = sampleSize;

    pmt->majortype = MEDIATYPE_Video;
    pmt->bFixedSizeSamples = TRUE;
    pmt->bTemporalCompression = FALSE;
    pmt->lSampleSize = sampleSize;
    pmt->formattype = FORMAT_VideoInfo;
    pmt->cbFormat = sizeof(VIDEOINFOHEADER);
    pmt->pbFormat = reinterpret_cast<BYTE*>(vih);

    if (preset.fmt == 0) {
        pmt->subtype = MEDIASUBTYPE_NV12;
        bmi.biBitCount = 12;
        bmi.biCompression = MAKEFOURCC('N', 'V', '1', '2');
    } else if (preset.fmt == 3) {
        pmt->subtype = MEDIASUBTYPE_I420;
        bmi.biBitCount = 12;
        bmi.biCompression = MAKEFOURCC('I', '4', '2', '0');
    } else if (preset.fmt == 1) {
        pmt->subtype = MEDIASUBTYPE_YUY2;
        bmi.biBitCount = 16;
        bmi.biCompression = MAKEFOURCC('Y', 'U', 'Y', '2');
    } else {
        pmt->subtype = MEDIASUBTYPE_RGB32;
        bmi.biBitCount = 32;
        bmi.biCompression = BI_RGB;
    }
    return S_OK;
}

bool ValidateMediaType(const AM_MEDIA_TYPE* pmt, FormatPreset* outPreset = nullptr) {
    if (!pmt) return false;
    if (pmt->majortype != MEDIATYPE_Video) return false;
    if (pmt->formattype != FORMAT_VideoInfo || pmt->cbFormat < sizeof(VIDEOINFOHEADER) || !pmt->pbFormat) {
        return false;
    }
    const VIDEOINFOHEADER* vih = reinterpret_cast<const VIDEOINFOHEADER*>(pmt->pbFormat);
    uint32_t w = static_cast<uint32_t>(vih->bmiHeader.biWidth);
    int rawH = vih->bmiHeader.biHeight;
    uint32_t h = static_cast<uint32_t>(rawH < 0 ? -rawH : rawH);
    if (w < 160 || h < 120 || w > samcam::SHM_MAX_WIDTH || h > samcam::SHM_MAX_HEIGHT) return false;

    int fmt = -1;
    if (pmt->subtype == MEDIASUBTYPE_NV12) fmt = 0;
    else if (pmt->subtype == MEDIASUBTYPE_YUY2) fmt = 1;
    else if (pmt->subtype == MEDIASUBTYPE_RGB32) fmt = 2;
    else if (pmt->subtype == MEDIASUBTYPE_I420 || pmt->subtype == MEDIASUBTYPE_IYUV) fmt = 3;
    else return false;

    uint32_t fps = 30;
    if (vih->AvgTimePerFrame > 0) {
        fps = static_cast<uint32_t>(10000000LL / vih->AvgTimePerFrame);
        if (fps < 1) fps = 1;
        if (fps > 120) fps = 120;
    }
    if (outPreset) {
        outPreset->width = w;
        outPreset->height = h;
        outPreset->fps = fps;
        outPreset->fmt = fmt;
    }
    return true;
}

class CSamcamFilter;
class CSamcamPin;

// --- IEnumMediaTypes ---
class CSamcamEnumMediaTypes final : public IEnumMediaTypes {
public:
    explicit CSamcamEnumMediaTypes(int pos = 0) : m_ref(1), m_pos(pos) {
        g_dllRefCount.fetch_add(1);
    }
    ~CSamcamEnumMediaTypes() {
        g_dllRefCount.fetch_sub(1);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumMediaTypes) {
            *ppv = static_cast<IEnumMediaTypes*>(this);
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

    HRESULT STDMETHODCALLTYPE Next(ULONG cMediaTypes, AM_MEDIA_TYPE** ppMediaTypes, ULONG* pcFetched) override {
        if (!ppMediaTypes) return E_POINTER;
        if (cMediaTypes > 1 && !pcFetched) return E_INVALIDARG;
        ULONG fetched = 0;
        while (fetched < cMediaTypes && m_pos < kNumPresets) {
            AM_MEDIA_TYPE* pmt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
            if (!pmt) break;
            if (FAILED(BuildPresetMediaType(kPresets[m_pos], pmt))) {
                CoTaskMemFree(pmt);
                break;
            }
            ppMediaTypes[fetched++] = pmt;
            m_pos++;
        }
        if (pcFetched) *pcFetched = fetched;
        return (fetched == cMediaTypes) ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG cMediaTypes) override {
        m_pos = std::min(kNumPresets, m_pos + static_cast<int>(cMediaTypes));
        return (m_pos < kNumPresets) ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        m_pos = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumMediaTypes** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CSamcamEnumMediaTypes(m_pos);
        return *ppEnum ? S_OK : E_OUTOFMEMORY;
    }

private:
    LONG m_ref;
    int m_pos;
};

// --- IEnumPins ---
class CSamcamEnumPins final : public IEnumPins {
public:
    CSamcamEnumPins(IPin* pin, int pos = 0) : m_ref(1), m_pin(pin), m_pos(pos) {
        if (m_pin) m_pin->AddRef();
        g_dllRefCount.fetch_add(1);
    }
    ~CSamcamEnumPins() {
        if (m_pin) m_pin->Release();
        g_dllRefCount.fetch_sub(1);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IEnumPins) {
            *ppv = static_cast<IEnumPins*>(this);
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

    HRESULT STDMETHODCALLTYPE Next(ULONG cPins, IPin** ppPins, ULONG* pcFetched) override {
        if (!ppPins) return E_POINTER;
        if (cPins > 1 && !pcFetched) return E_INVALIDARG;
        ULONG fetched = 0;
        if (m_pos == 0 && cPins >= 1 && m_pin) {
            m_pin->AddRef();
            ppPins[0] = m_pin;
            fetched = 1;
            m_pos = 1;
        }
        if (pcFetched) *pcFetched = fetched;
        return (fetched == cPins) ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Skip(ULONG cPins) override {
        m_pos = (m_pos + cPins >= 1) ? 1 : 0;
        return (m_pos < 1) ? S_OK : S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Reset() override {
        m_pos = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IEnumPins** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CSamcamEnumPins(m_pin, m_pos);
        return *ppEnum ? S_OK : E_OUTOFMEMORY;
    }

private:
    LONG m_ref;
    IPin* m_pin;
    int m_pos;
};

// --- Output Pin ---
class CSamcamPin final :
    public IPin,
    public IAMStreamConfig,
    public IKsPropertySet,
    public IAMPushSource,
    public IQualityControl {
public:
    explicit CSamcamPin(IBaseFilter* parentFilter)
        : m_parent(parentFilter) {
        InitializeCriticalSection(&m_cs);
        BuildPresetMediaType(kPresets[0], &m_preferredMt);
        std::memset(&m_connectedMt, 0, sizeof(m_connectedMt));
    }

    ~CSamcamPin() {
        StopStreaming();
        DisconnectInternal();
        FreeMediaTypeFields(m_preferredMt);
        DeleteCriticalSection(&m_cs);
    }

    // Delegate lifetime to parent filter (standard COM aggregation/subobject pattern)
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IPin) {
            *ppv = static_cast<IPin*>(this);
        } else if (riid == IID_IAMStreamConfig) {
            *ppv = static_cast<IAMStreamConfig*>(this);
        } else if (riid == IID_IKsPropertySet) {
            *ppv = static_cast<IKsPropertySet*>(this);
        } else if (riid == IID_IAMPushSource) {
            *ppv = static_cast<IAMPushSource*>(this);
        } else if (riid == IID_IAMLatency) {
            *ppv = static_cast<IAMLatency*>(this);
        } else if (riid == IID_IQualityControl) {
            *ppv = static_cast<IQualityControl*>(this);
        } else {
            *ppv = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return m_parent->AddRef(); }
    ULONG STDMETHODCALLTYPE Release() override { return m_parent->Release(); }

    // --- IPin ---
    HRESULT STDMETHODCALLTYPE Connect(IPin* pReceivePin, const AM_MEDIA_TYPE* pmt) override {
        if (!pReceivePin) return E_POINTER;
        EnterCriticalSection(&m_cs);
        if (m_connectedPin) {
            LeaveCriticalSection(&m_cs);
            return VFW_E_ALREADY_CONNECTED;
        }

        AM_MEDIA_TYPE tryMt;
        std::memset(&tryMt, 0, sizeof(tryMt));
        HRESULT hr = E_FAIL;

        if (pmt) {
            if (!ValidateMediaType(pmt)) {
                LeaveCriticalSection(&m_cs);
                return VFW_E_TYPE_NOT_ACCEPTED;
            }
            CopyMediaTypeData(&tryMt, pmt);
            hr = AttemptConnection(pReceivePin, &tryMt);
            FreeMediaTypeFields(tryMt);
        } else {
            // Try preferred format first, then presets
            CopyMediaTypeData(&tryMt, &m_preferredMt);
            hr = AttemptConnection(pReceivePin, &tryMt);
            FreeMediaTypeFields(tryMt);

            for (int i = 0; FAILED(hr) && i < kNumPresets; ++i) {
                std::memset(&tryMt, 0, sizeof(tryMt));
                if (SUCCEEDED(BuildPresetMediaType(kPresets[i], &tryMt))) {
                    hr = AttemptConnection(pReceivePin, &tryMt);
                    FreeMediaTypeFields(tryMt);
                }
            }
        }

        LeaveCriticalSection(&m_cs);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE ReceiveConnection(IPin*, const AM_MEDIA_TYPE*) override {
        return E_UNEXPECTED; // Output pin
    }

    HRESULT STDMETHODCALLTYPE Disconnect() override {
        EnterCriticalSection(&m_cs);
        if (!m_connectedPin) {
            LeaveCriticalSection(&m_cs);
            return S_FALSE;
        }
        StopStreaming();
        DisconnectInternal();
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ConnectedTo(IPin** pPin) override {
        if (!pPin) return E_POINTER;
        EnterCriticalSection(&m_cs);
        *pPin = m_connectedPin;
        if (*pPin) {
            (*pPin)->AddRef();
            LeaveCriticalSection(&m_cs);
            return S_OK;
        }
        LeaveCriticalSection(&m_cs);
        return VFW_E_NOT_CONNECTED;
    }

    HRESULT STDMETHODCALLTYPE ConnectionMediaType(AM_MEDIA_TYPE* pmt) override {
        if (!pmt) return E_POINTER;
        EnterCriticalSection(&m_cs);
        if (!m_connectedPin) {
            LeaveCriticalSection(&m_cs);
            return VFW_E_NOT_CONNECTED;
        }
        HRESULT hr = CopyMediaTypeData(pmt, &m_connectedMt);
        LeaveCriticalSection(&m_cs);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE QueryPinInfo(PIN_INFO* pInfo) override {
        if (!pInfo) return E_POINTER;
        pInfo->pFilter = m_parent;
        if (m_parent) m_parent->AddRef();
        pInfo->dir = PINDIR_OUTPUT;
        wcscpy_s(pInfo->achName, L"Capture");
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryDirection(PIN_DIRECTION* pPinDir) override {
        if (!pPinDir) return E_POINTER;
        *pPinDir = PINDIR_OUTPUT;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryId(LPWSTR* Id) override {
        if (!Id) return E_POINTER;
        const wchar_t* name = L"Capture";
        size_t bytes = (wcslen(name) + 1) * sizeof(wchar_t);
        *Id = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        if (!*Id) return E_OUTOFMEMORY;
        std::memcpy(*Id, name, bytes);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE QueryAccept(const AM_MEDIA_TYPE* pmt) override {
        return ValidateMediaType(pmt) ? S_OK : S_FALSE;
    }

    HRESULT STDMETHODCALLTYPE EnumMediaTypes(IEnumMediaTypes** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CSamcamEnumMediaTypes(0);
        return *ppEnum ? S_OK : E_OUTOFMEMORY;
    }

    HRESULT STDMETHODCALLTYPE QueryInternalConnections(IPin**, ULONG*) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE EndOfStream() override { return E_UNEXPECTED; }
    HRESULT STDMETHODCALLTYPE BeginFlush() override { return E_UNEXPECTED; }
    HRESULT STDMETHODCALLTYPE EndFlush() override { return E_UNEXPECTED; }
    HRESULT STDMETHODCALLTYPE NewSegment(REFERENCE_TIME, REFERENCE_TIME, double) override { return S_OK; }

    // --- IAMStreamConfig ---
    HRESULT STDMETHODCALLTYPE SetFormat(AM_MEDIA_TYPE* pmt) override {
        if (!pmt) return E_POINTER;
        if (!ValidateMediaType(pmt)) return VFW_E_INVALIDMEDIATYPE;
        EnterCriticalSection(&m_cs);
        if (m_streaming.load()) {
            LeaveCriticalSection(&m_cs);
            return VFW_E_NOT_STOPPED;
        }
        FreeMediaTypeFields(m_preferredMt);
        HRESULT hr = CopyMediaTypeData(&m_preferredMt, pmt);
        LeaveCriticalSection(&m_cs);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE GetFormat(AM_MEDIA_TYPE** ppmt) override {
        if (!ppmt) return E_POINTER;
        EnterCriticalSection(&m_cs);
        *ppmt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
        if (!*ppmt) {
            LeaveCriticalSection(&m_cs);
            return E_OUTOFMEMORY;
        }
        const AM_MEDIA_TYPE* src = m_connectedPin ? &m_connectedMt : &m_preferredMt;
        HRESULT hr = CopyMediaTypeData(*ppmt, src);
        if (FAILED(hr)) {
            CoTaskMemFree(*ppmt);
            *ppmt = nullptr;
        }
        LeaveCriticalSection(&m_cs);
        return hr;
    }

    HRESULT STDMETHODCALLTYPE GetNumberOfCapabilities(int* piCount, int* piSize) override {
        if (!piCount || !piSize) return E_POINTER;
        *piCount = kNumPresets;
        *piSize = sizeof(VIDEO_STREAM_CONFIG_CAPS);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetStreamCaps(int iIndex, AM_MEDIA_TYPE** ppmt, BYTE* pSCC) override {
        if (iIndex < 0 || iIndex >= kNumPresets) return S_FALSE;
        if (!ppmt || !pSCC) return E_POINTER;

        *ppmt = static_cast<AM_MEDIA_TYPE*>(CoTaskMemAlloc(sizeof(AM_MEDIA_TYPE)));
        if (!*ppmt) return E_OUTOFMEMORY;

        const FormatPreset& p = kPresets[iIndex];
        HRESULT hr = BuildPresetMediaType(p, *ppmt);
        if (FAILED(hr)) {
            CoTaskMemFree(*ppmt);
            *ppmt = nullptr;
            return hr;
        }

        VIDEO_STREAM_CONFIG_CAPS* caps = reinterpret_cast<VIDEO_STREAM_CONFIG_CAPS*>(pSCC);
        std::memset(caps, 0, sizeof(VIDEO_STREAM_CONFIG_CAPS));
        caps->guid = FORMAT_VideoInfo;
        caps->VideoStandard = AnalogVideo_None;
        caps->InputSize.cx = static_cast<LONG>(p.width);
        caps->InputSize.cy = static_cast<LONG>(p.height);
        caps->MinCroppingSize = caps->InputSize;
        caps->MaxCroppingSize = caps->InputSize;
        caps->CropGranularityX = 1;
        caps->CropGranularityY = 1;
        caps->CropAlignX = 1;
        caps->CropAlignY = 1;
        caps->MinOutputSize = caps->InputSize;
        caps->MaxOutputSize = caps->InputSize;
        caps->OutputGranularityX = 1;
        caps->OutputGranularityY = 1;
        caps->StretchTapsX = 0;
        caps->StretchTapsY = 0;
        caps->ShrinkTapsX = 0;
        caps->ShrinkTapsY = 0;
        caps->MinFrameInterval = 10000000LL / 60;
        caps->MaxFrameInterval = 10000000LL / 15;
        caps->MinBitsPerSecond = static_cast<LONG>(CalcFrameSize(p.width, p.height, p.fmt) * 8 * 15);
        caps->MaxBitsPerSecond = static_cast<LONG>(std::min<uint64_t>(0x7FFFFFFFULL, static_cast<uint64_t>(CalcFrameSize(p.width, p.height, p.fmt)) * 8ULL * 60ULL));
        return S_OK;
    }

    // --- IKsPropertySet ---
    HRESULT STDMETHODCALLTYPE Set(REFGUID, DWORD, LPVOID, DWORD, LPVOID, DWORD) override {
        return E_NOTIMPL;
    }

    HRESULT STDMETHODCALLTYPE Get(REFGUID guidPropSet, DWORD dwPropID, LPVOID, DWORD, LPVOID pPropData, DWORD cbPropData, DWORD* pcbReturned) override {
        if (guidPropSet == AMPROPSETID_Pin && dwPropID == AMPROPERTY_PIN_CATEGORY) {
            if (pcbReturned) *pcbReturned = sizeof(GUID);
            if (!pPropData) return S_OK;
            if (cbPropData < sizeof(GUID)) return E_UNEXPECTED;
            *reinterpret_cast<GUID*>(pPropData) = PIN_CATEGORY_CAPTURE;
            return S_OK;
        }
        return E_PROP_SET_UNSUPPORTED;
    }

    HRESULT STDMETHODCALLTYPE QuerySupported(REFGUID guidPropSet, DWORD dwPropID, DWORD* pTypeSupport) override {
        if (guidPropSet == AMPROPSETID_Pin && dwPropID == AMPROPERTY_PIN_CATEGORY) {
            if (pTypeSupport) *pTypeSupport = KSPROPERTY_SUPPORT_GET;
            return S_OK;
        }
        return E_PROP_SET_UNSUPPORTED;
    }

    // --- IAMPushSource / IAMLatency ---
    HRESULT STDMETHODCALLTYPE GetLatency(REFERENCE_TIME* prtLatency) override {
        if (!prtLatency) return E_POINTER;
        *prtLatency = 10000000LL / 30;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetPushSourceFlags(ULONG* pFlags) override {
        if (!pFlags) return E_POINTER;
        *pFlags = 0; // Live push source synced to clock
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetPushSourceFlags(ULONG) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE SetStreamOffset(REFERENCE_TIME) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetStreamOffset(REFERENCE_TIME* prtOffset) override {
        if (!prtOffset) return E_POINTER;
        *prtOffset = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetMaxStreamOffset(REFERENCE_TIME* prtMaxOffset) override {
        if (!prtMaxOffset) return E_POINTER;
        *prtMaxOffset = 0;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetMaxStreamOffset(REFERENCE_TIME) override { return E_NOTIMPL; }

    // --- IQualityControl ---
    HRESULT STDMETHODCALLTYPE Notify(IBaseFilter*, Quality) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE SetSink(IQualityControl*) override { return S_OK; }

    // --- Streaming lifecycle called by Filter ---
    HRESULT StartStreaming() {
        EnterCriticalSection(&m_cs);
        if (!m_connectedPin || !m_allocator || !m_memInput) {
            LeaveCriticalSection(&m_cs);
            return S_OK; // Connected later or unconnected pin
        }
        if (m_streaming.load()) {
            LeaveCriticalSection(&m_cs);
            return S_OK;
        }
        HRESULT hr = m_allocator->Commit();
        if (FAILED(hr)) {
            LeaveCriticalSection(&m_cs);
            return hr;
        }
        m_stopRequested.store(false);
        m_streaming.store(true);
        m_thread = CreateThread(nullptr, 0, &CSamcamPin::StreamThreadProc, this, 0, nullptr);
        if (!m_thread) {
            m_streaming.store(false);
            m_allocator->Decommit();
            LeaveCriticalSection(&m_cs);
            return E_FAIL;
        }
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }

    void StopStreaming() {
        HANDLE hThread = nullptr;
        EnterCriticalSection(&m_cs);
        if (m_streaming.load()) {
            m_stopRequested.store(true);
            hThread = m_thread;
            m_thread = nullptr;
        }
        LeaveCriticalSection(&m_cs);

        if (hThread) {
            WaitForSingleObject(hThread, 3000);
            CloseHandle(hThread);
        }

        EnterCriticalSection(&m_cs);
        m_streaming.store(false);
        if (m_allocator) {
            m_allocator->Decommit();
        }
        LeaveCriticalSection(&m_cs);
    }

private:
    HRESULT AttemptConnection(IPin* pReceivePin, const AM_MEDIA_TYPE* pmt) {
        FormatPreset preset{};
        if (!ValidateMediaType(pmt, &preset)) return VFW_E_TYPE_NOT_ACCEPTED;

        IMemInputPin* pMemInput = nullptr;
        HRESULT hr = pReceivePin->QueryInterface(IID_IMemInputPin, reinterpret_cast<void**>(&pMemInput));
        if (FAILED(hr) || !pMemInput) return VFW_E_NO_TRANSPORT;

        hr = pReceivePin->ReceiveConnection(this, pmt);
        if (FAILED(hr)) {
            pMemInput->Release();
            return hr;
        }

        IMemAllocator* pAlloc = nullptr;
        hr = pMemInput->GetAllocator(&pAlloc);
        if (FAILED(hr) || !pAlloc) {
            hr = CoCreateInstance(CLSID_MemoryAllocator, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_IMemAllocator, reinterpret_cast<void**>(&pAlloc));
            if (FAILED(hr) || !pAlloc) {
                pReceivePin->Disconnect();
                pMemInput->Release();
                return hr;
            }
        }

        ALLOCATOR_PROPERTIES req{}, actual{};
        pMemInput->GetAllocatorRequirements(&req);
        const uint32_t frameBytes = CalcFrameSize(preset.width, preset.height, preset.fmt);
        if (req.cBuffers < 3) req.cBuffers = 3;
        if (req.cbBuffer < static_cast<LONG>(frameBytes)) req.cbBuffer = static_cast<LONG>(frameBytes);
        if (req.cbAlign < 1) req.cbAlign = 1;

        hr = pAlloc->SetProperties(&req, &actual);
        if (SUCCEEDED(hr)) {
            hr = pMemInput->NotifyAllocator(pAlloc, FALSE);
        }
        if (FAILED(hr)) {
            pAlloc->Release();
            pReceivePin->Disconnect();
            pMemInput->Release();
            return hr;
        }

        m_connectedPin = pReceivePin;
        m_connectedPin->AddRef();
        m_memInput = pMemInput;
        m_allocator = pAlloc;
        m_activePreset = preset;
        FreeMediaTypeFields(m_connectedMt);
        CopyMediaTypeData(&m_connectedMt, pmt);
        return S_OK;
    }

    void DisconnectInternal() {
        if (m_allocator) {
            m_allocator->Decommit();
            m_allocator->Release();
            m_allocator = nullptr;
        }
        if (m_memInput) {
            m_memInput->Release();
            m_memInput = nullptr;
        }
        if (m_connectedPin) {
            m_connectedPin->Release();
            m_connectedPin = nullptr;
        }
        FreeMediaTypeFields(m_connectedMt);
    }

    static DWORD WINAPI StreamThreadProc(LPVOID param) {
        static_cast<CSamcamPin*>(param)->StreamLoop();
        return 0;
    }

    void StreamLoop() {
        timeBeginPeriod(1);

        const uint32_t dw = m_activePreset.width;
        const uint32_t dh = m_activePreset.height;
        const int targetFmt = m_activePreset.fmt;
        const uint32_t fps = m_activePreset.fps > 0 ? m_activePreset.fps : 30;
        const uint32_t targetBytes = CalcFrameSize(dw, dh, targetFmt);
        const REFERENCE_TIME frameDuration100ns = 10000000LL / static_cast<REFERENCE_TIME>(fps);

        std::vector<uint8_t> scratchBGRA;
        std::vector<uint8_t> cachedTargetFrame(targetBytes);
        std::vector<uint8_t> standbyBGRA;
        bool hasCachedFrame = false;
        int64_t lastReadSeq = -1;

        HANDLE hShm = nullptr;
        const void* shmView = nullptr;
        uint64_t lastShmCheckMs = 0;

        LARGE_INTEGER qpcFreq{}, qpcStart{};
        QueryPerformanceFrequency(&qpcFreq);
        QueryPerformanceCounter(&qpcStart);

        uint64_t frameIndex = 0;

        while (!m_stopRequested.load()) {
            const uint64_t nowMs = GetTickCount64();

            // Open or lazily retry shared memory mapping
            if (!shmView && (nowMs - lastShmCheckMs >= 250 || lastShmCheckMs == 0)) {
                lastShmCheckMs = nowMs;
                hShm = OpenFileMappingW(FILE_MAP_READ, FALSE, samcam::SHM_NAME);
                if (hShm) {
                    shmView = MapViewOfFile(hShm, FILE_MAP_READ, 0, 0, samcam::SHM_TOTAL_SIZE);
                    if (!shmView) {
                        CloseHandle(hShm);
                        hShm = nullptr;
                    }
                }
            }

            IMediaSample* pSample = nullptr;
            HRESULT hr = m_allocator->GetBuffer(&pSample, nullptr, nullptr, 0);
            if (FAILED(hr) || !pSample) {
                if (m_stopRequested.load()) break;
                Sleep(2);
                continue;
            }

            BYTE* dstBuf = nullptr;
            long dstCapacity = pSample->GetSize();
            if (SUCCEEDED(pSample->GetPointer(&dstBuf)) && dstBuf && dstCapacity >= static_cast<long>(targetBytes)) {
                bool gotLiveFrame = false;

                if (shmView) {
                    const auto* hdr = reinterpret_cast<const samcam::SamcamShmHeader*>(shmView);
                    if (hdr->magic == samcam::SHM_MAGIC && hdr->version == samcam::SHM_VERSION) {
                        uint32_t curActive = hdr->active;
                        uint64_t curHb = hdr->heartbeat_ms;
                        bool curAlive = (nowMs >= curHb) ? ((nowMs - curHb) < 6000) : true;
                        if (curActive != 1 || !curAlive) {
                            hasCachedFrame = false;
                            lastReadSeq = -1;
                        } else {
                            for (int attempt = 0; attempt < 16; ++attempt) {
                                int64_t seq1 = hdr->frame_seq;
                                if (seq1 & 1LL) {
                                    Sleep(0);
                                    continue;
                                }
                                if (hasCachedFrame && seq1 == lastReadSeq) {
                                    std::memcpy(dstBuf, cachedTargetFrame.data(), targetBytes);
                                    gotLiveFrame = true;
                                    break;
                                }
                                uint32_t active = hdr->active;
                                uint32_t sw = hdr->width;
                                uint32_t sh = hdr->height;
                                uint32_t sfmt = hdr->pixel_format;
                                uint32_t slot = hdr->active_slot;
                                uint64_t hb = hdr->heartbeat_ms;
                                bool producerAlive = (nowMs >= hb) ? ((nowMs - hb) < 6000) : true;

                                if (active != 1 || !producerAlive) {
                                    hasCachedFrame = false;
                                    lastReadSeq = -1;
                                    break;
                                }
                                if (sw > 0 && sh > 0 && sw <= samcam::SHM_MAX_WIDTH && sh <= samcam::SHM_MAX_HEIGHT) {
                                    const uint8_t* srcSlot = samcam::GetSlotPtrConst(shmView, slot);
                                    if (sfmt == samcam::SAMCAM_FMT_BGRA32) {
                                        size_t bytes = static_cast<size_t>(sw) * sh * 4u;
                                        scratchBGRA.resize(bytes);
                                        std::memcpy(scratchBGRA.data(), srcSlot, bytes);
                                        MemoryBarrier();
                                        int64_t seq2 = hdr->frame_seq;
                                        if (seq1 == seq2) {
                                            samcam::ConvertBGRA32ToTarget(
                                                scratchBGRA.data(), sw, sh, cachedTargetFrame.data(), dw, dh, targetFmt);
                                            hasCachedFrame = true;
                                            lastReadSeq = seq1;
                                            std::memcpy(dstBuf, cachedTargetFrame.data(), targetBytes);
                                            gotLiveFrame = true;
                                            break;
                                        }
                                    } else if (sfmt == samcam::SAMCAM_FMT_NV12 && sw == dw && sh == dh && targetFmt == 0) {
                                        std::memcpy(cachedTargetFrame.data(), srcSlot, targetBytes);
                                        MemoryBarrier();
                                        int64_t seq2 = hdr->frame_seq;
                                        if (seq1 == seq2) {
                                            hasCachedFrame = true;
                                            lastReadSeq = seq1;
                                            std::memcpy(dstBuf, cachedTargetFrame.data(), targetBytes);
                                            gotLiveFrame = true;
                                            break;
                                        }
                                    }
                                }
                                Sleep(0);
                            }
                            if (!gotLiveFrame && hasCachedFrame) {
                                std::memcpy(dstBuf, cachedTargetFrame.data(), targetBytes);
                                gotLiveFrame = true;
                            }
                        }
                    }
                } else {
                    hasCachedFrame = false;
                    lastReadSeq = -1;
                }

                if (!gotLiveFrame) {
                    // Render low-res standby buffer and convert to target format
                    const uint32_t sw = 640, sh = 360;
                    standbyBGRA.resize(static_cast<size_t>(sw) * sh * 4u);
                    samcam::RenderStandbyBGRA32(standbyBGRA.data(), sw, sh, nowMs);
                    samcam::ConvertBGRA32ToTarget(standbyBGRA.data(), sw, sh, dstBuf, dw, dh, targetFmt);
                }

                pSample->SetActualDataLength(static_cast<long>(targetBytes));
                pSample->SetSyncPoint(TRUE);
                pSample->SetDiscontinuity(frameIndex == 0 ? TRUE : FALSE);

                REFERENCE_TIME rtStart = static_cast<REFERENCE_TIME>(frameIndex) * frameDuration100ns;
                REFERENCE_TIME rtStop = rtStart + frameDuration100ns;
                pSample->SetTime(&rtStart, &rtStop);

                hr = m_memInput->Receive(pSample);
                if (FAILED(hr)) {
                    pSample->Release();
                    break;
                }
            }
            pSample->Release();
            frameIndex++;

            // Precise target frame pacing
            double targetElapsedSec = static_cast<double>(frameIndex) / static_cast<double>(fps);
            LARGE_INTEGER qpcNow{};
            QueryPerformanceCounter(&qpcNow);
            double actualElapsedSec = static_cast<double>(qpcNow.QuadPart - qpcStart.QuadPart) / static_cast<double>(qpcFreq.QuadPart);
            double sleepMs = (targetElapsedSec - actualElapsedSec) * 1000.0;
            if (sleepMs > 1.5 && !m_stopRequested.load()) {
                Sleep(static_cast<DWORD>(sleepMs - 0.5));
            }
            while (!m_stopRequested.load()) {
                QueryPerformanceCounter(&qpcNow);
                actualElapsedSec = static_cast<double>(qpcNow.QuadPart - qpcStart.QuadPart) / static_cast<double>(qpcFreq.QuadPart);
                if (actualElapsedSec >= targetElapsedSec) break;
                YieldProcessor();
            }
        }

        if (shmView) UnmapViewOfFile(shmView);
        if (hShm) CloseHandle(hShm);
        timeEndPeriod(1);
    }

    IBaseFilter* m_parent;
    CRITICAL_SECTION m_cs{};
    IPin* m_connectedPin = nullptr;
    IMemInputPin* m_memInput = nullptr;
    IMemAllocator* m_allocator = nullptr;
    AM_MEDIA_TYPE m_preferredMt{};
    AM_MEDIA_TYPE m_connectedMt{};
    FormatPreset m_activePreset{1920, 1080, 30, 0};

    HANDLE m_thread = nullptr;
    std::atomic<bool> m_streaming{false};
    std::atomic<bool> m_stopRequested{false};
};

// --- BaseFilter ---
class CSamcamFilter final :
    public IBaseFilter,
    public IAMFilterMiscFlags {
public:
    CSamcamFilter() : m_ref(1), m_state(State_Stopped), m_pin(this) {
        InitializeCriticalSection(&m_cs);
        g_dllRefCount.fetch_add(1);
    }
    ~CSamcamFilter() {
        m_pin.StopStreaming();
        if (m_clock) m_clock->Release();
        DeleteCriticalSection(&m_cs);
        g_dllRefCount.fetch_sub(1);
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IPersist || riid == IID_IMediaFilter || riid == IID_IBaseFilter) {
            *ppv = static_cast<IBaseFilter*>(this);
        } else if (riid == IID_IAMFilterMiscFlags) {
            *ppv = static_cast<IAMFilterMiscFlags*>(this);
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

    // IPersist
    HRESULT STDMETHODCALLTYPE GetClassID(CLSID* pClassID) override {
        if (!pClassID) return E_POINTER;
        *pClassID = CLSID_SamcamVirtualCamera;
        return S_OK;
    }

    // IMediaFilter
    HRESULT STDMETHODCALLTYPE Stop() override {
        EnterCriticalSection(&m_cs);
        m_pin.StopStreaming();
        m_state = State_Stopped;
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Pause() override {
        EnterCriticalSection(&m_cs);
        m_state = State_Paused;
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Run(REFERENCE_TIME) override {
        EnterCriticalSection(&m_cs);
        m_state = State_Running;
        HRESULT hr = m_pin.StartStreaming();
        LeaveCriticalSection(&m_cs);
        return hr;
    }
    HRESULT STDMETHODCALLTYPE GetState(DWORD, FILTER_STATE* State) override {
        if (!State) return E_POINTER;
        EnterCriticalSection(&m_cs);
        *State = m_state;
        LeaveCriticalSection(&m_cs);
        return (m_state == State_Paused) ? VFW_S_CANT_CUE : S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSyncSource(IReferenceClock* pClock) override {
        EnterCriticalSection(&m_cs);
        if (m_clock) m_clock->Release();
        m_clock = pClock;
        if (m_clock) m_clock->AddRef();
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetSyncSource(IReferenceClock** pClock) override {
        if (!pClock) return E_POINTER;
        EnterCriticalSection(&m_cs);
        *pClock = m_clock;
        if (*pClock) (*pClock)->AddRef();
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }

    // IBaseFilter
    HRESULT STDMETHODCALLTYPE EnumPins(IEnumPins** ppEnum) override {
        if (!ppEnum) return E_POINTER;
        *ppEnum = new CSamcamEnumPins(&m_pin, 0);
        return *ppEnum ? S_OK : E_OUTOFMEMORY;
    }
    HRESULT STDMETHODCALLTYPE FindPin(LPCWSTR Id, IPin** ppPin) override {
        if (!ppPin) return E_POINTER;
        if (Id && wcscmp(Id, L"Capture") == 0) {
            *ppPin = &m_pin;
            m_pin.AddRef();
            return S_OK;
        }
        *ppPin = nullptr;
        return VFW_E_NOT_FOUND;
    }
    HRESULT STDMETHODCALLTYPE QueryFilterInfo(FILTER_INFO* pInfo) override {
        if (!pInfo) return E_POINTER;
        wcscpy_s(pInfo->achName, m_name);
        pInfo->pGraph = m_graph;
        if (m_graph) m_graph->AddRef();
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE JoinFilterGraph(IFilterGraph* pGraph, LPCWSTR pName) override {
        EnterCriticalSection(&m_cs);
        m_graph = pGraph; // Weak ref per DirectShow spec!
        if (pName) wcscpy_s(m_name, pName);
        else wcscpy_s(m_name, kFriendlyName);
        LeaveCriticalSection(&m_cs);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE QueryVendorInfo(LPWSTR* pVendorInfo) override {
        if (!pVendorInfo) return E_POINTER;
        const wchar_t* vendor = L"SAMCAM Studio";
        size_t bytes = (wcslen(vendor) + 1) * sizeof(wchar_t);
        *pVendorInfo = static_cast<LPWSTR>(CoTaskMemAlloc(bytes));
        if (!*pVendorInfo) return E_OUTOFMEMORY;
        std::memcpy(*pVendorInfo, vendor, bytes);
        return S_OK;
    }

    // IAMFilterMiscFlags
    ULONG STDMETHODCALLTYPE GetMiscFlags() override {
        return AM_FILTER_MISC_FLAGS_IS_SOURCE;
    }

private:
    LONG m_ref;
    CRITICAL_SECTION m_cs{};
    FILTER_STATE m_state;
    IFilterGraph* m_graph = nullptr;
    IReferenceClock* m_clock = nullptr;
    wchar_t m_name[128] = L"SAMCAM Virtual Camera";
    CSamcamPin m_pin;
};

// --- IClassFactory ---
class CSamcamClassFactory final : public IClassFactory {
public:
    CSamcamClassFactory() : m_ref(1) { g_dllRefCount.fetch_add(1); }
    ~CSamcamClassFactory() { g_dllRefCount.fetch_sub(1); }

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

    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown* pUnkOuter, REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (pUnkOuter) return CLASS_E_NOAGGREGATION;
        CSamcamFilter* filter = new CSamcamFilter();
        if (!filter) return E_OUTOFMEMORY;
        HRESULT hr = filter->QueryInterface(riid, ppv);
        filter->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL fLock) override {
        if (fLock) g_dllRefCount.fetch_add(1);
        else g_dllRefCount.fetch_sub(1);
        return S_OK;
    }

private:
    LONG m_ref;
};

LSTATUS SetRegSz(HKEY root, const std::wstring& subkey, const wchar_t* valueName, const std::wstring& data) {
    HKEY hKey = nullptr;
    LSTATUS st = RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                                 KEY_WRITE, nullptr, &hKey, nullptr);
    if (st != ERROR_SUCCESS) return st;
    st = RegSetValueExW(hKey, valueName, 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(data.c_str()),
                        static_cast<DWORD>((data.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(hKey);
    return st;
}

HRESULT RegisterInHive(HKEY root) {
    wchar_t dllPath[MAX_PATH]{};
    GetModuleFileNameW(g_hInstance, dllPath, MAX_PATH);

    const std::wstring clsidBase = std::wstring(L"Software\\Classes\\CLSID\\") + kFilterClsidStr;
    LSTATUS st = SetRegSz(root, clsidBase, nullptr, kFriendlyName);
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);

    st = SetRegSz(root, clsidBase + L"\\InprocServer32", nullptr, dllPath);
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);

    st = SetRegSz(root, clsidBase + L"\\InprocServer32", L"ThreadingModel", L"Both");
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);

    const std::wstring catInstance = std::wstring(L"Software\\Classes\\CLSID\\") +
                                     kVideoCatClsidStr + L"\\Instance\\" + kFilterClsidStr;
    st = SetRegSz(root, catInstance, L"FriendlyName", kFriendlyName);
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);

    st = SetRegSz(root, catInstance, L"CLSID", kFilterClsidStr);
    if (st != ERROR_SUCCESS) return HRESULT_FROM_WIN32(st);

    return S_OK;
}

void UnregisterInHive(HKEY root) {
    const std::wstring clsidBase = std::wstring(L"Software\\Classes\\CLSID\\") + kFilterClsidStr;
    const std::wstring catInstance = std::wstring(L"Software\\Classes\\CLSID\\") +
                                     kVideoCatClsidStr + L"\\Instance\\" + kFilterClsidStr;
    RegDeleteTreeW(root, catInstance.c_str());
    RegDeleteTreeW(root, clsidBase.c_str());
}

} // namespace

extern "C" BOOL WINAPI DllMain(HINSTANCE hinstDLL, DWORD fdwReason, LPVOID) {
    if (fdwReason == DLL_PROCESS_ATTACH) {
        g_hInstance = hinstDLL;
        DisableThreadLibraryCalls(hinstDLL);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, LPVOID* ppv) {
    if (!ppv) return E_POINTER;
    if (rclsid == CLSID_SamcamVirtualCamera) {
        CSamcamClassFactory* cf = new CSamcamClassFactory();
        if (!cf) return E_OUTOFMEMORY;
        HRESULT hr = cf->QueryInterface(riid, ppv);
        cf->Release();
        return hr;
    }
    *ppv = nullptr;
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() {
    return (g_dllRefCount.load() == 0) ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer() {
    HRESULT hr = RegisterInHive(HKEY_LOCAL_MACHINE);
    if (hr == HRESULT_FROM_WIN32(ERROR_ACCESS_DENIED)) {
        hr = RegisterInHive(HKEY_CURRENT_USER);
    }
    return hr;
}

STDAPI DllUnregisterServer() {
    UnregisterInHive(HKEY_CURRENT_USER);
    UnregisterInHive(HKEY_LOCAL_MACHINE);
    return S_OK;
}

STDAPI DllInstall(BOOL bInstall, LPCWSTR pszCmdLine) {
    bool userScope = (pszCmdLine && (_wcsicmp(pszCmdLine, L"user") == 0));
    if (bInstall) {
        if (userScope) return RegisterInHive(HKEY_CURRENT_USER);
        return DllRegisterServer();
    } else {
        if (userScope) {
            UnregisterInHive(HKEY_CURRENT_USER);
            return S_OK;
        }
        return DllUnregisterServer();
    }
}
