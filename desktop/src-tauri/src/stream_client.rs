use crate::adb_manager::{self, AdbDeviceInfo};
use crate::config_store::{save_paired_devices, AppPaths};
use crate::engine_ffi::{cstr_to_string, query_gpu_telemetry, NativeEngine};
use crate::models::{
    AppSettings, CameraCapability, PairedDevice, TelemetrySnapshot, VideoEffectConfig,
};
use crate::vcam_manager;
use crate::wifi_discovery::now_ms;
use serde_json::{json, Value};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use sysinfo::{Pid, System};
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::TcpStream;
use tokio::sync::mpsc;

pub mod wire {
    pub const HANDSHAKE_REQ: u8 = 0x01;
    pub const HANDSHAKE_RESP: u8 = 0x02;
    pub const VIDEO_FRAME: u8 = 0x10;
    pub const AUDIO_FRAME: u8 = 0x11;
    pub const SEG_MASK_FRAME: u8 = 0x12;
    pub const CONTROL_CMD: u8 = 0x20;
    pub const TELEMETRY_PUSH: u8 = 0x21;
    pub const PING: u8 = 0x30;
    pub const PONG: u8 = 0x31;
}

#[derive(Default, Clone)]
pub struct ActiveSessionInfo {
    pub connected: bool,
    pub streaming: bool,
    pub connection_mode: String,
    pub device_id: Option<String>,
    pub device_name: Option<String>,
    pub manufacturer: Option<String>,
    pub android_version: Option<String>,
    pub access_mode: String,
    pub compatibility_note: Option<String>,
    pub battery_pct: Option<i32>,
    pub wifi_rssi: Option<i32>,
    pub wifi_speed_mbps: Option<i32>,
    pub wifi_standard: Option<String>,
    pub cameras: Vec<CameraCapability>,
    pub active_camera_id: String,
    pub bitrate_kbps: u32,
    pub latency_ms: f64,
    pub throughput_kbps: f64,
    pub last_error: Option<String>,
    pub last_error_hint: Option<String>,
    pub user_disconnected: bool,
}

pub struct AppSharedState {
    pub paths: AppPaths,
    pub engine: Arc<NativeEngine>,
    pub preview_ws_port: u16,
    pub settings: Arc<Mutex<AppSettings>>,
    pub effects: Arc<Mutex<VideoEffectConfig>>,
    pub paired_devices: Arc<Mutex<Vec<PairedDevice>>>,
    pub adb_devices: Arc<Mutex<Vec<AdbDeviceInfo>>>,
    pub session: Arc<Mutex<ActiveSessionInfo>>,
    pub ctrl_tx: Arc<Mutex<Option<mpsc::UnboundedSender<(u8, i64, Vec<u8>)>>>>,
    pub stop_flag: Arc<Mutex<Option<Arc<AtomicBool>>>>,
    pub connecting: Arc<AtomicBool>,
    pub vcam_active: Arc<AtomicBool>,
    pub mf_vcam_active: Arc<AtomicBool>,
    pub sys: Arc<Mutex<System>>,
    pub gpu_cache: Arc<Mutex<(String, Option<f32>, Option<f32>)>>,
}

pub fn build_packet(pkt_type: u8, pts_us: i64, payload: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(13 + payload.len());
    out.push(pkt_type);
    out.extend_from_slice(&(payload.len() as u32).to_be_bytes());
    out.extend_from_slice(&pts_us.to_be_bytes());
    out.extend_from_slice(payload);
    out
}

