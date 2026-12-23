#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define SAMCAM_ENGINE_EXPORTS

#include "../include/samcam_engine.h"
#include "../../native-vcam/include/samcam_vcam_shm.h"
#include "ai_processor.hpp"
#include "video_pipeline.hpp"

#include <windows.h>
#include <mfvirtualcamera.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "ole32.lib")

namespace {

using namespace samcam_ai;

// {8E2A91B4-5C12-4F7A-9E08-2C4B7A19D402} - matches samcam-mfcam64.dll
static constexpr wchar_t kMfSourceClsidStr[] = L"{8E2A91B4-5C12-4F7A-9E08-2C4B7A19D402}";

typedef HRESULT (STDAPICALLTYPE *PFN_MFCreateVirtualCamera)(
    MFVirtualCameraType type,
    MFVirtualCameraLifetime lifetime,
    MFVirtualCameraAccess access,
    LPCWSTR friendlyName,
    LPCWSTR sourceId,
    const GUID* categories,
    ULONG categoryCount,
    IMFVirtualCamera** virtualCamera);

void CopyStr(char* dst, size_t maxLen, const std::string& s) {
    if (!dst || maxLen == 0) return;
    size_t n = std::min(maxLen - 1, s.size());
    std::memcpy(dst, s.data(), n);
    dst[n] = '\0';
}

} // namespace

struct SamcamEngine {
    int gpuMode = SAMCAM_GPU_AUTO;
    HardwareDecoder decoder;
    AiProcessor ai;
    Mp4Recorder recorder;

    std::mutex cfgMu;
    SamcamVideoConfig cfg{};

    std::mutex maskMu;
    std::vector<uint8_t> phoneMask;
    uint32_t phoneMaskW = 0, phoneMaskH = 0;

    std::mutex procMu;
    std::vector<uint8_t> decodedBGRA;
    std::vector<uint8_t> processedBGRA;
    std::vector<uint8_t> frozenBGRA;
    uint32_t frozenW = 0, frozenH = 0;
    std::chrono::steady_clock::time_point lastFaceTime = std::chrono::steady_clock::now();
    uint32_t lastOutW = 0, lastOutH = 0;

    // Preview double-buffer (RGBA8 for WebGL2 / Canvas2D)
    std::mutex previewMu;
    std::vector<uint8_t> previewRGBA;
    uint32_t previewW = 0, previewH = 0;
    uint64_t previewSeq = 0;

    // Shared memory publisher for Virtual Camera
    HANDLE hShm = nullptr;
    void* shmView = nullptr;
    uint32_t shmWriteSlot = 0;
    std::atomic<bool> hbStop{false};
    std::thread hbThread;

    // Windows 11 MF virtual camera handle (when HKLM COM registered)
    HMODULE hMfSensorDll = nullptr;
    IMFVirtualCamera* mfVCam = nullptr;

    // Audio & Telemetry
    std::mutex audioMu;
    std::vector<int16_t> audioScratch;
    float audioLevelDb = -60.0f;

    std::mutex statMu;
    std::deque<std::chrono::steady_clock::time_point> fpsWindow;
    uint32_t inW = 0, inH = 0;
    double decodeMs = 0.0;
    double aiMs = 0.0;
    double encodeMs = 0.0;
    uint64_t totalFrames = 0;
    uint64_t droppedFrames = 0;
    std::string lastError;

    SamcamEngine(const wchar_t* modelsDir, int gm)
        : gpuMode(gm),
          decoder(gm),
          ai(modelsDir ? std::wstring(modelsDir) : std::wstring(), gm) {
        cfg.contrast = 1.0f;
        cfg.saturation = 1.0f;
        cfg.gamma = 1.0f;
        cfg.blur_intensity = 0.55f;
        cfg.dim_amount = 0.5f;
        cfg.edge_softness = 0.35f;
        cfg.auto_frame_zoom = 1.35f;
        cfg.mic_gain = 1.0f;
        cfg.virtual_cam_enabled = 1;
        cfg.solid_color_bgra = 0xFF00FF00u;

        InitSharedMemory();
    }

    ~SamcamEngine() {
        hbStop.store(true);
        if (hbThread.joinable()) hbThread.join();
        recorder.stop();
        SetMfVirtualCam(false);
        if (shmView) {
            auto* hdr = reinterpret_cast<samcam::SamcamShmHeader*>(shmView);
            hdr->active = 0;
            UnmapViewOfFile(shmView);
            shmView = nullptr;
        }
        if (hShm) { CloseHandle(hShm); hShm = nullptr; }
    }

