use crate::config_store::AppPaths;
use std::collections::HashMap;
use std::net::TcpListener;
use std::process::Command;
use std::sync::{Mutex, OnceLock};

#[cfg(target_os = "windows")]
use std::os::windows::process::CommandExt;

#[cfg(target_os = "windows")]
const CREATE_NO_WINDOW: u32 = 0x08000000;

const REMOTE_JAR_PATH: &str = "/data/local/tmp/samcam-server.jar";
const SERVER_MAIN_CLASS: &str = "com.samcam.server.SamcamServer";

#[derive(Debug, Clone)]
#[allow(dead_code)]
pub struct AdbDeviceInfo {
    pub serial: String,
    pub state: String,       // "device" | "unauthorized" | "offline"
    pub transport: String,   // "usb" | "wifi_adb"
    pub manufacturer: String,
    pub model: String,
    pub product: String,
    pub android_version: String,
    pub sdk_int: u32,
    pub wifi_ip: Option<String>,
    pub camera_count: usize,
    pub access_mode: String, // "direct_camera" | "screen_mirror" | "unsupported" | "pending"
    pub compatibility_note: String,
}

#[derive(Debug, Clone)]
struct CachedProps {
    manufacturer: String,
    model: String,
    android_version: String,
    sdk_int: u32,
    wifi_ip: Option<String>,
    camera_count: usize,
}

fn prop_cache() -> &'static Mutex<HashMap<String, CachedProps>> {
    static CACHE: OnceLock<Mutex<HashMap<String, CachedProps>>> = OnceLock::new();
    CACHE.get_or_init(|| Mutex::new(HashMap::new()))
}

fn run_adb(adb: &std::path::Path, args: &[&str]) -> Result<String, String> {
    let mut cmd = Command::new(adb);
    cmd.args(args);
    #[cfg(target_os = "windows")]
    cmd.creation_flags(CREATE_NO_WINDOW);
    let out = cmd.output().map_err(|e| format!("Failed to run ADB: {e}"))?;
    let stdout = String::from_utf8_lossy(&out.stdout).to_string();
    let stderr = String::from_utf8_lossy(&out.stderr).to_string();
    if out.status.success() {
        Ok(stdout)
    } else {
        Err(format!("{stdout}\n{stderr}").trim().to_string())
    }
}

pub fn ensure_adb_server(paths: &AppPaths) {
    if let Some(adb) = paths.adb_exe.as_ref() {
        let _ = run_adb(adb, &["start-server"]);
    }
}

pub fn adb_version(paths: &AppPaths) -> Option<String> {
    let adb = paths.adb_exe.as_ref()?;
    run_adb(adb, &["version"])
        .ok()
        .map(|s| s.lines().next().unwrap_or("").trim().to_string())
}

pub fn list_usb_devices_raw(paths: &AppPaths) -> String {
    let Some(adb) = paths.adb_exe.as_ref() else {
        return "ADB executable not found".into();
    };
    run_adb(adb, &["devices", "-l"]).unwrap_or_else(|e| e)
}

fn parse_wlan_ip(ip_route_out: &str) -> Option<String> {
    for line in ip_route_out.lines() {
        if line.contains("wlan") {
            let parts: Vec<&str> = line.split_whitespace().collect();
            for i in 0..parts.len() {
                if parts[i] == "src" && i + 1 < parts.len() {
                    let ip = parts[i + 1].trim();
                    if !ip.is_empty() && !ip.starts_with("127.") {
                        return Some(ip.to_string());
                    }
                }
            }
        }
    }
    None
}

fn inspect_device_props(adb: &std::path::Path, serial: &str, fallback_model: &str) -> CachedProps {
    let shell_cmd = "getprop ro.product.manufacturer; echo '---'; getprop ro.product.model; echo '---'; getprop ro.build.version.release; echo '---'; getprop ro.build.version.sdk; echo '---'; ip route 2>/dev/null; echo '---'; dumpsys media.camera 2>/dev/null | grep -m1 'Number of camera devices' || true";
    let raw = run_adb(adb, &["-s", serial, "shell", shell_cmd]).unwrap_or_default();
    let sections: Vec<&str> = raw.split("---").collect();

    let mfg = sections
        .first()
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "Android".into());
    let model = sections
        .get(1)
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| fallback_model.to_string());
    let android_version = sections
        .get(2)
        .map(|s| s.trim().to_string())
        .filter(|s| !s.is_empty())
        .unwrap_or_else(|| "Unknown".into());
    let sdk_int = sections
        .get(3)
        .and_then(|s| s.trim().parse::<u32>().ok())
        .unwrap_or(0);
    let wifi_ip = if serial.contains(':') {
        serial.split(':').next().map(|s| s.to_string())
    } else {
        sections.get(4).and_then(|s| parse_wlan_ip(s))
    };
    let camera_count = sections
        .get(5)
        .and_then(|s| {
            s.split(':')
                .last()
                .and_then(|n| n.trim().parse::<usize>().ok())
        })
        .unwrap_or(2);

    CachedProps {
        manufacturer: mfg,
        model,
        android_version,
        sdk_int,
        wifi_ip,
        camera_count,
    }
}

