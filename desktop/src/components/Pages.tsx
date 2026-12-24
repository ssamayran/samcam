import React, { useState } from "react";
import { open } from "@tauri-apps/plugin-dialog";
import {
  Usb,
  Wifi,
  Smartphone,
  Sparkles,
  Circle,
  Pause,
  Play,
  Square,
  FolderOpen,
  Camera,
  MonitorPlay,
  RefreshCw,
  ShieldAlert,
  CheckCircle2,
  Trash2,
  Terminal,
  RotateCcw,
  Cpu,
  SlidersHorizontal,
} from "lucide-react";
import {
  AppSettings,
  DiagnosticsReport,
  DiscoveredDevice,
  PairedDevice,
  TelemetrySnapshot,
  VideoEffectConfig,
} from "../types/samcam";
import { NumericSlider } from "./NumericSlider";

function formatBytes(b: number): string {
  if (b < 1024) return `${b} B`;
  if (b < 1024 * 1024) return `${(b / 1024).toFixed(1)} KB`;
  if (b < 1024 * 1024 * 1024) return `${(b / (1024 * 1024)).toFixed(1)} MB`;
  return `${(b / (1024 * 1024 * 1024)).toFixed(2)} GB`;
}

// ================= DASHBOARD =================
export const DashboardPage: React.FC<{
  telemetry: TelemetrySnapshot;
  devices: DiscoveredDevice[];
  onGoStudio: () => void;
  onConnect: (id: string) => void;
  onDisconnect: () => void;
  onToggleVirtualCam: () => void;
}> = ({ telemetry, devices, onGoStudio, onConnect, onDisconnect, onToggleVirtualCam }) => {
  return (
    <div className="flex-1 overflow-y-auto p-6 space-y-6 bg-[#07080B]">
      <div className="flex items-center justify-between">
        <div>
          <h1 className="text-xl font-semibold text-white">Studio Overview</h1>
          <p className="text-xs text-slate-400 mt-0.5">
            Real-time Android camera transport, DirectML AI segmentation, and OBS Virtual Camera status
          </p>
        </div>
        <button
          onClick={onGoStudio}
          className="px-4 py-2 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 text-xs font-semibold transition"
        >
          Open Camera Studio
        </button>
      </div>

      {/* Key Metrics */}
      <div className="grid grid-cols-1 md:grid-cols-4 gap-3.5">
        <div className="p-4 rounded-2xl bg-[#0D1017] border border-white/[0.07]">
          <div className="text-[11px] uppercase tracking-wider text-slate-400">Connection</div>
          <div className="text-lg font-semibold text-white mt-1 flex items-center gap-2">
            {telemetry.connected ? telemetry.connectionMode : "Standby"}
          </div>
          <div className="text-xs text-slate-400 mt-1 truncate">
            {telemetry.activeDeviceName ?? `${devices.length} device(s) detected`}
          </div>
        </div>

        <div className="p-4 rounded-2xl bg-[#0D1017] border border-white/[0.07]">
          <div className="text-[11px] uppercase tracking-wider text-slate-400">Video Stream</div>
          <div className="text-lg font-semibold text-white mt-1 font-mono">
            {telemetry.outWidth > 0 ? `${telemetry.outWidth}×${telemetry.outHeight}` : "Idle"}
          </div>
          <div className="text-xs text-slate-400 mt-1">
            {telemetry.fps > 0 ? `${telemetry.fps.toFixed(1)} FPS · ${telemetry.decoderName}` : "Decoder ready"}
          </div>
        </div>

        <div className="p-4 rounded-2xl bg-[#0D1017] border border-white/[0.07]">
          <div className="text-[11px] uppercase tracking-wider text-slate-400">AI & GPU Engine</div>
          <div className="text-lg font-semibold text-emerald-300 mt-1 truncate">
            {telemetry.aiProvider || "DirectML Ready"}
          </div>
          <div className="text-xs text-slate-400 mt-1 truncate">
            {telemetry.gpuName}
            {telemetry.gpuUtilPct !== null ? ` (${telemetry.gpuUtilPct.toFixed(0)}%)` : ""}
          </div>
        </div>

        <div className="p-4 rounded-2xl bg-[#0D1017] border border-white/[0.07]">
          <div className="text-[11px] uppercase tracking-wider text-slate-400">OBS Virtual Camera</div>
          <div className="text-lg font-semibold text-white mt-1 flex items-center justify-between">
            <span>{telemetry.vcamStatus.active ? "Broadcasting" : "Standby"}</span>
            <button
              onClick={onToggleVirtualCam}
              className="text-xs px-2.5 py-1 rounded-lg bg-white/[0.06] hover:bg-white/[0.12] text-sky-300"
            >
              {telemetry.vcamStatus.active ? "Stop" : "Start"}
            </button>
          </div>
          <div className="text-xs text-slate-400 mt-1">
            {telemetry.vcamStatus.dshowRegistered
              ? `DirectShow (${telemetry.vcamStatus.dshowScope})`
              : "Needs registration"}
          </div>
        </div>
      </div>

      {/* Quick Device Action */}
      <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3">
        <div className="flex items-center justify-between">
          <h2 className="text-sm font-semibold text-white">Smart Connect Devices</h2>
          {telemetry.connected && (
            <button
              onClick={onDisconnect}
              className="px-3 py-1.5 rounded-lg bg-red-500/15 text-red-300 border border-red-500/30 text-xs font-medium hover:bg-red-500/25"
            >
              Disconnect Active Phone
            </button>
          )}
        </div>
        {devices.length === 0 ? (
          <div className="text-xs text-slate-400 py-4">
            Plug in your Android phone over USB (with USB Debugging enabled) or enable Wireless ADB — zero companion app required on the phone.
          </div>
        ) : (
          <div className="grid grid-cols-1 md:grid-cols-2 gap-3">
            {devices.map((d) => (
              <div
                key={d.id}
                className="p-3.5 rounded-xl bg-white/[0.03] border border-white/[0.07] flex items-center justify-between"
              >
                <div>
                  <div className="text-sm font-medium text-white flex items-center gap-2">
                    <span>{d.name}</span>
                    {d.androidVersion && d.androidVersion !== "Unknown" && (
                      <span className="text-[10px] px-1.5 py-0.5 rounded bg-white/[0.06] text-slate-300">
                        Android {d.androidVersion}
                      </span>
                    )}
                  </div>
                  <div className="text-[11px] text-slate-400 mt-0.5">
                    {d.transportKind === "usb" ? `USB (${d.usbStatus})` : `Wi-Fi ADB (${d.usbStatus})`}
                    {" · "}
                    {d.accessMode === "screen_mirror"
                      ? "Screen Mirror Fallback"
                      : d.accessMode === "direct_camera"
                      ? "Direct Camera2 (App-Free)"
                      : d.accessMode}
                  </div>
                </div>
                {d.activeTransport ? (
                  <span className="px-2.5 py-1 rounded-lg bg-emerald-500/15 text-emerald-300 text-xs font-semibold uppercase">
                    Live ({d.activeTransport})
                  </span>
                ) : (
                  <button
                    onClick={() => onConnect(d.id)}
                    className="px-3 py-1.5 rounded-lg bg-sky-500 hover:bg-sky-400 text-slate-950 text-xs font-semibold"
                  >
                    Connect
                  </button>
                )}
              </div>
            ))}
          </div>
        )}
      </div>
    </div>
  );
};