    void InitSharedMemory() {
        hShm = CreateFileMappingW(
            INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
            0, static_cast<DWORD>(samcam::SHM_TOTAL_SIZE), samcam::SHM_NAME);
        if (hShm) {
            shmView = MapViewOfFile(hShm, FILE_MAP_ALL_ACCESS, 0, 0, samcam::SHM_TOTAL_SIZE);
            if (shmView) {
                auto* hdr = reinterpret_cast<samcam::SamcamShmHeader*>(shmView);
                if (hdr->magic != samcam::SHM_MAGIC) {
                    std::memset(hdr, 0, sizeof(samcam::SamcamShmHeader));
                    hdr->magic = samcam::SHM_MAGIC;
                    hdr->version = samcam::SHM_VERSION;
                    hdr->slot_size = samcam::SHM_SLOT_SIZE;
                }
                hdr->heartbeat_ms = GetTickCount64();
                hbStop.store(false);
                hbThread = std::thread([this]() {
                    while (!hbStop.load()) {
                        if (shmView) {
                            auto* h = reinterpret_cast<samcam::SamcamShmHeader*>(shmView);
                            h->heartbeat_ms = GetTickCount64();
                        }
                        Sleep(400);
                    }
                });
            }
        }
    }

    void PublishToVirtualCam(const uint8_t* bgra, uint32_t w, uint32_t h, bool enabled) {
        if (!shmView) return;
        auto* hdr = reinterpret_cast<samcam::SamcamShmHeader*>(shmView);
        hdr->heartbeat_ms = GetTickCount64();
        if (!enabled || !bgra || w == 0 || h == 0 || w > samcam::SHM_MAX_WIDTH || h > samcam::SHM_MAX_HEIGHT) {
            hdr->active = 0;
            return;
        }
        uint32_t nextSlot = (hdr->active_slot ^ 1u) & 1u;
        uint8_t* dst = samcam::GetSlotPtr(shmView, nextSlot);
        size_t bytes = static_cast<size_t>(w) * h * 4u;

        // Copy frame into the inactive back-buffer BEFORE toggling seqlock odd
        std::memcpy(dst, bgra, bytes);
        MemoryBarrier();

        // Seqlock write only wraps lightweight header metadata swap (~nanoseconds)
        int64_t seq = hdr->frame_seq;
        if (seq & 1LL) seq++;
        InterlockedExchange64(&hdr->frame_seq, seq + 1LL);
        MemoryBarrier();

        hdr->width = w;
        hdr->height = h;
        hdr->fps_num = 30;
        hdr->fps_den = 1;
        hdr->pixel_format = samcam::SAMCAM_FMT_BGRA32;
        hdr->active_slot = nextSlot;
        hdr->active = 1;
        hdr->heartbeat_ms = GetTickCount64();
        MemoryBarrier();
        InterlockedExchange64(&hdr->frame_seq, seq + 2LL);
        shmWriteSlot = nextSlot;
    }

    void PublishToPreview(const uint8_t* bgra, uint32_t w, uint32_t h, const SamcamVideoConfig& c) {
        uint32_t pw = w, ph = h;
        if (c.preview_max_width > 0 && static_cast<int>(w) > c.preview_max_width) {
            pw = static_cast<uint32_t>(c.preview_max_width);
            ph = std::max(2u, static_cast<uint32_t>((static_cast<uint64_t>(h) * pw) / w) & ~1u);
        }

        static thread_local std::vector<uint32_t> xLut;
        if (xLut.size() != pw) xLut.resize(pw);
        if (pw != w) {
            for (uint32_t x = 0; x < pw; ++x) {
                xLut[x] = std::min(w - 1, (x * w) / pw);
            }
        }

        std::lock_guard<std::mutex> lk(previewMu);
        previewW = pw;
        previewH = ph;
        previewRGBA.resize(static_cast<size_t>(pw) * ph * 4u);

        for (uint32_t y = 0; y < ph; ++y) {
            uint32_t sy = (ph == h) ? y : std::min(h - 1, (y * h) / ph);
            const uint32_t* srow32 = reinterpret_cast<const uint32_t*>(bgra + static_cast<size_t>(sy) * w * 4u);
            uint32_t* drow32 = reinterpret_cast<uint32_t*>(previewRGBA.data() + static_cast<size_t>(y) * pw * 4u);
            if (pw == w) {
                for (uint32_t x = 0; x < pw; ++x) {
                    uint32_t px = srow32[x];
                    drow32[x] = (px & 0xFF00FF00u) | ((px & 0x00FF0000u) >> 16) | ((px & 0x000000FFu) << 16);
                }
            } else {
                for (uint32_t x = 0; x < pw; ++x) {
                    uint32_t px = srow32[xLut[x]];
                    drow32[x] = (px & 0xFF00FF00u) | ((px & 0x00FF0000u) >> 16) | ((px & 0x000000FFu) << 16);
                }
            }
        }
        previewSeq++;
    }

