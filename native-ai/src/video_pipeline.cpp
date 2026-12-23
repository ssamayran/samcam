#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include "video_pipeline.hpp"

#include <windows.h>
#include <wincodec.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <algorithm>
#include <chrono>
#include <cstring>
#include <mutex>

namespace samcam_ai {

namespace {

enum AVPixelFormat GetHwFormatCallback(AVCodecContext* ctx, const enum AVPixelFormat* pix_fmts) {
    const auto* wanted = static_cast<const AVPixelFormat*>(ctx->opaque);
    for (const enum AVPixelFormat* p = pix_fmts; *p != AV_PIX_FMT_NONE; p++) {
        if (wanted && *p == *wanted) return *p;
    }
    for (const enum AVPixelFormat* p = pix_fmts; *p != AV_PIX_FMT_NONE; p++) {
        return *p;
    }
    return AV_PIX_FMT_NONE;
}

std::string WideToUtf8(const wchar_t* w) {
    if (!w || !w[0]) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    std::string out(len > 0 ? len - 1 : 0, '\0');
    if (len > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len, nullptr, nullptr);
    return out;
}

} // namespace

// ================= HardwareDecoder =================
struct HardwareDecoder::Impl {
    int gpuMode = SAMCAM_GPU_AUTO;
    int currentCodec = -1;
    AVCodecContext* ctx = nullptr;
    AVBufferRef* hwDevCtx = nullptr;
    AVPixelFormat hwPixFmt = AV_PIX_FMT_NONE;
    AVFrame* frame = nullptr;
    AVFrame* swFrame = nullptr;
    AVPacket* pkt = nullptr;
    SwsContext* sws = nullptr;
    int swsW = 0, swsH = 0;
    AVPixelFormat swsFmt = AV_PIX_FMT_NONE;
    std::string decName = "Uninitialized";
    std::string lastErr;
    bool hwFailed = false;

    explicit Impl(int gm) : gpuMode(gm) {
        frame = av_frame_alloc();
        swFrame = av_frame_alloc();
        pkt = av_packet_alloc();
    }

    ~Impl() {
        Close();
        if (frame) av_frame_free(&frame);
        if (swFrame) av_frame_free(&swFrame);
        if (pkt) av_packet_free(&pkt);
    }

    void Close() {
        if (sws) { sws_freeContext(sws); sws = nullptr; }
        swsW = 0; swsH = 0; swsFmt = AV_PIX_FMT_NONE;
        if (ctx) { avcodec_free_context(&ctx); ctx = nullptr; }
        if (hwDevCtx) { av_buffer_unref(&hwDevCtx); hwDevCtx = nullptr; }
        hwPixFmt = AV_PIX_FMT_NONE;
    }