pub fn scan_adb_devices(paths: &AppPaths) -> Result<Vec<AdbDeviceInfo>, String> {
    let adb = paths
        .adb_exe
        .as_ref()
        .ok_or_else(|| "ADB not found in platform-tools/ or adb/".to_string())?;
    let out = run_adb(adb, &["devices", "-l"])?;
    let mut list = Vec::new();
    for line in out.lines().skip(1) {
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let parts: Vec<&str> = trimmed.split_whitespace().collect();
        if parts.len() < 2 {
            continue;
        }
        let serial = parts[0].to_string();
        let state = parts[1].to_string();
        let transport = if serial.contains(':') {
            "wifi_adb".to_string()
        } else {
            "usb".to_string()
        };

        let mut model = serial.clone();
        let mut product = String::new();
        for tok in &parts[2..] {
            if let Some(m) = tok.strip_prefix("model:") {
                model = m.replace('_', " ");
            } else if let Some(p) = tok.strip_prefix("product:") {
                product = p.to_string();
            }
        }

        let (manufacturer, real_model, android_version, sdk_int, wifi_ip, camera_count, access_mode, compatibility_note) =
            if state == "device" {
                let cached_opt = prop_cache().lock().ok().and_then(|m| m.get(&serial).cloned());
                let props = match cached_opt {
                    Some(c) => c,
                    None => {
                        let p = inspect_device_props(adb, &serial, &model);
                        if let Ok(mut m) = prop_cache().lock() {
                            m.insert(serial.clone(), p.clone());
                        }
                        p
                    }
                };
                let (mode, note) = if props.sdk_int > 0 && props.sdk_int < 26 {
                    (
                        "screen_mirror".to_string(),
                        format!(
                            "Android {} (API {}) is below API 26; Screen Mirror fallback will be used.",
                            props.android_version, props.sdk_int
                        ),
                    )
                } else if props.camera_count == 0 {
                    (
                        "screen_mirror".to_string(),
                        "No Camera2 sensors reported by media.camera; app-free Screen Mirror fallback ready.".into(),
                    )
                } else {
                    (
                        "direct_camera".to_string(),
                        format!(
                            "App-free Direct Camera2 ready ({} sensors detected, Android {}).",
                            props.camera_count, props.android_version
                        ),
                    )
                };
                (
                    props.manufacturer,
                    props.model,
                    props.android_version,
                    props.sdk_int,
                    props.wifi_ip,
                    props.camera_count,
                    mode,
                    note,
                )
            } else {
                let note = if state == "unauthorized" {
                    "Tap 'Allow USB debugging' on your Android phone screen.".to_string()
                } else {
                    "Device offline via ADB — reconnect USB cable or toggle USB debugging.".to_string()
                };
                (
                    "Android".into(),
                    model,
                    "Unknown".into(),
                    0,
                    None,
                    0,
                    "pending".into(),
                    note,
                )
            };

        list.push(AdbDeviceInfo {
            serial,
            state,
            transport,
            manufacturer,
            model: real_model,
            product,
            android_version,
            sdk_int,
            wifi_ip,
            camera_count,
            access_mode,
            compatibility_note,
        });
    }
    Ok(list)
}

