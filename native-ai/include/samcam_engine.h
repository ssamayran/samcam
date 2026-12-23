#pragma once

#include <cstdint>
#include <cstddef>

#ifdef SAMCAM_ENGINE_EXPORTS
#define SAMCAM_API __declspec(dllexport)
#else
#define SAMCAM_API __declspec(dllimport)
#endif

extern "C" {

enum SamcamBgMode : int {
    SAMCAM_BG_OFF = 0,
    SAMCAM_BG_BLUR = 1,
    SAMCAM_BG_IMAGE = 2,
    SAMCAM_BG_SOLID = 3,
    SAMCAM_BG_TRANSPARENT = 4,
    SAMCAM_BG_DIM = 5,
    SAMCAM_BG_GREENSCREEN = 6,
    SAMCAM_BG_VIDEO = 7
};

enum SamcamSegEngine : int {
    SAMCAM_SEG_AUTO = 0,
    SAMCAM_SEG_PC_QUALITY = 1,   // MODNet Portrait Matting (DirectML/CPU)
    SAMCAM_SEG_PC_FAST = 2,      // MediaPipe Selfie Segmentation (DirectML/CPU)
    SAMCAM_SEG_PHONE = 3         // Android on-device segmentation mask
};

enum SamcamPerfMode : int {
    SAMCAM_PERF_QUALITY = 0,
    SAMCAM_PERF_BALANCED = 1,
    SAMCAM_PERF_PERFORMANCE = 2
};

enum SamcamGpuMode : int {
    SAMCAM_GPU_AUTO = 0,
    SAMCAM_GPU_NVIDIA = 1,
    SAMCAM_GPU_D3D11 = 2,
    SAMCAM_GPU_CPU = 3
};

struct SamcamVideoConfig {
    int bg_mode;
    int seg_engine;
    int perf_mode;
    float blur_intensity;        // 0.0 .. 1.0
    float dim_amount;            // 0.0 .. 1.0
    float edge_softness;         // 0.0 .. 1.0
    uint32_t solid_color_bgra;   // 0xAARRGGBB
    int auto_frame_enabled;      // 0 or 1
    float auto_frame_headroom;   // -0.3 .. 0.3
    float auto_frame_zoom;       // 1.0 .. 2.2
    int flip_h;
    int flip_v;
    int mirror_preview;
    int rotate_deg;              // 0, 90, 180, 270
    float brightness;            // -1.0 .. 1.0
    float contrast;              // 0.5 .. 2.0 (1.0 default)
    float saturation;            // 0.0 .. 2.0 (1.0 default)
    float gamma;                 // 0.5 .. 2.0 (1.0 default)
    float sharpness;             // 0.0 .. 1.0
    float temperature;           // -1.0 .. 1.0
    float tint;                  // -1.0 .. 1.0
    int virtual_cam_enabled;     // 0 or 1
    int preview_max_width;       // 0 = native, else e.g. 1280 or 960
    int preview_max_height;
    float mic_gain;              // 0.0 .. 3.0
    int mic_muted;               // 0 or 1
    int noise_suppression;       // 0 or 1
    int skin_smooth_enabled;     // 0 or 1
    float skin_smooth_intensity; // 0.0 .. 1.0
    float skin_smooth_detail;    // 0.0 .. 1.0
    int eye_contact_enabled;     // 0 or 1
    float eye_contact_strength;  // 0.0 .. 1.0
    int auto_light_enabled;      // 0 or 1
    float auto_light_strength;   // 0.0 .. 1.0
    float auto_light_warmth;     // -1.0 .. 1.0
    float auto_frame_smoothness; // 0.0 .. 1.0
    float auto_frame_deadzone;   // 0.0 .. 0.25
    int lut_preset;              // 0=none, 1=clean_studio, 2=moody_film, 3=cyberpunk_cool, 4=warm_creator, 5=monochrome
    float film_grain;            // 0.0 .. 1.0
    int privacy_mode;            // 0=off, 1=freeze, 2=brb
    int auto_pause_away_sec;     // 0=off, >0 seconds
    wchar_t bg_media_path[512];
};

struct SamcamEngineStats {
    uint32_t in_width;
    uint32_t in_height;
    uint32_t out_width;
    uint32_t out_height;
    double decode_fps;
    double render_fps;
    double decode_ms;
    double ai_ms;
    double encode_ms;
    uint64_t total_frames;
    uint64_t dropped_frames;
    char decoder_name[64];
    char ai_provider[64];
    char recorder_encoder[64];
    int rec_active;
    int rec_paused;
    double rec_seconds;
    uint64_t rec_bytes;
    float audio_level_db;
    int face_detected;
    float face_x;
    float face_y;
    float face_w;
    float face_h;
    char last_error[256];
};

struct SamcamEngine;

SAMCAM_API SamcamEngine* samcam_engine_create(const wchar_t* models_dir, int gpu_mode);
SAMCAM_API void samcam_engine_destroy(SamcamEngine* engine);

SAMCAM_API int samcam_engine_push_video_packet(
    SamcamEngine* engine,
    int codec_id,      // 0 = H264, 1 = HEVC
    int width,
    int height,
    int rotation_deg,
    int64_t pts_us,
    const uint8_t* data,
    size_t len);

SAMCAM_API int samcam_engine_push_raw_bgra(
    SamcamEngine* engine,
    int width,
    int height,
    int64_t pts_us,
    const uint8_t* bgra,
    size_t stride);

SAMCAM_API int samcam_engine_push_seg_mask(
    SamcamEngine* engine,
    int mw,
    int mh,
    int64_t pts_us,
    const uint8_t* mask_u8);

SAMCAM_API int samcam_engine_push_audio_pcm(
    SamcamEngine* engine,
    int sample_rate,
    int channels,
    int64_t pts_us,
    const int16_t* pcm,
    size_t num_frames);

SAMCAM_API void samcam_engine_set_config(SamcamEngine* engine, const SamcamVideoConfig* cfg);

// Copies latest processed preview frame as RGBA8 (for WebGL / HTML5 Canvas) if frame_seq > *last_seq.
// Returns 1 if new frame copied, 0 if unchanged, -1 on error/too small buffer.
SAMCAM_API int samcam_engine_copy_preview_rgba(
    SamcamEngine* engine,
    uint64_t* last_seq,
    uint32_t* out_w,
    uint32_t* out_h,
    uint8_t* out_rgba,
    size_t max_bytes);

SAMCAM_API int samcam_engine_capture_screenshot(SamcamEngine* engine, const wchar_t* file_path);

SAMCAM_API int samcam_engine_start_recording(
    SamcamEngine* engine,
    const wchar_t* mp4_path,
    int width,
    int height,
    int fps,
    int codec_id,      // 0 = H264, 1 = HEVC
    int bitrate_kbps,
    int record_audio);

SAMCAM_API int samcam_engine_pause_recording(SamcamEngine* engine, int paused);
SAMCAM_API int samcam_engine_stop_recording(SamcamEngine* engine);

SAMCAM_API void samcam_engine_get_stats(SamcamEngine* engine, SamcamEngineStats* out_stats);

// Helper to verify/activate Windows 11 MFCreateVirtualCamera when HKLM COM source is registered
SAMCAM_API int samcam_engine_set_mf_virtualcam(SamcamEngine* engine, int enable);

} // extern "C"
