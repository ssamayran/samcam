#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "ai_processor.hpp"

#include <windows.h>
#include <wincodec.h>
#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
#include <libavutil/imgutils.h>
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")

namespace samcam_ai {

namespace {

inline uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

inline uint8_t ClampFloatU8(float v) {
    int iv = static_cast<int>(v + 0.5f);
    return ClampU8(iv);
}

// Fast WIC image loader (PNG/JPEG/BMP/WebP -> BGRA32)
bool LoadImageFileBGRA(const wchar_t* path, std::vector<uint8_t>& out, uint32_t& w, uint32_t& h) {
    if (!path || !path[0]) return false;
    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        if (SUCCEEDED(hrCo)) CoUninitialize();
        return false;
    }

    IWICBitmapDecoder* decoder = nullptr;
    hr = factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnLoad, &decoder);
    if (SUCCEEDED(hr) && decoder) {
        IWICBitmapFrameDecode* frame = nullptr;
        hr = decoder->GetFrame(0, &frame);
        if (SUCCEEDED(hr) && frame) {
            UINT uw = 0, uh = 0;
            frame->GetSize(&uw, &uh);
            IWICFormatConverter* conv = nullptr;
            if (SUCCEEDED(factory->CreateFormatConverter(&conv)) && conv) {
                hr = conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
                if (SUCCEEDED(hr) && uw > 0 && uh > 0 && uw <= 4096 && uh <= 4096) {
                    w = uw;
                    h = uh;
                    out.resize(static_cast<size_t>(w) * h * 4u);
                    hr = conv->CopyPixels(nullptr, w * 4u, static_cast<UINT>(out.size()), out.data());
                }
                conv->Release();
            }
            frame->Release();
        }
        decoder->Release();
    }
    factory->Release();
    if (SUCCEEDED(hrCo)) CoUninitialize();
    return SUCCEEDED(hr) && !out.empty();
}

// Fast 3-pass separable box blur approximation of Gaussian blur on BGRA32 (runs on downscaled background for 60fps!)
void FastBoxBlurBGRA(std::vector<uint8_t>& buf, std::vector<uint8_t>& tmp, uint32_t w, uint32_t h, int radius) {
    if (radius <= 0 || w < 4 || h < 4) return;
    tmp.resize(buf.size());
    const int div = radius * 2 + 1;

    // Horizontal pass
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* srcRow = buf.data() + static_cast<size_t>(y) * w * 4u;
        uint8_t* dstRow = tmp.data() + static_cast<size_t>(y) * w * 4u;
        int sumB = 0, sumG = 0, sumR = 0;
        for (int k = -radius; k <= radius; ++k) {
            int xk = std::clamp(k, 0, static_cast<int>(w) - 1);
            sumB += srcRow[xk * 4 + 0];
            sumG += srcRow[xk * 4 + 1];
            sumR += srcRow[xk * 4 + 2];
        }
        for (uint32_t x = 0; x < w; ++x) {
            dstRow[x * 4 + 0] = static_cast<uint8_t>(sumB / div);
            dstRow[x * 4 + 1] = static_cast<uint8_t>(sumG / div);
            dstRow[x * 4 + 2] = static_cast<uint8_t>(sumR / div);
            dstRow[x * 4 + 3] = 255;

            int xSub = std::clamp(static_cast<int>(x) - radius, 0, static_cast<int>(w) - 1);
            int xAdd = std::clamp(static_cast<int>(x) + radius + 1, 0, static_cast<int>(w) - 1);
            sumB += srcRow[xAdd * 4 + 0] - srcRow[xSub * 4 + 0];
            sumG += srcRow[xAdd * 4 + 1] - srcRow[xSub * 4 + 1];
            sumR += srcRow[xAdd * 4 + 2] - srcRow[xSub * 4 + 2];
        }
    }

    // Vertical pass
    for (uint32_t x = 0; x < w; ++x) {
        int sumB = 0, sumG = 0, sumR = 0;
        for (int k = -radius; k <= radius; ++k) {
            int yk = std::clamp(k, 0, static_cast<int>(h) - 1);
            const uint8_t* p = tmp.data() + (static_cast<size_t>(yk) * w + x) * 4u;
            sumB += p[0]; sumG += p[1]; sumR += p[2];
        }
        for (uint32_t y = 0; y < h; ++y) {
            uint8_t* d = buf.data() + (static_cast<size_t>(y) * w + x) * 4u;
            d[0] = static_cast<uint8_t>(sumB / div);
            d[1] = static_cast<uint8_t>(sumG / div);
            d[2] = static_cast<uint8_t>(sumR / div);
            d[3] = 255;

            int ySub = std::clamp(static_cast<int>(y) - radius, 0, static_cast<int>(h) - 1);
            int yAdd = std::clamp(static_cast<int>(y) + radius + 1, 0, static_cast<int>(h) - 1);
            const uint8_t* pSub = tmp.data() + (static_cast<size_t>(ySub) * w + x) * 4u;
            const uint8_t* pAdd = tmp.data() + (static_cast<size_t>(yAdd) * w + x) * 4u;
            sumB += pAdd[0] - pSub[0];
            sumG += pAdd[1] - pSub[1];
            sumR += pAdd[2] - pSub[2];
        }
    }
}