pub fn push_and_start_server(paths: &AppPaths, serial: &str, force_restart: bool) -> Result<(), String> {
    let adb = paths
        .adb_exe
        .as_ref()
        .ok_or_else(|| "ADB not found in platform-tools/".to_string())?;
    let jar = paths
        .server_jar
        .as_ref()
        .ok_or_else(|| "samcam-server.jar not found in dependencies/".to_string())?;
    let expected_len = std::fs::metadata(jar).map(|m| m.len()).unwrap_or(0);

    let remote_stat = run_adb(
        adb,
        &["-s", serial, "shell", "stat -c %s /data/local/tmp/samcam-server.jar 2>/dev/null || echo 0"],
    )
    .unwrap_or_default();
    let remote_len = remote_stat.trim().parse::<u64>().unwrap_or(0);

    let needs_push = remote_len != expected_len || expected_len == 0;
    if needs_push || force_restart {
        let _ = run_adb(adb, &["-s", serial, "shell", "pkill -f com.samcam.server.SamcamServer || true"]);
    }
    if needs_push {
        let jar_str = jar.to_string_lossy().to_string();
        run_adb(adb, &["-s", serial, "push", &jar_str, REMOTE_JAR_PATH])?;
    }

    let running_check = run_adb(
        adb,
        &["-s", serial, "shell", "ps -ef 2>/dev/null | grep -F 'com.samcam.server.SamcamServer' | grep -v grep || true"],
    )
    .unwrap_or_default();

    if force_restart || running_check.trim().is_empty() {
        let cmd = format!(
            "nohup env CLASSPATH={REMOTE_JAR_PATH} app_process / {SERVER_MAIN_CLASS} --device-id {serial} </dev/null >/data/local/tmp/samcam.log 2>&1 & i=0; while [ $i -lt 30 ]; do grep -qF '@samcam' /proc/net/unix 2>/dev/null && break; sleep 0.1; i=$((i+1)); done"
        );
        run_adb(adb, &["-s", serial, "shell", &cmd])?;
    }

    Ok(())
}

pub fn forward_adb_port(paths: &AppPaths, serial: &str) -> Result<u16, String> {
    let adb = paths
        .adb_exe
        .as_ref()
        .ok_or_else(|| "ADB not found".to_string())?;
    let local_port = TcpListener::bind("127.0.0.1:0")
        .map_err(|e| format!("Failed allocating local port: {e}"))?
        .local_addr()
        .map_err(|e| format!("Local addr error: {e}"))?
        .port();
    let local_spec = format!("tcp:{local_port}");
    run_adb(adb, &["-s", serial, "forward", &local_spec, "localabstract:samcam"])?;
    Ok(local_port)
}

pub fn enable_adb_tcpip(paths: &AppPaths, serial: &str) -> Result<String, String> {
    let adb = paths
        .adb_exe
        .as_ref()
        .ok_or_else(|| "ADB not found".to_string())?;
    run_adb(adb, &["-s", serial, "tcpip", "5555"])?;
    std::thread::sleep(std::time::Duration::from_millis(600));
    let ip_out = run_adb(adb, &["-s", serial, "shell", "ip route"]).unwrap_or_default();
    let ip = parse_wlan_ip(&ip_out).ok_or_else(|| {
        "ADB TCP/IP port 5555 enabled, but phone Wi-Fi IP was not detected. Connect phone to same Wi-Fi network.".to_string()
    })?;
    let target = format!("{ip}:5555");
    let _ = run_adb(adb, &["connect", &target]);
    Ok(ip)
}

pub fn connect_adb_wifi(paths: &AppPaths, address: &str) -> Result<String, String> {
    let adb = paths
        .adb_exe
        .as_ref()
        .ok_or_else(|| "ADB not found".to_string())?;
    let trimmed = address.trim();
    if trimmed.is_empty() {
        return Err("Enter phone IP:port from Android Wireless Debugging".into());
    }
    let target = if trimmed.contains(':') {
        trimmed.to_string()
    } else {
        format!("{trimmed}:5555")
    };
    let out = run_adb(adb, &["connect", &target])?;
    if out.contains("connected to") || out.contains("already connected") {
        Ok(out.trim().to_string())
    } else {
        Err(out.trim().to_string())
    }
}

pub fn pair_adb_wireless(paths: &AppPaths, address: &str, code: &str) -> Result<String, String> {
    let adb = paths
        .adb_exe
        .as_ref()
        .ok_or_else(|| "ADB not found".to_string())?;
    let addr = address.trim();
    let pin = code.trim();
    if addr.is_empty() || pin.is_empty() {
        return Err("Provide Wireless Debugging IP:port and 6-digit pairing code".into());
    }
    run_adb(adb, &["pair", addr, pin])
}
