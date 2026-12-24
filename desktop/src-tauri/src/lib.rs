mod adb_manager;
mod config_store;
mod engine_ffi;
mod models;
mod preview_ws;
mod stream_client;
mod vcam_manager;
mod wifi_discovery;

use config_store::{
    default_settings, load_effects_config, load_paired_devices, load_settings, run_auto_cleanup,
    save_effects_config, save_paired_devices, save_settings, AppPaths,
};
use engine_ffi::NativeEngine;
use models::{
    AppSettings, DiagnosticsReport, DiscoveredDevice, PairedDevice, TelemetrySnapshot,
    VideoEffectConfig,
};
use serde_json::Value;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use sysinfo::System;
use tauri::{
    menu::{Menu, MenuItem},
    tray::{MouseButton, MouseButtonState, TrayIconBuilder, TrayIconEvent},
    Manager, State, WindowEvent,
};

use stream_client::{
    collect_telemetry, connect_via_adb, disconnect_active, parse_res, send_control_json,
    spawn_background_monitors, ActiveSessionInfo, AppSharedState,
};

#[tauri::command]
fn get_telemetry(state: State<'_, Arc<AppSharedState>>) -> TelemetrySnapshot {
    collect_telemetry(&state)
}

#[tauri::command]
fn get_devices(state: State<'_, Arc<AppSharedState>>) -> Vec<DiscoveredDevice> {
    let mut result: HashMap<String, DiscoveredDevice> = HashMap::new();
    let paired = state.paired_devices.lock().unwrap().clone();
    let active_sess = state.session.lock().unwrap().clone();
    let now = wifi_discovery::now_ms();

    let adb_list = state.adb_devices.lock().unwrap().clone();
    for u in adb_list {
        let base_ip = u.serial.split(':').next().map(|s| s.to_string());
        let matched_paired = paired.iter().find(|p| {
            p.usb_serial.as_deref() == Some(u.serial.as_str())
                || (u.transport == "wifi_adb" && base_ip.as_deref() == Some(p.last_ip.as_str()))
                || p.device_id == u.serial
        });
        let key = matched_paired
            .map(|p| p.device_id.clone())
            .unwrap_or_else(|| u.serial.clone());

        let usb_status = if u.state == "device" {
            "ready".to_string()
        } else {
            u.state.clone()
        };

        let is_active = active_sess.connected
            && active_sess.device_id.as_deref() == Some(key.as_str());

        let entry = result.entry(key.clone()).or_insert_with(|| DiscoveredDevice {
            id: key.clone(),
            name: format!("{} {}", u.manufacturer, u.model).trim().to_string(),
            manufacturer: u.manufacturer.clone(),
            model: u.model.clone(),
            android_version: Some(u.android_version.clone()),
            sdk_int: if u.sdk_int > 0 { Some(u.sdk_int) } else { None },
            usb_serial: Some(u.serial.clone()),
            usb_status: usb_status.clone(),
            transport_kind: u.transport.clone(),
            access_mode: u.access_mode.clone(),
            compatibility_note: Some(u.compatibility_note.clone()),
            wifi_ip: u.wifi_ip.clone(),
            wifi_port: 5555,
            wifi_rssi: None,
            wifi_speed_mbps: None,
            wifi_standard: None,
            paired: matched_paired.is_some(),
            adb_wireless_ready: u.wifi_ip.is_some() || u.transport == "wifi_adb",
            active_transport: None,
            last_seen_ms: now,
        });

        // Prefer USB transport info if both USB & Wi-Fi ADB handles point to same phone
        if u.transport == "usb" || entry.transport_kind != "usb" {
            entry.usb_serial = Some(u.serial.clone());
            entry.usb_status = usb_status;
            entry.transport_kind = u.transport.clone();
        }
        if let Some(wip) = u.wifi_ip.clone() {
            entry.wifi_ip = Some(wip);
            entry.adb_wireless_ready = true;
        }
        if is_active {
            entry.active_transport = Some(active_sess.connection_mode.to_lowercase());
            if let Some(note) = &active_sess.compatibility_note {
                entry.compatibility_note = Some(note.clone());
            }
            if !active_sess.access_mode.is_empty() && active_sess.access_mode != "disconnected" {
                entry.access_mode = active_sess.access_mode.clone();
            }
        }
    }

    for dev in result.values_mut() {
        if let Some(p) = paired.iter().find(|x| x.device_id == dev.id) {
            if let Some(alias) = &p.custom_alias {
                if !alias.is_empty() {
                    dev.name = alias.clone();
                }
            }
        }
    }

    let mut list: Vec<DiscoveredDevice> = result.into_values().collect();
    list.sort_by(|a, b| (a.transport_kind != "usb").cmp(&(b.transport_kind != "usb")).then(a.name.cmp(&b.name)));
    list
}