// ================= DEVICES & APP-FREE ADB PAIRING =================
export const DevicesPage: React.FC<{
  devices: DiscoveredDevice[];
  pairedDevices: PairedDevice[];
  settings: AppSettings;
  telemetry: TelemetrySnapshot;
  onConnect: (id: string, preferMode?: "usb" | "wifi") => void;
  onDisconnect: () => void;
  onEnableAdbWifi: (serial: string) => void;
  onConnectAdbWifi: (address: string) => void;
  onPairAdbWireless: (address: string, code: string) => void;
  onSetAccessMode: (mode: string) => void;
  onRenamePaired: (id: string, alias: string) => void;
  onForgetPaired: (id: string) => void;
  onToggleSmartConnect: (val: boolean) => void;
}> = ({
  devices,
  pairedDevices,
  settings,
  telemetry,
  onConnect,
  onDisconnect,
  onEnableAdbWifi,
  onConnectAdbWifi,
  onPairAdbWireless,
  onSetAccessMode,
  onRenamePaired,
  onForgetPaired,
  onToggleSmartConnect,
}) => {
  const [wifiAddr, setWifiAddr] = useState("");
  const [pairAddr, setPairAddr] = useState("");
  const [pairCode, setPairCode] = useState("");

  return (
    <div className="flex-1 overflow-y-auto p-6 space-y-6 bg-[#07080B]">
      <div className="flex items-center justify-between">
        <div>
          <h1 className="text-xl font-semibold text-white">Devices &amp; App-Free Connection</h1>
          <p className="text-xs text-slate-400 mt-0.5">
            Priority: 1. USB (ADB) → 2. Saved Wireless ADB → No Android Companion App Required
          </p>
        </div>

        <label className="flex items-center gap-2.5 px-3.5 py-2 rounded-xl bg-[#0D1017] border border-white/[0.08] cursor-pointer text-xs">
          <input
            type="checkbox"
            checked={settings.smartConnect}
            onChange={(e) => onToggleSmartConnect(e.target.checked)}
            className="accent-sky-400"
          />
          <span className="font-medium text-slate-200">Smart Connect &amp; Auto-Failover</span>
        </label>
      </div>

      {/* Live Discovered Devices */}
      <div className="space-y-3">
        <h2 className="text-xs font-semibold uppercase tracking-wider text-slate-400">
          Available Phones ({devices.length})
        </h2>

        {devices.length === 0 ? (
          <div className="p-6 rounded-2xl bg-[#0D1017] border border-white/[0.07] text-center text-xs text-slate-400">
            No phones discovered yet. Connect an Android phone over USB with <b>USB Debugging</b> enabled, or connect Wireless ADB below.
          </div>
        ) : (
          <div className="grid grid-cols-1 lg:grid-cols-2 gap-3.5">
            {devices.map((d) => (
              <div
                key={d.id}
                className="p-4 rounded-2xl bg-[#0D1017] border border-white/[0.08] space-y-3"
              >
                <div className="flex items-start justify-between">
                  <div>
                    <div className="text-sm font-semibold text-white flex items-center gap-2">
                      <span>{d.name}</span>
                      {d.paired && (
                        <span className="text-[10px] px-1.5 py-0.5 rounded bg-emerald-500/15 text-emerald-300 border border-emerald-500/30">
                          Trusted
                        </span>
                      )}
                      {d.androidVersion && d.androidVersion !== "Unknown" && (
                        <span className="text-[10px] px-1.5 py-0.5 rounded bg-white/[0.06] text-slate-300">
                          Android {d.androidVersion}
                        </span>
                      )}
                    </div>
                    <div className="text-[11px] text-slate-400 mt-0.5 font-mono">
                      {d.manufacturer} · {d.model}
                    </div>
                  </div>
                  {d.activeTransport && (
                    <button
                      onClick={onDisconnect}
                      className="px-2.5 py-1 rounded-lg bg-red-500/15 border border-red-500/30 text-red-300 text-xs"
                    >
                      Disconnect
                    </button>
                  )}
                </div>

                {/* Transport & compatibility badges */}
                <div className="flex flex-wrap gap-2 text-[11px]">
                  {d.usbSerial && (
                    <span className="flex items-center gap-1.5 px-2.5 py-1 rounded-lg bg-sky-500/10 border border-sky-500/25 text-sky-300">
                      <Usb className="w-3.5 h-3.5" />
                      {d.transportKind === "usb" ? "USB" : "Wi-Fi ADB"}: {d.usbStatus} ({d.usbSerial})
                    </span>
                  )}
                  <span
                    className={`flex items-center gap-1.5 px-2.5 py-1 rounded-lg border ${
                      d.accessMode === "direct_camera"
                        ? "bg-emerald-500/10 border-emerald-500/25 text-emerald-300"
                        : d.accessMode === "screen_mirror"
                        ? "bg-amber-500/10 border-amber-500/25 text-amber-300"
                        : "bg-white/[0.04] border-white/10 text-slate-300"
                    }`}
                  >
                    <Smartphone className="w-3.5 h-3.5" />
                    {d.accessMode === "direct_camera"
                      ? "Direct Camera2 (App-Free)"
                      : d.accessMode === "screen_mirror"
                      ? "Screen Mirror Fallback"
                      : "Compatibility Checking"}
                  </span>
                  {d.wifiIp && (
                    <span className="flex items-center gap-1.5 px-2.5 py-1 rounded-lg bg-violet-500/10 border border-violet-500/25 text-violet-300">
                      <Wifi className="w-3.5 h-3.5" />
                      LAN {d.wifiIp}
                    </span>
                  )}
                </div>

                {d.compatibilityNote && (
                  <p className="text-[11px] text-slate-400 leading-relaxed">
                    {d.compatibilityNote}
                  </p>
                )}

                {/* Actions */}
                <div className="flex flex-wrap items-center gap-2 pt-1">
                  {d.usbStatus === "ready" && (
                    <>
                      <button
                        onClick={() => onConnect(d.id, d.transportKind === "wifi_adb" ? "wifi" : "usb")}
                        className="px-3 py-1.5 rounded-lg bg-sky-500 hover:bg-sky-400 text-slate-950 text-xs font-semibold"
                      >
                        {d.transportKind === "wifi_adb" ? "Connect Wireless ADB" : "Connect USB"}
                      </button>
                      {d.transportKind === "usb" && (
                        <button
                          onClick={() => onEnableAdbWifi(d.usbSerial!)}
                          className="px-2.5 py-1.5 rounded-lg bg-white/[0.05] hover:bg-white/[0.1] border border-white/10 text-xs text-slate-300"
                        >
                          Enable Wireless ADB (No App)
                        </button>
                      )}
                      {d.wifiIp && d.transportKind === "usb" && (
                        <button
                          onClick={() => onConnect(d.id, "wifi")}
                          className="px-2.5 py-1.5 rounded-lg bg-violet-500/20 hover:bg-violet-500/30 border border-violet-400/35 text-violet-200 text-xs font-semibold"
                        >
                          Switch to Wi-Fi
                        </button>
                      )}
                    </>
                  )}
                </div>

                {/* Capture Mode Selector while connected */}
                {d.activeTransport && telemetry.connected && (
                  <div className="pt-2 border-t border-white/[0.06] flex items-center justify-between text-xs">
                    <span className="text-slate-400">Active Capture Method:</span>
                    <div className="flex gap-1.5">
                      <button
                        onClick={() => onSetAccessMode("direct_camera")}
                        className={`px-2.5 py-1 rounded-lg border text-[11px] font-medium ${
                          telemetry.accessMode !== "screen_mirror"
                            ? "bg-emerald-500/15 border-emerald-400/40 text-emerald-300"
                            : "bg-white/[0.03] border-white/10 text-slate-400"
                        }`}
                      >
                        Direct Camera2
                      </button>
                      <button
                        onClick={() => onSetAccessMode("screen_mirror")}
                        className={`px-2.5 py-1 rounded-lg border text-[11px] font-medium ${
                          telemetry.accessMode === "screen_mirror"
                            ? "bg-amber-500/15 border-amber-400/40 text-amber-300"
                            : "bg-white/[0.03] border-white/10 text-slate-400"
                        }`}
                      >
                        Screen Mirror Fallback
                      </button>
                    </div>
                  </div>
                )}
              </div>
            ))}
          </div>
        )}
      </div>

      {/* App-Free Wireless ADB & Compatibility Info */}
      <div className="grid grid-cols-1 lg:grid-cols-2 gap-4">
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3">
          <div className="flex items-center gap-2 text-sm font-semibold text-white">
            <Wifi className="w-4 h-4 text-violet-400" />
            <span>Wireless ADB Connection (No App Needed)</span>
          </div>
          <p className="text-xs text-slate-400 leading-relaxed">
            Either plug USB once and click <b>Enable Wireless ADB</b>, or use Android&apos;s built-in <b>Developer Options → Wireless debugging</b> IP:port below.
          </p>
          <div className="flex gap-2">
            <input
              type="text"
              value={wifiAddr}
              onChange={(e) => setWifiAddr(e.target.value)}
              placeholder="192.168.1.50:5555"
              className="flex-1 px-3 py-2 rounded-xl bg-black/40 border border-white/10 text-xs font-mono text-white outline-none"
            />
            <button
              onClick={() => {
                if (wifiAddr.trim()) onConnectAdbWifi(wifiAddr.trim());
              }}
              className="px-4 py-2 rounded-xl bg-sky-500 hover:bg-sky-400 text-slate-950 text-xs font-semibold"
            >
              Connect
            </button>
          </div>
          <div className="pt-2 border-t border-white/[0.06] space-y-2">
            <div className="text-[11px] font-medium text-slate-300">
              Pair Android 11+ Wireless Debugging (first time without USB)
            </div>
            <div className="flex gap-2">
              <input
                type="text"
                value={pairAddr}
                onChange={(e) => setPairAddr(e.target.value)}
                placeholder="Pair IP:port"
                className="flex-1 px-2.5 py-1.5 rounded-lg bg-black/40 border border-white/10 text-xs font-mono text-white outline-none"
              />
              <input
                type="text"
                maxLength={6}
                value={pairCode}
                onChange={(e) => setPairCode(e.target.value)}
                placeholder="6-digit code"
                className="w-28 px-2.5 py-1.5 rounded-lg bg-black/40 border border-white/10 text-xs font-mono text-white outline-none"
              />
              <button
                onClick={() => {
                  if (pairAddr.trim() && pairCode.trim()) onPairAdbWireless(pairAddr.trim(), pairCode.trim());
                }}
                className="px-3 py-1.5 rounded-lg bg-violet-500/20 hover:bg-violet-500/30 border border-violet-400/35 text-violet-200 text-xs font-semibold"
              >
                Pair
              </button>
            </div>
          </div>
        </div>

        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-2.5">
          <div className="flex items-center gap-2 text-sm font-semibold text-white">
            <Smartphone className="w-4 h-4 text-sky-400" />
            <span>Zero-APK Phone Usability &amp; Compatibility</span>
          </div>
          <ul className="text-xs text-slate-400 space-y-1.5 list-disc pl-4 leading-relaxed">
            <li>
              <b>Direct Camera2 Mode:</b> Captures front, rear wide, ultra-wide, and telephoto sensors via ADB shell without opening any app or taking over the screen — you can keep using your phone normally or turn its screen off.
            </li>
            <li>
              <b>Shared Hardware Rule:</b> If another camera app on your phone opens a sensor simultaneously, Android pauses that sensor until closed.
            </li>
            <li>
              <b>OEM Restrictions:</b> Some customized Android ROMs block shell Camera2 access. On those devices, SAMCAM automatically activates app-free <b>Screen Mirror Fallback</b>.
            </li>
          </ul>
        </div>
      </div>

      {/* Trusted Paired Devices */}
      <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3">
        <h2 className="text-sm font-semibold text-white">Remembered Devices</h2>
        {pairedDevices.length === 0 ? (
          <div className="text-xs text-slate-400">
            No trusted devices saved yet. Connecting once via USB or Wireless ADB automatically remembers your phone.
          </div>
        ) : (
          <div className="space-y-2">
            {pairedDevices.map((p) => (
              <div
                key={p.deviceId}
                className="flex items-center justify-between p-3 rounded-xl bg-white/[0.02] border border-white/[0.06]"
              >
                <div className="flex items-center gap-3">
                  <input
                    type="text"
                    defaultValue={p.customAlias || p.name}
                    onBlur={(e) => onRenamePaired(p.deviceId, e.target.value)}
                    className="bg-transparent border-b border-transparent focus:border-sky-400 text-sm font-medium text-white outline-none px-1"
                    title="Click to rename device"
                  />
                  <span className="text-[11px] font-mono text-slate-500">
                    {p.lastIp ? `${p.lastIp}:${p.port}` : "USB"} · {p.deviceId.slice(0, 12)}
                  </span>
                </div>
                <button
                  onClick={() => onForgetPaired(p.deviceId)}
                  className="p-1.5 rounded-lg text-slate-400 hover:text-red-400 hover:bg-red-500/10 transition"
                  title="Forget device"
                >
                  <Trash2 className="w-4 h-4" />
                </button>
              </div>
            ))}
          </div>
        )}
      </div>
    </div>
  );
};