async fn read_packet<R: AsyncReadExt + Unpin>(reader: &mut R) -> Result<(u8, i64, Vec<u8>), String> {
    let mut hdr = [0u8; 13];
    reader
        .read_exact(&mut hdr)
        .await
        .map_err(|e| format!("Socket read error: {e}"))?;
    let pkt_type = hdr[0];
    let len = u32::from_be_bytes([hdr[1], hdr[2], hdr[3], hdr[4]]) as usize;
    let pts_us = i64::from_be_bytes([
        hdr[5], hdr[6], hdr[7], hdr[8], hdr[9], hdr[10], hdr[11], hdr[12],
    ]);
    if len > 32 * 1024 * 1024 {
        return Err(format!("Oversized packet ({len} bytes)"));
    }
    let mut payload = vec![0u8; len];
    if len > 0 {
        reader
            .read_exact(&mut payload)
            .await
            .map_err(|e| format!("Socket payload error: {e}"))?;
    }
    Ok((pkt_type, pts_us, payload))
}

pub fn disconnect_active(state: &AppSharedState, mark_user_disconnected: bool) {
    if let Ok(mut flag) = state.stop_flag.lock() {
        if let Some(f) = flag.take() {
            f.store(true, Ordering::SeqCst);
        }
    }
    if let Ok(mut tx) = state.ctrl_tx.lock() {
        *tx = None;
    }
    if let Ok(mut sess) = state.session.lock() {
        sess.connected = false;
        sess.streaming = false;
        sess.connection_mode = "Disconnected".into();
        sess.access_mode = "disconnected".into();
        if mark_user_disconnected {
            sess.user_disconnected = true;
        }
    }
}

pub fn send_control_json(state: &AppSharedState, cmd: Value) -> Result<(), String> {
    let bytes = cmd.to_string().into_bytes();
    let tx_opt = state.ctrl_tx.lock().map_err(|e| e.to_string())?.clone();
    let Some(tx) = tx_opt else {
        return Err("No active Android device connected".into());
    };
    tx.send((wire::CONTROL_CMD, 0, bytes))
        .map_err(|_| "Control channel closed".to_string())
}

pub async fn connect_via_adb(
    state: Arc<AppSharedState>,
    serial: String,
    transport_mode: String, // "USB" | "Wi-Fi"
) -> Result<(), String> {
    if state
        .connecting
        .compare_exchange(false, true, Ordering::SeqCst, Ordering::SeqCst)
        .is_err()
    {
        return Err("Connection already in progress".into());
    }

    struct ResetGuard(Arc<AtomicBool>);
    impl Drop for ResetGuard {
        fn drop(&mut self) {
            self.0.store(false, Ordering::SeqCst);
        }
    }
    let _guard = ResetGuard(state.connecting.clone());

    adb_manager::push_and_start_server(&state.paths, &serial, false)?;
    let local_port = adb_manager::forward_adb_port(&state.paths, &serial)?;
    match connect_and_stream(
        state.clone(),
        "127.0.0.1".into(),
        local_port,
        transport_mode.clone(),
        Some(serial.clone()),
    )
    .await
    {
        Ok(()) => Ok(()),
        Err(first_err) => {
            state.paths.append_log(&format!("First ADB connect attempt failed ({first_err}); restarting device server..."));
            adb_manager::push_and_start_server(&state.paths, &serial, true)?;
            let retry_port = adb_manager::forward_adb_port(&state.paths, &serial)?;
            connect_and_stream(
                state,
                "127.0.0.1".into(),
                retry_port,
                transport_mode,
                Some(serial),
            )
            .await
        }
    }
}

fn lookup_detected_wifi_ip(state: &AppSharedState, adb_serial: &Option<String>) -> Option<String> {
    let serial = adb_serial.as_ref()?;
    let g = state.adb_devices.lock().ok()?;
    g.iter().find(|d| &d.serial == serial).and_then(|d| d.wifi_ip.clone())
}