    bool Init(int codecId, bool allowHw) {
        Close();
        currentCodec = codecId;
        const AVCodecID avId = (codecId == 1) ? AV_CODEC_ID_HEVC : AV_CODEC_ID_H264;
        const AVCodec* dec = avcodec_find_decoder(avId);
        if (!dec) {
            lastErr = "FFmpeg decoder missing for codec";
            return false;
        }

        auto tryHwType = [&](AVHWDeviceType hwType, const char* label) -> bool {
            AVPixelFormat targetFmt = AV_PIX_FMT_NONE;
            for (int i = 0;; ++i) {
                const AVCodecHWConfig* cfg = avcodec_get_hw_config(dec, i);
                if (!cfg) break;
                if ((cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX) && cfg->device_type == hwType) {
                    targetFmt = cfg->pix_fmt;
                    break;
                }
            }
            if (targetFmt == AV_PIX_FMT_NONE) return false;

            AVBufferRef* dev = nullptr;
            if (av_hwdevice_ctx_create(&dev, hwType, nullptr, nullptr, 0) < 0) return false;

            AVCodecContext* c = avcodec_alloc_context3(dec);
            if (!c) { av_buffer_unref(&dev); return false; }
            c->flags |= AV_CODEC_FLAG_LOW_DELAY;
            c->flags2 |= AV_CODEC_FLAG2_FAST;
            // Single worker thread avoids multi-frame decoder pipeline lag on HW NVDEC/D3D11VA
            c->thread_count = 1;
            c->delay = 0;
            hwPixFmt = targetFmt;
            c->opaque = &hwPixFmt;
            c->get_format = GetHwFormatCallback;
            c->hw_device_ctx = av_buffer_ref(dev);

            if (avcodec_open2(c, dec, nullptr) < 0) {
                avcodec_free_context(&c);
                av_buffer_unref(&dev);
                return false;
            }
            ctx = c;
            hwDevCtx = dev;
            decName = label;
            return true;
        };

        if (allowHw && gpuMode != SAMCAM_GPU_CPU) {
            if (gpuMode == SAMCAM_GPU_AUTO || gpuMode == SAMCAM_GPU_NVIDIA) {
                if (tryHwType(AV_HWDEVICE_TYPE_CUDA, codecId == 1 ? "CUDA NVDEC (HEVC)" : "CUDA NVDEC (H.264)")) {
                    return true;
                }
            }
            if (gpuMode == SAMCAM_GPU_AUTO || gpuMode == SAMCAM_GPU_D3D11 || gpuMode == SAMCAM_GPU_NVIDIA) {
                if (tryHwType(AV_HWDEVICE_TYPE_D3D11VA, codecId == 1 ? "D3D11VA (HEVC)" : "D3D11VA (H.264)")) {
                    return true;
                }
            }
        }

        // Software CPU fallback
        ctx = avcodec_alloc_context3(dec);
        if (!ctx) return false;
        ctx->flags |= AV_CODEC_FLAG_LOW_DELAY;
        ctx->flags2 |= AV_CODEC_FLAG2_FAST;
        ctx->thread_type = FF_THREAD_SLICE;
        ctx->thread_count = 4;
        ctx->delay = 0;
        if (avcodec_open2(ctx, dec, nullptr) < 0) {
            avcodec_free_context(&ctx);
            lastErr = "Failed to open software video decoder";
            return false;
        }
        decName = (codecId == 1) ? "FFmpeg CPU (HEVC)" : "FFmpeg CPU (H.264)";
        return true;
    }
};

HardwareDecoder::HardwareDecoder(int gpuMode) : m_impl(std::make_unique<Impl>(gpuMode)) {}
HardwareDecoder::~HardwareDecoder() = default;

std::string HardwareDecoder::activeDecoderName() const { return m_impl->decName; }
std::string HardwareDecoder::lastError() const { return m_impl->lastErr; }

bool HardwareDecoder::decodePacket(
    int codecId, const uint8_t* data, size_t len,
    std::vector<uint8_t>& outBGRA, uint32_t& outW, uint32_t& outH, double& outDecodeMs) {
    outDecodeMs = 0.0;
    if (!data || len == 0) return false;
    auto t0 = std::chrono::steady_clock::now();

    if (!m_impl->ctx || m_impl->currentCodec != codecId) {
        if (!m_impl->Init(codecId, !m_impl->hwFailed)) return false;
    }

    av_packet_unref(m_impl->pkt);
    m_impl->pkt->data = const_cast<uint8_t*>(data);
    m_impl->pkt->size = static_cast<int>(len);

    int ret = avcodec_send_packet(m_impl->ctx, m_impl->pkt);
    if (ret < 0 && m_impl->hwDevCtx && !m_impl->hwFailed) {
        // Fallback to CPU cleanly if HW decoder rejects stream
        m_impl->hwFailed = true;
        if (!m_impl->Init(codecId, false)) return false;
        ret = avcodec_send_packet(m_impl->ctx, m_impl->pkt);
    }
    if (ret < 0) {
        m_impl->lastErr = "avcodec_send_packet failed";
        return false;
    }

    bool gotFrame = false;
    while (true) {
        ret = avcodec_receive_frame(m_impl->ctx, m_impl->frame);
        if (ret == AVERROR(EAGAIN) || ret == AVERROR_EOF) break;
        if (ret < 0) {
            if (m_impl->hwDevCtx && !m_impl->hwFailed) {
                m_impl->hwFailed = true;
                m_impl->Init(codecId, false);
            }
            break;
        }

        AVFrame* srcFrame = m_impl->frame;
        if (srcFrame->format == m_impl->hwPixFmt && m_impl->hwDevCtx) {
            av_frame_unref(m_impl->swFrame);
            if (av_hwframe_transfer_data(m_impl->swFrame, srcFrame, 0) < 0) {
                av_frame_unref(m_impl->frame);
                continue;
            }
            srcFrame = m_impl->swFrame;
        }

        const int w = srcFrame->width;
        const int h = srcFrame->height;
        const AVPixelFormat fmt = static_cast<AVPixelFormat>(srcFrame->format);
        if (w <= 0 || h <= 0 || fmt == AV_PIX_FMT_NONE) {
            av_frame_unref(m_impl->frame);
            continue;
        }

        if (!m_impl->sws || m_impl->swsW != w || m_impl->swsH != h || m_impl->swsFmt != fmt) {
            if (m_impl->sws) sws_freeContext(m_impl->sws);
            m_impl->sws = sws_getContext(w, h, fmt, w, h, AV_PIX_FMT_BGRA, SWS_FAST_BILINEAR, nullptr, nullptr, nullptr);
            m_impl->swsW = w;
            m_impl->swsH = h;
            m_impl->swsFmt = fmt;
        }
        if (!m_impl->sws) {
            av_frame_unref(m_impl->frame);
            continue;
        }

        outW = static_cast<uint32_t>(w);
        outH = static_cast<uint32_t>(h);
        outBGRA.resize(static_cast<size_t>(w) * h * 4u);
        uint8_t* dstSlice[1] = { outBGRA.data() };
        int dstStride[1] = { w * 4 };
        sws_scale(m_impl->sws, srcFrame->data, srcFrame->linesize, 0, h, dstSlice, dstStride);
        gotFrame = true;
        av_frame_unref(m_impl->frame);
    }

    auto t1 = std::chrono::steady_clock::now();
    outDecodeMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return gotFrame;
}

// ================= Mp4Recorder =================
struct Mp4Recorder::Impl {
    std::mutex mu;
    bool active = false;
    bool paused = false;
    std::string encName = "None";
    std::string lastErr;
    std::string outPathUtf8;

