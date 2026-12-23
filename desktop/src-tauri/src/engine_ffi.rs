use crate::config_store::AppPaths;
use crate::models::VideoEffectConfig;
use libloading::{Library, Symbol};
use std::ffi::CStr;
use std::os::raw::{c_char, c_double, c_float, c_int, c_void};
use std::path::Path;
use std::process::Command;
use std::sync::Mutex;

#[repr(C)]
pub struct NativeVideoConfig {
    pub bg_mode: c_int,
    pub seg_engine: c_int,
    pub perf_mode: c_int,
    pub blur_intensity: c_float,
    pub dim_amount: c_float,
    pub edge_softness: c_float,
    pub solid_color_bgra: u32,
    pub auto_frame_enabled: c_int,
    pub auto_frame_headroom: c_float,
    pub auto_frame_zoom: c_float,
    pub flip_h: c_int,
    pub flip_v: c_int,
    pub mirror_preview: c_int,
    pub rotate_deg: c_int,
    pub brightness: c_float,
    pub contrast: c_float,
    pub saturation: c_float,
    pub gamma: c_float,
    pub sharpness: c_float,
    pub temperature: c_float,
    pub tint: c_float,
    pub virtual_cam_enabled: c_int,
    pub preview_max_width: c_int,
    pub preview_max_height: c_int,
    pub mic_gain: c_float,
    pub mic_muted: c_int,
    pub noise_suppression: c_int,
    pub skin_smooth_enabled: c_int,
    pub skin_smooth_intensity: c_float,
    pub skin_smooth_detail: c_float,
    pub eye_contact_enabled: c_int,
    pub eye_contact_strength: c_float,
    pub auto_light_enabled: c_int,
    pub auto_light_strength: c_float,
    pub auto_light_warmth: c_float,
    pub auto_frame_smoothness: c_float,
    pub auto_frame_deadzone: c_float,
    pub lut_preset: c_int,
    pub film_grain: c_float,
    pub privacy_mode: c_int,
    pub auto_pause_away_sec: c_int,
    pub bg_media_path: [u16; 512],
}

#[repr(C)]
#[derive(Clone, Copy)]
pub struct NativeEngineStats {
    pub in_width: u32,
    pub in_height: u32,
    pub out_width: u32,
    pub out_height: u32,
    pub decode_fps: c_double,
    pub render_fps: c_double,
    pub decode_ms: c_double,
    pub ai_ms: c_double,
    pub encode_ms: c_double,
    pub total_frames: u64,
    pub dropped_frames: u64,
    pub decoder_name: [c_char; 64],
    pub ai_provider: [c_char; 64],
    pub recorder_encoder: [c_char; 64],
    pub rec_active: c_int,
    pub rec_paused: c_int,
    pub rec_seconds: c_double,
    pub rec_bytes: u64,
    pub audio_level_db: c_float,
    pub face_detected: c_int,
    pub face_x: c_float,
    pub face_y: c_float,
    pub face_w: c_float,
    pub face_h: c_float,
    pub last_error: [c_char; 256],
}

impl Default for NativeEngineStats {
    fn default() -> Self {
        unsafe { std::mem::zeroed() }
    }
}

fn to_wide_null(s: &str) -> Vec<u16> {
    s.encode_utf16().chain(std::iter::once(0)).collect()
}

fn parse_hex_bgra(hex: &str) -> u32 {
    let clean = hex.trim().trim_start_matches('#');
    if clean.len() == 6 {
        if let Ok(rgb) = u32::from_str_radix(clean, 16) {
            return 0xFF00_0000 | rgb;
        }
    }
    0xFF00_FF00
}

pub fn cstr_to_string(buf: &[c_char]) -> String {
    unsafe {
        let ptr = buf.as_ptr();
        CStr::from_ptr(ptr).to_string_lossy().into_owned()
    }
}

#[cfg(target_os = "windows")]
unsafe fn add_dll_dir(dir: &Path) {
    #[link(name = "kernel32")]
    extern "system" {
        fn SetDllDirectoryW(lpPathName: *const u16) -> c_int;
    }
    let w = to_wide_null(&dir.to_string_lossy());
    SetDllDirectoryW(w.as_ptr());
}

