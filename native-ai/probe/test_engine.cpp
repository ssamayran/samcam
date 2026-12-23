#include <iostream>
#include <vector>
#include <windows.h>
#include "../include/samcam_engine.h"

int main() {
    auto* eng = samcam_engine_create(L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\.toolchain\\models", SAMCAM_GPU_AUTO);
    if (!eng) { std::cerr << "Create failed!\n"; return 1; }

    SamcamVideoConfig cfg{};
    cfg.bg_mode = SAMCAM_BG_BLUR;
    cfg.seg_engine = SAMCAM_SEG_PC_QUALITY;
    cfg.perf_mode = SAMCAM_PERF_BALANCED;
    cfg.blur_intensity = 0.7f;
    cfg.edge_softness = 0.4f;
    cfg.contrast = 1.05f;
    cfg.saturation = 1.1f;
    cfg.gamma = 1.0f;
    cfg.virtual_cam_enabled = 1;
    cfg.preview_max_width = 1280;
    cfg.mic_gain = 1.0f;
    samcam_engine_set_config(eng, &cfg);

    const int W = 1280, H = 720;
    std::vector<uint8_t> frame(W * H * 4);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            size_t idx = (static_cast<size_t>(y) * W + x) * 4;
            bool person = ((x - W / 2) * (x - W / 2) + (y - H / 2) * (y - H / 2) < 180 * 180);
            frame[idx + 0] = person ? 190 : 40;
            frame[idx + 1] = person ? 160 : 80 + (x % 40);
            frame[idx + 2] = person ? 210 : 120;
            frame[idx + 3] = 255;
        }
    }

    int rec = samcam_engine_start_recording(eng, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\native-ai\\probe\\test_rec.mp4", 1280, 720, 30, 0, 4000, 0);
    std::cout << "start_recording=" << rec << "\n";

    for (int i = 0; i < 10; ++i) {
        samcam_engine_push_raw_bgra(eng, W, H, i * 33333, frame.data(), W * 4);
        Sleep(15);
    }

    int snap = samcam_engine_capture_screenshot(eng, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\native-ai\\probe\\test_snap.png");
    std::cout << "capture_screenshot=" << snap << "\n";

    samcam_engine_stop_recording(eng);

    SamcamEngineStats st{};
    samcam_engine_get_stats(eng, &st);
    std::cout << "AI Provider: " << st.ai_provider << ", Rec Encoder: " << st.recorder_encoder
              << ", Frames: " << st.total_frames << ", AI ms: " << st.ai_ms
              << ", Rec bytes: " << st.rec_bytes << "\n";

    samcam_engine_destroy(eng);
    return 0;
}