// ================= AI VIDEO EFFECTS =================
export const EffectsPage: React.FC<{
  effects: VideoEffectConfig;
  telemetry: TelemetrySnapshot;
  onUpdateEffects: (patch: Partial<VideoEffectConfig>) => void;
}> = ({ effects, telemetry, onUpdateEffects }) => {
  const chooseBackgroundFile = async (kind: "image" | "video") => {
    const file = await open({
      multiple: false,
      filters:
        kind === "image"
          ? [{ name: "Images", extensions: ["png", "jpg", "jpeg", "webp", "bmp"] }]
          : [{ name: "Videos", extensions: ["mp4", "mkv", "mov", "webm"] }],
    });
    if (typeof file === "string") {
      onUpdateEffects({ bgMode: kind, bgMediaPath: file });
    }
  };

  return (
    <div className="flex-1 overflow-y-auto p-6 space-y-6 bg-[#07080B]">
      <div className="flex items-center justify-between">
        <div>
          <h1 className="text-xl font-semibold text-white flex items-center gap-2">
            <Sparkles className="w-5 h-5 text-sky-400" />
            <span>AI Video Effects & Framing</span>
          </h1>
          <p className="text-xs text-slate-400 mt-0.5">
            Real-time portrait matting & segmentation powered by {telemetry.aiProvider || "DirectML GPU"} ({telemetry.aiMs.toFixed(1)} ms/frame)
          </p>
        </div>
      </div>

      {/* Background Segmentation Mode */}
      <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-4">
        <div className="text-sm font-semibold text-white">Background Mode</div>
        <div className="grid grid-cols-2 sm:grid-cols-4 gap-2.5">
          {[
            { id: "off", label: "Original Feed" },
            { id: "blur", label: "Portrait Bokeh Blur" },
            { id: "dim", label: "Background Dim" },
            { id: "greenscreen", label: "Virtual Green Screen" },
            { id: "solid", label: "Solid Color" },
            { id: "transparent", label: "Transparent Alpha" },
            { id: "image", label: "Custom Image" },
            { id: "video", label: "Custom Video" },
          ].map((m) => (
            <button
              key={m.id}
              onClick={() => {
                if (m.id === "image" && !effects.bgMediaPath) {
                  chooseBackgroundFile("image");
                } else if (m.id === "video" && !effects.bgMediaPath) {
                  chooseBackgroundFile("video");
                } else {
                  onUpdateEffects({ bgMode: m.id as VideoEffectConfig["bgMode"] });
                }
              }}
              className={`p-3 rounded-xl border text-left text-xs font-medium transition ${
                effects.bgMode === m.id
                  ? "bg-sky-500/15 border-sky-400/45 text-white"
                  : "bg-white/[0.02] border-white/[0.07] text-slate-300 hover:bg-white/[0.05]"
              }`}
            >
              {m.label}
            </button>
          ))}
        </div>

        {effects.bgMode === "blur" && (
          <div className="pt-2">
            <NumericSlider
              label="Blur Intensity"
              value={Math.round(effects.blurIntensity * 100)}
              min={10}
              max={100}
              step={5}
              unit="%"
              onChange={(v) => onUpdateEffects({ blurIntensity: v / 100 })}
            />
          </div>
        )}

        {effects.bgMode === "dim" && (
          <div className="pt-2">
            <NumericSlider
              label="Dim Strength"
              value={Math.round(effects.dimAmount * 100)}
              min={10}
              max={100}
              step={5}
              unit="%"
              onChange={(v) => onUpdateEffects({ dimAmount: v / 100 })}
            />
          </div>
        )}

        {effects.bgMode === "solid" && (
          <div className="flex items-center gap-3 pt-2">
            <span className="text-xs text-slate-300">Background Color:</span>
            <input
              type="color"
              value={effects.solidColor}
              onChange={(e) => onUpdateEffects({ solidColor: e.target.value })}
              className="w-10 h-8 rounded bg-transparent cursor-pointer"
            />
            <span className="text-xs font-mono text-slate-400">{effects.solidColor}</span>
          </div>
        )}

        {(effects.bgMode === "image" || effects.bgMode === "video") && (
          <div className="flex items-center justify-between p-3 rounded-xl bg-black/30 border border-white/[0.06]">
            <span className="text-xs text-slate-300 truncate mr-3">
              {effects.bgMediaPath || "No media selected"}
            </span>
            <button
              onClick={() => chooseBackgroundFile(effects.bgMode === "video" ? "video" : "image")}
              className="px-3 py-1.5 rounded-lg bg-sky-500/20 border border-sky-400/35 text-sky-300 text-xs font-medium shrink-0"
            >
              Browse File
            </button>
          </div>
        )}

        <NumericSlider
          label="Hair & Edge Feather Refinement"
          value={Math.round(effects.edgeSoftness * 100)}
          min={0}
          max={100}
          step={5}
          unit="%"
          onChange={(v) => onUpdateEffects({ edgeSoftness: v / 100 })}
        />
      </div>

      {/* Processing Engine & Performance */}
      <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3">
          <div className="text-sm font-semibold text-white">AI Segmentation Engine</div>
          <div className="space-y-2">
            {[
              { id: "auto", title: "Automatic (PC GPU DirectML)", desc: "Uses NVIDIA / DirectML GPU acceleration with CPU fallback" },
              { id: "pc_quality", title: "PC Processing (MODNet Quality)", desc: "DirectML GPU portrait alpha matting for crisp hair edges" },
              { id: "pc_fast", title: "PC Processing (Selfie Fast)", desc: "Ultra-fast 60 FPS lightweight DirectML segmentation" },
              { id: "cpu", title: "CPU Fallback Processing", desc: "Software segmentation on CPU when GPU acceleration is disabled" },
            ].map((item) => (
              <button
                key={item.id}
                onClick={() => onUpdateEffects({ segEngine: item.id as VideoEffectConfig["segEngine"] })}
                className={`w-full text-left p-3 rounded-xl border transition ${
                  effects.segEngine === item.id
                    ? "bg-sky-500/12 border-sky-400/40 text-white"
                    : "bg-white/[0.02] border-white/[0.06] text-slate-300 hover:bg-white/[0.04]"
                }`}
              >
                <div className="text-xs font-semibold">{item.title}</div>
                <div className="text-[11px] text-slate-400 mt-0.5">{item.desc}</div>
              </button>
            ))}
          </div>
        </div>

        {/* Auto-Framing & Face Tracking */}
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-4">
          <div className="flex items-center justify-between">
            <div>
              <div className="text-sm font-semibold text-white">Auto Framing & Centering</div>
              <div className="text-[11px] text-slate-400">YuNet real-time face tracking crop</div>
            </div>
            <input
              type="checkbox"
              checked={effects.autoFrameEnabled}
              onChange={(e) => onUpdateEffects({ autoFrameEnabled: e.target.checked })}
              className="w-4 h-4 accent-sky-400 cursor-pointer"
            />
          </div>

          <NumericSlider
            label="Subject Zoom Target"
            value={effects.autoFrameZoom}
            min={1.0}
            max={2.0}
            step={0.05}
            decimals={2}
            unit="×"
            onChange={(v) => onUpdateEffects({ autoFrameZoom: v })}
          />

          <NumericSlider
            label="Headroom Offset"
            value={effects.autoFrameHeadroom}
            min={-0.3}
            max={0.3}
            step={0.02}
            decimals={2}
            onChange={(v) => onUpdateEffects({ autoFrameHeadroom: v })}
          />

          <div className="pt-2 border-t border-white/[0.06]">
            <label className="text-xs font-semibold text-slate-300 block mb-2">Performance Mode</label>
            <div className="flex gap-2">
              {(["quality", "balanced", "performance"] as const).map((pm) => (
                <button
                  key={pm}
                  onClick={() => onUpdateEffects({ perfMode: pm })}
                  className={`flex-1 py-1.5 rounded-lg text-xs capitalize border ${
                    effects.perfMode === pm
                      ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                      : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                  }`}
                >
                  {pm}
                </button>
              ))}
            </div>
          </div>
        </div>
      </div>
    </div>
  );
};