#[tauri::command]
async fn connect_device(
    state: State<'_, Arc<AppSharedState>>,
    device_id: String,
    prefer_mode: Option<String>,
) -> Result<(), String> {
    let devices = get_devices(state.clone());
    let dev = devices
        .into_iter()
        .find(|d| d.id == device_id)
        .ok_or_else(|| "Selected Android device is no longer detected via ADB".to_string())?;

    if dev.usb_status == "unauthorized" {
        return Err("USB debugging authorization pending: accept 'Allow USB debugging' on your phone screen.".into());
    }
    if dev.usb_status != "ready" {
        return Err(format!("Device state is '{}' — reconnect USB or enable USB Debugging.", dev.usb_status));
    }

    let serial = dev
        .usb_serial
        .ok_or_else(|| "No ADB handle found for selected device".to_string())?;

    let mode_label = match prefer_mode.as_deref() {
        Some("wifi") => {
            if let Some(ip) = dev.wifi_ip {
                let target = if ip.contains(':') { ip } else { format!("{ip}:5555") };
                adb_manager::connect_adb_wifi(&state.paths, &target)?;
                return connect_via_adb(state.inner().clone(), target, "Wi-Fi".into()).await;
            }
            "Wi-Fi"
        }
        _ => {
            if dev.transport_kind == "wifi_adb" { "Wi-Fi" } else { "USB" }
        }
    };

    connect_via_adb(state.inner().clone(), serial, mode_label.into()).await
}

#[tauri::command]
fn disconnect_device(state: State<'_, Arc<AppSharedState>>) {
    disconnect_active(&state, true);
}

#[tauri::command]
fn enable_adb_wireless(state: State<'_, Arc<AppSharedState>>, serial: String) -> Result<String, String> {
    let ip = adb_manager::enable_adb_tcpip(&state.paths, &serial)?;
    if let Ok(mut list) = state.paired_devices.lock() {
        if let Some(d) = list.iter_mut().find(|p| p.usb_serial.as_deref() == Some(serial.as_str()) || p.device_id == serial) {
            d.last_ip = ip.clone();
            d.port = 5555;
            save_paired_devices(&state.paths, &list);
        }
    }
    Ok(ip)
}

#[tauri::command]
async fn connect_adb_wifi(
    state: State<'_, Arc<AppSharedState>>,
    address: String,
) -> Result<String, String> {
    let msg = adb_manager::connect_adb_wifi(&state.paths, &address)?;
    let target = if address.trim().contains(':') {
        address.trim().to_string()
    } else {
        format!("{}:5555", address.trim())
    };
    let _ = connect_via_adb(state.inner().clone(), target, "Wi-Fi".into()).await;
    Ok(msg)
}

#[tauri::command]
fn pair_adb_wireless(
    state: State<'_, Arc<AppSharedState>>,
    address: String,
    code: String,
) -> Result<String, String> {
    adb_manager::pair_adb_wireless(&state.paths, &address, &code)
}

#[tauri::command]
fn set_camera_access_mode(state: State<'_, Arc<AppSharedState>>, mode: String) -> Result<(), String> {
    send_control_json(
        &state,
        serde_json::json!({ "cmd": "set_access_mode", "accessMode": mode }),
    )
}

