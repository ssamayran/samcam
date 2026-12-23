use crate::config_store::AppPaths;
use crate::models::VirtualCamStatus;
use std::path::Path;
use std::process::Command;

#[cfg(target_os = "windows")]
use std::os::windows::process::CommandExt;

#[cfg(target_os = "windows")]
const CREATE_NO_WINDOW: u32 = 0x08000000;

const DSHOW_CLSID: &str = "{7D8F3A1E-4C2B-4E91-9A62-8F03D4C1E201}";
const MF_CLSID: &str = "{8E2A91B4-5C12-4F7A-9E08-2C4B7A19D402}";

fn reg_key_exists(key: &str) -> bool {
    #[cfg(target_os = "windows")]
    {
        if let Ok(out) = Command::new("reg")
            .creation_flags(CREATE_NO_WINDOW)
            .args(["query", key])
            .output()
        {
            return out.status.success();
        }
    }
    false
}

pub fn get_virtual_cam_status(active: bool, mf_active: bool) -> VirtualCamStatus {
    let hklm_dshow = reg_key_exists(&format!(r"HKLM\SOFTWARE\Classes\CLSID\{DSHOW_CLSID}"));
    let hkcu_dshow = reg_key_exists(&format!(r"HKCU\SOFTWARE\Classes\CLSID\{DSHOW_CLSID}"));
    let mf_reg = reg_key_exists(&format!(r"HKLM\SOFTWARE\Classes\CLSID\{MF_CLSID}"));

    let obs_path_str = r"C:\Program Files\obs-studio\bin\64bit\obs64.exe";
    let obs_installed = Path::new(obs_path_str).exists();

    let scope = if hklm_dshow {
        "HKLM"
    } else if hkcu_dshow {
        "HKCU"
    } else {
        "Not Registered"
    };

    VirtualCamStatus {
        active,
        dshow_registered: hklm_dshow || hkcu_dshow,
        dshow_scope: scope.into(),
        mf_registered: mf_reg,
        mf_active,
        obs_installed,
        obs_path: if obs_installed { obs_path_str.into() } else { String::new() },
        device_name: "SAMCAM Virtual Camera".into(),
    }
}

pub fn ensure_dshow_registered(paths: &AppPaths) -> Result<String, String> {
    if let Some(dll64) = &paths.vcam_dshow64 {
        let dll_str = dll64.to_string_lossy().to_string();
        let mut cmd = Command::new("regsvr32.exe");
        #[cfg(target_os = "windows")]
        cmd.creation_flags(CREATE_NO_WINDOW);
        let out = cmd
            .args(["/s", "/n", "/i:user", &dll_str])
            .output()
            .map_err(|e| format!("Failed launching regsvr32: {e}"))?;
        if !out.status.success() {
            return Err(format!("regsvr32 exited with status {:?}", out.status.code()));
        }
        return Ok(format!("Registered SAMCAM Virtual Camera ({dll_str})"));
    }
    Err("samcam-vcam64.dll not found in drivers/".into())
}

pub fn register_system_wide_elevated(paths: &AppPaths) -> Result<String, String> {
    let mut cmds = Vec::new();
    if let Some(d64) = &paths.vcam_dshow64 {
        cmds.push(format!("regsvr32.exe /s \"{}\"", d64.to_string_lossy()));
    }
    if let Some(d32) = &paths.vcam_dshow32 {
        cmds.push(format!("regsvr32.exe /s \"{}\"", d32.to_string_lossy()));
    }
    if let Some(mf64) = &paths.vcam_mf64 {
        cmds.push(format!("regsvr32.exe /s \"{}\"", mf64.to_string_lossy()));
    }
    if cmds.is_empty() {
        return Err("No virtual camera driver DLLs found".into());
    }
    let script = cmds.join(" ; ");
    #[cfg(target_os = "windows")]
    {
        let out = Command::new("powershell")
            .creation_flags(CREATE_NO_WINDOW)
            .args([
                "-NoProfile",
                "-Command",
                &format!("Start-Process cmd -Verb RunAs -Wait -ArgumentList '/c {}'", script.replace('\'', "''")),
            ])
            .output()
            .map_err(|e| e.to_string())?;
        if out.status.success() {
            return Ok("System-wide Virtual Camera drivers registered".into());
        }
        return Err("Elevation cancelled or failed".into());
    }
    #[cfg(not(target_os = "windows"))]
    Err("Unsupported OS".into())
}
