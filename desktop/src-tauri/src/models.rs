use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct CameraCapability {
    pub id: String,
    pub label: String,
    pub lens_type: String,
    pub facing: String,
    pub focal_length_mm: f32,
    pub is_logical_multi_cam: bool,
    pub physical_ids: Vec<String>,
    pub resolutions: Vec<String>,
    pub fps_options: Vec<u32>,
    pub supports_hevc: bool,
    pub min_zoom: f32,
    pub max_zoom: f32,
    pub supports_exposure_comp: bool,
    pub ev_min: i32,
    pub ev_max: i32,
    pub ev_step: f32,
    pub supports_manual_exposure: bool,
    pub iso_min: i32,
    pub iso_max: i32,
    pub shutter_min_ns: i64,
    pub shutter_max_ns: i64,
    pub supports_ae_lock: bool,
    pub supports_auto_focus: bool,
    pub supports_continuous_focus: bool,
    pub supports_manual_focus: bool,
    pub min_focus_distance: f32,
    pub wb_modes: Vec<String>,
    pub supports_manual_wb: bool,
    pub supports_torch: bool,
    pub supports_hdr: bool,
    pub supports_ois: bool,
    pub supports_eis: bool,
    pub supports_face_detection: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct DiscoveredDevice {
    pub id: String,
    pub name: String,
    pub manufacturer: String,
    pub model: String,
    pub android_version: Option<String>,
    pub sdk_int: Option<u32>,
    pub usb_serial: Option<String>,
    pub usb_status: String, // "ready", "unauthorized", "offline", "disconnected"
    pub transport_kind: String, // "usb" | "wifi_adb" | "disconnected"
    pub access_mode: String, // "direct_camera" | "screen_mirror" | "unsupported" | "pending"
    pub compatibility_note: Option<String>,
    pub wifi_ip: Option<String>,
    pub wifi_port: u16,
    pub wifi_rssi: Option<i32>,
    pub wifi_speed_mbps: Option<i32>,
    pub wifi_standard: Option<String>,
    pub paired: bool,
    pub adb_wireless_ready: bool,
    pub active_transport: Option<String>, // "usb" | "wifi" | null
    pub last_seen_ms: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct PairedDevice {
    pub device_id: String,
    pub name: String,
    pub custom_alias: Option<String>,
    pub last_ip: String,
    pub port: u16,
    pub pair_secret: String,
    pub usb_serial: Option<String>,
    pub paired_at: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase", default)]
pub struct VideoEffectConfig {
    pub bg_mode: String,        // "off" | "blur" | "image" | "video" | "solid" | "transparent" | "dim" | "greenscreen"
    pub seg_engine: String,     // "auto" | "pc_quality" | "pc_fast" | "phone"
    pub perf_mode: String,      // "quality" | "balanced" | "performance"
    pub blur_intensity: f32,
    pub dim_amount: f32,
    pub edge_softness: f32,
    pub solid_color: String,    // "#00FF00"
    pub bg_media_path: String,
    pub auto_frame_enabled: bool,
    pub auto_frame_headroom: f32,
    pub auto_frame_zoom: f32,
    pub flip_h: bool,
    pub flip_v: bool,
    pub mirror_preview: bool,
    pub rotate_deg: i32,
    pub brightness: f32,
    pub contrast: f32,
    pub saturation: f32,
    pub gamma: f32,
    pub sharpness: f32,
    pub temperature: f32,
    pub tint: f32,
    pub virtual_cam_enabled: bool,
    pub preview_quality: String, // "low" | "medium" | "high" | "native"
    pub mic_gain: f32,
    pub mic_muted: bool,
    pub noise_suppression: bool,
    pub skin_smooth_enabled: bool,
    pub skin_smooth_intensity: f32,
    pub skin_smooth_detail: f32,
    pub eye_contact_enabled: bool,
    pub eye_contact_strength: f32,
    pub auto_light_enabled: bool,
    pub auto_light_strength: f32,
    pub auto_light_warmth: f32,
    pub auto_frame_smoothness: f32,
    pub auto_frame_deadzone: f32,
    pub lut_preset: String, // "none" | "clean_studio" | "moody_film" | "cyberpunk_cool" | "warm_creator" | "monochrome"
    pub film_grain: f32,
    pub privacy_mode: String, // "off" | "freeze" | "brb"
    pub auto_pause_away_sec: u32,
    pub perf_overlay: bool,
}

impl Default for VideoEffectConfig {
    fn default() -> Self {
        Self {
            bg_mode: "off".into(),
            seg_engine: "auto".into(),
            perf_mode: "balanced".into(),
            blur_intensity: 0.55,
            dim_amount: 0.5,
            edge_softness: 0.35,
            solid_color: "#00FF00".into(),
            bg_media_path: String::new(),
            auto_frame_enabled: false,
            auto_frame_headroom: 0.0,
            auto_frame_zoom: 1.35,
            flip_h: false,
            flip_v: false,
            mirror_preview: false,
            rotate_deg: 0,
            brightness: 0.0,
            contrast: 1.0,
            saturation: 1.0,
            gamma: 1.0,
            sharpness: 0.0,
            temperature: 0.0,
            tint: 0.0,
            virtual_cam_enabled: true,
            preview_quality: "high".into(),
            mic_gain: 1.0,
            mic_muted: false,
            noise_suppression: true,
            skin_smooth_enabled: false,
            skin_smooth_intensity: 0.45,
            skin_smooth_detail: 0.65,
            eye_contact_enabled: false,
            eye_contact_strength: 0.5,
            auto_light_enabled: false,
            auto_light_strength: 0.45,
            auto_light_warmth: 0.1,
            auto_frame_smoothness: 0.55,
            auto_frame_deadzone: 0.04,
            lut_preset: "none".into(),
            film_grain: 0.0,
            privacy_mode: "off".into(),
            auto_pause_away_sec: 0,
            perf_overlay: false,
        }
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct AppSettings {
    pub start_with_windows: bool,
    pub minimize_to_tray: bool,
    pub theme: String,
    pub language: String,
    pub auto_start_stream: bool,
    pub smart_connect: bool,
    pub prefer_usb: bool,
    pub auto_reconnect: bool,
    pub auto_upgrade_to_usb: bool,
    pub gpu_mode: String,        // "auto" | "nvidia" | "d3d11" | "cpu"
    pub preview_quality: String, // "low" | "medium" | "high" | "native"
    pub default_resolution: String,
    pub default_fps: u32,
    pub default_bitrate_kbps: u32,
    pub default_codec: String,   // "h264" | "hevc"
    pub quality_preset: String,  // "low" | "balanced" | "high" | "ultra"
    pub recording_dir: String,
    pub screenshot_dir: String,
    pub auto_cleanup_days: u32,
    pub audio_enabled: bool,
    pub echo_reduction: bool,
    pub noise_suppression: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct VirtualCamStatus {
    pub active: bool,
    pub dshow_registered: bool,
    pub dshow_scope: String,     // "HKLM" | "HKCU" | "Not Registered"
    pub mf_registered: bool,
    pub mf_active: bool,
    pub obs_installed: bool,
    pub obs_path: String,
    pub device_name: String,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct TelemetrySnapshot {
    pub connected: bool,
    pub streaming: bool,
    pub connection_mode: String, // "USB" | "Wi-Fi" | "Disconnected"
    pub active_device_id: Option<String>,
    pub active_device_name: Option<String>,
    pub manufacturer: Option<String>,
    pub android_version: Option<String>,
    pub access_mode: String, // "direct_camera" | "screen_mirror" | "unsupported" | "disconnected"
    pub compatibility_note: Option<String>,
    pub battery_pct: Option<i32>,
    pub wifi_rssi: Option<i32>,
    pub wifi_speed_mbps: Option<i32>,
    pub wifi_standard: Option<String>,
    pub cameras: Vec<CameraCapability>,
    pub active_camera_id: String,
    pub in_width: u32,
    pub in_height: u32,
    pub out_width: u32,
    pub out_height: u32,
    pub fps: f64,
    pub bitrate_kbps: u32,
    pub throughput_kbps: f64,
    pub latency_ms: f64,
    pub decode_ms: f64,
    pub ai_ms: f64,
    pub encode_ms: f64,
    pub dropped_frames: u64,
    pub decoder_name: String,
    pub ai_provider: String,
    pub recorder_encoder: String,
    pub gpu_name: String,
    pub gpu_util_pct: Option<f32>,
    pub gpu_temp_c: Option<f32>,
    pub cpu_usage_pct: f32,
    pub memory_mb: u64,
    pub rec_active: bool,
    pub rec_paused: bool,
    pub rec_seconds: f64,
    pub rec_bytes: u64,
    pub audio_level_db: f32,
    pub face_detected: bool,
    pub face_box: [f32; 4],
    pub preview_ws_port: u16,
    pub last_error: Option<String>,
    pub last_error_hint: Option<String>,
    pub vcam_status: VirtualCamStatus,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct DiagnosticsReport {
    pub adb_found: bool,
    pub adb_path: String,
    pub adb_version: String,
    pub adb_devices_raw: String,
    pub engine_loaded: bool,
    pub engine_path: String,
    pub models_found: Vec<String>,
    pub vcam_dshow_dll: String,
    pub vcam_dshow_registered: bool,
    pub vcam_mf_dll: String,
    pub vcam_mf_registered: bool,
    pub ffmpeg_found: bool,
    pub ffmpeg_path: String,
    pub obs_detected: bool,
    pub gpu_info: String,
    pub server_jar_found: bool,
    pub server_jar_path: String,
    pub local_ips: Vec<String>,
}