#[tauri::command]
fn get_paired_devices(state: State<'_, Arc<AppSharedState>>) -> Vec<PairedDevice> {
    state.paired_devices.lock().unwrap().clone()
}

#[tauri::command]
fn rename_paired_device(state: State<'_, Arc<AppSharedState>>, device_id: String, alias: String) {
    if let Ok(mut list) = state.paired_devices.lock() {
        if let Some(d) = list.iter_mut().find(|x| x.device_id == device_id) {
            d.custom_alias = if alias.trim().is_empty() { None } else { Some(alias.trim().to_string()) };
            save_paired_devices(&state.paths, &list);
        }
    }
}

#[tauri::command]
fn forget_paired_device(state: State<'_, Arc<AppSharedState>>, device_id: String) {
    if let Ok(mut list) = state.paired_devices.lock() {
        list.retain(|x| x.device_id != device_id);
        save_paired_devices(&state.paths, &list);
    }
}

#[tauri::command]
fn send_camera_control(state: State<'_, Arc<AppSharedState>>, command: Value) -> Result<(), String> {
    if let Some(cmd_name) = command.get("cmd").and_then(|v| v.as_str()) {
        if cmd_name == "set_camera" {
            if let Some(cid) = command.get("cameraId").and_then(|v| v.as_str()) {
                state.session.lock().unwrap().active_camera_id = cid.to_string();
            }
        } else if cmd_name == "set_stream_format" || cmd_name == "set_bitrate" {
            if let Some(br) = command.get("bitrateKbps").and_then(|v| v.as_u64()) {
                state.session.lock().unwrap().bitrate_kbps = br as u32;
            }
        } else if cmd_name == "start_stream" {
            state.session.lock().unwrap().streaming = true;
        } else if cmd_name == "stop_stream" {
            state.session.lock().unwrap().streaming = false;
        }
    }
    send_control_json(&state, command)
}

#[tauri::command]
fn get_effects_config(state: State<'_, Arc<AppSharedState>>) -> VideoEffectConfig {
    state.effects.lock().unwrap().clone()
}

#[tauri::command]
fn update_effects_config(state: State<'_, Arc<AppSharedState>>, mut config: VideoEffectConfig) {
    if config.seg_engine == "phone" {
        config.seg_engine = "auto".into();
    }
    *state.effects.lock().unwrap() = config.clone();
    save_effects_config(&state.paths, &config);
    state.engine.set_config(&config);
    state.vcam_active.store(config.virtual_cam_enabled, Ordering::SeqCst);
}

#[tauri::command]
fn set_virtual_cam(state: State<'_, Arc<AppSharedState>>, enabled: bool) -> Result<(), String> {
    if enabled {
        let _ = vcam_manager::ensure_dshow_registered(&state.paths);
    }
    let mut cfg = state.effects.lock().unwrap().clone();
    cfg.virtual_cam_enabled = enabled;
    *state.effects.lock().unwrap() = cfg.clone();
    save_effects_config(&state.paths, &cfg);
    state.engine.set_config(&cfg);
    state.vcam_active.store(enabled, Ordering::SeqCst);

    let mf_res = state.engine.set_mf_virtualcam(enabled);
    state.mf_vcam_active.store(enabled && mf_res == 1, Ordering::SeqCst);
    Ok(())
}

#[tauri::command]
fn restart_virtual_cam(state: State<'_, Arc<AppSharedState>>) -> Result<(), String> {
    set_virtual_cam(state.clone(), false)?;
    std::thread::sleep(std::time::Duration::from_millis(250));
    set_virtual_cam(state, true)
}

#[tauri::command]
fn register_vcam_drivers(state: State<'_, Arc<AppSharedState>>, system_wide: bool) -> Result<String, String> {
    if system_wide {
        vcam_manager::register_system_wide_elevated(&state.paths)
    } else {
        vcam_manager::ensure_dshow_registered(&state.paths)
    }
}