    static bool NeedsAiOrTransform(const SamcamVideoConfig& c) {
        return c.bg_mode != SAMCAM_BG_OFF ||
               c.auto_frame_enabled != 0 ||
               c.skin_smooth_enabled != 0 ||
               c.eye_contact_enabled != 0 ||
               c.auto_light_enabled != 0 ||
               c.lut_preset != 0 ||
               c.film_grain > 0.005f ||
               (c.rotate_deg % 360) != 0 ||
               c.flip_h != 0 ||
               c.flip_v != 0 ||
               c.mirror_preview != 0 ||
               std::fabs(c.brightness) > 0.005f ||
               std::fabs(c.contrast - 1.0f) > 0.005f ||
               std::fabs(c.saturation - 1.0f) > 0.005f ||
               std::fabs(c.gamma - 1.0f) > 0.005f ||
               std::fabs(c.temperature) > 0.005f ||
               std::fabs(c.tint) > 0.005f;
    }

    void ProcessDecodedBGRA(const uint8_t* bgra, uint32_t w, uint32_t h, double decMs) {
        SamcamVideoConfig c{};
        {
            std::lock_guard<std::mutex> lk(cfgMu);
            c = cfg;
        }

        // Privacy BRB / Blackout mode
        if (c.privacy_mode == 2) {
            uint32_t bw = w > 0 ? w : 1280;
            uint32_t bh = h > 0 ? h : 720;
            processedBGRA.resize(static_cast<size_t>(bw) * bh * 4u);
            samcam::RenderStandbyBGRA32(processedBGRA.data(), bw, bh, GetTickCount64());
            lastOutW = bw;
            lastOutH = bh;
            PublishToVirtualCam(processedBGRA.data(), bw, bh, c.virtual_cam_enabled != 0);
            PublishToPreview(processedBGRA.data(), bw, bh, c);
            return;
        }

        // Privacy Freeze mode
        if (c.privacy_mode == 1 && !frozenBGRA.empty() && frozenW > 0 && frozenH > 0) {
            lastOutW = frozenW;
            lastOutH = frozenH;
            PublishToVirtualCam(frozenBGRA.data(), frozenW, frozenH, c.virtual_cam_enabled != 0);
            PublishToPreview(frozenBGRA.data(), frozenW, frozenH, c);
            return;
        }

        const uint8_t* outPtr = bgra;
        uint32_t outW = w, outH = h;
        double aMs = 0.0;

        if (NeedsAiOrTransform(c)) {
            std::vector<uint8_t> localMask;
            uint32_t pmw = 0, pmh = 0;
            {
                std::lock_guard<std::mutex> lk(maskMu);
                if (!phoneMask.empty()) {
                    localMask = phoneMask;
                    pmw = phoneMaskW;
                    pmh = phoneMaskH;
                }
            }
            ai.processFrame(bgra, w, h, c,
                            localMask.empty() ? nullptr : localMask.data(), pmw, pmh,
                            processedBGRA, outW, outH, aMs);
            outPtr = processedBGRA.data();
        }

        // Auto-pause / dim if user steps away for > auto_pause_away_sec
        if (c.auto_pause_away_sec > 0) {
            auto fb = ai.lastFace();
            auto now = std::chrono::steady_clock::now();
            if (fb.valid) {
                lastFaceTime = now;
            } else if (std::chrono::duration_cast<std::chrono::seconds>(now - lastFaceTime).count() >= c.auto_pause_away_sec) {
                if (outPtr != processedBGRA.data()) {
                    processedBGRA.assign(outPtr, outPtr + static_cast<size_t>(outW) * outH * 4u);
                    outPtr = processedBGRA.data();
                }
                const size_t n = static_cast<size_t>(outW) * outH * 4u;
                for (size_t i = 0; i < n; i += 4) {
                    processedBGRA[i] = static_cast<uint8_t>(processedBGRA[i] >> 2);
                    processedBGRA[i + 1] = static_cast<uint8_t>(processedBGRA[i + 1] >> 2);
                    processedBGRA[i + 2] = static_cast<uint8_t>(processedBGRA[i + 2] >> 2);
                }
            }
        }

        // Cache latest frame for instant Privacy Freeze
        frozenW = outW;
        frozenH = outH;
        frozenBGRA.assign(outPtr, outPtr + static_cast<size_t>(outW) * outH * 4u);

        lastOutW = outW;
        lastOutH = outH;

        PublishToVirtualCam(outPtr, outW, outH, c.virtual_cam_enabled != 0);
        PublishToPreview(outPtr, outW, outH, c);

        double encMs = 0.0;
        if (recorder.isActive() && !recorder.isPaused()) {
            auto t0 = std::chrono::steady_clock::now();
            recorder.pushVideoBGRA(outPtr, outW, outH);
            auto t1 = std::chrono::steady_clock::now();
            encMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
        }

        std::lock_guard<std::mutex> lk(statMu);
        auto now = std::chrono::steady_clock::now();
        fpsWindow.push_back(now);
        while (!fpsWindow.empty() && std::chrono::duration<double>(now - fpsWindow.front()).count() > 2.0) {
            fpsWindow.pop_front();
        }
        inW = w;
        inH = h;
        decodeMs = decMs;
        aiMs = aMs;
        encodeMs = encMs;
        totalFrames++;
    }

