import React, { useCallback, useEffect, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { AnimatePresence, motion } from "framer-motion";
import { AlertCircle, CheckCircle2, X } from "lucide-react";
import {
  AppSettings,
  CameraUiControls,
  DiagnosticsReport,
  DiscoveredDevice,
  NavTab,
  PairedDevice,
  TelemetrySnapshot,
  VideoEffectConfig,
} from "./types/samcam";
import { TopBar, StudioTheme } from "./components/TopBar";
import { Sidebar } from "./components/Sidebar";
import { PreviewCanvas } from "./components/PreviewCanvas";
import { CameraControlPanel } from "./components/CameraControlPanel";
import { ProFxPanel } from "./components/ProFxPanel";
import { BottomBar } from "./components/BottomBar";
import {
  DashboardPage,
  DevicesPage,
  EffectsPage,
  RecordingPage,
  VirtualCamPage,
  SettingsPage,
} from "./components/Pages";

const EMPTY_TELEMETRY: TelemetrySnapshot = {
  connected: false,
  streaming: false,
  connectionMode: "Disconnected",
  activeDeviceId: null,
  activeDeviceName: null,
  manufacturer: null,
  androidVersion: null,
  accessMode: "disconnected",
  compatibilityNote: null,
  batteryPct: null,
  wifiRssi: null,
  wifiSpeedMbps: null,
  wifiStandard: null,
  cameras: [],
  activeCameraId: "0",
  inWidth: 0,
  inHeight: 0,
  outWidth: 0,
  outHeight: 0,
  fps: 0,
  bitrateKbps: 10000,
  throughputKbps: 0,
  latencyMs: 0,
  decodeMs: 0,
  aiMs: 0,
  encodeMs: 0,
  droppedFrames: 0,
  decoderName: "",
  aiProvider: "",
  recorderEncoder: "",
  gpuName: "",
  gpuUtilPct: null,
  gpuTempC: null,
  cpuUsagePct: 0,
  memoryMb: 0,
  recActive: false,
  recPaused: false,
  recSeconds: 0,
  recBytes: 0,
  audioLevelDb: -60,
  faceDetected: false,
  faceBox: [0, 0, 0, 0],
  previewWsPort: 0,
  lastError: null,
  lastErrorHint: null,
  vcamStatus: {
    active: true,
    dshowRegistered: false,
    dshowScope: "Checking",
    mfRegistered: false,
    mfActive: false,
    obsInstalled: false,
    obsPath: "",
    deviceName: "SAMCAM Virtual Camera",
  },
};

export function App() {
  const [activeTab, setActiveTab] = useState<NavTab>(() => {
    const saved = localStorage.getItem("samcam.activeTab") as NavTab | null;
    return saved || "studio";
  });
  const [isPortrait, setIsPortrait] = useState<boolean>(
    () => window.innerHeight > window.innerWidth || window.innerWidth < 960
  );
  const [bottomDrawerHeight, setBottomDrawerHeight] = useState<number>(() => {
    const saved = Number(localStorage.getItem("samcam.bottomDrawerHeight"));
    return Number.isFinite(saved) && saved >= 200 && saved <= 700 ? saved : 340;
  });
  const [theme, setTheme] = useState<StudioTheme>(() => {
    const saved = localStorage.getItem("samcam.theme") as StudioTheme | null;
    return saved || "oled";
  });
  const [pipMode, setPipMode] = useState(false);
  const [phoneDimmed, setPhoneDimmed] = useState(false);
  const [leftSidebarWidth, setLeftSidebarWidth] = useState<number>(() => {
    const saved = Number(localStorage.getItem("samcam.leftSidebarWidth"));
    return Number.isFinite(saved) && saved >= 160 && saved <= 320 ? saved : 208;
  });
  const [rightSidebarWidth, setRightSidebarWidth] = useState<number>(() => {
    const saved = Number(localStorage.getItem("samcam.rightSidebarWidth"));
    return Number.isFinite(saved) && saved >= 320 && saved <= 640 ? saved : 400;
  });
  const [telemetry, setTelemetry] = useState<TelemetrySnapshot>(EMPTY_TELEMETRY);
  const [devices, setDevices] = useState<DiscoveredDevice[]>([]);
  const [pairedDevices, setPairedDevices] = useState<PairedDevice[]>([]);
  const [effects, setEffects] = useState<VideoEffectConfig>({
    bgMode: "off",
    segEngine: "auto",
    perfMode: "balanced",
    blurIntensity: 0.55,
    dimAmount: 0.5,
    edgeSoftness: 0.35,
    solidColor: "#00FF00",
    bgMediaPath: "",
    autoFrameEnabled: false,
    autoFrameHeadroom: 0,
    autoFrameZoom: 1.35,
    flipH: false,
    flipV: false,
    mirrorPreview: false,
    rotateDeg: 0,
    brightness: 0,
    contrast: 1,
    saturation: 1,
    gamma: 1,
    sharpness: 0,
    temperature: 0,
    tint: 0,
    virtualCamEnabled: true,
    previewQuality: "high",
    micGain: 1,
    micMuted: false,
    noiseSuppression: true,
    skinSmoothEnabled: false,
    skinSmoothIntensity: 0.45,
    skinSmoothDetail: 0.65,
    eyeContactEnabled: false,
    eyeContactStrength: 0.5,
    autoLightEnabled: false,
    autoLightStrength: 0.4,
    autoLightWarmth: 0.1,
    autoFrameSmoothness: 0.75,
    autoFrameDeadzone: 0.08,
    lutPreset: "none",
    filmGrain: 0,
    privacyMode: "off",
    autoPauseAwaySec: 0,
    perfOverlay: false,
  });
  const [settings, setSettings] = useState<AppSettings | null>(null);
  const [diagnostics, setDiagnostics] = useState<DiagnosticsReport | null>(null);
  const [logs, setLogs] = useState("");
  const [lastSavedPath, setLastSavedPath] = useState<string | null>(null);
  const [toast, setToast] = useState<{ kind: "ok" | "err"; text: string; hint?: string } | null>(null);

  const [controls, setControls] = useState<CameraUiControls>({
    resolution: "1920x1080",
    fps: 30,
    bitrateKbps: 10000,
    useHevc: false,
    qualityPreset: "high",
    zoom: 1.0,
    aeMode: "auto",
    aeLock: false,
    evIndex: 0,
    iso: 400,
    shutterNs: 16_666_666,
    afMode: "continuous",
    focusDistance: 0,
    focusPeaking: false,
    wbMode: "auto",
    wbKelvin: 5500,
    wbTint: 0,
    torch: false,
    hdr: false,
    stabilization: "off",
    faceDetect: true,
  });

  const notify = useCallback((kind: "ok" | "err", text: string, hint?: string) => {
    setToast({ kind, text, hint });
    setTimeout(() => setToast((cur) => (cur?.text === text ? null : cur)), 5000);
  }, []);

  useEffect(() => {
    const onResize = () => {
      setIsPortrait(window.innerHeight > window.innerWidth || window.innerWidth < 960);
    };
    window.addEventListener("resize", onResize);
    return () => window.removeEventListener("resize", onResize);
  }, []);

  useEffect(() => {
    localStorage.setItem("samcam.activeTab", activeTab);
  }, [activeTab]);

  useEffect(() => {
    localStorage.setItem("samcam.controls", JSON.stringify(controls));
  }, [controls]);

  useEffect(() => {
    localStorage.setItem("samcam.effects", JSON.stringify(effects));
  }, [effects]);

  useEffect(() => {
    document.documentElement.setAttribute("data-theme", theme);
    localStorage.setItem("samcam.theme", theme);
  }, [theme]);

  useEffect(() => {
    const onKeyDown = (e: KeyboardEvent) => {
      if (e.ctrlKey && e.shiftKey && e.key.toLowerCase() === "m") {
        e.preventDefault();
        invoke("open_mirror_window").catch((err) => notify("err", String(err)));
      } else if (e.key === "F9") {
        e.preventDefault();
        invoke<string>("capture_screenshot")
          .then((p) => { setLastSavedPath(p); notify("ok", `Snapshot saved: ${p}`); })
          .catch((err) => notify("err", String(err)));
      } else if (e.key === "F10") {
        e.preventDefault();
        setEffects((prev) => {
          const nextMode: "off" | "freeze" = prev.privacyMode === "freeze" ? "off" : "freeze";
          const next = { ...prev, privacyMode: nextMode };
          invoke("set_effects", { effects: next }).catch(() => {});
          notify("ok", nextMode === "freeze" ? "Frame Frozen (F10)" : "Frame Unfrozen (F10)");
          return next;
        });
      } else if (e.ctrlKey && e.shiftKey && e.key.toLowerCase() === "b") {
        e.preventDefault();
        setControls((prev) => {
          const nextTorch = !prev.torch;
          invoke("send_camera_control", { cmd: { cmd: "set_torch", torch: nextTorch } }).catch(() => {});
          notify("ok", nextTorch ? "Phone Torch ON" : "Phone Torch OFF");
          return { ...prev, torch: nextTorch };
        });
      }
    };
    window.addEventListener("keydown", onKeyDown);
    return () => window.removeEventListener("keydown", onKeyDown);
  }, [notify]);

  useEffect(() => {
    (async () => {
      try {
        const [s, eff, pd] = await Promise.all([
          invoke<AppSettings>("get_settings"),
          invoke<VideoEffectConfig>("get_effects_config"),
          invoke<PairedDevice[]>("get_paired_devices"),
        ]);
        setSettings(s);
        setControls((prev) => ({
          ...prev,
          resolution: s.defaultResolution || prev.resolution,
          fps: s.defaultFps || prev.fps,
          bitrateKbps: s.defaultBitrateKbps || prev.bitrateKbps,
          useHevc: s.defaultCodec === "hevc",
          qualityPreset: s.qualityPreset || prev.qualityPreset,
        }));
        setEffects(eff);
        setPairedDevices(pd);
      } catch (e) {
        notify("err", String(e));
      }
    })();
  }, [notify]);

  // High-frequency telemetry & device discovery polling
  useEffect(() => {
    const tId = window.setInterval(async () => {
      try {
        const t = await invoke<TelemetrySnapshot>("get_telemetry");
        setTelemetry(t);
      } catch {}
    }, 300);

    const dId = window.setInterval(async () => {
      try {
        const [devs, pd] = await Promise.all([
          invoke<DiscoveredDevice[]>("get_devices"),
          invoke<PairedDevice[]>("get_paired_devices"),
        ]);
        setDevices(devs);
        setPairedDevices(pd);
      } catch {}
    }, 1500);

    return () => {
      clearInterval(tId);
      clearInterval(dId);
    };
  }, []);

  const sendControl = useCallback(
    async (command: Record<string, unknown>) => {
      try {
        await invoke("send_camera_control", { command });
      } catch (e) {
        notify("err", String(e));
      }
    },
    [notify]
  );

  const handleUpdateEffects = useCallback(
    async (patch: Partial<VideoEffectConfig>) => {
      setEffects((prev) => {
        const next = { ...prev, ...patch };
        invoke("update_effects_config", { config: next }).catch((e) => notify("err", String(e)));
        return next;
      });
    },
    [notify]
  );

  const handleUpdateControls = useCallback(
    (patch: Partial<CameraUiControls>, cmdPayload?: Record<string, unknown>) => {
      setControls((prev) => ({ ...prev, ...patch }));
      if (cmdPayload && telemetry.connected) {
        sendControl(cmdPayload);
      }
    },
    [sendControl, telemetry.connected]
  );

  const handleUpdateStreamFormat = useCallback(
    (patch: Partial<CameraUiControls>) => {
      setControls((prev) => {
        const next = { ...prev, ...patch };
        const [w, h] = next.resolution.split("x").map(Number);
        if (telemetry.connected) {
          sendControl({
            cmd: "set_stream_format",
            width: w || 1920,
            height: h || 1080,
            fps: next.fps,
            bitrateKbps: next.bitrateKbps,
            useHevc: next.useHevc,
          });
        }
        return next;
      });
    },
    [sendControl, telemetry.connected]
  );

  const handleConnectDevice = async (deviceId: string, preferMode?: "usb" | "wifi") => {
    try {
      await invoke("connect_device", {
        deviceId,
        preferMode: preferMode ?? null,
      });
      notify("ok", "Connected app-free to Android camera");
    } catch (e) {
      notify("err", String(e));
    }
  };

  const handleToggleStream = async () => {
    if (!telemetry.connected) return;
    if (telemetry.streaming) {
      await sendControl({ cmd: "stop_stream" });
    } else {
      const [w, h] = controls.resolution.split("x").map(Number);
      await sendControl({
        cmd: "start_stream",
        cameraId: telemetry.activeCameraId,
        width: w || 1920,
        height: h || 1080,
        fps: controls.fps,
        bitrateKbps: controls.bitrateKbps,
        useHevc: controls.useHevc,
        audioEnabled: settings?.audioEnabled ?? true,
        noiseSuppression: settings?.noiseSuppression ?? true,
        echoCancel: settings?.echoReduction ?? true,
      });
    }
  };

  const handleToggleRecord = async () => {
    if (telemetry.recActive) {
      await invoke("stop_recording");
      notify("ok", "Recording saved cleanly");
    } else {
      try {
        const path = await invoke<string>("start_recording", {
          resolution: null,
          codec: settings?.defaultCodec ?? "h264",
          bitrateKbps: null,
          withAudio: settings?.audioEnabled ?? true,
        });
        setLastSavedPath(path);
        notify("ok", `Recording started: ${path}`);
      } catch (e) {
        notify("err", String(e));
      }
    }
  };

  const handleScreenshot = async () => {
    try {
      const path = await invoke<string>("capture_screenshot");
      setLastSavedPath(path);
      notify("ok", `Snapshot saved: ${path}`);
    } catch (e) {
      notify("err", String(e));
    }
  };

  const handleRunDiagnostics = async () => {
    try {
      const [rep, l] = await Promise.all([
        invoke<DiagnosticsReport>("run_diagnostics"),
        invoke<string>("get_recent_logs"),
      ]);
      setDiagnostics(rep);
      setLogs(l);
    } catch (e) {
      notify("err", String(e));
    }
  };

  return (
    <div className="h-screen w-screen flex flex-col bg-[#07080B] text-slate-100 overflow-hidden">
      {!pipMode && (
        <TopBar
          telemetry={telemetry}
          theme={theme}
          phoneDimmed={phoneDimmed}
          onCycleTheme={() => {
            const order: StudioTheme[] = ["oled", "glassmorphism", "neumorphism", "skeuomorphism", "neobrutalism"];
            setTheme((cur) => order[(order.indexOf(cur) + 1) % order.length]);
          }}
          onOpenSettings={() => setActiveTab("settings")}
          onSelectTab={setActiveTab}
          onToggleMirror={() => invoke("open_mirror_window").catch((e) => notify("err", String(e)))}
          onTogglePip={() => {
            const next = !pipMode;
            setPipMode(next);
            invoke("set_pip_mode", { enabled: next }).catch(() => {});
          }}
          onTogglePhoneDim={() => {
            const next = !phoneDimmed;
            setPhoneDimmed(next);
            invoke("set_phone_screen_dim", { dim: next }).catch(() => {});
          }}
        />
      )}

      {/* Global Error / Recovery Banner */}
      {(telemetry.lastError || toast) && (
        <div className="px-4 py-2 bg-[#0F121A] border-b border-white/[0.08] flex items-center justify-between text-xs">
          {toast ? (
            <div className="flex items-center gap-2">
              {toast.kind === "ok" ? (
                <CheckCircle2 className="w-4 h-4 text-emerald-400 shrink-0" />
              ) : (
                <AlertCircle className="w-4 h-4 text-red-400 shrink-0" />
              )}
              <span className={toast.kind === "ok" ? "text-emerald-200" : "text-red-200"}>
                {toast.text}
              </span>
            </div>
          ) : (
            <div className="flex items-center gap-2 text-amber-200">
              <AlertCircle className="w-4 h-4 text-amber-400 shrink-0" />
              <span>
                <b>{telemetry.lastError}</b>
                {telemetry.lastErrorHint ? ` — ${telemetry.lastErrorHint}` : ""}
              </span>
            </div>
          )}
          {toast && (
            <button onClick={() => setToast(null)} className="text-slate-400 hover:text-white">
              <X className="w-3.5 h-3.5" />
            </button>
          )}
        </div>
      )}

      <div className={`flex-1 flex min-h-0 ${isPortrait ? "flex-col" : "flex-row"}`}>
        <Sidebar
          activeTab={activeTab}
          onSelectTab={setActiveTab}
          recActive={telemetry.recActive}
          connected={telemetry.connected}
          width={leftSidebarWidth}
          horizontal={isPortrait}
        />

        {/* Left Sidebar Resize Handle (landscape only) */}
        {!isPortrait && (
          <div
            role="separator"
            aria-orientation="vertical"
            onMouseDown={(e) => {
              e.preventDefault();
              const startX = e.clientX;
              const startW = leftSidebarWidth;
              const onMove = (ev: MouseEvent) => {
                const next = Math.max(160, Math.min(320, startW + (ev.clientX - startX)));
                setLeftSidebarWidth(next);
                localStorage.setItem("samcam.leftSidebarWidth", String(next));
              };
              const onUp = () => {
                window.removeEventListener("mousemove", onMove);
                window.removeEventListener("mouseup", onUp);
              };
              window.addEventListener("mousemove", onMove);
              window.addEventListener("mouseup", onUp);
            }}
            className="w-1 shrink-0 cursor-col-resize bg-transparent hover:bg-sky-500/40 active:bg-sky-400/60 transition-colors"
          />
        )}

        <main className={`flex-1 flex min-w-0 min-h-0 ${isPortrait ? "flex-col" : "flex-row"}`}>
          {/* Persistent Live Camera Preview — always visible across all tabs */}
          <PreviewCanvas
            telemetry={telemetry}
            effects={effects}
            audioEnabled={settings?.audioEnabled ?? false}
            devices={devices}
            focusPeaking={controls.focusPeaking}
            onToggleFocusPeaking={() =>
              setControls((c) => ({ ...c, focusPeaking: !c.focusPeaking }))
            }
            onTapToFocus={(x, y) => sendControl({ cmd: "tap_to_focus", x, y })}
            onMirrorTouch={(nx, ny, act) => sendControl({ cmd: "touch_event", nx, ny, act })}
            onConnectDevice={(id) => handleConnectDevice(id)}
            onZoomWheel={(delta) => {
              const cap = telemetry.cameras.find((c) => c.id === telemetry.activeCameraId);
              const minZ = cap?.minZoom ?? 1;
              const maxZ = cap?.maxZoom ?? 4;
              const nextZ = Math.max(minZ, Math.min(maxZ, Number((controls.zoom + delta).toFixed(2))));
              handleUpdateControls({ zoom: nextZ }, { cmd: "set_zoom", zoom: nextZ });
            }}
          />

          {/* Right / Bottom Drawer Resize Handle */}
          <div
            role="separator"
            aria-orientation={isPortrait ? "horizontal" : "vertical"}
            onMouseDown={(e) => {
              e.preventDefault();
              if (isPortrait) {
                const startY = e.clientY;
                const startH = bottomDrawerHeight;
                const onMove = (ev: MouseEvent) => {
                  const next = Math.max(200, Math.min(700, startH - (ev.clientY - startY)));
                  setBottomDrawerHeight(next);
                  localStorage.setItem("samcam.bottomDrawerHeight", String(next));
                };
                const onUp = () => {
                  window.removeEventListener("mousemove", onMove);
                  window.removeEventListener("mouseup", onUp);
                };
                window.addEventListener("mousemove", onMove);
                window.addEventListener("mouseup", onUp);
              } else {
                const startX = e.clientX;
                const startW = rightSidebarWidth;
                const onMove = (ev: MouseEvent) => {
                  const next = Math.max(320, Math.min(640, startW - (ev.clientX - startX)));
                  setRightSidebarWidth(next);
                  localStorage.setItem("samcam.rightSidebarWidth", String(next));
                };
                const onUp = () => {
                  window.removeEventListener("mousemove", onMove);
                  window.removeEventListener("mouseup", onUp);
                };
                window.addEventListener("mousemove", onMove);
                window.addEventListener("mouseup", onUp);
              }
            }}
            className={
              isPortrait
                ? "h-1.5 w-full shrink-0 cursor-row-resize bg-transparent hover:bg-sky-500/40 active:bg-sky-400/60 transition-colors"
                : "w-1 shrink-0 cursor-col-resize bg-transparent hover:bg-sky-500/40 active:bg-sky-400/60 transition-colors"
            }
          />

          {/* Persistent Right / Bottom Side Drawer */}
          <div
            style={isPortrait ? { height: bottomDrawerHeight } : { width: rightSidebarWidth }}
            className={`shrink-0 bg-[#0B0D13] flex flex-col min-h-0 overflow-y-auto ${
              isPortrait ? "w-full border-t border-white/[0.07]" : "border-l border-white/[0.07]"
            }`}
          >
            <AnimatePresence mode="wait">
              {activeTab === "studio" && (
                <motion.div
                  key="studio"
                  initial={{ opacity: 0, x: 10 }}
                  animate={{ opacity: 1, x: 0 }}
                  exit={{ opacity: 0, x: -10 }}
                  transition={{ duration: 0.12 }}
                  className="flex-1 flex flex-col min-h-0"
                >
                  <CameraControlPanel
                    telemetry={telemetry}
                    controls={controls}
                    effects={effects}
                    onUpdateControls={handleUpdateControls}
                    onSwitchCamera={(cameraId) => sendControl({ cmd: "set_camera", cameraId })}
                    onUpdateStreamFormat={handleUpdateStreamFormat}
                    onUpdateEffects={handleUpdateEffects}
                  />
                </motion.div>
              )}

              {activeTab === "profx" && (
                <motion.div
                  key="profx"
                  initial={{ opacity: 0, x: 10 }}
                  animate={{ opacity: 1, x: 0 }}
                  exit={{ opacity: 0, x: -10 }}
                  transition={{ duration: 0.12 }}
                  className="flex-1 flex flex-col min-h-0"
                >
                  <ProFxPanel
                    effects={effects}
                    onUpdateEffects={handleUpdateEffects}
                  />
                </motion.div>
              )}

            {activeTab === "dashboard" && (
              <DashboardPage
                key="dashboard"
                telemetry={telemetry}
                devices={devices}
                onGoStudio={() => setActiveTab("studio")}
                onConnect={(id) => handleConnectDevice(id)}
                onDisconnect={() => invoke("disconnect_device")}
                onToggleVirtualCam={async () => {
                  await invoke("set_virtual_cam", { enabled: !effects.virtualCamEnabled });
                  handleUpdateEffects({ virtualCamEnabled: !effects.virtualCamEnabled });
                }}
              />
            )}

            {activeTab === "devices" && settings && (
              <DevicesPage
                key="devices"
                devices={devices}
                pairedDevices={pairedDevices}
                settings={settings}
                telemetry={telemetry}
                onConnect={handleConnectDevice}
                onDisconnect={() => invoke("disconnect_device")}
                onEnableAdbWifi={async (serial) => {
                  try {
                    const ip = await invoke<string>("enable_adb_wireless", { serial });
                    notify("ok", `Wireless ADB enabled (${ip}:5555). You can now unplug USB safely.`);
                  } catch (e) {
                    notify("err", String(e));
                  }
                }}
                onConnectAdbWifi={async (address) => {
                  try {
                    const msg = await invoke<string>("connect_adb_wifi", { address });
                    notify("ok", msg || "Connected over Wireless ADB");
                  } catch (e) {
                    notify("err", String(e));
                  }
                }}
                onPairAdbWireless={async (address, code) => {
                  try {
                    const msg = await invoke<string>("pair_adb_wireless", { address, code });
                    notify("ok", msg || "Paired Wireless Debugging device");
                  } catch (e) {
                    notify("err", String(e));
                  }
                }}
                onSetAccessMode={async (mode) => {
                  try {
                    await invoke("set_camera_access_mode", { mode });
                    notify("ok", `Switched capture mode to ${mode === "screen_mirror" ? "Screen Mirror Fallback" : "Direct Camera2"}`);
                  } catch (e) {
                    notify("err", String(e));
                  }
                }}
                onRenamePaired={(deviceId, alias) => invoke("rename_paired_device", { deviceId, alias })}
                onForgetPaired={(deviceId) => invoke("forget_paired_device", { deviceId })}
                onToggleSmartConnect={(val) => {
                  const next = { ...settings, smartConnect: val };
                  setSettings(next);
                  invoke("update_settings", { settings: next });
                }}
              />
            )}

            {activeTab === "effects" && (
              <EffectsPage
                key="effects"
                effects={effects}
                telemetry={telemetry}
                onUpdateEffects={handleUpdateEffects}
              />
            )}

            {activeTab === "recording" && settings && (
              <RecordingPage
                key="recording"
                telemetry={telemetry}
                settings={settings}
                lastSavedPath={lastSavedPath}
                onStartRec={async (resolution, codec, bitrateKbps, withAudio) => {
                  try {
                    const p = await invoke<string>("start_recording", {
                      resolution,
                      codec,
                      bitrateKbps,
                      withAudio,
                    });
                    setLastSavedPath(p);
                    notify("ok", `Recording to ${p}`);
                  } catch (e) {
                    notify("err", String(e));
                  }
                }}
                onPauseRec={(paused) => invoke("pause_recording", { paused })}
                onStopRec={() => invoke("stop_recording")}
                onScreenshot={handleScreenshot}
                onOpenFolder={(path) => invoke("open_folder", { path })}
                onUpdateSettings={(s) => {
                  setSettings(s);
                  invoke("update_settings", { settings: s });
                }}
              />
            )}

            {activeTab === "virtualcam" && (
              <VirtualCamPage
                key="virtualcam"
                telemetry={telemetry}
                onToggleVcam={async (enabled) => {
                  await invoke("set_virtual_cam", { enabled });
                  setEffects((e) => ({ ...e, virtualCamEnabled: enabled }));
                }}
                onRestartVcam={async () => {
                  await invoke("restart_virtual_cam");
                  notify("ok", "SAMCAM Virtual Camera restarted");
                }}
                onRegisterDrivers={async (systemWide) => {
                  try {
                    const msg = await invoke<string>("register_vcam_drivers", { systemWide });
                    notify("ok", msg);
                  } catch (e) {
                    notify("err", String(e));
                  }
                }}
              />
            )}

            {activeTab === "settings" && settings && (
              <SettingsPage
                key="settings"
                settings={settings}
                diagnostics={diagnostics}
                logs={logs}
                onUpdateSettings={async (s) => {
                  setSettings(s);
                  await invoke("update_settings", { settings: s });
                  notify("ok", "Settings saved");
                }}
                onResetSettings={async () => {
                  const def = await invoke<AppSettings>("reset_settings");
                  setSettings(def);
                  notify("ok", "Configuration reset to defaults");
                }}
                onRunDiagnostics={handleRunDiagnostics}
              />
            )}
            </AnimatePresence>
          </div>
        </main>
      </div>

      <BottomBar
        telemetry={telemetry}
        effects={effects}
        onToggleStream={handleToggleStream}
        onToggleRecord={handleToggleRecord}
        onTogglePauseRecord={() => invoke("pause_recording", { paused: !telemetry.recPaused })}
        onScreenshot={handleScreenshot}
        onToggleFreeze={() => {
          const nextMode: "off" | "freeze" = effects.privacyMode === "freeze" ? "off" : "freeze";
          handleUpdateEffects({ privacyMode: nextMode });
        }}
        onToggleMute={() => {
          const next = !effects.micMuted;
          handleUpdateEffects({ micMuted: next });
          if (telemetry.connected) {
            sendControl({
              cmd: "set_audio",
              enabled: settings?.audioEnabled ?? true,
              muted: next,
              noiseSuppression: settings?.noiseSuppression ?? true,
              echoCancel: settings?.echoReduction ?? true,
            });
          }
        }}
        onChangePreviewQuality={(previewQuality) => handleUpdateEffects({ previewQuality })}
        onToggleVirtualCam={async () => {
          const next = !effects.virtualCamEnabled;
          await invoke("set_virtual_cam", { enabled: next });
          setEffects((e) => ({ ...e, virtualCamEnabled: next }));
        }}
      />
    </div>
  );
}

export default App;