// Fast bilinear resize of grayscale float mask [0..1] using precomputed fixed-point LUT
void ResizeMaskBilinear(const float* src, uint32_t sw, uint32_t sh, uint8_t* dst, uint32_t dw, uint32_t dh, float edgeSoftness) {
    if (!src || !dst || sw == 0 || sh == 0 || dw == 0 || dh == 0) return;

    const float lo = 0.08f + edgeSoftness * 0.12f;
    const float hi = 0.92f - edgeSoftness * 0.06f;
    const float invSpan = 1.0f / std::max(0.05f, hi - lo);

    // Precompute quantized LUT on src mask [0..sw*sh] once (tiny!) instead of per-output-pixel
    static thread_local std::vector<uint8_t> srcQuant;
    const size_t srcN = static_cast<size_t>(sw) * sh;
    srcQuant.resize(srcN);
    for (size_t i = 0; i < srcN; ++i) {
        float a = std::clamp((src[i] - lo) * invSpan, 0.0f, 1.0f);
        a = a * a * (3.0f - 2.0f * a);
        srcQuant[i] = static_cast<uint8_t>(a * 255.0f + 0.5f);
    }

    static thread_local std::vector<uint32_t> x0Lut, x1Lut, wxLut;
    x0Lut.resize(dw);
    x1Lut.resize(dw);
    wxLut.resize(dw);
    const float sxScale = static_cast<float>(sw) / static_cast<float>(dw);
    for (uint32_t x = 0; x < dw; ++x) {
        float fx = std::max(0.0f, (x + 0.5f) * sxScale - 0.5f);
        uint32_t ix0 = std::min(sw - 1, static_cast<uint32_t>(fx));
        uint32_t ix1 = std::min(ix0 + 1, sw - 1);
        uint32_t wx = static_cast<uint32_t>((fx - ix0) * 256.0f + 0.5f);
        x0Lut[x] = ix0;
        x1Lut[x] = ix1;
        wxLut[x] = wx > 256 ? 256 : wx;
    }

    const float syScale = static_cast<float>(sh) / static_cast<float>(dh);
    for (uint32_t y = 0; y < dh; ++y) {
        float fy = std::max(0.0f, (y + 0.5f) * syScale - 0.5f);
        uint32_t y0 = std::min(sh - 1, static_cast<uint32_t>(fy));
        uint32_t y1 = std::min(y0 + 1, sh - 1);
        uint32_t wy = static_cast<uint32_t>((fy - y0) * 256.0f + 0.5f);
        if (wy > 256) wy = 256;
        uint32_t iwy = 256 - wy;

        const uint8_t* r0 = srcQuant.data() + static_cast<size_t>(y0) * sw;
        const uint8_t* r1 = srcQuant.data() + static_cast<size_t>(y1) * sw;
        uint8_t* drow = dst + static_cast<size_t>(y) * dw;

        for (uint32_t x = 0; x < dw; ++x) {
            uint32_t x0 = x0Lut[x], x1 = x1Lut[x], wx = wxLut[x];
            uint32_t iwx = 256 - wx;
            uint32_t v0 = r0[x0] * iwx + r0[x1] * wx;
            uint32_t v1 = r1[x0] * iwx + r1[x1] * wx;
            drow[x] = static_cast<uint8_t>((v0 * iwy + v1 * wy + 32768u) >> 16);
        }
    }
}

void TransformOrientation(
    const uint8_t* src, uint32_t sw, uint32_t sh,
    std::vector<uint8_t>& dst, uint32_t& dw, uint32_t& dh,
    int rotateDeg, bool flipH, bool flipV) {
    const int rot = ((rotateDeg % 360) + 360) % 360;
    if (rot == 90 || rot == 270) {
        dw = sh; dh = sw;
    } else {
        dw = sw; dh = sh;
    }
    dst.resize(static_cast<size_t>(dw) * dh * 4u);

    if (rot == 0 && !flipH && !flipV) {
        std::memcpy(dst.data(), src, dst.size());
        return;
    }

    for (uint32_t y = 0; y < dh; ++y) {
        uint8_t* drow = dst.data() + static_cast<size_t>(y) * dw * 4u;
        for (uint32_t x = 0; x < dw; ++x) {
            uint32_t tx = flipH ? (dw - 1 - x) : x;
            uint32_t ty = flipV ? (dh - 1 - y) : y;
            uint32_t sx = tx, sy = ty;
            if (rot == 90) {
                sx = ty;
                sy = sh - 1 - tx;
            } else if (rot == 180) {
                sx = sw - 1 - tx;
                sy = sh - 1 - ty;
            } else if (rot == 270) {
                sx = sw - 1 - ty;
                sy = tx;
            }
            const uint8_t* p = src + (static_cast<size_t>(sy) * sw + sx) * 4u;
            drow[x * 4 + 0] = p[0];
            drow[x * 4 + 1] = p[1];
            drow[x * 4 + 2] = p[2];
            drow[x * 4 + 3] = p[3];
        }
    }
}

} // namespace

struct AiProcessor::Impl {
    Ort::Env env{ORT_LOGGING_LEVEL_ERROR, "samcam_ai"};
    std::unique_ptr<Ort::Session> selfieSess;
    std::unique_ptr<Ort::Session> modnetSess;
    std::unique_ptr<Ort::Session> yunetSess;
    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    std::string providerName = "CPU";
    bool dmlActive = false;

    // Cached buffers
    std::vector<float> inputTensor;
    std::vector<float> prevMask;
    uint32_t prevMaskW = 0, prevMaskH = 0;
    std::vector<uint8_t> fullMask;
    std::vector<uint8_t> workOrient;
    std::vector<uint8_t> workCrop;
    std::vector<uint8_t> bgDown;
    std::vector<uint8_t> bgTmp;

    // Custom background image cache
    std::wstring loadedBgImgPath;
    std::vector<uint8_t> bgImageBGRA;
    uint32_t bgImageW = 0, bgImageH = 0;

    // Custom background video cache (FFmpeg)
    std::wstring loadedBgVidPath;
    AVFormatContext* vidFmt = nullptr;
    AVCodecContext* vidDec = nullptr;
    SwsContext* vidSws = nullptr;
    int vidStreamIdx = -1;
    AVFrame* vidFrame = nullptr;
    std::vector<uint8_t> bgVideoBGRA;
    uint32_t bgVideoW = 0, bgVideoH = 0;
    uint64_t lastVidStepMs = 0;

    // Face tracking & Auto framing smoothed viewport
    mutable std::mutex faceMu;
    FaceBox lastFace{};
    uint64_t frameCounter = 0;
    float smoothCx = 0.5f;
    float smoothCy = 0.45f;
    float smoothZoom = 1.0f;

    Impl(const std::wstring& modelsDir, int gpuMode) {
        LoadModels(modelsDir, gpuMode);
    }

    ~Impl() {
        CloseBgVideo();
    }