    AVFormatContext* fmtCtx = nullptr;
    AVStream* vStream = nullptr;
    AVCodecContext* vEnc = nullptr;
    SwsContext* vSws = nullptr;
    AVFrame* vFrame = nullptr;
    int width = 1920, height = 1080, fps = 30;
    int swsInW = 0, swsInH = 0;

    bool hasAudio = false;
    AVStream* aStream = nullptr;
    AVCodecContext* aEnc = nullptr;
    SwrContext* aSwr = nullptr;
    AVFrame* aFrame = nullptr;
    std::vector<float> audioFifo;
    int64_t nextAudioPts = 0;

    std::chrono::steady_clock::time_point startTime;
    std::chrono::steady_clock::time_point pauseStart;
    double pausedAccumSec = 0.0;
    int64_t vFrameIdx = 0;
    uint64_t approxBytes = 0;

    ~Impl() { StopInternal(); }

    void StopInternal() {
        if (!active && !fmtCtx) return;
        active = false;

        if (vEnc && fmtCtx) {
            avcodec_send_frame(vEnc, nullptr);
            AVPacket* pkt = av_packet_alloc();
            while (avcodec_receive_packet(vEnc, pkt) == 0) {
                av_packet_rescale_ts(pkt, vEnc->time_base, vStream->time_base);
                pkt->stream_index = vStream->index;
                av_interleaved_write_frame(fmtCtx, pkt);
                av_packet_unref(pkt);
            }
            av_packet_free(&pkt);
        }
        if (aEnc && fmtCtx) {
            avcodec_send_frame(aEnc, nullptr);
            AVPacket* pkt = av_packet_alloc();
            while (avcodec_receive_packet(aEnc, pkt) == 0) {
                av_packet_rescale_ts(pkt, aEnc->time_base, aStream->time_base);
                pkt->stream_index = aStream->index;
                av_interleaved_write_frame(fmtCtx, pkt);
                av_packet_unref(pkt);
            }
            av_packet_free(&pkt);
        }
        if (fmtCtx) {
            av_write_trailer(fmtCtx);
            if (!(fmtCtx->oformat->flags & AVFMT_NOFILE) && fmtCtx->pb) {
                avio_closep(&fmtCtx->pb);
            }
            avformat_free_context(fmtCtx);
            fmtCtx = nullptr;
        }
        if (vSws) { sws_freeContext(vSws); vSws = nullptr; }
        if (vFrame) { av_frame_free(&vFrame); vFrame = nullptr; }
        if (vEnc) { avcodec_free_context(&vEnc); vEnc = nullptr; }
        if (aSwr) { swr_free(&aSwr); aSwr = nullptr; }
        if (aFrame) { av_frame_free(&aFrame); aFrame = nullptr; }
        if (aEnc) { avcodec_free_context(&aEnc); aEnc = nullptr; }
        vStream = nullptr;
        aStream = nullptr;
        audioFifo.clear();
        swsInW = 0; swsInH = 0;
    }
};

Mp4Recorder::Mp4Recorder() : m_impl(std::make_unique<Impl>()) {}
Mp4Recorder::~Mp4Recorder() = default;

bool Mp4Recorder::start(const wchar_t* mp4Path, int width, int height, int fps, int codecId, int bitrateKbps, bool withAudio, int gpuMode) {
    std::lock_guard<std::mutex> lk(m_impl->mu);
    m_impl->StopInternal();

    m_impl->outPathUtf8 = WideToUtf8(mp4Path);
    if (m_impl->outPathUtf8.empty()) {
        m_impl->lastErr = "Empty recording output path";
        return false;
    }
    m_impl->width = (width > 0 ? width : 1920) & ~1;
    m_impl->height = (height > 0 ? height : 1080) & ~1;
    m_impl->fps = std::clamp(fps, 15, 60);
    m_impl->paused = false;
    m_impl->pausedAccumSec = 0.0;
    m_impl->vFrameIdx = 0;
    m_impl->nextAudioPts = 0;
    m_impl->approxBytes = 0;

    if (avformat_alloc_output_context2(&m_impl->fmtCtx, nullptr, "mp4", m_impl->outPathUtf8.c_str()) < 0 || !m_impl->fmtCtx) {
        m_impl->lastErr = "Failed to create MP4 muxer context";
        return false;
    }

    const char* candidates[4] = {};
    if (codecId == 1) {
        candidates[0] = (gpuMode != SAMCAM_GPU_CPU) ? "hevc_nvenc" : nullptr;
        candidates[1] = (gpuMode != SAMCAM_GPU_CPU) ? "hevc_mf" : nullptr;
        candidates[2] = "libx265";
    } else {
        candidates[0] = (gpuMode != SAMCAM_GPU_CPU) ? "h264_nvenc" : nullptr;
        candidates[1] = (gpuMode != SAMCAM_GPU_CPU) ? "h264_mf" : nullptr;
        candidates[2] = "libx264";
    }

    const AVCodec* enc = nullptr;
    AVCodecContext* encCtx = nullptr;
    for (const char* name : candidates) {
        if (!name) continue;
        const AVCodec* c = avcodec_find_encoder_by_name(name);
        if (!c) continue;
        AVCodecContext* ctx = avcodec_alloc_context3(c);
        if (!ctx) continue;
        ctx->width = m_impl->width;
        ctx->height = m_impl->height;
        ctx->time_base = {1, m_impl->fps};
        ctx->framerate = {m_impl->fps, 1};
        ctx->pix_fmt = AV_PIX_FMT_NV12;
        if (std::strcmp(name, "libx264") == 0 || std::strcmp(name, "libx265") == 0) {
            ctx->pix_fmt = AV_PIX_FMT_YUV420P;
            av_opt_set(ctx->priv_data, "preset", "veryfast", 0);
            av_opt_set(ctx->priv_data, "tune", "zerolatency", 0);
        } else if (std::strstr(name, "nvenc")) {
            av_opt_set(ctx->priv_data, "preset", "p4", 0);
            av_opt_set(ctx->priv_data, "rc", "cbr", 0);
        }
        ctx->bit_rate = static_cast<int64_t>(std::max(1000, bitrateKbps)) * 1000LL;
        ctx->gop_size = m_impl->fps * 2;
        ctx->max_b_frames = 0;
        if (m_impl->fmtCtx->oformat->flags & AVFMT_GLOBALHEADER) {
            ctx->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
        }
        if (avcodec_open2(ctx, c, nullptr) >= 0) {
            enc = c;
            encCtx = ctx;
            m_impl->encName = name;
            break;
        }
        avcodec_free_context(&ctx);
    }

    if (!enc || !encCtx) {
        m_impl->lastErr = "No suitable H.264/HEVC encoder available";
        m_impl->StopInternal();
        return false;
    }

    m_impl->vEnc = encCtx;
    m_impl->vStream = avformat_new_stream(m_impl->fmtCtx, nullptr);
    avcodec_parameters_from_context(m_impl->vStream->codecpar, encCtx);
    m_impl->vStream->time_base = encCtx->time_base;

    m_impl->vFrame = av_frame_alloc();
    m_impl->vFrame->format = encCtx->pix_fmt;
    m_impl->vFrame->width = m_impl->width;
    m_impl->vFrame->height = m_impl->height;
    av_frame_get_buffer(m_impl->vFrame, 32);

    // Optional AAC Audio track
    m_impl->hasAudio = false;
    if (withAudio) {
        const AVCodec* aac = avcodec_find_encoder(AV_CODEC_ID_AAC);
        if (aac) {
            m_impl->aEnc = avcodec_alloc_context3(aac);
            m_impl->aEnc->sample_rate = 48000;
            av_channel_layout_default(&m_impl->aEnc->ch_layout, 2);
            m_impl->aEnc->sample_fmt = AV_SAMPLE_FMT_FLTP;
            m_impl->aEnc->bit_rate = 160000;
            if (m_impl->fmtCtx->oformat->flags & AVFMT_GLOBALHEADER) {
                m_impl->aEnc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
            }
            if (avcodec_open2(m_impl->aEnc, aac, nullptr) >= 0) {
                m_impl->aStream = avformat_new_stream(m_impl->fmtCtx, nullptr);
                avcodec_parameters_from_context(m_impl->aStream->codecpar, m_impl->aEnc);
                m_impl->aStream->time_base = {1, 48000};
                m_impl->aFrame = av_frame_alloc();
                m_impl->aFrame->format = AV_SAMPLE_FMT_FLTP;
                m_impl->aFrame->nb_samples = m_impl->aEnc->frame_size > 0 ? m_impl->aEnc->frame_size : 1024;
                av_channel_layout_copy(&m_impl->aFrame->ch_layout, &m_impl->aEnc->ch_layout);
                av_frame_get_buffer(m_impl->aFrame, 0);
                m_impl->hasAudio = true;
            } else {
                avcodec_free_context(&m_impl->aEnc);
            }
        }
    }

    if (!(m_impl->fmtCtx->oformat->flags & AVFMT_NOFILE)) {
        if (avio_open(&m_impl->fmtCtx->pb, m_impl->outPathUtf8.c_str(), AVIO_FLAG_WRITE) < 0) {
            m_impl->lastErr = "Failed to open MP4 output file for writing";
            m_impl->StopInternal();
            return false;
        }
    }
    if (avformat_write_header(m_impl->fmtCtx, nullptr) < 0) {
        m_impl->lastErr = "Failed to write MP4 header";
        m_impl->StopInternal();
        return false;
    }

    m_impl->startTime = std::chrono::steady_clock::now();
    m_impl->active = true;
    return true;
}

void Mp4Recorder::setPaused(bool paused) {
    std::lock_guard<std::mutex> lk(m_impl->mu);
    if (!m_impl->active || m_impl->paused == paused) return;
    if (paused) {
        m_impl->pauseStart = std::chrono::steady_clock::now();
    } else {
        auto now = std::chrono::steady_clock::now();
        m_impl->pausedAccumSec += std::chrono::duration<double>(now - m_impl->pauseStart).count();
    }
    m_impl->paused = paused;
}

void Mp4Recorder::pushVideoBGRA(const uint8_t* bgra, uint32_t sw, uint32_t sh) {
    std::lock_guard<std::mutex> lk(m_impl->mu);
    if (!m_impl->active || m_impl->paused || !bgra || sw == 0 || sh == 0) return;

    if (!m_impl->vSws || m_impl->swsInW != static_cast<int>(sw) || m_impl->swsInH != static_cast<int>(sh)) {
        if (m_impl->vSws) sws_freeContext(m_impl->vSws);
        m_impl->vSws = sws_getContext(
            static_cast<int>(sw), static_cast<int>(sh), AV_PIX_FMT_BGRA,
            m_impl->width, m_impl->height, m_impl->vEnc->pix_fmt,
            SWS_BILINEAR, nullptr, nullptr, nullptr);
        m_impl->swsInW = static_cast<int>(sw);
        m_impl->swsInH = static_cast<int>(sh);
    }
    if (!m_impl->vSws) return;

    av_frame_make_writable(m_impl->vFrame);
    const uint8_t* srcSlice[1] = { bgra };
    int srcStride[1] = { static_cast<int>(sw * 4u) };
    sws_scale(m_impl->vSws, srcSlice, srcStride, 0, static_cast<int>(sh),
              m_impl->vFrame->data, m_impl->vFrame->linesize);

    auto now = std::chrono::steady_clock::now();
    double elapsed = std::chrono::duration<double>(now - m_impl->startTime).count() - m_impl->pausedAccumSec;
    int64_t pts = static_cast<int64_t>(std::max(0.0, elapsed) * m_impl->fps + 0.5);
    if (pts <= m_impl->vFrameIdx && m_impl->vFrameIdx > 0) pts = m_impl->vFrameIdx + 1;
    m_impl->vFrameIdx = pts;
    m_impl->vFrame->pts = pts;

    if (avcodec_send_frame(m_impl->vEnc, m_impl->vFrame) >= 0) {
        AVPacket* pkt = av_packet_alloc();
        while (avcodec_receive_packet(m_impl->vEnc, pkt) == 0) {
            av_packet_rescale_ts(pkt, m_impl->vEnc->time_base, m_impl->vStream->time_base);
            pkt->stream_index = m_impl->vStream->index;
            m_impl->approxBytes += static_cast<uint64_t>(pkt->size);
            av_interleaved_write_frame(m_impl->fmtCtx, pkt);
            av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
    }
}

void Mp4Recorder::pushAudioPCM(const int16_t* pcm, size_t numFrames, int sampleRate, int channels) {
    std::lock_guard<std::mutex> lk(m_impl->mu);
    if (!m_impl->active || m_impl->paused || !m_impl->hasAudio || !pcm || numFrames == 0) return;

    // Resample / convert simple interleaved S16 -> planar float 48kHz stereo
    const int srcCh = std::max(1, channels);
    const double ratio = 48000.0 / static_cast<double>(std::max(8000, sampleRate));
    const size_t outFrames = static_cast<size_t>(numFrames * ratio);
    const size_t oldSz = m_impl->audioFifo.size();
    m_impl->audioFifo.resize(oldSz + outFrames * 2u);

    for (size_t i = 0; i < outFrames; ++i) {
        size_t si = std::min(numFrames - 1, static_cast<size_t>(i / ratio));
        float l = pcm[si * srcCh] / 32768.0f;
        float r = (srcCh > 1) ? (pcm[si * srcCh + 1] / 32768.0f) : l;
        m_impl->audioFifo[oldSz + i * 2 + 0] = l;
        m_impl->audioFifo[oldSz + i * 2 + 1] = r;
    }

    const int frameSize = m_impl->aFrame->nb_samples;
    while (m_impl->audioFifo.size() >= static_cast<size_t>(frameSize) * 2u) {
        av_frame_make_writable(m_impl->aFrame);
        float* ch0 = reinterpret_cast<float*>(m_impl->aFrame->data[0]);
        float* ch1 = reinterpret_cast<float*>(m_impl->aFrame->data[1]);
        for (int i = 0; i < frameSize; ++i) {
            ch0[i] = m_impl->audioFifo[i * 2 + 0];
            ch1[i] = m_impl->audioFifo[i * 2 + 1];
        }
        m_impl->audioFifo.erase(m_impl->audioFifo.begin(), m_impl->audioFifo.begin() + static_cast<ptrdiff_t>(frameSize * 2));
        m_impl->aFrame->pts = m_impl->nextAudioPts;
        m_impl->nextAudioPts += frameSize;

        if (avcodec_send_frame(m_impl->aEnc, m_impl->aFrame) >= 0) {
            AVPacket* pkt = av_packet_alloc();
            while (avcodec_receive_packet(m_impl->aEnc, pkt) == 0) {
                av_packet_rescale_ts(pkt, m_impl->aEnc->time_base, m_impl->aStream->time_base);
                pkt->stream_index = m_impl->aStream->index;
                m_impl->approxBytes += static_cast<uint64_t>(pkt->size);
                av_interleaved_write_frame(m_impl->fmtCtx, pkt);
                av_packet_unref(pkt);
            }
            av_packet_free(&pkt);
        }
    }
}

void Mp4Recorder::stop() {
    std::lock_guard<std::mutex> lk(m_impl->mu);
    m_impl->StopInternal();
}

bool Mp4Recorder::isActive() const { return m_impl->active; }
bool Mp4Recorder::isPaused() const { return m_impl->paused; }
double Mp4Recorder::elapsedSeconds() const {
    if (!m_impl->active) return 0.0;
    auto now = m_impl->paused ? m_impl->pauseStart : std::chrono::steady_clock::now();
    return std::max(0.0, std::chrono::duration<double>(now - m_impl->startTime).count() - m_impl->pausedAccumSec);
}
uint64_t Mp4Recorder::bytesWritten() const { return m_impl->approxBytes; }
std::string Mp4Recorder::encoderName() const { return m_impl->encName; }
std::string Mp4Recorder::lastError() const { return m_impl->lastErr; }

bool SaveScreenshotWIC(const wchar_t* path, const uint8_t* bgra, uint32_t w, uint32_t h) {
    if (!path || !bgra || w == 0 || h == 0) return false;
    HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    IWICImagingFactory* factory = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    if (FAILED(hr) || !factory) {
        if (SUCCEEDED(hrCo)) CoUninitialize();
        return false;
    }

    const std::wstring wp(path);
    const bool isJpg = (wp.size() >= 4 && (_wcsicmp(wp.c_str() + wp.size() - 4, L".jpg") == 0 ||
                                          (wp.size() >= 5 && _wcsicmp(wp.c_str() + wp.size() - 5, L".jpeg") == 0)));
    GUID fmtGuid = isJpg ? GUID_ContainerFormatJpeg : GUID_ContainerFormatPng;

    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    hr = factory->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(path, GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = factory->CreateEncoder(fmtGuid, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
    WICPixelFormatGUID pf = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&pf);
    if (SUCCEEDED(hr)) hr = frame->WritePixels(h, w * 4u, w * h * 4u, const_cast<BYTE*>(bgra));
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();

    if (frame) frame->Release();
    if (encoder) encoder->Release();
    if (stream) stream->Release();
    factory->Release();
    if (SUCCEEDED(hrCo)) CoUninitialize();
    return SUCCEEDED(hr);
}

} // namespace samcam_ai