pub struct NativeEngine {
    _lib: Library,
    handle: *mut c_void,
    fn_destroy: unsafe extern "C" fn(*mut c_void),
    fn_push_video: unsafe extern "C" fn(*mut c_void, c_int, c_int, c_int, c_int, i64, *const u8, usize) -> c_int,
    fn_push_seg_mask: unsafe extern "C" fn(*mut c_void, c_int, c_int, i64, *const u8) -> c_int,
    fn_push_audio: unsafe extern "C" fn(*mut c_void, c_int, c_int, i64, *const i16, usize) -> c_int,
    fn_set_config: unsafe extern "C" fn(*mut c_void, *const NativeVideoConfig),
    fn_copy_preview: unsafe extern "C" fn(*mut c_void, *mut u64, *mut u32, *mut u32, *mut u8, usize) -> c_int,
    fn_screenshot: unsafe extern "C" fn(*mut c_void, *const u16) -> c_int,
    fn_start_rec: unsafe extern "C" fn(*mut c_void, *const u16, c_int, c_int, c_int, c_int, c_int, c_int) -> c_int,
    fn_pause_rec: unsafe extern "C" fn(*mut c_void, c_int) -> c_int,
    fn_stop_rec: unsafe extern "C" fn(*mut c_void) -> c_int,
    fn_get_stats: unsafe extern "C" fn(*mut c_void, *mut NativeEngineStats),
    fn_set_mf_vcam: unsafe extern "C" fn(*mut c_void, c_int) -> c_int,
    pub loaded_path: String,
    pub preview_mu: Mutex<()>,
}

unsafe impl Send for NativeEngine {}
unsafe impl Sync for NativeEngine {}

