use crate::models::{AppSettings, PairedDevice, VideoEffectConfig};
use std::fs::{self, OpenOptions};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::process::Command;

#[derive(Debug, Clone)]
#[allow(dead_code)]
pub struct AppPaths {
    pub root_dir: PathBuf,
    pub adb_exe: Option<PathBuf>,
    pub ffmpeg_exe: Option<PathBuf>,
    pub engine_dll: Option<PathBuf>,
    pub deps_dir: PathBuf,
    pub models_dir: PathBuf,
    pub vcam_dshow64: Option<PathBuf>,
    pub vcam_dshow32: Option<PathBuf>,
    pub vcam_mf64: Option<PathBuf>,
    pub server_jar: Option<PathBuf>,
    pub config_dir: PathBuf,
    pub logs_dir: PathBuf,
}

impl AppPaths {
    pub fn resolve() -> Self {
        let exe_dir = std::env::current_exe()
            .ok()
            .and_then(|p| p.parent().map(|d| d.to_path_buf()))
            .unwrap_or_else(|| std::env::current_dir().unwrap_or_else(|_| PathBuf::from(".")));

        // Walk upward to support both portable ZIP layout and `cargo tauri dev`
        let mut search_roots = vec![exe_dir.clone()];
        let mut cur = exe_dir.as_path();
        for _ in 0..6 {
            if let Some(p) = cur.parent() {
                search_roots.push(p.to_path_buf());
                cur = p;
            }
        }

        let pick_first = |rel_candidates: &[&str]| -> Option<PathBuf> {
            for r in &search_roots {
                for rel in rel_candidates {
                    let cand = r.join(rel);
                    if cand.exists() {
                        return Some(cand);
                    }
                }
            }
            None
        };

        let root_dir = search_roots
            .iter()
            .find(|r| r.join("platform-tools").exists() || r.join("native-ai").exists())
            .cloned()
            .unwrap_or_else(|| exe_dir.clone());

        let adb_exe = pick_first(&[
            "platform-tools/adb.exe",
            "adb/adb.exe",
            ".toolchain/extracted-pt/platform-tools/adb.exe",
            ".toolchain/android-sdk/platform-tools/adb.exe",
        ]);

        let ffmpeg_exe = pick_first(&[
            "dependencies/ffmpeg.exe",
            ".toolchain/ffmpeg-shared/ffmpeg-master-latest-win64-gpl-shared/bin/ffmpeg.exe",
        ]);

        let engine_dll = pick_first(&[
            "dependencies/samcam_engine.dll",
            "samcam_engine.dll",
            "native-ai/build/samcam_engine.dll",
        ]);

        let deps_dir = engine_dll
            .as_ref()
            .and_then(|p| p.parent().map(|d| d.to_path_buf()))
            .unwrap_or_else(|| root_dir.join("dependencies"));

        let models_dir = pick_first(&[
            "dependencies/models",
            ".toolchain/models",
        ])
        .unwrap_or_else(|| deps_dir.join("models"));

        let vcam_dshow64 = pick_first(&[
            "drivers/samcam-vcam64.dll",
            "native-vcam/build/samcam-vcam64.dll",
        ]);
        let vcam_dshow32 = pick_first(&[
            "drivers/samcam-vcam32.dll",
            "native-vcam/build/samcam-vcam32.dll",
        ]);
        let vcam_mf64 = pick_first(&[
            "drivers/samcam-mfcam64.dll",
            "native-vcam/build/samcam-mfcam64.dll",
        ]);

        let server_jar = pick_first(&[
            "dependencies/samcam-server.jar",
            "resources/samcam-server.jar",
            "desktop/src-tauri/resources/samcam-server.jar",
            "android-server/build/samcam-server.jar",
        ]);

        let config_dir = root_dir.join("config");
        let logs_dir = root_dir.join("logs");
        let _ = fs::create_dir_all(&config_dir);
        let _ = fs::create_dir_all(&logs_dir);

        Self {
            root_dir,
            adb_exe,
            ffmpeg_exe,
            engine_dll,
            deps_dir,
            models_dir,
            vcam_dshow64,
            vcam_dshow32,
            vcam_mf64,
            server_jar,
            config_dir,
            logs_dir,
        }
    }

    pub fn append_log(&self, line: &str) {
        let log_file = self.logs_dir.join("samcam.log");
        if let Ok(mut f) = OpenOptions::new().create(true).append(true).open(log_file) {
            let ts = chrono::Local::now().format("%Y-%m-%d %H:%M:%S");
            let _ = writeln!(f, "[{ts}] {line}");
        }
    }

    pub fn read_recent_logs(&self, max_lines: usize) -> String {
        let log_file = self.logs_dir.join("samcam.log");
        let content = fs::read_to_string(log_file).unwrap_or_default();
        let lines: Vec<&str> = content.lines().collect();
        let start = lines.len().saturating_sub(max_lines);
        lines[start..].join("\n")
    }
}