pub async fn connect_and_stream(
    state: Arc<AppSharedState>,
    host: String,
    port: u16,
    transport_mode: String, // "USB" | "Wi-Fi"
    adb_serial: Option<String>,
) -> Result<(), String> {
    disconnect_active(&state, false);

    let addr = format!("{host}:{port}");
    let mut stream_opt = None;
    for attempt in 0..6 {
        match tokio::time::timeout(Duration::from_secs(2), TcpStream::connect(&addr)).await {
            Ok(Ok(s)) => {
                stream_opt = Some(s);
                break;
            }
            _ => {
                if attempt < 5 {
                    tokio::time::sleep(Duration::from_millis(180)).await;
                }
            }
        }
    }
    let stream = stream_opt.ok_or_else(|| format!("Could not connect to device stream at {addr}"))?;
    let _ = stream.set_nodelay(true);

    let (mut reader, mut writer) = stream.into_split();

    let hs_req = json!({
        "clientName": "SAMCAM Studio Windows",
        "accessMode": "auto"
    })
    .to_string()
    .into_bytes();

    writer
        .write_all(&build_packet(wire::HANDSHAKE_REQ, 0, &hs_req))
        .await
        .map_err(|e| format!("Handshake write failed: {e}"))?;

    let (ptype, _, payload) = tokio::time::timeout(Duration::from_secs(6), read_packet(&mut reader))
        .await
        .map_err(|_| "Timed out waiting for Android device camera server handshake".to_string())??;

    if ptype != wire::HANDSHAKE_RESP {
        return Err("Unexpected handshake response from Android device".into());
    }
    let resp: Value = serde_json::from_slice(&payload).map_err(|e| e.to_string())?;
    if !resp.get("accepted").and_then(|v| v.as_bool()).unwrap_or(false) {
        let reason = resp.get("reason").and_then(|v| v.as_str()).unwrap_or("REJECTED");
        return Err(format!("Device rejected camera stream: {reason}"));
    }

    let device_id = resp
        .get("deviceId")
        .and_then(|v| v.as_str())
        .unwrap_or("unknown")
        .to_string();
    let device_name = resp
        .get("deviceName")
        .and_then(|v| v.as_str())
        .unwrap_or("Android Device")
        .to_string();
    let manufacturer = resp
        .get("manufacturer")
        .and_then(|v| v.as_str())
        .map(|s| s.to_string());
    let android_version = resp
        .get("androidVersion")
        .and_then(|v| v.as_str())
        .map(|s| s.to_string());
    let access_mode = resp
        .get("accessMode")
        .and_then(|v| v.as_str())
        .unwrap_or("direct_camera")
        .to_string();
    let compatibility_note = resp
        .get("compatibilityNote")
        .and_then(|v| v.as_str())
        .map(|s| s.to_string());
    let battery_pct = resp
        .get("batteryPct")
        .and_then(|v| v.as_i64())
        .filter(|&n| n >= 0)
        .map(|n| n as i32);

    let cameras: Vec<CameraCapability> = resp
        .get("cameras")
        .and_then(|v| serde_json::from_value(v.clone()).ok())
        .unwrap_or_default();

    // Remember trusted ADB device & any detected LAN IP for Smart Connect wireless failover
    let detected_wifi_ip = lookup_detected_wifi_ip(&state, &adb_serial);

    if let Ok(mut list) = state.paired_devices.lock() {
        let prev = list.iter().find(|d| d.device_id == device_id).cloned();
        let alias = prev.as_ref().and_then(|d| d.custom_alias.clone());
        let prev_ip = prev.as_ref().map(|d| d.last_ip.clone()).unwrap_or_default();
        let prev_port = prev.as_ref().map(|d| d.port).unwrap_or(0);
        let chosen_ip = detected_wifi_ip
            .filter(|s| !s.is_empty())
            .unwrap_or(prev_ip);
        let usb_ser = adb_serial
            .as_ref()
            .filter(|s| !s.contains(':'))
            .cloned()
            .or_else(|| prev.and_then(|p| p.usb_serial));

        list.retain(|d| d.device_id != device_id);
        list.push(PairedDevice {
            device_id: device_id.clone(),
            name: device_name.clone(),
            custom_alias: alias,
            last_ip: chosen_ip,
            port: if adb_serial.as_deref().is_some_and(|s| s.contains(':')) {
                adb_serial
                    .as_deref()
                    .and_then(|s| s.split(':').nth(1))
                    .and_then(|p| p.parse::<u16>().ok())
                    .unwrap_or(5555)
            } else {
                prev_port
            },
            pair_secret: String::new(),
            usb_serial: usb_ser,
            paired_at: chrono::Local::now().to_rfc3339(),
        });
        save_paired_devices(&state.paths, &list);
    }

    let default_cam_id = cameras
        .iter()
        .find(|c| c.lens_type == "wide")
        .or_else(|| cameras.first())
        .map(|c| c.id.clone())
        .unwrap_or_else(|| "0".into());

    let (tx, mut rx) = mpsc::unbounded_channel::<(u8, i64, Vec<u8>)>();
    let stop_flag = Arc::new(AtomicBool::new(false));
    {
        *state.ctrl_tx.lock().unwrap() = Some(tx.clone());
        *state.stop_flag.lock().unwrap() = Some(stop_flag.clone());
    }

    let settings = state.settings.lock().unwrap().clone();
    let effects = state.effects.lock().unwrap().clone();
    state.engine.set_config(&effects);

    let (def_w, def_h) = parse_res(&settings.default_resolution).unwrap_or((1920, 1080));
    {
        let mut sess = state.session.lock().unwrap();
        sess.connected = true;
        sess.streaming = settings.auto_start_stream;
        sess.connection_mode = transport_mode.clone();
        sess.device_id = Some(device_id.clone());
        sess.device_name = Some(device_name.clone());
        sess.manufacturer = manufacturer;
        sess.android_version = android_version;
        sess.access_mode = access_mode.clone();
        sess.compatibility_note = compatibility_note;
        sess.battery_pct = battery_pct;
        sess.wifi_rssi = None;
        sess.wifi_speed_mbps = None;
        sess.wifi_standard = None;
        sess.cameras = cameras;
        sess.active_camera_id = default_cam_id.clone();
        sess.bitrate_kbps = settings.default_bitrate_kbps;
        sess.last_error = None;
        sess.last_error_hint = None;
        sess.user_disconnected = false;
    }

    state.paths.append_log(&format!(
        "Connected app-free to {device_name} ({device_id}) via {transport_mode} [mode={access_mode}]"
    ));

    if settings.auto_start_stream {
        let start_cmd = json!({
            "cmd": "start_stream",
            "cameraId": default_cam_id,
            "width": def_w,
            "height": def_h,
            "fps": settings.default_fps,
            "bitrateKbps": settings.default_bitrate_kbps,
            "useHevc": settings.default_codec == "hevc",
            "audioEnabled": settings.audio_enabled,
            "noiseSuppression": settings.noise_suppression,
            "echoCancel": settings.echo_reduction,
        });
        let _ = tx.send((wire::CONTROL_CMD, 0, start_cmd.to_string().into_bytes()));
    }

    // Writer + Ping loop
    let stop_writer = stop_flag.clone();
    let tx_ping = tx.clone();
    tauri::async_runtime::spawn(async move {
        let mut interval = tokio::time::interval(Duration::from_millis(1500));
        loop {
            tokio::select! {
                Some((t, pts, data)) = rx.recv() => {
                    if stop_writer.load(Ordering::SeqCst) { break; }
                    if writer.write_all(&build_packet(t, pts, &data)).await.is_err() {
                        break;
                    }
                }
                _ = interval.tick() => {
                    if stop_writer.load(Ordering::SeqCst) { break; }
                    let now_us = now_ms() as i64 * 1000;
                    let _ = tx_ping.send((wire::PING, now_us, Vec::new()));
                }
            }
        }
        stop_writer.store(true, Ordering::SeqCst);
    });

    // Reader loop + decoupled low-latency decode worker
    struct PendingVideo {
        is_key: bool,
        is_hevc: bool,
        w: u16,
        h: u16,
        pts_us: i64,
        nal: Vec<u8>,
    }
    struct DecodeQueue {
        items: std::collections::VecDeque<PendingVideo>,
        closed: bool,
    }
    let dec_queue = Arc::new((
        Mutex::new(DecodeQueue {
            items: std::collections::VecDeque::with_capacity(8),
            closed: false,
        }),
        std::sync::Condvar::new(),
    ));

    // Dedicated video decode thread prevents TCP/ADB socket bufferbloat during heavy AI/60fps load
    let dec_q_worker = dec_queue.clone();
    let eng_worker = state.engine.clone();
    let tx_idr = tx.clone();
    let stop_dec = stop_flag.clone();
    std::thread::Builder::new()
        .name("samcam_video_decode".into())
        .spawn(move || {
            let mut last_idr_req = Instant::now() - Duration::from_secs(2);
            loop {
                let pkt_opt = {
                    let (mu, cv) = &*dec_q_worker;
                    let mut g = mu.lock().unwrap();
                    while g.items.is_empty() && !g.closed && !stop_dec.load(Ordering::SeqCst) {
                        g = cv.wait(g).unwrap();
                    }
                    if g.closed || stop_dec.load(Ordering::SeqCst) {
                        None
                    } else {
                        // Fast-forward directly to newest IDR keyframe if backlog builds up (>= 2 packets)
                        if g.items.len() >= 2 {
                            if let Some(key_pos) = g.items.iter().rposition(|p| p.is_key) {
                                if key_pos > 0 {
                                    g.items.drain(..key_pos);
                                }
                            } else if g.items.len() >= 3 && last_idr_req.elapsed() >= Duration::from_millis(300) {
                                last_idr_req = Instant::now();
                                let _ = tx_idr.send((
                                    wire::CONTROL_CMD,
                                    0,
                                    br#"{"cmd":"request_keyframe"}"#.to_vec(),
                                ));
                            }
                        }
                        g.items.pop_front()
                    }
                };
                let Some(pkt) = pkt_opt else { break };
                eng_worker.push_video_packet(pkt.is_hevc, pkt.w, pkt.h, pkt.pts_us, &pkt.nal);
            }
        })
        .ok();

    let state_reader = state.clone();
    let stop_reader = stop_flag.clone();
    let dec_q_reader = dec_queue.clone();
    tauri::async_runtime::spawn(async move {
        let mut bytes_in_window: usize = 0;
        let mut win_start = Instant::now();
        let mut last_perf_log = Instant::now() - Duration::from_secs(15);

        while !stop_reader.load(Ordering::SeqCst) {
            match read_packet(&mut reader).await {
                Ok((pkt_type, pts_us, payload)) => {
                    bytes_in_window += 13 + payload.len();
                    let elapsed = win_start.elapsed().as_secs_f64();
                    if elapsed >= 1.0 {
                        let kbps = (bytes_in_window as f64 * 8.0) / (elapsed * 1000.0);
                        if let Ok(mut s) = state_reader.session.lock() {
                            s.throughput_kbps = kbps;
                        }
                        bytes_in_window = 0;
                        win_start = Instant::now();
                    }

                    match pkt_type {
                        wire::VIDEO_FRAME => {
                            if payload.len() > 5 {
                                let flags = payload[0];
                                let is_key = (flags & 1) != 0;
                                let is_hevc = (flags & 2) != 0;
                                let w = u16::from_be_bytes([payload[1], payload[2]]);
                                let h = u16::from_be_bytes([payload[3], payload[4]]);
                                let pv = PendingVideo {
                                    is_key,
                                    is_hevc,
                                    w,
                                    h,
                                    pts_us,
                                    nal: payload[5..].to_vec(),
                                };
                                let (mu, cv) = &*dec_q_reader;
                                if let Ok(mut g) = mu.lock() {
                                    g.items.push_back(pv);
                                    cv.notify_one();
                                }
                            }
                        }
                        wire::AUDIO_FRAME => {
                            if payload.len() > 5 {
                                let sr = u32::from_be_bytes([payload[0], payload[1], payload[2], payload[3]]);
                                let ch = payload[4];
                                state_reader.engine.push_audio_pcm(sr, ch, pts_us, &payload[5..]);
                            }
                        }
                        wire::PONG => {
                            let now_us = now_ms() as i64 * 1000;
                            let rtt = ((now_us - pts_us) as f64 / 1000.0).clamp(0.1, 2000.0);
                            if let Ok(mut s) = state_reader.session.lock() {
                                s.latency_ms = rtt;
                            }
                            if last_perf_log.elapsed() >= Duration::from_secs(10) {
                                last_perf_log = Instant::now();
                                let st = state_reader.engine.get_stats();
                                state_reader.paths.append_log(&format!(
                                    "PERF fps={:.1} res={}x{} dec={:.2}ms ai={:.2}ms rtt={:.1}ms dec={}",
                                    st.render_fps,
                                    st.out_width,
                                    st.out_height,
                                    st.decode_ms,
                                    st.ai_ms,
                                    rtt,
                                    cstr_to_string(&st.decoder_name)
                                ));
                            }
                        }
                        wire::TELEMETRY_PUSH => {
                            if let Ok(v) = serde_json::from_slice::<Value>(&payload) {
                                if let Ok(mut s) = state_reader.session.lock() {
                                    if let Some(b) = v.get("batteryPct").and_then(|x| x.as_i64()).filter(|&n| n >= 0) {
                                        s.battery_pct = Some(b as i32);
                                    }
                                    if let Some(am) = v.get("accessMode").and_then(|x| x.as_str()) {
                                        s.access_mode = am.to_string();
                                    }
                                    if let Some(cn) = v.get("compatibilityNote").and_then(|x| x.as_str()) {
                                        s.compatibility_note = Some(cn.to_string());
                                    }
                                    if let Some(err_msg) = v.get("errorMessage").and_then(|x| x.as_str()) {
                                        let code = v.get("errorCode").and_then(|x| x.as_str()).unwrap_or("CAMERA");
                                        s.last_error = Some(format!("{code}: {err_msg}"));
                                        s.last_error_hint = Some(recovery_hint_for_error(code));
                                    }
                                }
                            }
                        }
                        _ => {}
                    }
                }
                Err(e) => {
                    state_reader.paths.append_log(&format!("Stream disconnected: {e}"));
                    break;
                }
            }
        }

        {
            let (mu, cv) = &*dec_q_reader;
            if let Ok(mut g) = mu.lock() {
                g.closed = true;
                g.items.clear();
                cv.notify_all();
            }
        }

        let was_mode = {
            let mut s = state_reader.session.lock().unwrap();
            let prev = s.connection_mode.clone();
            let was_user_stop = s.user_disconnected;
            s.connected = false;
            s.streaming = false;
            s.connection_mode = "Disconnected".into();
            if was_user_stop {
                None
            } else {
                Some((prev, s.device_id.clone()))
            }
        };

        // Seamless wireless ADB failover only if wireless ADB port (>0) was previously enabled
        if let Some((prev_mode, Some(dev_id))) = was_mode {
            let settings = state_reader.settings.lock().unwrap().clone();
            if settings.auto_reconnect && prev_mode == "USB" {
                let paired = state_reader.paired_devices.lock().unwrap().clone();
                if let Some(pd) = paired.into_iter().find(|d| d.device_id == dev_id && !d.last_ip.is_empty() && d.port > 0) {
                    let target = format!("{}:{}", pd.last_ip, pd.port);
                    state_reader.paths.append_log(&format!("USB lost — attempting wireless ADB failover to {target}"));
                    let st_fail = state_reader.clone();
                    std::thread::spawn(move || {
                        if adb_manager::connect_adb_wifi(&st_fail.paths, &target).is_ok() {
                            let _ = tauri::async_runtime::block_on(connect_via_adb(st_fail, target, "Wi-Fi".into()));
                        }
                    });
                }
            }
        }
    });

    Ok(())
}