    std::unique_ptr<Ort::Session> CreateSession(const std::wstring& path, int gpuMode, bool& usedDml) {
        usedDml = false;
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return nullptr;

        if (gpuMode != SAMCAM_GPU_CPU) {
            try {
                Ort::SessionOptions opts;
                opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
                opts.DisableMemPattern();
                opts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
                OrtApi const& api = Ort::GetApi();
                const OrtDmlApi* dml = nullptr;
                api.GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&dml));
                if (dml) {
                    OrtStatus* st = dml->SessionOptionsAppendExecutionProvider_DML(opts, 0);
                    if (!st) {
                        auto sess = std::make_unique<Ort::Session>(env, path.c_str(), opts);
                        usedDml = true;
                        return sess;
                    }
                    api.ReleaseStatus(st);
                }
            } catch (...) {
                usedDml = false;
            }
        }

        try {
            Ort::SessionOptions opts;
            opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
            opts.SetIntraOpNumThreads(4);
            return std::make_unique<Ort::Session>(env, path.c_str(), opts);
        } catch (...) {
            return nullptr;
        }
    }

    void LoadModels(const std::wstring& dir, int gpuMode) {
        std::wstring base = dir;
        if (!base.empty() && base.back() != L'\\' && base.back() != L'/') base += L'\\';

        bool d1 = false, d2 = false, d3 = false;
        selfieSess = CreateSession(base + L"selfie_segmentation.onnx", gpuMode, d1);
        modnetSess = CreateSession(base + L"modnet_portrait_matting.onnx", gpuMode, d2);
        yunetSess  = CreateSession(base + L"face_detection_yunet.onnx", gpuMode, d3);

        dmlActive = (d1 || d2 || d3);
        if (dmlActive) providerName = "DirectML (GPU)";
        else if (selfieSess || modnetSess) providerName = "ONNX CPU";
        else providerName = "Unavailable";
    }

    void CloseBgVideo() {
        if (vidSws) { sws_freeContext(vidSws); vidSws = nullptr; }
        if (vidFrame) { av_frame_free(&vidFrame); vidFrame = nullptr; }
        if (vidDec) { avcodec_free_context(&vidDec); vidDec = nullptr; }
        if (vidFmt) { avformat_close_input(&vidFmt); vidFmt = nullptr; }
        vidStreamIdx = -1;
    }

    bool StepBgVideo(const wchar_t* wpath) {
        if (!wpath || !wpath[0]) return false;
        if (loadedBgVidPath != wpath) {
            CloseBgVideo();
            loadedBgVidPath = wpath;
            int len = WideCharToMultiByte(CP_UTF8, 0, wpath, -1, nullptr, 0, nullptr, nullptr);
            std::string utf8(len > 0 ? len - 1 : 0, '\0');
            if (len > 1) WideCharToMultiByte(CP_UTF8, 0, wpath, -1, utf8.data(), len, nullptr, nullptr);

            if (avformat_open_input(&vidFmt, utf8.c_str(), nullptr, nullptr) < 0) return false;
            if (avformat_find_stream_info(vidFmt, nullptr) < 0) { CloseBgVideo(); return false; }
            const AVCodec* dec = nullptr;
            vidStreamIdx = av_find_best_stream(vidFmt, AVMEDIA_TYPE_VIDEO, -1, -1, &dec, 0);
            if (vidStreamIdx < 0 || !dec) { CloseBgVideo(); return false; }
            vidDec = avcodec_alloc_context3(dec);
            avcodec_parameters_to_context(vidDec, vidFmt->streams[vidStreamIdx]->codecpar);
            if (avcodec_open2(vidDec, dec, nullptr) < 0) { CloseBgVideo(); return false; }
            vidFrame = av_frame_alloc();
            bgVideoW = static_cast<uint32_t>(std::max(1, vidDec->width));
            bgVideoH = static_cast<uint32_t>(std::max(1, vidDec->height));
            bgVideoBGRA.resize(static_cast<size_t>(bgVideoW) * bgVideoH * 4u);
            vidSws = sws_getContext(vidDec->width, vidDec->height, vidDec->pix_fmt,
                                    vidDec->width, vidDec->height, AV_PIX_FMT_BGRA,
                                    SWS_BILINEAR, nullptr, nullptr, nullptr);
            lastVidStepMs = 0;
        }
        if (!vidFmt || !vidDec || !vidSws) return !bgVideoBGRA.empty();

        uint64_t nowMs = GetTickCount64();
        if (lastVidStepMs != 0 && (nowMs - lastVidStepMs) < 30 && !bgVideoBGRA.empty()) {
            return true;
        }
        lastVidStepMs = nowMs;

        AVPacket* pkt = av_packet_alloc();
        bool decoded = false;
        for (int tries = 0; tries < 16 && !decoded; ++tries) {
            int r = av_read_frame(vidFmt, pkt);
            if (r == AVERROR_EOF) {
                av_seek_frame(vidFmt, vidStreamIdx, 0, AVSEEK_FLAG_BACKWARD);
                avcodec_flush_buffers(vidDec);
                r = av_read_frame(vidFmt, pkt);
            }
            if (r < 0) break;
            if (pkt->stream_index == vidStreamIdx) {
                if (avcodec_send_packet(vidDec, pkt) >= 0) {
                    if (avcodec_receive_frame(vidDec, vidFrame) >= 0) {
                        uint8_t* dstSlice[1] = { bgVideoBGRA.data() };
                        int dstStride[1] = { static_cast<int>(bgVideoW * 4u) };
                        sws_scale(vidSws, vidFrame->data, vidFrame->linesize, 0, vidDec->height, dstSlice, dstStride);
                        decoded = true;
                    }
                }
            }
            av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
        return !bgVideoBGRA.empty();
    }

    void RunYuNetFaceDetect(const uint8_t* bgra, uint32_t w, uint32_t h) {
        if (!yunetSess || !bgra || w == 0 || h == 0) return;
        constexpr int S = 640;
        inputTensor.resize(static_cast<size_t>(3) * S * S);
        float* chB = inputTensor.data();
        float* chG = chB + S * S;
        float* chR = chG + S * S;

        for (int y = 0; y < S; ++y) {
            uint32_t sy = std::min(h - 1, static_cast<uint32_t>((static_cast<uint64_t>(y) * h) / S));
            const uint8_t* srow = bgra + static_cast<size_t>(sy) * w * 4u;
            for (int x = 0; x < S; ++x) {
                uint32_t sx = std::min(w - 1, static_cast<uint32_t>((static_cast<uint64_t>(x) * w) / S));
                const uint8_t* p = srow + sx * 4u;
                size_t idx = static_cast<size_t>(y) * S + x;
                chB[idx] = static_cast<float>(p[0]);
                chG[idx] = static_cast<float>(p[1]);
                chR[idx] = static_cast<float>(p[2]);
            }
        }

        const int64_t inShape[4] = {1, 3, S, S};
        Ort::Value inVal = Ort::Value::CreateTensor<float>(memInfo, inputTensor.data(), inputTensor.size(), inShape, 4);
        const char* inNames[] = {"input"};
        const char* outNames[] = {"cls_8", "cls_16", "cls_32", "obj_8", "obj_16", "obj_32", "bbox_8", "bbox_16", "bbox_32"};
        auto outs = yunetSess->Run(Ort::RunOptions{nullptr}, inNames, &inVal, 1, outNames, 9);

        const int strides[3] = {8, 16, 32};
        float bestScore = 0.55f;
        FaceBox best{};

        for (int sIdx = 0; sIdx < 3; ++sIdx) {
            const float* cls = outs[sIdx].GetTensorData<float>();
            const float* obj = outs[sIdx + 3].GetTensorData<float>();
            const float* box = outs[sIdx + 6].GetTensorData<float>();
            const int stride = strides[sIdx];
            const int grid = S / stride;
            const int total = grid * grid;
            for (int i = 0; i < total; ++i) {
                float c = std::clamp(cls[i], 0.0f, 1.0f);
                float o = std::clamp(obj[i], 0.0f, 1.0f);
                float sc = std::sqrt(c * o);
                if (sc > bestScore) {
                    int row = i / grid;
                    int col = i % grid;
                    float cx = (col + box[i * 4 + 0]) * stride / static_cast<float>(S);
                    float cy = (row + box[i * 4 + 1]) * stride / static_cast<float>(S);
                    float bw = std::exp(box[i * 4 + 2]) * stride / static_cast<float>(S);
                    float bh = std::exp(box[i * 4 + 3]) * stride / static_cast<float>(S);
                    bestScore = sc;
                    best.valid = true;
                    best.x = std::clamp(cx - bw * 0.5f, 0.0f, 1.0f);
                    best.y = std::clamp(cy - bh * 0.5f, 0.0f, 1.0f);
                    best.w = std::clamp(bw, 0.02f, 1.0f);
                    best.h = std::clamp(bh, 0.02f, 1.0f);
                    best.score = sc;
                }
            }
        }

        std::lock_guard<std::mutex> lk(faceMu);
        lastFace = best;
    }

    bool RunSegmentation(const uint8_t* bgra, uint32_t w, uint32_t h, const SamcamVideoConfig& cfg,
                         const uint8_t* phoneMask, uint32_t pmw, uint32_t pmh) {
        if (cfg.seg_engine == SAMCAM_SEG_PHONE && phoneMask && pmw > 0 && pmh > 0) {
            prevMaskW = pmw;
            prevMaskH = pmh;
            prevMask.resize(static_cast<size_t>(pmw) * pmh);
            for (size_t i = 0; i < prevMask.size(); ++i) {
                float curr = phoneMask[i] / 255.0f;
                prevMask[i] = 0.75f * curr + 0.25f * prevMask[i];
            }
            ResizeMaskBilinear(prevMask.data(), pmw, pmh, fullMask.data(), w, h, cfg.edge_softness);
            return true;
        }

        bool useModnet = false;
        if (cfg.seg_engine == SAMCAM_SEG_PC_QUALITY && modnetSess) useModnet = true;
        else if (cfg.seg_engine == SAMCAM_SEG_AUTO && modnetSess && cfg.perf_mode != SAMCAM_PERF_PERFORMANCE && dmlActive) useModnet = true;
        else if (!selfieSess && modnetSess) useModnet = true;

        uint32_t mw = 256, mh = 256;
        if (useModnet) {
            // Multiple of 32 matching aspect ratio
            if (cfg.perf_mode == SAMCAM_PERF_QUALITY) {
                mw = 512;
                mh = std::max(160u, ((static_cast<uint32_t>(512.0f * h / std::max(1u, w)) + 15) / 32) * 32);
            } else {
                mw = 384;
                mh = std::max(128u, ((static_cast<uint32_t>(384.0f * h / std::max(1u, w)) + 15) / 32) * 32);
            }
        }

        if (!useModnet && !selfieSess) return false;

        const size_t plane = static_cast<size_t>(mw) * mh;
        inputTensor.resize(plane * 3u);
        float* chR = inputTensor.data();
        float* chG = chR + plane;
        float* chB = chG + plane;

        for (uint32_t y = 0; y < mh; ++y) {
            uint32_t sy = std::min(h - 1, static_cast<uint32_t>((static_cast<uint64_t>(y) * h) / mh));
            const uint8_t* srow = bgra + static_cast<size_t>(sy) * w * 4u;
            for (uint32_t x = 0; x < mw; ++x) {
                uint32_t sx = std::min(w - 1, static_cast<uint32_t>((static_cast<uint64_t>(x) * w) / mw));
                const uint8_t* p = srow + sx * 4u;
                size_t idx = static_cast<size_t>(y) * mw + x;
                if (useModnet) {
                    chR[idx] = p[2] / 127.5f - 1.0f;
                    chG[idx] = p[1] / 127.5f - 1.0f;
                    chB[idx] = p[0] / 127.5f - 1.0f;
                } else {
                    chR[idx] = p[2] / 255.0f;
                    chG[idx] = p[1] / 255.0f;
                    chB[idx] = p[0] / 255.0f;
                }
            }
        }

        const int64_t inShape[4] = {1, 3, static_cast<int64_t>(mh), static_cast<int64_t>(mw)};
        Ort::Value inVal = Ort::Value::CreateTensor<float>(memInfo, inputTensor.data(), inputTensor.size(), inShape, 4);

        std::vector<Ort::Value> outs;
        if (useModnet) {
            const char* inNames[] = {"input"};
            const char* outNames[] = {"output"};
            outs = modnetSess->Run(Ort::RunOptions{nullptr}, inNames, &inVal, 1, outNames, 1);
        } else {
            const char* inNames[] = {"pixel_values"};
            const char* outNames[] = {"alphas"};
            outs = selfieSess->Run(Ort::RunOptions{nullptr}, inNames, &inVal, 1, outNames, 1);
        }

        const float* rawMask = outs[0].GetTensorData<float>();
        if (prevMaskW != mw || prevMaskH != mh) {
            prevMaskW = mw;
            prevMaskH = mh;
            prevMask.assign(rawMask, rawMask + plane);
        } else {
            // Temporal smoothing reduces flicker around hair & shoulders
            for (size_t i = 0; i < plane; ++i) {
                float curr = std::clamp(rawMask[i], 0.0f, 1.0f);
                float diff = std::fabs(curr - prevMask[i]);
                float alpha = diff > 0.25f ? 0.85f : 0.65f;
                prevMask[i] = alpha * curr + (1.0f - alpha) * prevMask[i];
            }
        }

        fullMask.resize(static_cast<size_t>(w) * h);
        ResizeMaskBilinear(prevMask.data(), mw, mh, fullMask.data(), w, h, cfg.edge_softness);
        return true;
    }

    void ApplyAutoFraming(const uint8_t* src, uint32_t w, uint32_t h, const SamcamVideoConfig& cfg,
                          std::vector<uint8_t>& out) {
        if ((frameCounter % 4) == 0) {
            RunYuNetFaceDetect(src, w, h);
        }
        FaceBox fb;
        {
            std::lock_guard<std::mutex> lk(faceMu);
            fb = lastFace;
        }
        float targetCx = 0.5f;
        float targetCy = 0.45f;
        float targetZoom = std::clamp(cfg.auto_frame_zoom, 1.0f, 2.2f);
        if (fb.valid) {
            targetCx = fb.x + fb.w * 0.5f;
            targetCy = fb.y + fb.h * 0.5f + cfg.auto_frame_headroom * 0.3f;
        }

        float deadzone = std::clamp(cfg.auto_frame_deadzone, 0.0f, 0.25f);
        float dx = targetCx - smoothCx;
        float dy = targetCy - smoothCy;
        if (std::fabs(dx) < deadzone) dx = 0.0f;
        if (std::fabs(dy) < deadzone) dy = 0.0f;

        float alpha = std::clamp(0.25f - cfg.auto_frame_smoothness * 0.21f, 0.03f, 0.30f);
        smoothCx += dx * alpha;
        smoothCy += dy * alpha;
        smoothZoom += (targetZoom - smoothZoom) * alpha;

        if (smoothZoom <= 1.01f) {
            out.assign(src, src + static_cast<size_t>(w) * h * 4u);
            return;
        }

        float cropW = w / smoothZoom;
        float cropH = h / smoothZoom;
        float x0 = std::clamp(smoothCx * w - cropW * 0.5f, 0.0f, static_cast<float>(w) - cropW);
        float y0 = std::clamp(smoothCy * h - cropH * 0.5f, 0.0f, static_cast<float>(h) - cropH);

        out.resize(static_cast<size_t>(w) * h * 4u);
        for (uint32_t y = 0; y < h; ++y) {
            float syf = y0 + (y * cropH) / h;
            uint32_t sy = std::min(h - 1, static_cast<uint32_t>(syf));
            const uint8_t* srow = src + static_cast<size_t>(sy) * w * 4u;
            uint8_t* drow = out.data() + static_cast<size_t>(y) * w * 4u;
            for (uint32_t x = 0; x < w; ++x) {
                float sxf = x0 + (x * cropW) / w;
                uint32_t sx = std::min(w - 1, static_cast<uint32_t>(sxf));
                const uint8_t* p = srow + sx * 4u;
                drow[x * 4 + 0] = p[0];
                drow[x * 4 + 1] = p[1];
                drow[x * 4 + 2] = p[2];
                drow[x * 4 + 3] = 255;
            }
        }
    }

    void ApplySkinSmoothing(uint8_t* buf, uint32_t w, uint32_t h, const SamcamVideoConfig& cfg) {
        if (!cfg.skin_smooth_enabled || cfg.skin_smooth_intensity <= 0.01f) return;
        const float intensity = std::clamp(cfg.skin_smooth_intensity, 0.0f, 1.0f);
        const float detailKeep = std::clamp(cfg.skin_smooth_detail, 0.0f, 1.0f);

        // Downscale 2x for fast edge-preserving skin blur
        const uint32_t dw = std::max(32u, w / 2u);
        const uint32_t dh = std::max(32u, h / 2u);
        bgDown.resize(static_cast<size_t>(dw) * dh * 4u);
        for (uint32_t y = 0; y < dh; ++y) {
            const uint8_t* srow = buf + static_cast<size_t>(std::min(h - 1, y * 2u)) * w * 4u;
            uint8_t* drow = bgDown.data() + static_cast<size_t>(y) * dw * 4u;
            for (uint32_t x = 0; x < dw; ++x) {
                const uint8_t* p = srow + std::min(w - 1, x * 2u) * 4u;
                drow[x * 4 + 0] = p[0];
                drow[x * 4 + 1] = p[1];
                drow[x * 4 + 2] = p[2];
                drow[x * 4 + 3] = 255;
            }
        }
        int rad = std::clamp(static_cast<int>(2 + intensity * 6.0f), 2, 8);
        FastBoxBlurBGRA(bgDown, bgTmp, dw, dh, rad);

        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* brow = bgDown.data() + static_cast<size_t>(std::min(dh - 1, y / 2u)) * dw * 4u;
            uint8_t* drow = buf + static_cast<size_t>(y) * w * 4u;
            for (uint32_t x = 0; x < w; ++x) {
                uint8_t* p = drow + x * 4u;
                const uint8_t* bp = brow + std::min(dw - 1, x / 2u) * 4u;

                // YCbCr skin-tone mask
                float r = p[2], g = p[1], b = p[0];
                float cb = 128.0f - 0.168736f * r - 0.331264f * g + 0.5f * b;
                float cr = 128.0f + 0.5f * r - 0.418688f * g - 0.081312f * b;
                if (cb >= 77.0f && cb <= 127.0f && cr >= 133.0f && cr <= 173.0f) {
                    // Edge-preserving check: avoid blurring sharp hair/eye edges
                    int diff = std::abs(static_cast<int>(p[0]) - static_cast<int>(bp[0])) +
                               std::abs(static_cast<int>(p[1]) - static_cast<int>(bp[1])) +
                               std::abs(static_cast<int>(p[2]) - static_cast<int>(bp[2]));
                    float edgeFactor = std::clamp(1.0f - (diff / 140.0f) * (0.4f + detailKeep * 0.6f), 0.0f, 1.0f);
                    float blend = intensity * edgeFactor * 0.82f;
                    p[0] = ClampFloatU8(p[0] + (bp[0] - p[0]) * blend);
                    p[1] = ClampFloatU8(p[1] + (bp[1] - p[1]) * blend);
                    p[2] = ClampFloatU8(p[2] + (bp[2] - p[2]) * blend);
                }
            }
        }
    }

    void ApplyAutoLighting(uint8_t* buf, uint32_t w, uint32_t h, const SamcamVideoConfig& cfg) {
        if (!cfg.auto_light_enabled || cfg.auto_light_strength <= 0.01f) return;
        const float str = std::clamp(cfg.auto_light_strength, 0.0f, 1.0f);
        const float warm = std::clamp(cfg.auto_light_warmth, -1.0f, 1.0f);
        FaceBox fb;
        {
            std::lock_guard<std::mutex> lk(faceMu);
            fb = lastFace;
        }
        float cx = fb.valid ? (fb.x + fb.w * 0.5f) : 0.5f;
        float cy = fb.valid ? (fb.y + fb.h * 0.45f) : 0.42f;
        float rad = fb.valid ? std::max(0.22f, fb.w * 1.4f) : 0.35f;
        float invRad2 = 1.0f / (rad * rad);

        for (uint32_t y = 0; y < h; ++y) {
            float ny = static_cast<float>(y) / h;
            float dy = ny - cy;
            uint8_t* row = buf + static_cast<size_t>(y) * w * 4u;
            for (uint32_t x = 0; x < w; ++x) {
                float nx = static_cast<float>(x) / w;
                float dx = nx - cx;
                float d2 = dx * dx + dy * dy;
                float glow = std::max(0.0f, 1.0f - d2 * invRad2);
                float boost = 1.0f + str * (0.20f + 0.35f * glow);
                uint8_t* p = row + x * 4u;
                // Shadow lift + subtle studio key-light warmth
                float b = p[0] * boost + str * 10.0f * (1.0f - warm * 0.4f);
                float g = p[1] * boost + str * 10.0f;
                float r = p[2] * boost + str * 10.0f * (1.0f + warm * 0.5f);
                p[0] = ClampFloatU8(b);
                p[1] = ClampFloatU8(g);
                p[2] = ClampFloatU8(r);
            }
        }
    }

    void ApplyEyeContact(uint8_t* buf, uint32_t w, uint32_t h, const SamcamVideoConfig& cfg) {
        if (!cfg.eye_contact_enabled || cfg.eye_contact_strength <= 0.01f) return;
        FaceBox fb;
        {
            std::lock_guard<std::mutex> lk(faceMu);
            fb = lastFace;
        }
        if (!fb.valid) return;
        // Subtle horizontal/vertical gaze centering in the upper-middle eye band
        int x0 = std::clamp(static_cast<int>((fb.x + fb.w * 0.18f) * w), 4, static_cast<int>(w) - 5);
        int x1 = std::clamp(static_cast<int>((fb.x + fb.w * 0.82f) * w), x0 + 4, static_cast<int>(w) - 4);
        int y0 = std::clamp(static_cast<int>((fb.y + fb.h * 0.24f) * h), 4, static_cast<int>(h) - 5);
        int y1 = std::clamp(static_cast<int>((fb.y + fb.h * 0.44f) * h), y0 + 4, static_cast<int>(h) - 4);

        float offsetNorm = 0.5f - (fb.x + fb.w * 0.5f);
        int shiftX = static_cast<int>(std::clamp(offsetNorm * 8.0f * cfg.eye_contact_strength, -4.0f, 4.0f));
        int shiftY = static_cast<int>(std::clamp(-2.0f * cfg.eye_contact_strength, -3.0f, 0.0f));
        if (shiftX == 0 && shiftY == 0) return;

        for (int y = y0; y < y1; ++y) {
            int sy = std::clamp(y - shiftY, 0, static_cast<int>(h) - 1);
            uint8_t* drow = buf + static_cast<size_t>(y) * w * 4u;
            const uint8_t* srow = buf + static_cast<size_t>(sy) * w * 4u;
            for (int x = x0; x < x1; ++x) {
                int sx = std::clamp(x - shiftX, 0, static_cast<int>(w) - 1);
                float alpha = 0.45f * cfg.eye_contact_strength;
                uint8_t* dp = drow + x * 4u;
                const uint8_t* sp = srow + sx * 4u;
                dp[0] = ClampFloatU8(dp[0] + (sp[0] - dp[0]) * alpha);
                dp[1] = ClampFloatU8(dp[1] + (sp[1] - dp[1]) * alpha);
                dp[2] = ClampFloatU8(dp[2] + (sp[2] - dp[2]) * alpha);
            }
        }
    }

    void ApplyColorAdjustments(uint8_t* buf, uint32_t w, uint32_t h, const SamcamVideoConfig& cfg) {
        bool needColor = (cfg.lut_preset != 0 ||
                          cfg.film_grain > 0.005f ||
                          std::fabs(cfg.brightness) > 0.005f ||
                          std::fabs(cfg.contrast - 1.0f) > 0.005f ||
                          std::fabs(cfg.saturation - 1.0f) > 0.005f ||
                          std::fabs(cfg.gamma - 1.0f) > 0.005f ||
                          std::fabs(cfg.temperature) > 0.005f ||
                          std::fabs(cfg.tint) > 0.005f);
        if (!needColor) return;

        float lutContrast = cfg.contrast;
        float lutSat = cfg.saturation;
        float lutTemp = cfg.temperature;
        float lutBright = cfg.brightness;
        if (cfg.lut_preset == 1) { // Clean Studio
            lutContrast *= 1.08f; lutSat *= 1.06f; lutBright += 0.03f;
        } else if (cfg.lut_preset == 2) { // Moody Film
            lutContrast *= 1.18f; lutSat *= 0.78f; lutBright -= 0.05f; lutTemp -= 0.10f;
        } else if (cfg.lut_preset == 3) { // Cyberpunk Cool
            lutContrast *= 1.15f; lutSat *= 1.25f; lutTemp -= 0.35f;
        } else if (cfg.lut_preset == 4) { // Warm Creator
            lutContrast *= 1.06f; lutSat *= 1.12f; lutTemp += 0.28f;
        } else if (cfg.lut_preset == 5) { // Monochrome
            lutContrast *= 1.20f; lutSat = 0.0f;
        }

        // Precompute gamma LUT
        uint8_t gammaLut[256];
        const float invGamma = 1.0f / std::clamp(cfg.gamma, 0.4f, 2.5f);
        const float contrast = std::clamp(lutContrast, 0.3f, 2.5f);
        const float bright = lutBright * 128.0f;

        for (int i = 0; i < 256; ++i) {
            float v = (i - 128.0f) * contrast + 128.0f + bright;
            v = std::clamp(v / 255.0f, 0.0f, 1.0f);
            gammaLut[i] = ClampFloatU8(std::pow(v, invGamma) * 255.0f);
        }

        const float sat = std::clamp(lutSat, 0.0f, 2.5f);
        const float tempR = lutTemp * 28.0f;
        const float tempB = -lutTemp * 28.0f;
        const float tintG = -cfg.tint * 20.0f;
        const float grainAmp = std::clamp(cfg.film_grain, 0.0f, 1.0f) * 18.0f;
        uint32_t seed = static_cast<uint32_t>(frameCounter * 747796405u + 2891336453u);

        const size_t n = static_cast<size_t>(w) * h;
        for (size_t i = 0; i < n; ++i) {
            uint8_t* p = buf + i * 4u;
            float b = gammaLut[p[0]] + tempB;
            float g = gammaLut[p[1]] + tintG;
            float r = gammaLut[p[2]] + tempR;

            if (std::fabs(sat - 1.0f) > 0.005f) {
                float lum = 0.114f * b + 0.587f * g + 0.299f * r;
                b = lum + (b - lum) * sat;
                g = lum + (g - lum) * sat;
                r = lum + (r - lum) * sat;
            }
            if (grainAmp > 0.1f) {
                seed = seed * 1664525u + 1013904223u;
                float nval = ((static_cast<int>((seed >> 24) & 0xFF) - 128) / 128.0f) * grainAmp;
                b += nval; g += nval; r += nval;
            }
            p[0] = ClampFloatU8(b);
            p[1] = ClampFloatU8(g);
            p[2] = ClampFloatU8(r);
        }
    }
};