impl NativeEngine {
    pub fn load(paths: &AppPaths, gpu_mode: &str) -> Result<Self, String> {
        let dll_path = paths
            .engine_dll
            .as_ref()
            .ok_or_else(|| "samcam_engine.dll not found in dependencies/".to_string())?;

        // Ensure dependent FFmpeg and ONNX Runtime DLLs are resolved from dependencies dir
        #[cfg(target_os = "windows")]
        unsafe {
            add_dll_dir(&paths.deps_dir);
            if let Some(parent) = dll_path.parent() {
                add_dll_dir(parent);
            }
        }
        if let Ok(cur_path) = std::env::var("PATH") {
            let new_path = format!("{};{}", paths.deps_dir.to_string_lossy(), cur_path);
            std::env::set_var("PATH", new_path);
        }

        unsafe {
            let lib = Library::new(dll_path)
                .map_err(|e| format!("Failed loading {}: {}", dll_path.display(), e))?;

            let fn_create: Symbol<unsafe extern "C" fn(*const u16, c_int) -> *mut c_void> =
                lib.get(b"samcam_engine_create").map_err(|e| e.to_string())?;
            let fn_destroy: Symbol<unsafe extern "C" fn(*mut c_void)> =
                lib.get(b"samcam_engine_destroy").map_err(|e| e.to_string())?;
            let fn_push_video: Symbol<unsafe extern "C" fn(*mut c_void, c_int, c_int, c_int, c_int, i64, *const u8, usize) -> c_int> =
                lib.get(b"samcam_engine_push_video_packet").map_err(|e| e.to_string())?;
            let fn_push_seg_mask: Symbol<unsafe extern "C" fn(*mut c_void, c_int, c_int, i64, *const u8) -> c_int> =
                lib.get(b"samcam_engine_push_seg_mask").map_err(|e| e.to_string())?;
            let fn_push_audio: Symbol<unsafe extern "C" fn(*mut c_void, c_int, c_int, i64, *const i16, usize) -> c_int> =
                lib.get(b"samcam_engine_push_audio_pcm").map_err(|e| e.to_string())?;
            let fn_set_config: Symbol<unsafe extern "C" fn(*mut c_void, *const NativeVideoConfig)> =
                lib.get(b"samcam_engine_set_config").map_err(|e| e.to_string())?;
            let fn_copy_preview: Symbol<unsafe extern "C" fn(*mut c_void, *mut u64, *mut u32, *mut u32, *mut u8, usize) -> c_int> =
                lib.get(b"samcam_engine_copy_preview_rgba").map_err(|e| e.to_string())?;
            let fn_screenshot: Symbol<unsafe extern "C" fn(*mut c_void, *const u16) -> c_int> =
                lib.get(b"samcam_engine_capture_screenshot").map_err(|e| e.to_string())?;
            let fn_start_rec: Symbol<unsafe extern "C" fn(*mut c_void, *const u16, c_int, c_int, c_int, c_int, c_int, c_int) -> c_int> =
                lib.get(b"samcam_engine_start_recording").map_err(|e| e.to_string())?;
            let fn_pause_rec: Symbol<unsafe extern "C" fn(*mut c_void, c_int) -> c_int> =
                lib.get(b"samcam_engine_pause_recording").map_err(|e| e.to_string())?;
            let fn_stop_rec: Symbol<unsafe extern "C" fn(*mut c_void) -> c_int> =
                lib.get(b"samcam_engine_stop_recording").map_err(|e| e.to_string())?;
            let fn_get_stats: Symbol<unsafe extern "C" fn(*mut c_void, *mut NativeEngineStats)> =
                lib.get(b"samcam_engine_get_stats").map_err(|e| e.to_string())?;
            let fn_set_mf_vcam: Symbol<unsafe extern "C" fn(*mut c_void, c_int) -> c_int> =
                lib.get(b"samcam_engine_set_mf_virtualcam").map_err(|e| e.to_string())?;

            let gm = match gpu_mode {
                "nvidia" => 1,
                "d3d11" => 2,
                "cpu" => 3,
                _ => 0,
            };
            let w_models = to_wide_null(&paths.models_dir.to_string_lossy());
            let handle = fn_create(w_models.as_ptr(), gm);
            if handle.is_null() {
                return Err("samcam_engine_create returned null".into());
            }

            let d = *fn_destroy;
            let pv = *fn_push_video;
            let psm = *fn_push_seg_mask;
            let pa = *fn_push_audio;
            let sc = *fn_set_config;
            let cp = *fn_copy_preview;
            let ss = *fn_screenshot;
            let sr = *fn_start_rec;
            let pr = *fn_pause_rec;
            let str_ = *fn_stop_rec;
            let gs = *fn_get_stats;
            let smf = *fn_set_mf_vcam;

            Ok(Self {
                _lib: lib,
                handle,
                fn_destroy: d,
                fn_push_video: pv,
                fn_push_seg_mask: psm,
                fn_push_audio: pa,
                fn_set_config: sc,
                fn_copy_preview: cp,
                fn_screenshot: ss,
                fn_start_rec: sr,
                fn_pause_rec: pr,
                fn_stop_rec: str_,
                fn_get_stats: gs,
                fn_set_mf_vcam: smf,
                loaded_path: dll_path.to_string_lossy().to_string(),
                preview_mu: Mutex::new(()),
            })
        }
    }

    pub fn push_video_packet(&self, is_hevc: bool, w: u16, h: u16, pts_us: i64, data: &[u8]) -> i32 {
        unsafe {
            (self.fn_push_video)(
                self.handle,
                if is_hevc { 1 } else { 0 },
                w as c_int,
                h as c_int,
                0,
                pts_us,
                data.as_ptr(),
                data.len(),
            )
        }
    }

    pub fn push_seg_mask(&self, mw: u16, mh: u16, pts_us: i64, mask: &[u8]) -> i32 {
        unsafe {
            (self.fn_push_seg_mask)(self.handle, mw as c_int, mh as c_int, pts_us, mask.as_ptr())
        }
    }

    pub fn push_audio_pcm(&self, sample_rate: u32, channels: u8, pts_us: i64, pcm_bytes: &[u8]) -> i32 {
        let ch = (channels as usize).max(1);
        let num_frames = pcm_bytes.len() / (2 * ch);
        if num_frames == 0 {
            return 0;
        }
        unsafe {
            (self.fn_push_audio)(
                self.handle,
                sample_rate as c_int,
                ch as c_int,
                pts_us,
                pcm_bytes.as_ptr() as *const i16,
                num_frames,
            )
        }
    }