pub fn parse_res(res: &str) -> Option<(i32, i32)> {
    let mut parts = res.split('x');
    let w = parts.next()?.trim().parse::<i32>().ok()?;
    let h = parts.next()?.trim().parse::<i32>().ok()?;
    Some((w, h))
}

pub fn recovery_hint_for_error(code: &str) -> String {
    match code {
        "CAMERA_PERMISSION_DENIED" => {
            "This Android ROM blocked shell Camera2 access. Switch to Screen Mirror fallback or check USB debugging (Security Settings).".into()
        }
        "CAMERA_ERROR" => "Close any other camera app currently open on your phone or reconnect USB.".into(),
        "USB_UNAUTHORIZED" => "Check your phone screen and tap 'Allow USB debugging' (check 'Always allow from this computer').".into(),
        "ADB_NOT_FOUND" => "Ensure platform-tools/adb.exe is intact next to SAMCAM.exe or run Diagnostics.".into(),
        "VCAM_UNAVAILABLE" => "Go to Virtual Camera -> Register Virtual Camera Driver to repair DirectShow registration.".into(),
        _ => "Check your USB cable connection or ensure USB Debugging is enabled on your phone.".into(),
    }
}

pub fn spawn_background_monitors(state: Arc<AppSharedState>) {
    adb_manager::ensure_adb_server(&state.paths);

    // GPU telemetry sampler
    let st_gpu = state.clone();
    std::thread::spawn(move || loop {
        let gpu = query_gpu_telemetry();
        if let Ok(mut g) = st_gpu.gpu_cache.lock() {
            *g = (gpu.name, gpu.util_pct, gpu.temp_c);
        }
        std::thread::sleep(Duration::from_millis(2000));
    });

    // App-free ADB auto-discovery & Smart Connect loop
    let st_mon = state.clone();
    tauri::async_runtime::spawn(async move {
        let mut last_wifi_probe = Instant::now() - Duration::from_secs(15);
        loop {
            if let Ok(adb_list) = adb_manager::scan_adb_devices(&st_mon.paths) {
                if let Ok(mut cache) = st_mon.adb_devices.lock() {
                    *cache = adb_list.clone();
                }

                let settings = st_mon.settings.lock().unwrap().clone();
                let sess_snap = st_mon.session.lock().unwrap().clone();

                if settings.smart_connect
                    && !sess_snap.user_disconnected
                    && !st_mon.connecting.load(Ordering::SeqCst)
                {
                    let ready_usb = adb_list
                        .iter()
                        .find(|d| d.state == "device" && d.transport == "usb")
                        .cloned();
                    let ready_wifi = adb_list
                        .iter()
                        .find(|d| d.state == "device" && d.transport == "wifi_adb")
                        .cloned();

                    if !sess_snap.connected {
                        if let Some(u) = ready_usb {
                            let _ = connect_via_adb(st_mon.clone(), u.serial, "USB".into()).await;
                        } else if let Some(w) = ready_wifi {
                            let _ = connect_via_adb(st_mon.clone(), w.serial, "Wi-Fi".into()).await;
                        } else if last_wifi_probe.elapsed() >= Duration::from_secs(10) {
                            last_wifi_probe = Instant::now();
                            let paired = st_mon.paired_devices.lock().unwrap().clone();
                            for pd in paired {
                                if !pd.last_ip.is_empty() && pd.port > 0 {
                                    let target = format!("{}:{}", pd.last_ip, pd.port);
                                    if adb_manager::connect_adb_wifi(&st_mon.paths, &target).is_ok() {
                                        let _ = connect_via_adb(st_mon.clone(), target, "Wi-Fi".into()).await;
                                        break;
                                    }
                                }
                            }
                        }
                    } else if sess_snap.connection_mode == "Wi-Fi" && settings.auto_upgrade_to_usb {
                        if let Some(u) = ready_usb {
                            let _ = connect_via_adb(st_mon.clone(), u.serial, "USB".into()).await;
                        }
                    }
                }
            }
            tokio::time::sleep(Duration::from_millis(2000)).await;
        }
    });
}