// ================= RECORDING STUDIO =================
export const RecordingPage: React.FC<{
  telemetry: TelemetrySnapshot;
  settings: AppSettings;
  lastSavedPath: string | null;
  onStartRec: (res: string, codec: "h264" | "hevc", bitrateKbps: number, withAudio: boolean) => void;
  onPauseRec: (paused: boolean) => void;
  onStopRec: () => void;
  onScreenshot: () => void;
  onOpenFolder: (dir: string) => void;
  onUpdateSettings: (s: AppSettings) => void;
}> = ({
  telemetry,
  settings,
  lastSavedPath,
  onStartRec,
  onPauseRec,
  onStopRec,
  onScreenshot,
  onOpenFolder,
  onUpdateSettings,
}) => {
  const [recRes, setRecRes] = useState("1920x1080");
  const [recCodec, setRecCodec] = useState<"h264" | "hevc">("h264");
  const [recBitrate, setRecBitrate] = useState(14000);
  const [recAudio, setRecAudio] = useState(true);

  const pickRecFolder = async () => {
    const dir = await open({ directory: true, defaultPath: settings.recordingDir });
    if (typeof dir === "string") {
      onUpdateSettings({ ...settings, recordingDir: dir });
    }
  };

  return (
    <div className="flex-1 overflow-y-auto p-6 space-y-6 bg-[#07080B]">
      <div>
        <h1 className="text-xl font-semibold text-white">Local Recording Studio</h1>
        <p className="text-xs text-slate-400 mt-0.5">
          Hardware-accelerated MP4 recording ({telemetry.recorderEncoder || "NVENC / MediaFoundation / x264"}) independent from OBS output
        </p>
      </div>

      <div className="grid grid-cols-1 lg:grid-cols-2 gap-5">
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-4">
          <div className="flex items-center justify-between">
            <span className="text-sm font-semibold text-white">Capture Controls</span>
            <span className="text-xs font-mono text-slate-400">
              {telemetry.recActive ? formatBytes(telemetry.recBytes) : "Ready"}
            </span>
          </div>

          <div className="grid grid-cols-2 gap-3">
            <div>
              <label className="text-[11px] text-slate-400 block mb-1">Recording Resolution</label>
              <select
                disabled={telemetry.recActive}
                value={recRes}
                onChange={(e) => setRecRes(e.target.value)}
                className="w-full bg-[#131620] border border-white/10 rounded-xl px-3 py-2 text-xs text-white"
              >
                <option value="1280x720">1280×720 (720p)</option>
                <option value="1920x1080">1920×1080 (1080p)</option>
                <option value="2560x1440">2560×1440 (1440p)</option>
                <option value="3840x2160">3840×2160 (4K)</option>
              </select>
            </div>
            <div>
              <label className="text-[11px] text-slate-400 block mb-1">Encoder Codec</label>
              <select
                disabled={telemetry.recActive}
                value={recCodec}
                onChange={(e) => setRecCodec(e.target.value as "h264" | "hevc")}
                className="w-full bg-[#131620] border border-white/10 rounded-xl px-3 py-2 text-xs text-white"
              >
                <option value="h264">H.264 (NVENC / MP4)</option>
                <option value="hevc">H.265 / HEVC (NVENC)</option>
              </select>
            </div>
          </div>

          <NumericSlider
            label="Recording Bitrate"
            disabled={telemetry.recActive}
            value={Math.round(recBitrate / 1000)}
            min={4}
            max={40}
            step={1}
            unit="Mbps"
            onChange={(mbps) => setRecBitrate(mbps * 1000)}
          />

          <label className="flex items-center gap-2 text-xs text-slate-300 cursor-pointer">
            <input
              type="checkbox"
              disabled={telemetry.recActive}
              checked={recAudio}
              onChange={(e) => setRecAudio(e.target.checked)}
              className="accent-sky-400"
            />
            <span>Include Phone Microphone Audio Track (AAC 160 kbps)</span>
          </label>

          <div className="flex items-center gap-2.5 pt-2">
            {!telemetry.recActive ? (
              <button
                onClick={() => onStartRec(recRes, recCodec, recBitrate, recAudio)}
                className="flex items-center gap-2 px-5 py-2.5 rounded-xl bg-red-600 hover:bg-red-500 text-white text-xs font-semibold"
              >
                <Circle className="w-3.5 h-3.5 fill-white" /> Start MP4 Recording
              </button>
            ) : (
              <>
                <button
                  onClick={() => onPauseRec(!telemetry.recPaused)}
                  className="flex items-center gap-1.5 px-4 py-2.5 rounded-xl bg-white/[0.08] text-white text-xs font-semibold"
                >
                  {telemetry.recPaused ? <Play className="w-3.5 h-3.5" /> : <Pause className="w-3.5 h-3.5" />}
                  {telemetry.recPaused ? "Resume" : "Pause"}
                </button>
                <button
                  onClick={onStopRec}
                  className="flex items-center gap-1.5 px-4 py-2.5 rounded-xl bg-red-600 text-white text-xs font-semibold"
                >
                  <Square className="w-3.5 h-3.5 fill-white" /> Stop ({telemetry.recSeconds.toFixed(1)}s)
                </button>
              </>
            )}

            <button
              onClick={onScreenshot}
              className="flex items-center gap-1.5 px-4 py-2.5 rounded-xl bg-white/[0.05] hover:bg-white/[0.1] border border-white/10 text-xs font-medium text-slate-200"
            >
              <Camera className="w-3.5 h-3.5 text-sky-400" /> Screenshot
            </button>
          </div>
        </div>

        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-4">
          <div className="text-sm font-semibold text-white">Output Storage</div>
          <div className="space-y-2 text-xs">
            <div className="text-slate-400">Recordings Directory</div>
            <div className="flex gap-2">
              <div className="flex-1 px-3 py-2 rounded-xl bg-black/30 border border-white/[0.07] font-mono text-slate-300 truncate">
                {settings.recordingDir}
              </div>
              <button
                onClick={pickRecFolder}
                className="px-3 py-2 rounded-xl bg-white/[0.06] hover:bg-white/[0.1] text-slate-200"
              >
                Change
              </button>
              <button
                onClick={() => onOpenFolder(settings.recordingDir)}
                className="px-3 py-2 rounded-xl bg-sky-500/15 text-sky-300 border border-sky-400/30 flex items-center gap-1"
              >
                <FolderOpen className="w-3.5 h-3.5" /> Open
              </button>
            </div>
          </div>

          {lastSavedPath && (
            <div className="p-3 rounded-xl bg-emerald-500/10 border border-emerald-500/25 text-xs text-emerald-200 break-all">
              Saved: {lastSavedPath}
            </div>
          )}
        </div>
      </div>
    </div>
  );
};