    pub fn set_config(&self, cfg: &VideoEffectConfig) {
        let bg_mode = match cfg.bg_mode.as_str() {
            "blur" => 1,
            "image" => 2,
            "solid" => 3,
            "transparent" => 4,
            "dim" => 5,
            "greenscreen" => 6,
            "video" => 7,
            _ => 0,
        };
        let seg_engine = match cfg.seg_engine.as_str() {
            "pc_quality" => 1,
            "pc_fast" => 2,
            "phone" => 3,
            _ => 0,
        };
        let perf_mode = match cfg.perf_mode.as_str() {
            "quality" => 0,
            "performance" => 2,
            _ => 1,
        };
        let (pw, ph) = match cfg.preview_quality.as_str() {
            "low" => (640, 360),
            "medium" => (960, 540),
            "high" => (1280, 720),
            _ => (0, 0),
        };
        let mut media_w = [0u16; 512];
        let encoded: Vec<u16> = cfg.bg_media_path.encode_utf16().collect();
        let copy_len = encoded.len().min(511);
        media_w[..copy_len].copy_from_slice(&encoded[..copy_len]);

        let lut_preset = match cfg.lut_preset.as_str() {
            "clean_studio" => 1,
            "moody_film" => 2,
            "cyberpunk_cool" => 3,
            "warm_creator" => 4,
            "monochrome" => 5,
            _ => 0,
        };
        let privacy_mode = match cfg.privacy_mode.as_str() {
            "freeze" => 1,
            "brb" => 2,
            _ => 0,
        };

        let native = NativeVideoConfig {
            bg_mode,
            seg_engine,
            perf_mode,
            blur_intensity: cfg.blur_intensity,
            dim_amount: cfg.dim_amount,
            edge_softness: cfg.edge_softness,
            solid_color_bgra: parse_hex_bgra(&cfg.solid_color),
            auto_frame_enabled: if cfg.auto_frame_enabled { 1 } else { 0 },
            auto_frame_headroom: cfg.auto_frame_headroom,
            auto_frame_zoom: cfg.auto_frame_zoom,
            flip_h: if cfg.flip_h { 1 } else { 0 },
            flip_v: if cfg.flip_v { 1 } else { 0 },
            mirror_preview: if cfg.mirror_preview { 1 } else { 0 },
            rotate_deg: cfg.rotate_deg,
            brightness: cfg.brightness,
            contrast: cfg.contrast,
            saturation: cfg.saturation,
            gamma: cfg.gamma,
            sharpness: cfg.sharpness,
            temperature: cfg.temperature,
            tint: cfg.tint,
            virtual_cam_enabled: if cfg.virtual_cam_enabled { 1 } else { 0 },
            preview_max_width: pw,
            preview_max_height: ph,
            mic_gain: cfg.mic_gain,
            mic_muted: if cfg.mic_muted { 1 } else { 0 },
            noise_suppression: if cfg.noise_suppression { 1 } else { 0 },
            skin_smooth_enabled: if cfg.skin_smooth_enabled { 1 } else { 0 },
            skin_smooth_intensity: cfg.skin_smooth_intensity,
            skin_smooth_detail: cfg.skin_smooth_detail,
            eye_contact_enabled: if cfg.eye_contact_enabled { 1 } else { 0 },
            eye_contact_strength: cfg.eye_contact_strength,
            auto_light_enabled: if cfg.auto_light_enabled { 1 } else { 0 },
            auto_light_strength: cfg.auto_light_strength,
            auto_light_warmth: cfg.auto_light_warmth,
            auto_frame_smoothness: cfg.auto_frame_smoothness,
            auto_frame_deadzone: cfg.auto_frame_deadzone,
            lut_preset,
            film_grain: cfg.film_grain,
            privacy_mode,
            auto_pause_away_sec: cfg.auto_pause_away_sec as c_int,
            bg_media_path: media_w,
        };
        unsafe { (self.fn_set_config)(self.handle, &native) }
    }