#[tauri::command]
fn start_recording(
    state: State<'_, Arc<AppSharedState>>,
    resolution: Option<String>,
    codec: Option<String>,
    bitrate_kbps: Option<i32>,
    with_audio: Option<bool>,
) -> Result<String, String> {
    let settings = state.settings.lock().unwrap().clone();
    let stats = state.engine.get_stats();
    let (rw, rh) = resolution
        .as_deref()
        .and_then(parse_res)
        .unwrap_or_else(|| {
            if stats.out_width > 0 && stats.out_height > 0 {
                (stats.out_width as i32, stats.out_height as i32)
            } else {
                (1920, 1080)
            }
        });
    let fps = if stats.render_fps > 18.0 {
        stats.render_fps.round() as i32
    } else {
        settings.default_fps as i32
    };
    let use_hevc = codec.as_deref().unwrap_or(&settings.default_codec) == "hevc";
    let br = bitrate_kbps.unwrap_or(settings.default_bitrate_kbps as i32);
    let audio = with_audio.unwrap_or(settings.audio_enabled);

    let ts = chrono::Local::now().format("%Y-%m-%d_%H-%M-%S");
    let filename = format!("SAMCAM_{ts}.mp4");
    let out_path = std::path::Path::new(&settings.recording_dir).join(&filename);
    let out_str = out_path.to_string_lossy().to_string();

    state
        .engine
        .start_recording(&out_str, rw, rh, fps, use_hevc, br, audio)?;
    Ok(out_str)
}

#[tauri::command]
fn pause_recording(state: State<'_, Arc<AppSharedState>>, paused: bool) {
    state.engine.pause_recording(paused);
}

#[tauri::command]
fn stop_recording(state: State<'_, Arc<AppSharedState>>) {
    state.engine.stop_recording();
}

#[tauri::command]
fn capture_screenshot(state: State<'_, Arc<AppSharedState>>) -> Result<String, String> {
    let settings = state.settings.lock().unwrap().clone();
    let ts = chrono::Local::now().format("%Y-%m-%d_%H-%M-%S");
    let out_path = std::path::Path::new(&settings.screenshot_dir).join(format!("SAMCAM_{ts}.png"));
    let out_str = out_path.to_string_lossy().to_string();
    state.engine.capture_screenshot(&out_str)?;
    Ok(out_str)
}

#[tauri::command]
fn get_settings(state: State<'_, Arc<AppSharedState>>) -> AppSettings {
    state.settings.lock().unwrap().clone()
}

#[tauri::command]
fn update_settings(state: State<'_, Arc<AppSharedState>>, settings: AppSettings) -> Result<(), String> {
    let prev_audio = state.settings.lock().unwrap().audio_enabled;
    save_settings(&state.paths, &settings)?;
    *state.settings.lock().unwrap() = settings.clone();
    if settings.auto_cleanup_days > 0 {
        run_auto_cleanup(&settings.recording_dir, settings.auto_cleanup_days);
        run_auto_cleanup(&settings.screenshot_dir, settings.auto_cleanup_days);
    }
    if prev_audio != settings.audio_enabled {
        let muted = state.effects.lock().unwrap().mic_muted;
        let _ = send_control_json(
            &state,
            serde_json::json!({
                "cmd": "set_audio",
                "enabled": settings.audio_enabled,
                "muted": muted,
                "noiseSuppression": settings.noise_suppression,
                "echoCancel": settings.echo_reduction
            }),
        );
    }
    Ok(())
}

#[tauri::command]
fn reset_settings(state: State<'_, Arc<AppSharedState>>) -> Result<AppSettings, String> {
    let def = default_settings();
    save_settings(&state.paths, &def)?;
    *state.settings.lock().unwrap() = def.clone();
    let eff = VideoEffectConfig::default();
    save_effects_config(&state.paths, &eff);
    *state.effects.lock().unwrap() = eff.clone();
    state.engine.set_config(&eff);
    Ok(def)
}

