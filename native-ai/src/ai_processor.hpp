#pragma once

#include "../include/samcam_engine.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace samcam_ai {

struct FaceBox {
    bool valid = false;
    float x = 0.0f; // normalized 0..1
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
    float score = 0.0f;
};

class AiProcessor {
public:
    AiProcessor(const std::wstring& modelsDir, int gpuMode);
    ~AiProcessor();

    std::string activeProviderName() const;
    FaceBox lastFace() const;

    // Processes an input BGRA32 frame (sw x sh) into dstBGRA (dw x dh, may equal sw x sh).
    // If phoneMask != nullptr (mw x mh), uses phone segmentation mask when seg_engine == SAMCAM_SEG_PHONE (or fallback).
    void processFrame(
        const uint8_t* srcBGRA, uint32_t sw, uint32_t sh,
        const SamcamVideoConfig& cfg,
        const uint8_t* phoneMask, uint32_t pmw, uint32_t pmh,
        std::vector<uint8_t>& outBGRA,
        uint32_t& outW, uint32_t& outH,
        double& outAiMs);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace samcam_ai