    int SetMfVirtualCam(bool enable) {
        if (!enable) {
            if (mfVCam) {
                mfVCam->Stop();
                mfVCam->Remove();
                mfVCam->Release();
                mfVCam = nullptr;
            }
            if (hMfSensorDll) {
                FreeLibrary(hMfSensorDll);
                hMfSensorDll = nullptr;
            }
            return 1;
        }
        if (mfVCam) return 1;
        if (!hMfSensorDll) {
            hMfSensorDll = LoadLibraryW(L"mfsensorgroup.dll");
        }
        if (!hMfSensorDll) return -1;
        auto pfn = reinterpret_cast<PFN_MFCreateVirtualCamera>(
            GetProcAddress(hMfSensorDll, "MFCreateVirtualCamera"));
        if (!pfn) return -1;

        IMFVirtualCamera* vcam = nullptr;
        HRESULT hr = pfn(
            MFVirtualCameraType_SoftwareCameraSource,
            MFVirtualCameraLifetime_Session,
            MFVirtualCameraAccess_CurrentUser,
            L"SAMCAM Virtual Camera",
            kMfSourceClsidStr,
            nullptr, 0, &vcam);
        if (FAILED(hr) || !vcam) return -2;
        hr = vcam->Start(nullptr);
        if (FAILED(hr)) {
            vcam->Release();
            return -3;
        }
        mfVCam = vcam;
        return 1;
    }
};