AiProcessor::AiProcessor(const std::wstring& modelsDir, int gpuMode)
    : m_impl(std::make_unique<Impl>(modelsDir, gpuMode)) {}

AiProcessor::~AiProcessor() = default;

std::string AiProcessor::activeProviderName() const {
    return m_impl->providerName;
}

FaceBox AiProcessor::lastFace() const {
    std::lock_guard<std::mutex> lk(m_impl->faceMu);
    return m_impl->lastFace;
}

void AiProcessor::processFrame(
    const uint8_t* srcBGRA, uint32_t sw, uint32_t sh,
    const SamcamVideoConfig& cfg,
    const uint8_t* phoneMask, uint32_t pmw, uint32_t pmh,
    std::vector<uint8_t>& outBGRA,
    uint32_t& outW, uint32_t& outH,
    double& outAiMs) {
    outAiMs = 0.0;
    if (!srcBGRA || sw == 0 || sh == 0) return;

    m_impl->frameCounter++;

    // 1. Orientation (rotation + flips + mirror)
    bool effFlipH = (cfg.flip_h != 0) ^ (cfg.mirror_preview != 0);
    TransformOrientation(srcBGRA, sw, sh, m_impl->workOrient, outW, outH, cfg.rotate_deg, effFlipH, cfg.flip_v != 0);

    // 2. Auto-framing (optional face tracking crop)
    const uint8_t* activeSrc = m_impl->workOrient.data();
    if (cfg.auto_frame_enabled) {
        m_impl->ApplyAutoFraming(m_impl->workOrient.data(), outW, outH, cfg, m_impl->workCrop);
        activeSrc = m_impl->workCrop.data();
    }

    const size_t totalBytes = static_cast<size_t>(outW) * outH * 4u;
    outBGRA.resize(totalBytes);
    std::memcpy(outBGRA.data(), activeSrc, totalBytes);

    // 3. Smart AI & Pro FX (Skin Smoothing, Auto-Lighting, Eye Contact, Color/LUT)
    if ((cfg.eye_contact_enabled || cfg.auto_light_enabled) && !cfg.auto_frame_enabled && (m_impl->frameCounter % 6) == 0) {
        m_impl->RunYuNetFaceDetect(outBGRA.data(), outW, outH);
    }
    m_impl->ApplySkinSmoothing(outBGRA.data(), outW, outH, cfg);
    m_impl->ApplyAutoLighting(outBGRA.data(), outW, outH, cfg);
    m_impl->ApplyEyeContact(outBGRA.data(), outW, outH, cfg);
    m_impl->ApplyColorAdjustments(outBGRA.data(), outW, outH, cfg);

    // 4. AI Background Segmentation & Compositing
    if (cfg.bg_mode != SAMCAM_BG_OFF) {
        auto t0 = std::chrono::steady_clock::now();
        m_impl->fullMask.resize(static_cast<size_t>(outW) * outH);
        bool hasMask = m_impl->RunSegmentation(outBGRA.data(), outW, outH, cfg, phoneMask, pmw, pmh);
        auto t1 = std::chrono::steady_clock::now();
        outAiMs = std::chrono::duration<double, std::milli>(t1 - t0).count();

        if (hasMask) {
            const uint8_t* mask = m_impl->fullMask.data();
            const size_t pxCount = static_cast<size_t>(outW) * outH;

            if (cfg.bg_mode == SAMCAM_BG_BLUR) {
                // Downscale by 4x -> 3-pass separable box blur -> bilinear upscale composite
                uint32_t bw = std::max(32u, outW / 4u);
                uint32_t bh = std::max(32u, outH / 4u);
                m_impl->bgDown.resize(static_cast<size_t>(bw) * bh * 4u);
                for (uint32_t y = 0; y < bh; ++y) {
                    uint32_t sy = std::min(outH - 1, (y * outH) / bh);
                    const uint8_t* srow = outBGRA.data() + static_cast<size_t>(sy) * outW * 4u;
                    uint8_t* drow = m_impl->bgDown.data() + static_cast<size_t>(y) * bw * 4u;
                    for (uint32_t x = 0; x < bw; ++x) {
                        uint32_t sx = std::min(outW - 1, (x * outW) / bw);
                        const uint8_t* p = srow + sx * 4u;
                        drow[x * 4 + 0] = p[0]; drow[x * 4 + 1] = p[1]; drow[x * 4 + 2] = p[2]; drow[x * 4 + 3] = 255;
                    }
                }
                int rad = std::clamp(static_cast<int>(2 + cfg.blur_intensity * 16.0f), 2, 20);
                FastBoxBlurBGRA(m_impl->bgDown, m_impl->bgTmp, bw, bh, rad);

                std::vector<uint32_t> bxLut(outW);
                for (uint32_t x = 0; x < outW; ++x) bxLut[x] = std::min(bw - 1, (x * bw) / outW);

                for (uint32_t y = 0; y < outH; ++y) {
                    uint32_t by = std::min(bh - 1, (y * bh) / outH);
                    const uint8_t* brow = m_impl->bgDown.data() + static_cast<size_t>(by) * bw * 4u;
                    uint8_t* dst = outBGRA.data() + static_cast<size_t>(y) * outW * 4u;
                    const uint8_t* mrow = mask + static_cast<size_t>(y) * outW;
                    for (uint32_t x = 0; x < outW; ++x) {
                        uint32_t a = mrow[x];
                        if (a >= 253) continue;
                        const uint8_t* bp = brow + bxLut[x] * 4u;
                        uint32_t ia = 256u - a;
                        uint8_t* dp = dst + x * 4u;
                        dp[0] = static_cast<uint8_t>((dp[0] * a + bp[0] * ia) >> 8);
                        dp[1] = static_cast<uint8_t>((dp[1] * a + bp[1] * ia) >> 8);
                        dp[2] = static_cast<uint8_t>((dp[2] * a + bp[2] * ia) >> 8);
                        dp[3] = 255;
                    }
                }
            } else if (cfg.bg_mode == SAMCAM_BG_DIM) {
                float keep = std::clamp(1.0f - cfg.dim_amount * 0.85f, 0.08f, 1.0f);
                for (size_t i = 0; i < pxCount; ++i) {
                    float a = mask[i] / 255.0f;
                    float factor = a + (1.0f - a) * keep;
                    uint8_t* dp = outBGRA.data() + i * 4u;
                    dp[0] = static_cast<uint8_t>(dp[0] * factor);
                    dp[1] = static_cast<uint8_t>(dp[1] * factor);
                    dp[2] = static_cast<uint8_t>(dp[2] * factor);
                    dp[3] = 255;
                }
            } else if (cfg.bg_mode == SAMCAM_BG_TRANSPARENT) {
                for (size_t i = 0; i < pxCount; ++i) {
                    uint8_t a = mask[i];
                    uint8_t* dp = outBGRA.data() + i * 4u;
                    dp[0] = static_cast<uint8_t>((dp[0] * a) / 255u);
                    dp[1] = static_cast<uint8_t>((dp[1] * a) / 255u);
                    dp[2] = static_cast<uint8_t>((dp[2] * a) / 255u);
                    dp[3] = a;
                }
            } else if (cfg.bg_mode == SAMCAM_BG_SOLID || cfg.bg_mode == SAMCAM_BG_GREENSCREEN) {
                uint8_t sb = 0, sg = 255, sr = 0;
                if (cfg.bg_mode == SAMCAM_BG_SOLID) {
                    sb = static_cast<uint8_t>(cfg.solid_color_bgra & 0xFF);
                    sg = static_cast<uint8_t>((cfg.solid_color_bgra >> 8) & 0xFF);
                    sr = static_cast<uint8_t>((cfg.solid_color_bgra >> 16) & 0xFF);
                }
                for (size_t i = 0; i < pxCount; ++i) {
                    uint32_t a = mask[i];
                    uint32_t ia = 255u - a;
                    uint8_t* dp = outBGRA.data() + i * 4u;
                    dp[0] = static_cast<uint8_t>((dp[0] * a + sb * ia) / 255u);
                    dp[1] = static_cast<uint8_t>((dp[1] * a + sg * ia) / 255u);
                    dp[2] = static_cast<uint8_t>((dp[2] * a + sr * ia) / 255u);
                    dp[3] = 255;
                }
            } else if (cfg.bg_mode == SAMCAM_BG_IMAGE) {
                if (m_impl->loadedBgImgPath != cfg.bg_media_path) {
                    m_impl->loadedBgImgPath = cfg.bg_media_path;
                    m_impl->bgImageBGRA.clear();
                    m_impl->bgImageW = 0; m_impl->bgImageH = 0;
                    LoadImageFileBGRA(cfg.bg_media_path, m_impl->bgImageBGRA, m_impl->bgImageW, m_impl->bgImageH);
                }
                if (!m_impl->bgImageBGRA.empty() && m_impl->bgImageW > 0 && m_impl->bgImageH > 0) {
                    for (uint32_t y = 0; y < outH; ++y) {
                        uint32_t by = (y * m_impl->bgImageH) / outH;
                        const uint8_t* brow = m_impl->bgImageBGRA.data() + static_cast<size_t>(by) * m_impl->bgImageW * 4u;
                        uint8_t* dst = outBGRA.data() + static_cast<size_t>(y) * outW * 4u;
                        const uint8_t* mrow = mask + static_cast<size_t>(y) * outW;
                        for (uint32_t x = 0; x < outW; ++x) {
                            uint32_t bx = (x * m_impl->bgImageW) / outW;
                            const uint8_t* bp = brow + bx * 4u;
                            uint32_t a = mrow[x];
                            uint32_t ia = 255u - a;
                            uint8_t* dp = dst + x * 4u;
                            dp[0] = static_cast<uint8_t>((dp[0] * a + bp[0] * ia) / 255u);
                            dp[1] = static_cast<uint8_t>((dp[1] * a + bp[1] * ia) / 255u);
                            dp[2] = static_cast<uint8_t>((dp[2] * a + bp[2] * ia) / 255u);
                            dp[3] = 255;
                        }
                    }
                }
            } else if (cfg.bg_mode == SAMCAM_BG_VIDEO) {
                if (m_impl->StepBgVideo(cfg.bg_media_path) && m_impl->bgVideoW > 0 && m_impl->bgVideoH > 0) {
                    for (uint32_t y = 0; y < outH; ++y) {
                        uint32_t by = (y * m_impl->bgVideoH) / outH;
                        const uint8_t* brow = m_impl->bgVideoBGRA.data() + static_cast<size_t>(by) * m_impl->bgVideoW * 4u;
                        uint8_t* dst = outBGRA.data() + static_cast<size_t>(y) * outW * 4u;
                        const uint8_t* mrow = mask + static_cast<size_t>(y) * outW;
                        for (uint32_t x = 0; x < outW; ++x) {
                            uint32_t bx = (x * m_impl->bgVideoW) / outW;
                            const uint8_t* bp = brow + bx * 4u;
                            uint32_t a = mrow[x];
                            uint32_t ia = 255u - a;
                            uint8_t* dp = dst + x * 4u;
                            dp[0] = static_cast<uint8_t>((dp[0] * a + bp[0] * ia) / 255u);
                            dp[1] = static_cast<uint8_t>((dp[1] * a + bp[1] * ia) / 255u);
                            dp[2] = static_cast<uint8_t>((dp[2] * a + bp[2] * ia) / 255u);
                            dp[3] = 255;
                        }
                    }
                }
            }
        }
    }
}

} // namespace samcam_ai