    pub fn copy_preview_rgba(&self, last_seq: &mut u64, buf: &mut Vec<u8>) -> Option<(u32, u32)> {
        let _lk = self.preview_mu.lock().ok()?;
        let mut w = 0u32;
        let mut h = 0u32;
        if buf.len() < 1920 * 1080 * 4 {
            buf.resize(1920 * 1080 * 4, 0);
        }
        let mut r = unsafe {
            (self.fn_copy_preview)(self.handle, last_seq, &mut w, &mut h, buf.as_mut_ptr(), buf.len())
        };
        if r == -1 && w > 0 && h > 0 && w <= 3840 && h <= 2160 {
            buf.resize((w as usize) * (h as usize) * 4, 0);
            r = unsafe {
                (self.fn_copy_preview)(self.handle, last_seq, &mut w, &mut h, buf.as_mut_ptr(), buf.len())
            };
        }
        if r == 1 && w > 0 && h > 0 {
            Some((w, h))
        } else {
            None
        }
    }

    pub fn capture_screenshot(&self, path: &str) -> Result<(), String> {
        let w = to_wide_null(path);
        let r = unsafe { (self.fn_screenshot)(self.handle, w.as_ptr()) };
        if r == 1 {
            Ok(())
        } else if r == -2 {
            Err("No active camera frame available yet to capture".into())
        } else {
            Err("Failed writing screenshot image".into())
        }
    }

    pub fn start_recording(&self, mp4_path: &str, w: i32, h: i32, fps: i32, hevc: bool, bitrate_kbps: i32, with_audio: bool) -> Result<(), String> {
        let wp = to_wide_null(mp4_path);
        let r = unsafe {
            (self.fn_start_rec)(
                self.handle,
                wp.as_ptr(),
                w,
                h,
                fps,
                if hevc { 1 } else { 0 },
                bitrate_kbps,
                if with_audio { 1 } else { 0 },
            )
        };
        if r == 1 {
            Ok(())
        } else {
            Err("Failed to initialize MP4 recorder".into())
        }
    }

    pub fn pause_recording(&self, paused: bool) {
        unsafe {
            (self.fn_pause_rec)(self.handle, if paused { 1 } else { 0 });
        }
    }

    pub fn stop_recording(&self) {
        unsafe {
            (self.fn_stop_rec)(self.handle);
        }
    }

    pub fn get_stats(&self) -> NativeEngineStats {
        let mut st = NativeEngineStats::default();
        unsafe { (self.fn_get_stats)(self.handle, &mut st) };
        st
    }

    pub fn set_mf_virtualcam(&self, enable: bool) -> i32 {
        unsafe { (self.fn_set_mf_vcam)(self.handle, if enable { 1 } else { 0 }) }
    }
}

impl Drop for NativeEngine {
    fn drop(&mut self) {
        unsafe {
            (self.fn_destroy)(self.handle);
        }
    }
}

pub struct GpuTelemetry {
    pub name: String,
    pub util_pct: Option<f32>,
    pub temp_c: Option<f32>,
}

pub fn query_gpu_telemetry() -> GpuTelemetry {
    #[cfg(target_os = "windows")]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x08000000;
        if let Ok(out) = Command::new("nvidia-smi")
            .creation_flags(CREATE_NO_WINDOW)
            .args([
                "--query-gpu=name,utilization.gpu,temperature.gpu",
                "--format=csv,noheader,nounits",
            ])
            .output()
        {
            if out.status.success() {
                let s = String::from_utf8_lossy(&out.stdout);
                if let Some(line) = s.lines().next() {
                    let parts: Vec<&str> = line.split(',').map(|x| x.trim()).collect();
                    if parts.len() >= 3 {
                        return GpuTelemetry {
                            name: parts[0].to_string(),
                            util_pct: parts[1].parse::<f32>().ok(),
                            temp_c: parts[2].parse::<f32>().ok(),
                        };
                    }
                }
            }
        }
    }
    GpuTelemetry {
        name: "Direct3D 11 / Software".into(),
        util_pct: None,
        temp_c: None,
    }
}