#[tauri::command]
fn run_diagnostics(state: State<'_, Arc<AppSharedState>>) -> DiagnosticsReport {
    let vcam = vcam_manager::get_virtual_cam_status(
        state.vcam_active.load(Ordering::SeqCst),
        state.mf_vcam_active.load(Ordering::SeqCst),
    );
    let mut models = Vec::new();
    if let Ok(entries) = std::fs::read_dir(&state.paths.models_dir) {
        for e in entries.flatten() {
            if let Some(name) = e.file_name().to_str() {
                if name.ends_with(".onnx") {
                    models.push(name.to_string());
                }
            }
        }
    }
    let gpu = state.gpu_cache.lock().unwrap().clone();
    DiagnosticsReport {
        adb_found: state.paths.adb_exe.is_some(),
        adb_path: state
            .paths
            .adb_exe
            .as_ref()
            .map(|p| p.to_string_lossy().to_string())
            .unwrap_or_else(|| "Missing".into()),
        adb_version: adb_manager::adb_version(&state.paths).unwrap_or_else(|| "Unavailable".into()),
        adb_devices_raw: adb_manager::list_usb_devices_raw(&state.paths),
        engine_loaded: true,
        engine_path: state.engine.loaded_path.clone(),
        models_found: models,
        vcam_dshow_dll: state
            .paths
            .vcam_dshow64
            .as_ref()
            .map(|p| p.to_string_lossy().to_string())
            .unwrap_or_else(|| "Missing".into()),
        vcam_dshow_registered: vcam.dshow_registered,
        vcam_mf_dll: state
            .paths
            .vcam_mf64
            .as_ref()
            .map(|p| p.to_string_lossy().to_string())
            .unwrap_or_else(|| "Missing".into()),
        vcam_mf_registered: vcam.mf_registered,
        ffmpeg_found: state.paths.ffmpeg_exe.is_some(),
        ffmpeg_path: state
            .paths
            .ffmpeg_exe
            .as_ref()
            .map(|p| p.to_string_lossy().to_string())
            .unwrap_or_else(|| "Shared DLLs bundled".into()),
        obs_detected: vcam.obs_installed,
        gpu_info: gpu.0,
        server_jar_found: state.paths.server_jar.is_some(),
        server_jar_path: state
            .paths
            .server_jar
            .as_ref()
            .map(|p| p.to_string_lossy().to_string())
            .unwrap_or_else(|| "Missing".into()),
        local_ips: wifi_discovery::get_local_ipv4s(),
    }
}

#[tauri::command]
fn get_recent_logs(state: State<'_, Arc<AppSharedState>>) -> String {
    state.paths.read_recent_logs(200)
}

#[tauri::command]
fn open_folder(path: String) -> Result<(), String> {
    #[cfg(target_os = "windows")]
    {
        std::process::Command::new("explorer")
            .arg(&path)
            .spawn()
            .map_err(|e| e.to_string())?;
    }
    Ok(())
}

#[tauri::command]
async fn open_mirror_window(app: tauri::AppHandle) -> Result<(), String> {
    if let Some(w) = app.get_webview_window("phone-mirror") {
        let _ = w.unminimize();
        let _ = w.show();
        let _ = w.set_focus();
        return Ok(());
    }
    tauri::WebviewWindowBuilder::new(
        &app,
        "phone-mirror",
        tauri::WebviewUrl::App("index.html".into()),
    )
    .title("SAMCAM — Phone Mirror")
    .inner_size(420.0, 860.0)
    .min_inner_size(320.0, 540.0)
    .resizable(true)
    .initialization_script("window.__SAMCAM_WINDOW__ = 'mirror';")
    .build()
    .map_err(|e| e.to_string())?;
    Ok(())
}

#[tauri::command]
fn set_window_always_on_top(app: tauri::AppHandle, label: String, on_top: bool) -> Result<(), String> {
    if let Some(w) = app.get_webview_window(&label) {
        w.set_always_on_top(on_top).map_err(|e| e.to_string())?;
    }
    Ok(())
}

