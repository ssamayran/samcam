#pragma once

#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <windows.h>

namespace samcam {

static constexpr uint32_t SHM_MAGIC = 0x53414D43u; // 'SAMC'
static constexpr uint32_t SHM_VERSION = 1u;

// Max supported frame size: 3840x2160 BGRA32 (4 bytes/px) = 33,177,600 bytes
static constexpr uint32_t SHM_MAX_WIDTH = 3840u;
static constexpr uint32_t SHM_MAX_HEIGHT = 2160u;
static constexpr uint32_t SHM_SLOT_STRIDE = SHM_MAX_WIDTH * 4u;
static constexpr uint32_t SHM_SLOT_SIZE = SHM_MAX_WIDTH * SHM_MAX_HEIGHT * 4u;

static constexpr wchar_t SHM_NAME[] = L"Local\\SAMCAM_VCam_SharedMem_v1";
static constexpr wchar_t SHM_EVENT_NAME[] = L"Local\\SAMCAM_VCam_FrameEvent_v1";

// Pixel format stored in shared memory slots
enum SamcamShmFormat : uint32_t {
    SAMCAM_FMT_BGRA32 = 1, // Top-down B, G, R, A (8-bit per channel)
    SAMCAM_FMT_NV12   = 2  // Y plane (W*H) + interleaved UV plane (W*H/2)
};

#pragma pack(push, 8)
struct SamcamShmHeader {
    uint32_t magic;            // SHM_MAGIC
    uint32_t version;          // SHM_VERSION
    volatile int64_t frame_seq;// Seqlock: odd = writing, even = committed
    uint32_t active;           // 1 = live feed active, 0 = standby
    uint32_t width;            // Active frame width
    uint32_t height;           // Active frame height
    uint32_t fps_num;          // e.g., 30 or 60
    uint32_t fps_den;          // e.g., 1
    uint32_t pixel_format;     // SamcamShmFormat (producer writes BGRA32 or NV12)
    uint32_t active_slot;      // 0 or 1 (double buffer)
    uint64_t timestamp_100ns;  // Timestamp in 100ns units
    uint64_t heartbeat_ms;     // GetTickCount64() from producer
    uint32_t slot_size;        // SHM_SLOT_SIZE
    uint32_t reserved[5];
};
#pragma pack(pop)

// Total shared memory mapping size: header (4KB aligned) + 2 frame slots
static constexpr size_t SHM_HEADER_PADDED = 4096u;
static constexpr size_t SHM_TOTAL_SIZE = SHM_HEADER_PADDED + static_cast<size_t>(SHM_SLOT_SIZE) * 2u;

inline uint8_t* GetSlotPtr(void* base, uint32_t slot_idx) {
    return reinterpret_cast<uint8_t*>(base) + SHM_HEADER_PADDED + static_cast<size_t>(slot_idx & 1u) * SHM_SLOT_SIZE;
}

inline const uint8_t* GetSlotPtrConst(const void* base, uint32_t slot_idx) {
    return reinterpret_cast<const uint8_t*>(base) + SHM_HEADER_PADDED + static_cast<size_t>(slot_idx & 1u) * SHM_SLOT_SIZE;
}

// Helper: clamp integer to [0, 255]
inline uint8_t ClampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

// Draw clean standby frame (dark obsidian gradient + subtle studio grid + live animated bar + text indicator)
// directly into BGRA32 buffer so OBS never sees garbage when SAMCAM camera is on standby.
inline void RenderStandbyBGRA32(uint8_t* dst, uint32_t w, uint32_t h, uint64_t tick_ms) {
    if (!dst || w == 0 || h == 0) return;
    const uint32_t scan_y = static_cast<uint32_t>((tick_ms / 16) % h);
    for (uint32_t y = 0; y < h; ++y) {
        uint8_t* row = dst + static_cast<size_t>(y) * w * 4u;
        int base_g = 12 + static_cast<int>((y * 10) / h);
        bool is_grid = ((y % 80) == 0);
        bool is_scan = (y >= scan_y && y < scan_y + 3);
        for (uint32_t x = 0; x < w; ++x) {
            bool gx = ((x % 80) == 0);
            uint8_t b = static_cast<uint8_t>(base_g + 4);
            uint8_t g = static_cast<uint8_t>(base_g);
            uint8_t r = static_cast<uint8_t>(base_g);
            if (is_grid || gx) {
                b = 34; g = 28; r = 24;
            }
            // Center reticle diamond/crosshair
            int dx = static_cast<int>(x) - static_cast<int>(w / 2);
            int dy = static_cast<int>(y) - static_cast<int>(h / 2);
            int dist2 = dx * dx + dy * dy;
            if (dist2 > 3400 && dist2 < 3800) {
                b = 245; g = 165; r = 60; // Subtle cyan/amber accent ring
            } else if ((std::abs(dx) < 28 && std::abs(dy) <= 1) || (std::abs(dy) < 28 && std::abs(dx) <= 1)) {
                b = 220; g = 190; r = 130;
            }
            if (is_scan) {
                b = static_cast<uint8_t>(b + 12);
                g = static_cast<uint8_t>(g + 8);
            }
            row[x * 4 + 0] = b;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = r;
            row[x * 4 + 3] = 255;
        }
    }
}

// Bilinear-ish / fast aspect-preserving resize + format conversion from BGRA32 source -> target (NV12, YUY2, RGB32_BOTTOM_UP, or I420)
// Letterboxes cleanly if source aspect != target aspect.
inline void ConvertBGRA32ToTarget(
    const uint8_t* src, uint32_t sw, uint32_t sh,
    uint8_t* dst, uint32_t dw, uint32_t dh,
    int target_fmt // 0 = NV12, 1 = YUY2, 2 = RGB32_BOTTOM_UP, 3 = I420
) {
    if (!src || !dst || sw == 0 || sh == 0 || dw == 0 || dh == 0) return;

    // Aspect-ratio-preserving destination viewport
    double src_ar = static_cast<double>(sw) / static_cast<double>(sh);
    double dst_ar = static_cast<double>(dw) / static_cast<double>(dh);
    uint32_t rw = dw, rh = dh, ox = 0, oy = 0;
    if (src_ar > dst_ar * 1.001) {
        rh = static_cast<uint32_t>(dw / src_ar + 0.5);
        if (rh > dh) rh = dh;
        oy = (dh - rh) / 2;
    } else if (dst_ar > src_ar * 1.001) {
        rw = static_cast<uint32_t>(dh * src_ar + 0.5);
        if (rw > dw) rw = dw;
        ox = (dw - rw) / 2;
    }
    if (rw == 0) rw = 1;
    if (rh == 0) rh = 1;

    auto sample_px = [&](uint32_t dx, uint32_t dy, uint8_t& b, uint8_t& g, uint8_t& r) {
        if (dx < ox || dx >= ox + rw || dy < oy || dy >= oy + rh) {
            b = 10; g = 10; r = 12;
            return;
        }
        uint32_t sx = ((dx - ox) * sw) / rw;
        uint32_t sy = ((dy - oy) * sh) / rh;
        if (sx >= sw) sx = sw - 1;
        if (sy >= sh) sy = sh - 1;
        const uint8_t* p = src + (static_cast<size_t>(sy) * sw + sx) * 4u;
        b = p[0]; g = p[1]; r = p[2];
    };

    if (target_fmt == 2) {
        // Bottom-up RGB32 (BGRX)
        for (uint32_t y = 0; y < dh; ++y) {
            uint8_t* drow = dst + static_cast<size_t>(dh - 1 - y) * dw * 4u;
            if (y < oy || y >= oy + rh) {
                for (uint32_t x = 0; x < dw; ++x) {
                    drow[x * 4 + 0] = 10; drow[x * 4 + 1] = 10; drow[x * 4 + 2] = 12; drow[x * 4 + 3] = 255;
                }
                continue;
            }
            uint32_t sy = ((y - oy) * sh) / rh;
            if (sy >= sh) sy = sh - 1;
            const uint8_t* srow = src + static_cast<size_t>(sy) * sw * 4u;
            if (ox == 0 && rw == dw && sw == dw) {
                std::memcpy(drow, srow, static_cast<size_t>(dw) * 4u);
            } else {
                for (uint32_t x = 0; x < dw; ++x) {
                    if (x < ox || x >= ox + rw) {
                        drow[x * 4 + 0] = 10; drow[x * 4 + 1] = 10; drow[x * 4 + 2] = 12; drow[x * 4 + 3] = 255;
                    } else {
                        uint32_t sx = ((x - ox) * sw) / rw;
                        if (sx >= sw) sx = sw - 1;
                        const uint8_t* p = srow + sx * 4u;
                        drow[x * 4 + 0] = p[0]; drow[x * 4 + 1] = p[1]; drow[x * 4 + 2] = p[2]; drow[x * 4 + 3] = 255;
                    }
                }
            }
        }
        return;
    }

    if (target_fmt == 1) {
        // YUY2 (packed 4:2:2: Y0 U0 Y1 V0), BT.601 studio range
        for (uint32_t y = 0; y < dh; ++y) {
            uint8_t* drow = dst + static_cast<size_t>(y) * dw * 2u;
            for (uint32_t x = 0; x + 1 < dw; x += 2) {
                uint8_t b0, g0, r0, b1, g1, r1;
                sample_px(x, y, b0, g0, r0);
                sample_px(x + 1, y, b1, g1, r1);
                int y0 = ((66 * r0 + 129 * g0 + 25 * b0 + 128) >> 8) + 16;
                int y1 = ((66 * r1 + 129 * g1 + 25 * b1 + 128) >> 8) + 16;
                int ra = (r0 + r1) >> 1;
                int ga = (g0 + g1) >> 1;
                int ba = (b0 + b1) >> 1;
                int u  = ((-38 * ra - 74 * ga + 112 * ba + 128) >> 8) + 128;
                int v  = ((112 * ra - 94 * ga - 18 * ba + 128) >> 8) + 128;
                drow[x * 2 + 0] = ClampU8(y0);
                drow[x * 2 + 1] = ClampU8(u);
                drow[x * 2 + 2] = ClampU8(y1);
                drow[x * 2 + 3] = ClampU8(v);
            }
        }
        return;
    }

    // target_fmt == 0 (NV12) or target_fmt == 3 (I420)
    uint8_t* y_plane = dst;
    uint8_t* uv_plane = dst + static_cast<size_t>(dw) * dh;
    uint8_t* u_plane = uv_plane;
    uint8_t* v_plane = uv_plane + (static_cast<size_t>(dw) * dh) / 4u;
    const bool is_i420 = (target_fmt == 3);
    for (uint32_t y = 0; y < dh; ++y) {
        uint8_t* yrow = y_plane + static_cast<size_t>(y) * dw;
        const bool write_uv = ((y & 1u) == 0);
        uint8_t* uvrow = write_uv ? (uv_plane + static_cast<size_t>(y / 2) * dw) : nullptr;
        uint8_t* urow = (is_i420 && write_uv) ? (u_plane + static_cast<size_t>(y / 2) * (dw / 2)) : nullptr;
        uint8_t* vrow = (is_i420 && write_uv) ? (v_plane + static_cast<size_t>(y / 2) * (dw / 2)) : nullptr;
        uint32_t sy = (y >= oy && y < oy + rh) ? (((y - oy) * sh) / rh) : 0;
        if (sy >= sh) sy = sh - 1;
        const uint8_t* srow = src + static_cast<size_t>(sy) * sw * 4u;
        bool y_in = (y >= oy && y < oy + rh);

        for (uint32_t x = 0; x < dw; x += 2) {
            uint8_t b0 = 10, g0 = 10, r0 = 12;
            uint8_t b1 = 10, g1 = 10, r1 = 12;
            if (y_in) {
                if (x >= ox && x < ox + rw) {
                    uint32_t sx0 = ((x - ox) * sw) / rw;
                    if (sx0 >= sw) sx0 = sw - 1;
                    const uint8_t* p0 = srow + sx0 * 4u;
                    b0 = p0[0]; g0 = p0[1]; r0 = p0[2];
                }
                if (x + 1 < dw && x + 1 >= ox && x + 1 < ox + rw) {
                    uint32_t sx1 = ((x + 1 - ox) * sw) / rw;
                    if (sx1 >= sw) sx1 = sw - 1;
                    const uint8_t* p1 = srow + sx1 * 4u;
                    b1 = p1[0]; g1 = p1[1]; r1 = p1[2];
                }
            }
            int yy0 = ((66 * r0 + 129 * g0 + 25 * b0 + 128) >> 8) + 16;
            int yy1 = ((66 * r1 + 129 * g1 + 25 * b1 + 128) >> 8) + 16;
            yrow[x] = ClampU8(yy0);
            if (x + 1 < dw) yrow[x + 1] = ClampU8(yy1);
            if (write_uv && (x + 1 < dw)) {
                int ra = (r0 + r1) >> 1;
                int ga = (g0 + g1) >> 1;
                int ba = (b0 + b1) >> 1;
                int u = ((-38 * ra - 74 * ga + 112 * ba + 128) >> 8) + 128;
                int v = ((112 * ra - 94 * ga - 18 * ba + 128) >> 8) + 128;
                if (is_i420) {
                    urow[x / 2] = ClampU8(u);
                    vrow[x / 2] = ClampU8(v);
                } else {
                    uvrow[x] = ClampU8(u);
                    uvrow[x + 1] = ClampU8(v);
                }
            }
        }
    }
}

} // namespace samcam