pub fn collect_telemetry(state: &AppSharedState) -> TelemetrySnapshot {
    let eng_stats = state.engine.get_stats();
    let sess = state.session.lock().unwrap().clone();
    let effects = state.effects.lock().unwrap().clone();
    let (gpu_name, gpu_util, gpu_temp) = state.gpu_cache.lock().unwrap().clone();

    let (cpu_usage, mem_mb) = {
        let mut sys = state.sys.lock().unwrap();
        sys.refresh_processes(sysinfo::ProcessesToUpdate::Some(&[Pid::from_u32(std::process::id())]), true);
        let p = sys.process(Pid::from_u32(std::process::id()));
        (
            p.map(|x| x.cpu_usage()).unwrap_or(0.0),
            p.map(|x| x.memory() / (1024 * 1024)).unwrap_or(0),
        )
    };

    let mut err = sess.last_error.clone();
    let mut hint = sess.last_error_hint.clone();
    let eng_err = cstr_to_string(&eng_stats.last_error);
    if err.is_none() && !eng_err.is_empty() {
        err = Some(eng_err);
        hint = Some("Check GPU/decoder settings or switch GPU acceleration mode to D3D11/CPU.".into());
    }

    let vcam_status = vcam_manager::get_virtual_cam_status(
        effects.virtual_cam_enabled && state.vcam_active.load(Ordering::SeqCst),
        state.mf_vcam_active.load(Ordering::SeqCst),
    );

    TelemetrySnapshot {
        connected: sess.connected,
        streaming: sess.streaming,
        connection_mode: if sess.connected { sess.connection_mode } else { "Disconnected".into() },
        active_device_id: sess.device_id,
        active_device_name: sess.device_name,
        manufacturer: sess.manufacturer,
        android_version: sess.android_version,
        access_mode: if sess.connected {
            sess.access_mode
        } else {
            "disconnected".into()
        },
        compatibility_note: sess.compatibility_note,
        battery_pct: sess.battery_pct,
        wifi_rssi: sess.wifi_rssi,
        wifi_speed_mbps: sess.wifi_speed_mbps,
        wifi_standard: sess.wifi_standard,
        cameras: sess.cameras,
        active_camera_id: sess.active_camera_id,
        in_width: eng_stats.in_width,
        in_height: eng_stats.in_height,
        out_width: eng_stats.out_width,
        out_height: eng_stats.out_height,
        fps: eng_stats.render_fps,
        bitrate_kbps: sess.bitrate_kbps,
        throughput_kbps: sess.throughput_kbps,
        latency_ms: sess.latency_ms,
        decode_ms: eng_stats.decode_ms,
        ai_ms: eng_stats.ai_ms,
        encode_ms: eng_stats.encode_ms,
        dropped_frames: eng_stats.dropped_frames,
        decoder_name: cstr_to_string(&eng_stats.decoder_name),
        ai_provider: cstr_to_string(&eng_stats.ai_provider),
        recorder_encoder: cstr_to_string(&eng_stats.recorder_encoder),
        gpu_name,
        gpu_util_pct: gpu_util,
        gpu_temp_c: gpu_temp,
        cpu_usage_pct: cpu_usage,
        memory_mb: mem_mb,
        rec_active: eng_stats.rec_active != 0,
        rec_paused: eng_stats.rec_paused != 0,
        rec_seconds: eng_stats.rec_seconds,
        rec_bytes: eng_stats.rec_bytes,
        audio_level_db: eng_stats.audio_level_db,
        face_detected: eng_stats.face_detected != 0,
        face_box: [eng_stats.face_x, eng_stats.face_y, eng_stats.face_w, eng_stats.face_h],
        preview_ws_port: state.preview_ws_port,
        last_error: err,
        last_error_hint: hint,
        vcam_status,
    }
}