pub fn default_settings() -> AppSettings {
    let videos = dirs::video_dir()
        .unwrap_or_else(|| PathBuf::from("."))
        .join("SAMCAM");
    let pics = dirs::picture_dir()
        .unwrap_or_else(|| PathBuf::from("."))
        .join("SAMCAM");
    let _ = fs::create_dir_all(&videos);
    let _ = fs::create_dir_all(&pics);

    AppSettings {
        start_with_windows: false,
        minimize_to_tray: true,
        theme: "obsidian".into(),
        language: "en".into(),
        auto_start_stream: true,
        smart_connect: true,
        prefer_usb: true,
        auto_reconnect: true,
        auto_upgrade_to_usb: true,
        gpu_mode: "auto".into(),
        preview_quality: "high".into(),
        default_resolution: "1920x1080".into(),
        default_fps: 30,
        default_bitrate_kbps: 10000,
        default_codec: "h264".into(),
        quality_preset: "high".into(),
        recording_dir: videos.to_string_lossy().to_string(),
        screenshot_dir: pics.to_string_lossy().to_string(),
        auto_cleanup_days: 0,
        audio_enabled: false,
        echo_reduction: true,
        noise_suppression: true,
    }
}

pub fn load_settings(paths: &AppPaths) -> AppSettings {
    let p = paths.config_dir.join("samcam.json");
    if let Ok(raw) = fs::read_to_string(&p) {
        if let Ok(s) = serde_json::from_str::<AppSettings>(raw.trim_start_matches('\u{feff}')) {
            let _ = fs::create_dir_all(&s.recording_dir);
            let _ = fs::create_dir_all(&s.screenshot_dir);
            return s;
        }
    }
    let s = default_settings();
    let _ = save_settings(paths, &s);
    s
}

pub fn save_settings(paths: &AppPaths, settings: &AppSettings) -> Result<(), String> {
    let _ = fs::create_dir_all(&settings.recording_dir);
    let _ = fs::create_dir_all(&settings.screenshot_dir);
    let p = paths.config_dir.join("samcam.json");
    let json = serde_json::to_string_pretty(settings).map_err(|e| e.to_string())?;
    fs::write(p, json).map_err(|e| e.to_string())?;
    apply_windows_startup(settings.start_with_windows);
    Ok(())
}

pub fn load_effects_config(paths: &AppPaths) -> VideoEffectConfig {
    let p = paths.config_dir.join("effects.json");
    if let Ok(raw) = fs::read_to_string(p) {
        if let Ok(mut cfg) = serde_json::from_str::<VideoEffectConfig>(raw.trim_start_matches('\u{feff}')) {
            if cfg.seg_engine == "phone" {
                cfg.seg_engine = "auto".into();
            }
            return cfg;
        }
    }
    VideoEffectConfig::default()
}

pub fn save_effects_config(paths: &AppPaths, cfg: &VideoEffectConfig) {
    let p = paths.config_dir.join("effects.json");
    if let Ok(json) = serde_json::to_string_pretty(cfg) {
        let _ = fs::write(p, json);
    }
}

pub fn load_paired_devices(paths: &AppPaths) -> Vec<PairedDevice> {
    let p = paths.config_dir.join("paired_devices.json");
    if let Ok(raw) = fs::read_to_string(p) {
        if let Ok(list) = serde_json::from_str::<Vec<PairedDevice>>(&raw) {
            return list;
        }
    }
    Vec::new()
}

pub fn save_paired_devices(paths: &AppPaths, devices: &[PairedDevice]) {
    let p = paths.config_dir.join("paired_devices.json");
    if let Ok(json) = serde_json::to_string_pretty(devices) {
        let _ = fs::write(p, json);
    }
}

pub fn apply_windows_startup(enable: bool) {
    #[cfg(target_os = "windows")]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x08000000;
        if enable {
            if let Ok(exe) = std::env::current_exe() {
                let val = format!("\"{}\" --minimized", exe.to_string_lossy());
                let _ = Command::new("reg")
                    .creation_flags(CREATE_NO_WINDOW)
                    .args([
                        "add",
                        r"HKCU\Software\Microsoft\Windows\CurrentVersion\Run",
                        "/v",
                        "SAMCAM",
                        "/t",
                        "REG_SZ",
                        "/d",
                        &val,
                        "/f",
                    ])
                    .output();
            }
        } else {
            let _ = Command::new("reg")
                .creation_flags(CREATE_NO_WINDOW)
                .args([
                    "delete",
                    r"HKCU\Software\Microsoft\Windows\CurrentVersion\Run",
                    "/v",
                    "SAMCAM",
                    "/f",
                ])
                .output();
        }
    }
}

pub fn run_auto_cleanup(dir: &str, days: u32) {
    if days == 0 {
        return;
    }
    let cutoff = std::time::Duration::from_secs(days as u64 * 86400);
    let now = std::time::SystemTime::now();
    if let Ok(entries) = fs::read_dir(Path::new(dir)) {
        for entry in entries.flatten() {
            if let Ok(meta) = entry.metadata() {
                if meta.is_file() {
                    if let Ok(modified) = meta.modified() {
                        if let Ok(age) = now.duration_since(modified) {
                            if age > cutoff {
                                let _ = fs::remove_file(entry.path());
                            }
                        }
                    }
                }
            }
        }
    }
}