#[tauri::command]
fn set_pip_mode(app: tauri::AppHandle, enabled: bool) -> Result<(), String> {
    if let Some(w) = app.get_webview_window("main") {
        w.set_always_on_top(enabled).map_err(|e| e.to_string())?;
        if enabled {
            let _ = w.set_size(tauri::LogicalSize::new(420.0, 290.0));
        } else {
            let _ = w.set_size(tauri::LogicalSize::new(1360.0, 860.0));
        }
    }
    Ok(())
}

#[tauri::command]
async fn capture_phone_screen(state: State<'_, Arc<AppSharedState>>) -> Result<tauri::ipc::Response, String> {
    let adb = state.paths.adb_exe.clone().ok_or_else(|| "ADB not found".to_string())?;
    let bytes = tokio::task::spawn_blocking(move || {
        let mut cmd = std::process::Command::new(&adb);
        #[cfg(target_os = "windows")]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000);
        }
        cmd.args(["exec-out", "screencap", "-p"]);
        let out = cmd.output().map_err(|e| e.to_string())?;
        if !out.status.success() || out.stdout.is_empty() {
            return Err("screencap failed".to_string());
        }
        Ok(out.stdout)
    })
    .await
    .map_err(|e| e.to_string())??;
    Ok(tauri::ipc::Response::new(bytes))
}

