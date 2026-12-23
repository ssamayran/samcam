#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iostream>
#include <vector>
#include <string>
#include <cstring>
#include "../include/samcam_engine.h"

#pragma comment(lib, "ws2_32.lib")

uint32_t ReadBE32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
uint64_t ReadBE64(const uint8_t* p) {
    return (uint64_t(ReadBE32(p)) << 32) | uint64_t(ReadBE32(p + 4));
}
void WritePacket(SOCKET s, uint8_t type, int64_t pts, const void* payload, uint32_t len) {
    uint8_t hdr[13];
    hdr[0] = type;
    hdr[1] = (len >> 24) & 0xFF; hdr[2] = (len >> 16) & 0xFF; hdr[3] = (len >> 8) & 0xFF; hdr[4] = len & 0xFF;
    uint64_t u = static_cast<uint64_t>(pts);
    for (int i = 0; i < 8; ++i) hdr[5 + i] = (u >> (56 - i * 8)) & 0xFF;
    send(s, reinterpret_cast<const char*>(hdr), 13, 0);
    if (len > 0) send(s, reinterpret_cast<const char*>(payload), len, 0);
}
bool RecvExact(SOCKET s, uint8_t* buf, size_t n) {
    size_t got = 0;
    while (got < n) {
        int r = recv(s, reinterpret_cast<char*>(buf + got), static_cast<int>(n - got), 0);
        if (r <= 0) return false;
        got += r;
    }
    return true;
}

int main() {
    WSADATA wsa{};
    WSAStartup(MAKEWORD(2, 2), &wsa);

    SOCKET sock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(27199);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (connect(sock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::cerr << "TCP connect failed: " << WSAGetLastError() << "\n";
        return 1;
    }

    std::string hs = R"({"clientName":"SAMCAM-Test","pairToken":"","pin":""})";
    WritePacket(sock, 0x01, 0, hs.data(), static_cast<uint32_t>(hs.size()));

    uint8_t hdr[13];
    if (!RecvExact(sock, hdr, 13)) { std::cerr << "Handshake read failed\n"; return 2; }
    uint32_t len = ReadBE32(hdr + 1);
    std::vector<uint8_t> payload(len);
    if (len && !RecvExact(sock, payload.data(), len)) { std::cerr << "Handshake payload failed\n"; return 3; }

    std::string respStr(reinterpret_cast<char*>(payload.data()), payload.size());
    std::cout << "HANDSHAKE TYPE=" << int(hdr[0]) << " LEN=" << len << "\n";
    std::cout << "HANDSHAKE RESP: " << respStr << "\n";

    auto* eng = samcam_engine_create(L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\.toolchain\\models", SAMCAM_GPU_AUTO);
    SamcamVideoConfig cfg{};
    cfg.bg_mode = SAMCAM_BG_BLUR;
    cfg.seg_engine = SAMCAM_SEG_PC_FAST;
    cfg.perf_mode = SAMCAM_PERF_BALANCED;
    cfg.blur_intensity = 0.65f;
    cfg.edge_softness = 0.4f;
    cfg.contrast = 1.0f;
    cfg.saturation = 1.0f;
    cfg.gamma = 1.0f;
    cfg.virtual_cam_enabled = 1;
    cfg.preview_max_width = 1280;
    cfg.mic_gain = 1.0f;
    samcam_engine_set_config(eng, &cfg);

    // Use Front Camera ("1") so desk-facing rear camera isn't black!
    std::string startCmd = R"({"cmd":"start_stream","cameraId":"1","width":1920,"height":1080,"fps":30,"bitrateKbps":8000,"useHevc":false,"audioEnabled":true,"noiseSuppression":true,"echoCancel":true})";
    WritePacket(sock, 0x20, 0, startCmd.data(), static_cast<uint32_t>(startCmd.size()));

    samcam_engine_start_recording(eng, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\native-ai\\probe\\live_phone_rec.mp4", 1920, 1080, 30, 0, 8000, 1);

    int videoFrames = 0, audioFrames = 0;
    auto tStart = GetTickCount64();
    while (videoFrames < 60 && (GetTickCount64() - tStart) < 12000) {
        if (!RecvExact(sock, hdr, 13)) break;
        uint8_t ptype = hdr[0];
        uint32_t plen = ReadBE32(hdr + 1);
        int64_t pts = static_cast<int64_t>(ReadBE64(hdr + 5));
        payload.resize(plen);
        if (plen && !RecvExact(sock, payload.data(), plen)) break;

        if (ptype == 0x10 && plen > 5) {
            uint8_t flags = payload[0];
            uint16_t w = (uint16_t(payload[1]) << 8) | payload[2];
            uint16_t h = (uint16_t(payload[3]) << 8) | payload[4];
            int r = samcam_engine_push_video_packet(eng, (flags & 2) ? 1 : 0, w, h, 0, pts, payload.data() + 5, plen - 5);
            if (r == 1) videoFrames++;
        } else if (ptype == 0x11 && plen > 5) {
            uint32_t sr = ReadBE32(payload.data());
            uint8_t ch = payload[4];
            samcam_engine_push_audio_pcm(eng, sr, ch, pts, reinterpret_cast<const int16_t*>(payload.data() + 5), (plen - 5) / (2 * std::max<uint8_t>(1, ch)));
            audioFrames++;
        }
    }

    int snap = samcam_engine_capture_screenshot(eng, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\native-ai\\probe\\live_phone_snap.png");
    samcam_engine_stop_recording(eng);

    SamcamEngineStats st{};
    samcam_engine_get_stats(eng, &st);
    std::cout << "LIVE PHONE RESULT: decodedVideo=" << videoFrames
              << ", audioChunks=" << audioFrames
              << ", size=" << st.in_width << "x" << st.in_height
              << ", fps=" << st.render_fps
              << ", decoder=" << st.decoder_name
              << ", ai=" << st.ai_provider
              << ", decode_ms=" << st.decode_ms
              << ", ai_ms=" << st.ai_ms
              << ", snap=" << snap
              << ", rec_bytes=" << st.rec_bytes << "\n";

    std::string stopCmd = R"({"cmd":"stop_stream"})";
    WritePacket(sock, 0x20, 0, stopCmd.data(), static_cast<uint32_t>(stopCmd.size()));
    closesocket(sock);
    samcam_engine_destroy(eng);
    WSACleanup();
    return 0;
}