extern "C" {

SAMCAM_API SamcamEngine* samcam_engine_create(const wchar_t* models_dir, int gpu_mode) {
    return new SamcamEngine(models_dir, gpu_mode);
}

SAMCAM_API void samcam_engine_destroy(SamcamEngine* engine) {
    delete engine;
}

SAMCAM_API int samcam_engine_push_video_packet(
    SamcamEngine* engine, int codec_id, int /*width*/, int /*height*/, int /*rotation_deg*/,
    int64_t /*pts_us*/, const uint8_t* data, size_t len) {
    if (!engine || !data || len == 0) return -1;
    std::lock_guard<std::mutex> lk(engine->procMu);
    uint32_t w = 0, h = 0;
    double dms = 0.0;
    if (!engine->decoder.decodePacket(codec_id, data, len, engine->decodedBGRA, w, h, dms)) {
        std::lock_guard<std::mutex> slk(engine->statMu);
        if (!engine->decoder.lastError().empty()) {
            engine->lastError = engine->decoder.lastError();
        }
        return 0;
    }
    engine->ProcessDecodedBGRA(engine->decodedBGRA.data(), w, h, dms);
    return 1;
}

SAMCAM_API int samcam_engine_push_raw_bgra(
    SamcamEngine* engine, int width, int height, int64_t /*pts_us*/, const uint8_t* bgra, size_t stride) {
    if (!engine || !bgra || width <= 0 || height <= 0) return -1;
    std::lock_guard<std::mutex> lk(engine->procMu);
    const uint32_t w = static_cast<uint32_t>(width);
    const uint32_t h = static_cast<uint32_t>(height);
    if (stride == static_cast<size_t>(w) * 4u) {
        engine->ProcessDecodedBGRA(bgra, w, h, 0.0);
    } else {
        engine->decodedBGRA.resize(static_cast<size_t>(w) * h * 4u);
        for (uint32_t y = 0; y < h; ++y) {
            std::memcpy(engine->decodedBGRA.data() + static_cast<size_t>(y) * w * 4u,
                        bgra + static_cast<size_t>(y) * stride, static_cast<size_t>(w) * 4u);
        }
        engine->ProcessDecodedBGRA(engine->decodedBGRA.data(), w, h, 0.0);
    }
    return 1;
}

SAMCAM_API int samcam_engine_push_seg_mask(
    SamcamEngine* engine, int mw, int mh, int64_t /*pts_us*/, const uint8_t* mask_u8) {
    if (!engine || !mask_u8 || mw <= 0 || mh <= 0) return -1;
    std::lock_guard<std::mutex> lk(engine->maskMu);
    engine->phoneMaskW = static_cast<uint32_t>(mw);
    engine->phoneMaskH = static_cast<uint32_t>(mh);
    engine->phoneMask.assign(mask_u8, mask_u8 + static_cast<size_t>(mw) * mh);
    return 1;
}

SAMCAM_API int samcam_engine_push_audio_pcm(
    SamcamEngine* engine, int sample_rate, int channels, int64_t /*pts_us*/, const int16_t* pcm, size_t num_frames) {
    if (!engine || !pcm || num_frames == 0) return -1;
    SamcamVideoConfig c{};
    {
        std::lock_guard<std::mutex> lk(engine->cfgMu);
        c = engine->cfg;
    }

    const int ch = std::max(1, channels);
    const size_t samples = num_frames * static_cast<size_t>(ch);
    std::lock_guard<std::mutex> alk(engine->audioMu);
    engine->audioScratch.resize(samples);

    double sumSq = 0.0;
    const float gain = c.mic_muted ? 0.0f : std::clamp(c.mic_gain, 0.0f, 3.0f);
    for (size_t i = 0; i < samples; ++i) {
        float s = static_cast<float>(pcm[i]) * gain;
        if (c.noise_suppression && std::fabs(s) < 280.0f) {
            s *= 0.12f; // Soft noise gate below -41 dBFS
        }
        int iv = std::clamp(static_cast<int>(s), -32768, 32767);
        engine->audioScratch[i] = static_cast<int16_t>(iv);
        double norm = iv / 32768.0;
        sumSq += norm * norm;
    }
    double rms = std::sqrt(sumSq / std::max<size_t>(1, samples));
    float db = rms > 1e-6 ? static_cast<float>(20.0 * std::log10(rms)) : -60.0f;
    engine->audioLevelDb = std::clamp(db, -60.0f, 0.0f);

    if (engine->recorder.isActive() && !engine->recorder.isPaused()) {
        engine->recorder.pushAudioPCM(engine->audioScratch.data(), num_frames, sample_rate, ch);
    }
    return 1;
}

SAMCAM_API void samcam_engine_set_config(SamcamEngine* engine, const SamcamVideoConfig* cfg) {
    if (!engine || !cfg) return;
    std::lock_guard<std::mutex> lk(engine->cfgMu);
    engine->cfg = *cfg;
    if (engine->shmView && cfg->virtual_cam_enabled == 0) {
        auto* hdr = reinterpret_cast<samcam::SamcamShmHeader*>(engine->shmView);
        hdr->active = 0;
    }
}

SAMCAM_API int samcam_engine_copy_preview_rgba(
    SamcamEngine* engine, uint64_t* last_seq, uint32_t* out_w, uint32_t* out_h, uint8_t* out_rgba, size_t max_bytes) {
    if (!engine || !last_seq || !out_w || !out_h || !out_rgba) return -1;
    std::lock_guard<std::mutex> lk(engine->previewMu);
    if (engine->previewSeq == *last_seq || engine->previewRGBA.empty()) return 0;
    size_t needed = engine->previewRGBA.size();
    if (needed > max_bytes) {
        *out_w = engine->previewW;
        *out_h = engine->previewH;
        return -1;
    }
    std::memcpy(out_rgba, engine->previewRGBA.data(), needed);
    *out_w = engine->previewW;
    *out_h = engine->previewH;
    *last_seq = engine->previewSeq;
    return 1;
}

SAMCAM_API int samcam_engine_capture_screenshot(SamcamEngine* engine, const wchar_t* file_path) {
    if (!engine || !file_path) return -1;
    std::vector<uint8_t> snap;
    uint32_t w = 0, h = 0;
    {
        std::lock_guard<std::mutex> lk(engine->procMu);
        if (engine->processedBGRA.empty() || engine->lastOutW == 0 || engine->lastOutH == 0) return -2;
        snap = engine->processedBGRA;
        w = engine->lastOutW;
        h = engine->lastOutH;
    }
    return SaveScreenshotWIC(file_path, snap.data(), w, h) ? 1 : -3;
}

SAMCAM_API int samcam_engine_start_recording(
    SamcamEngine* engine, const wchar_t* mp4_path, int width, int height, int fps,
    int codec_id, int bitrate_kbps, int record_audio) {
    if (!engine) return -1;
    return engine->recorder.start(mp4_path, width, height, fps, codec_id, bitrate_kbps, record_audio != 0, engine->gpuMode) ? 1 : -2;
}

SAMCAM_API int samcam_engine_pause_recording(SamcamEngine* engine, int paused) {
    if (!engine) return -1;
    engine->recorder.setPaused(paused != 0);
    return 1;
}

SAMCAM_API int samcam_engine_stop_recording(SamcamEngine* engine) {
    if (!engine) return -1;
    engine->recorder.stop();
    return 1;
}

SAMCAM_API void samcam_engine_get_stats(SamcamEngine* engine, SamcamEngineStats* out_stats) {
    if (!engine || !out_stats) return;
    std::memset(out_stats, 0, sizeof(SamcamEngineStats));

    {
        std::lock_guard<std::mutex> lk(engine->statMu);
        out_stats->in_width = engine->inW;
        out_stats->in_height = engine->inH;
        out_stats->out_width = engine->lastOutW;
        out_stats->out_height = engine->lastOutH;
        out_stats->decode_ms = engine->decodeMs;
        out_stats->ai_ms = engine->aiMs;
        out_stats->encode_ms = engine->encodeMs;
        out_stats->total_frames = engine->totalFrames;
        out_stats->dropped_frames = engine->droppedFrames;
        if (engine->fpsWindow.size() >= 2) {
            double span = std::chrono::duration<double>(engine->fpsWindow.back() - engine->fpsWindow.front()).count();
            if (span > 0.05) {
                double fps = static_cast<double>(engine->fpsWindow.size() - 1) / span;
                out_stats->decode_fps = fps;
                out_stats->render_fps = fps;
            }
        }
        CopyStr(out_stats->last_error, sizeof(out_stats->last_error), engine->lastError);
    }

    CopyStr(out_stats->decoder_name, sizeof(out_stats->decoder_name), engine->decoder.activeDecoderName());
    CopyStr(out_stats->ai_provider, sizeof(out_stats->ai_provider), engine->ai.activeProviderName());
    CopyStr(out_stats->recorder_encoder, sizeof(out_stats->recorder_encoder), engine->recorder.encoderName());
    out_stats->rec_active = engine->recorder.isActive() ? 1 : 0;
    out_stats->rec_paused = engine->recorder.isPaused() ? 1 : 0;
    out_stats->rec_seconds = engine->recorder.elapsedSeconds();
    out_stats->rec_bytes = engine->recorder.bytesWritten();

    {
        std::lock_guard<std::mutex> lk(engine->audioMu);
        out_stats->audio_level_db = engine->audioLevelDb;
    }

    auto fb = engine->ai.lastFace();
    out_stats->face_detected = fb.valid ? 1 : 0;
    out_stats->face_x = fb.x;
    out_stats->face_y = fb.y;
    out_stats->face_w = fb.w;
    out_stats->face_h = fb.h;
}

SAMCAM_API int samcam_engine_set_mf_virtualcam(SamcamEngine* engine, int enable) {
    if (!engine) return -1;
    return engine->SetMfVirtualCam(enable != 0);
}

} // extern "C"