#[tauri::command]
async fn send_phone_touch(
    state: State<'_, Arc<AppSharedState>>,
    x1: i32,
    y1: i32,
    x2: i32,
    y2: i32,
    duration_ms: i32,
) -> Result<(), String> {
    let adb = state.paths.adb_exe.clone().ok_or_else(|| "ADB not found".to_string())?;
    tokio::task::spawn_blocking(move || {
        let mut cmd = std::process::Command::new(&adb);
        #[cfg(target_os = "windows")]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000);
        }
        let dist = (x2 - x1).abs() + (y2 - y1).abs();
        if dist < 12 {
            cmd.args(["shell", "input", "tap", &x1.to_string(), &y1.to_string()]);
        } else {
            cmd.args([
                "shell",
                "input",
                "swipe",
                &x1.to_string(),
                &y1.to_string(),
                &x2.to_string(),
                &y2.to_string(),
                &duration_ms.max(50).to_string(),
            ]);
        }
        let _ = cmd.output();
        Ok(())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
async fn set_phone_screen_dim(state: State<'_, Arc<AppSharedState>>, dim: bool) -> Result<(), String> {
    let adb = state.paths.adb_exe.clone().ok_or_else(|| "ADB not found".to_string())?;
    tokio::task::spawn_blocking(move || {
        let mut cmd = std::process::Command::new(&adb);
        #[cfg(target_os = "windows")]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x08000000);
        }
        let val = if dim { "1" } else { "120" };
        cmd.args(["shell", "settings", "put", "system", "screen_brightness", val]);
        let _ = cmd.output();
        Ok(())
    })
    .await
    .map_err(|e| e.to_string())?
}

#[cfg_attr(mobile, tauri::mobile_entry_point)]
pub fn run() {
    let paths = AppPaths::resolve();
    let log_paths = paths.clone();
    std::panic::set_hook(Box::new(move |info| {
        log_paths.append_log(&format!("FATAL PANIC: {info}"));
    }));
    paths.append_log("SAMCAM Studio starting (app-free PC-only architecture)...");

    let settings = load_settings(&paths);
    let effects = load_effects_config(&paths);
    let paired = load_paired_devices(&paths);

    match vcam_manager::ensure_dshow_registered(&paths) {
        Ok(msg) => paths.append_log(&msg),
        Err(err) => paths.append_log(&format!("Virtual camera auto-registration notice: {err}")),
    }

    let engine = Arc::new(
        NativeEngine::load(&paths, &settings.gpu_mode)
            .expect("Failed loading SAMCAM native video/AI engine (samcam_engine.dll)"),
    );
    engine.set_config(&effects);

    let preview_ws_port = preview_ws::start_preview_ws_server(engine.clone());

    let vcam_on = Arc::new(AtomicBool::new(effects.virtual_cam_enabled));
    let mf_on = Arc::new(AtomicBool::new(false));
    if effects.virtual_cam_enabled && engine.set_mf_virtualcam(true) == 1 {
        mf_on.store(true, Ordering::SeqCst);
    }

    let state = Arc::new(AppSharedState {
        paths,
        engine,
        preview_ws_port,
        settings: Arc::new(Mutex::new(settings)),
        effects: Arc::new(Mutex::new(effects)),
        paired_devices: Arc::new(Mutex::new(paired)),
        adb_devices: Arc::new(Mutex::new(Vec::new())),
        session: Arc::new(Mutex::new(ActiveSessionInfo::default())),
        ctrl_tx: Arc::new(Mutex::new(None)),
        stop_flag: Arc::new(Mutex::new(None)),
        connecting: Arc::new(AtomicBool::new(false)),
        vcam_active: vcam_on,
        mf_vcam_active: mf_on,
        sys: Arc::new(Mutex::new(System::new())),
        gpu_cache: Arc::new(Mutex::new(("Detecting GPU...".into(), None, None))),
    });

    let state_bg = state.clone();

    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .plugin(tauri_plugin_opener::init())
        .manage(state.clone())
        .setup(move |app| {
            spawn_background_monitors(state_bg.clone());

            let show_item = MenuItem::with_id(app, "show", "Open SAMCAM Studio", true, None::<&str>)?;
            let quit_item = MenuItem::with_id(app, "quit", "Quit SAMCAM", true, None::<&str>)?;
            let menu = Menu::with_items(app, &[&show_item, &quit_item])?;

            let mut tray_builder = TrayIconBuilder::new()
                .menu(&menu)
                .tooltip("SAMCAM Studio — Virtual Camera Active");
            if let Some(icon) = app.default_window_icon().cloned() {
                tray_builder = tray_builder.icon(icon);
            }
            tray_builder
                .on_menu_event(|app, event| match event.id.as_ref() {
                    "show" => {
                        if let Some(w) = app.get_webview_window("main") {
                            let _ = w.show();
                            let _ = w.set_focus();
                        }
                    }
                    "quit" => {
                        app.exit(0);
                    }
                    _ => {}
                })
                .on_tray_icon_event(|tray, event| {
                    if let TrayIconEvent::Click {
                        button: MouseButton::Left,
                        button_state: MouseButtonState::Up,
                        ..
                    } = event
                    {
                        let app = tray.app_handle();
                        if let Some(w) = app.get_webview_window("main") {
                            let _ = w.show();
                            let _ = w.set_focus();
                        }
                    }
                })
                .build(app)?;

            if std::env::args().any(|a| a == "--minimized") {
                if let Some(w) = app.get_webview_window("main") {
                    let _ = w.hide();
                }
            }

            Ok(())
        })
        .on_window_event(|window, event| {
            if let WindowEvent::CloseRequested { api, .. } = event {
                if window.label() == "main" {
                    let state = window.state::<Arc<AppSharedState>>();
                    let minimize = state.settings.lock().map(|s| s.minimize_to_tray).unwrap_or(true);
                    if minimize {
                        api.prevent_close();
                        let _ = window.hide();
                    }
                }
            }
        })
        .invoke_handler(tauri::generate_handler![
            get_telemetry,
            get_devices,
            connect_device,
            disconnect_device,
            enable_adb_wireless,
            connect_adb_wifi,
            pair_adb_wireless,
            set_camera_access_mode,
            get_paired_devices,
            rename_paired_device,
            forget_paired_device,
            send_camera_control,
            get_effects_config,
            update_effects_config,
            set_virtual_cam,
            restart_virtual_cam,
            register_vcam_drivers,
            start_recording,
            pause_recording,
            stop_recording,
            capture_screenshot,
            get_settings,
            update_settings,
            reset_settings,
            run_diagnostics,
            get_recent_logs,
            open_folder,
            open_mirror_window,
            set_window_always_on_top,
            set_pip_mode,
            capture_phone_screen,
            send_phone_touch,
            set_phone_screen_dim
        ])
        .run(tauri::generate_context!())
        .expect("error while running SAMCAM Studio");
}