// ================= VIRTUAL CAMERA & OBS =================
export const VirtualCamPage: React.FC<{
  telemetry: TelemetrySnapshot;
  onToggleVcam: (enable: boolean) => void;
  onRestartVcam: () => void;
  onRegisterDrivers: (systemWide: boolean) => void;
}> = ({ telemetry, onToggleVcam, onRestartVcam, onRegisterDrivers }) => {
  const v = telemetry.vcamStatus;
  return (
    <div className="flex-1 overflow-y-auto p-6 space-y-6 bg-[#07080B]">
      <div className="flex items-center justify-between">
        <div>
          <h1 className="text-xl font-semibold text-white">Virtual Camera & OBS Integration</h1>
          <p className="text-xs text-slate-400 mt-0.5">
            Native DirectShow & Media Foundation virtual webcam delivering processed video to OBS Studio
          </p>
        </div>

        <div className="flex items-center gap-2">
          <button
            onClick={() => onToggleVcam(!v.active)}
            className={`px-4 py-2 rounded-xl text-xs font-semibold transition ${
              v.active
                ? "bg-red-500/15 text-red-300 border border-red-500/35 hover:bg-red-500/25"
                : "bg-emerald-500 text-slate-950 hover:bg-emerald-400"
            }`}
          >
            {v.active ? "Stop Virtual Camera" : "Start Virtual Camera"}
          </button>
          <button
            onClick={onRestartVcam}
            className="flex items-center gap-1.5 px-3.5 py-2 rounded-xl bg-white/[0.05] hover:bg-white/[0.1] border border-white/10 text-xs text-slate-200"
          >
            <RefreshCw className="w-3.5 h-3.5" /> Restart
          </button>
        </div>
      </div>

      <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3">
          <div className="flex items-center justify-between">
            <div className="text-sm font-semibold text-white flex items-center gap-2">
              <MonitorPlay className="w-4 h-4 text-sky-400" />
              <span>Driver Registration Status</span>
            </div>
            {v.dshowRegistered ? (
              <span className="flex items-center gap-1 text-xs text-emerald-300 font-medium">
                <CheckCircle2 className="w-4 h-4" /> Ready ({v.dshowScope})
              </span>
            ) : (
              <span className="flex items-center gap-1 text-xs text-amber-300 font-medium">
                <ShieldAlert className="w-4 h-4" /> Not Registered
              </span>
            )}
          </div>

          <div className="text-xs text-slate-300 space-y-1.5">
            <div>
              DirectShow Source: <b className="font-mono text-sky-300">{v.deviceName}</b>
            </div>
            <div>
              Windows 11 Media Foundation Source:{" "}
              <span className={v.mfRegistered ? "text-emerald-300" : "text-slate-400"}>
                {v.mfRegistered ? (v.mfActive ? "Active" : "Registered (Standby)") : "Optional (Requires Admin Registration)"}
              </span>
            </div>
            <div>
              OBS Studio:{" "}
              <span className={v.obsInstalled ? "text-emerald-300" : "text-slate-400"}>
                {v.obsInstalled ? `Detected (${v.obsPath})` : "Not detected in default Program Files path"}
              </span>
            </div>
          </div>

          <div className="flex flex-wrap gap-2 pt-2">
            <button
              onClick={() => onRegisterDrivers(false)}
              className="px-3 py-1.5 rounded-lg bg-white/[0.06] hover:bg-white/[0.12] border border-white/10 text-xs text-slate-200"
            >
              Repair User Registration
            </button>
            <button
              onClick={() => onRegisterDrivers(true)}
              className="px-3 py-1.5 rounded-lg bg-sky-500/15 hover:bg-sky-500/25 border border-sky-400/30 text-xs text-sky-300"
            >
              Install System-Wide + Win11 MF Driver (UAC)
            </button>
          </div>
        </div>

        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3">
          <div className="text-sm font-semibold text-white">Using SAMCAM in OBS Studio</div>
          <ol className="text-xs text-slate-300 space-y-2 list-decimal list-inside leading-relaxed">
            <li>Connect your phone in <b>Camera Studio</b> so live video appears.</li>
            <li>Ensure Virtual Camera is started above (remains active when minimized to tray).</li>
            <li>Open <b>OBS Studio</b> → <b>Sources</b> → click <b>+</b> → select <b>Video Capture Device</b>.</li>
            <li>Under <b>Device</b>, choose <b className="text-sky-300 font-mono">SAMCAM Virtual Camera</b>.</li>
            <li>Supports <b>NV12 / YUY2 / RGB32</b> across 720p, 1080p, 1440p, and 4K up to 60 FPS with AI background blur & effects applied.</li>
          </ol>
        </div>
      </div>
    </div>
  );
};

