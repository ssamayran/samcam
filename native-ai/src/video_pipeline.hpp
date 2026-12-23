#pragma once

#include "../include/samcam_engine.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace samcam_ai {

class HardwareDecoder {
public:
    explicit HardwareDecoder(int gpuMode);
    ~HardwareDecoder();

    std::string activeDecoderName() const;
    std::string lastError() const;

    // Decodes an Annex-B H.264 or HEVC access unit into BGRA32.
    bool decodePacket(
        int codecId,
        const uint8_t* data,
        size_t len,
        std::vector<uint8_t>& outBGRA,
        uint32_t& outW,
        uint32_t& outH,
        double& outDecodeMs);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

class Mp4Recorder {
public:
    Mp4Recorder();
    ~Mp4Recorder();

    bool start(const wchar_t* mp4Path, int width, int height, int fps, int codecId, int bitrateKbps, bool withAudio, int gpuMode);
    void setPaused(bool paused);
    void pushVideoBGRA(const uint8_t* bgra, uint32_t sw, uint32_t sh);
    void pushAudioPCM(const int16_t* pcm, size_t numFrames, int sampleRate, int channels);
    void stop();

    bool isActive() const;
    bool isPaused() const;
    double elapsedSeconds() const;
    uint64_t bytesWritten() const;
    std::string encoderName() const;
    std::string lastError() const;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

bool SaveScreenshotWIC(const wchar_t* path, const uint8_t* bgra, uint32_t w, uint32_t h);

} // namespace samcam_ai