// ================= SETTINGS & DIAGNOSTICS =================
export const SettingsPage: React.FC<{
  settings: AppSettings;
  diagnostics: DiagnosticsReport | null;
  logs: string;
  theme?: string;
  onChangeTheme?: (t: "oled" | "glassmorphism" | "neumorphism" | "skeuomorphism" | "neobrutalism") => void;
  onUpdateSettings: (s: AppSettings) => void;
  onResetSettings: () => void;
  onRunDiagnostics: () => void;
}> = ({ settings, diagnostics, logs, theme = "oled", onChangeTheme, onUpdateSettings, onResetSettings, onRunDiagnostics }) => {
  const [section, setSection] = useState<"general" | "connection" | "performance" | "advanced">("general");

  return (
    <div className="flex-1 overflow-y-auto p-6 space-y-5 bg-[#07080B]">
      <div className="flex items-center justify-between">
        <h1 className="text-xl font-semibold text-white">Studio Settings</h1>
        <button
          onClick={onResetSettings}
          className="flex items-center gap-1.5 px-3 py-1.5 rounded-xl bg-white/[0.04] hover:bg-red-500/15 border border-white/10 text-xs text-slate-300 hover:text-red-300"
        >
          <RotateCcw className="w-3.5 h-3.5" /> Reset Defaults
        </button>
      </div>

      <div className="flex gap-2 border-b border-white/[0.07] pb-2">
        {(["general", "connection", "performance", "advanced"] as const).map((s) => (
          <button
            key={s}
            onClick={() => {
              setSection(s);
              if (s === "advanced") onRunDiagnostics();
            }}
            className={`px-3.5 py-1.5 rounded-lg text-xs font-medium capitalize transition ${
              section === s
                ? "bg-sky-500/15 text-sky-300 border border-sky-400/35"
                : "text-slate-400 hover:text-white"
            }`}
          >
            {s === "advanced" ? "Advanced & Diagnostics" : s}
          </button>
        ))}
      </div>

      {section === "general" && (
        <div className="grid grid-cols-1 md:grid-cols-2 gap-4">
          <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3.5 text-xs">
            <div className="text-sm font-semibold text-white">Application Behavior</div>
            {[
              { key: "startWithWindows" as const, label: "Launch SAMCAM when Windows starts" },
              { key: "minimizeToTray" as const, label: "Minimize to System Tray (keeps Virtual Camera alive)" },
              { key: "autoStartStream" as const, label: "Automatically start video stream upon phone connection" },
            ].map((item) => (
              <label key={item.key} className="flex items-center justify-between cursor-pointer">
                <span className="text-slate-300">{item.label}</span>
                <input
                  type="checkbox"
                  checked={settings[item.key]}
                  onChange={(e) => onUpdateSettings({ ...settings, [item.key]: e.target.checked })}
                  className="accent-sky-400 w-4 h-4"
                />
              </label>
            ))}
          </div>

          <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3 text-xs">
            <div className="text-sm font-semibold text-white">5-Style UI Theme</div>
            <div className="grid grid-cols-2 sm:grid-cols-3 gap-2">
              {(["oled", "glassmorphism", "neumorphism", "skeuomorphism", "neobrutalism"] as const).map((t) => (
                <button
                  key={t}
                  onClick={() => onChangeTheme?.(t)}
                  className={`px-3 py-2 rounded-xl text-xs font-medium capitalize border transition ${
                    theme === t
                      ? "bg-sky-500/20 border-sky-400/50 text-sky-300"
                      : "bg-white/[0.02] border-white/[0.07] text-slate-300 hover:bg-white/[0.05]"
                  }`}
                >
                  {t}
                </button>
              ))}
            </div>
          </div>

          <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-2.5 text-xs">
            <div className="text-sm font-semibold text-white">Stream Deck Global Hotkeys</div>
            <div className="space-y-1.5 text-slate-300">
              <div className="flex justify-between"><span>Pop-Out Mirror Window</span><kbd className="px-2 py-0.5 rounded bg-black/50 border border-white/10 font-mono text-sky-300">Ctrl+Shift+M</kbd></div>
              <div className="flex justify-between"><span>Take Snapshot</span><kbd className="px-2 py-0.5 rounded bg-black/50 border border-white/10 font-mono text-sky-300">F9</kbd></div>
              <div className="flex justify-between"><span>Freeze / Pause Virtual Cam</span><kbd className="px-2 py-0.5 rounded bg-black/50 border border-white/10 font-mono text-sky-300">F10</kbd></div>
              <div className="flex justify-between"><span>Toggle Phone Torch</span><kbd className="px-2 py-0.5 rounded bg-black/50 border border-white/10 font-mono text-sky-300">Ctrl+Shift+B</kbd></div>
            </div>
          </div>

          <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3 text-xs">
            <div className="text-sm font-semibold text-white">Storage & Auto-Cleanup</div>
            <div>
              <label className="text-slate-400 block mb-1">Screenshots Folder</label>
              <div className="px-3 py-2 rounded-lg bg-black/30 border border-white/[0.07] font-mono text-slate-300 truncate">
                {settings.screenshotDir}
              </div>
            </div>
            <div>
              <label className="text-slate-400 block mb-1">Auto-delete recordings older than (days, 0 = never)</label>
              <input
                type="number"
                min={0}
                max={365}
                value={settings.autoCleanupDays}
                onChange={(e) => onUpdateSettings({ ...settings, autoCleanupDays: Number(e.target.value) })}
                className="w-28 px-3 py-1.5 rounded-lg bg-black/40 border border-white/10 text-white"
              />
            </div>
          </div>
        </div>
      )}

      {section === "connection" && (
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-4 text-xs max-w-2xl">
          <div className="text-sm font-semibold text-white">USB, Wi-Fi & Audio Preferences</div>
          {[
            { key: "smartConnect" as const, label: "Smart Connect (USB → Paired Wi-Fi → Local Discovery)" },
            { key: "preferUsb" as const, label: "Prefer USB over Wi-Fi for lowest latency" },
            { key: "autoReconnect" as const, label: "Automatic reconnect & USB → Wi-Fi seamless failover" },
            { key: "autoUpgradeToUsb" as const, label: "Upgrade Wi-Fi session to USB automatically when cable is plugged" },
            { key: "audioEnabled" as const, label: "Enable Phone Audio (Mic) — OFF by default so OK Google / Gemini stays free" },
            { key: "noiseSuppression" as const, label: "Enable noise suppression on phone microphone" },
            { key: "echoReduction" as const, label: "Enable hardware acoustic echo cancellation" },
          ].map((item) => (
            <label key={item.key} className="flex items-center justify-between cursor-pointer">
              <span className="text-slate-300">{item.label}</span>
              <input
                type="checkbox"
                checked={settings[item.key]}
                onChange={(e) => onUpdateSettings({ ...settings, [item.key]: e.target.checked })}
                className="accent-sky-400 w-4 h-4"
              />
            </label>
          ))}
        </div>
      )}

      {section === "performance" && (
        <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-4 text-xs max-w-2xl">
          <div className="text-sm font-semibold text-white flex items-center gap-2">
            <Cpu className="w-4 h-4 text-sky-400" />
            <span>GPU Acceleration & Default Stream</span>
          </div>
          <div className="grid grid-cols-2 gap-3">
            <div>
              <label className="text-slate-400 block mb-1">GPU Acceleration Mode</label>
              <select
                value={settings.gpuMode}
                onChange={(e) =>
                  onUpdateSettings({ ...settings, gpuMode: e.target.value as AppSettings["gpuMode"] })
                }
                className="w-full bg-[#131620] border border-white/10 rounded-lg px-3 py-2 text-white"
              >
                <option value="auto">Auto (NVDEC / D3D11VA + DirectML)</option>
                <option value="nvidia">NVIDIA CUDA / DirectML</option>
                <option value="d3d11">Universal Direct3D 11 + DirectML</option>
                <option value="cpu">CPU Software Fallback</option>
              </select>
            </div>
            <div>
              <label className="text-slate-400 block mb-1">Default Resolution</label>
              <select
                value={settings.defaultResolution}
                onChange={(e) => onUpdateSettings({ ...settings, defaultResolution: e.target.value })}
                className="w-full bg-[#131620] border border-white/10 rounded-lg px-3 py-2 text-white"
              >
                <option value="1280x720">1280×720</option>
                <option value="1920x1080">1920×1080</option>
                <option value="2560x1440">2560×1440</option>
                <option value="3840x2160">3840×2160</option>
              </select>
            </div>
          </div>
          <p className="text-[11px] text-slate-400">
            Note: Changing GPU Acceleration Mode takes effect after restarting SAMCAM Studio.
          </p>
        </div>
      )}

      {section === "advanced" && (
        <div className="space-y-4">
          <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-3 text-xs">
            <div className="flex items-center justify-between">
              <div className="text-sm font-semibold text-white flex items-center gap-2">
                <SlidersHorizontal className="w-4 h-4 text-sky-400" />
                <span>ADB, Engine & Driver Diagnostics</span>
              </div>
              <button
                onClick={onRunDiagnostics}
                className="px-3 py-1 rounded-lg bg-sky-500/15 text-sky-300 border border-sky-400/30"
              >
                Re-Run Checks
              </button>
            </div>

            {diagnostics && (
              <div className="grid grid-cols-1 md:grid-cols-2 gap-3 font-mono text-[11px]">
                <div className="p-3 rounded-xl bg-black/35 border border-white/[0.06] space-y-1">
                  <div>ADB: {diagnostics.adbFound ? `OK (${diagnostics.adbVersion})` : "MISSING"}</div>
                  <div className="text-slate-400 truncate">{diagnostics.adbPath}</div>
                  <div>Engine: {diagnostics.engineLoaded ? "Loaded" : "Error"}</div>
                  <div>AI Models: {diagnostics.modelsFound.join(", ") || "None"}</div>
                  <div>GPU: {diagnostics.gpuInfo}</div>
                </div>
                <div className="p-3 rounded-xl bg-black/35 border border-white/[0.06] space-y-1">
                  <div>VCam DirectShow: {diagnostics.vcamDshowRegistered ? "Registered" : "Not Registered"}</div>
                  <div>VCam Win11 MF: {diagnostics.vcamMfRegistered ? "Registered" : "Not Registered"}</div>
                  <div>OBS Studio: {diagnostics.obsDetected ? "Detected" : "Not found"}</div>
                  <div>Device Server: {diagnostics.serverJarFound ? "Bundled (Zero-APK)" : "Missing"}</div>
                  <div>Local IPv4: {diagnostics.localIps.join(", ")}</div>
                </div>
              </div>
            )}
          </div>

          <div className="p-5 rounded-2xl bg-[#0D1017] border border-white/[0.07] space-y-2">
            <div className="text-sm font-semibold text-white flex items-center gap-2">
              <Terminal className="w-4 h-4 text-sky-400" />
              <span>Runtime Logs</span>
            </div>
            <pre className="p-3 rounded-xl bg-black/50 border border-white/[0.06] text-[11px] font-mono text-slate-300 max-h-64 overflow-y-auto whitespace-pre-wrap">
              {logs || "No log entries yet."}
            </pre>
          </div>
        </div>
      )}
    </div>
  );
};
