import React, { useEffect, useRef, useState } from "react";
import { Usb, Wifi, WifiOff, Settings, Cpu, Activity, Battery, Smartphone, Palette, PictureInPicture2, Moon } from "lucide-react";
import { TelemetrySnapshot, NavTab } from "../types/samcam";

export type StudioTheme = "oled" | "glassmorphism" | "neumorphism" | "skeuomorphism" | "neobrutalism";

interface TopBarProps {
  telemetry: TelemetrySnapshot;
  theme: StudioTheme;
  phoneDimmed: boolean;
  onCycleTheme: () => void;
  onOpenSettings: () => void;
  onSelectTab: (tab: NavTab) => void;
  onToggleMirror: () => void;
  onTogglePip: () => void;
  onTogglePhoneDim: () => void;
}

export const TopBar: React.FC<TopBarProps> = ({
  telemetry,
  theme,
  phoneDimmed,
  onCycleTheme,
  onOpenSettings,
  onSelectTab,
  onToggleMirror,
  onTogglePip,
  onTogglePhoneDim,
}) => {
  const isUsb = telemetry.connectionMode === "USB";
  const isWifi = telemetry.connectionMode === "Wi-Fi";
  const [fpsHistory, setFpsHistory] = useState<number[]>([]);
  const lastSampleRef = useRef<number>(0);

  useEffect(() => {
    const now = Date.now();
    if (now - lastSampleRef.current < 400) return;
    lastSampleRef.current = now;
    setFpsHistory((prev) => [...prev.slice(-19), telemetry.fps || 0]);
  }, [telemetry.fps]);

  const sparkPoints = fpsHistory
    .map((v, i) => {
      const x = (i / Math.max(1, fpsHistory.length - 1)) * 42;
      const y = 14 - Math.min(14, (v / 60) * 14);
      return `${x.toFixed(1)},${y.toFixed(1)}`;
    })
    .join(" ");

  return (
    <header className="h-12 px-4 flex items-center justify-between bg-[#0A0C11] border-b border-white/[0.07] shrink-0">
      {/* Left Brand + Device Pill */}
      <div className="flex items-center gap-4">
        <div
          className="flex items-center gap-2.5 cursor-pointer"
          onClick={() => onSelectTab("studio")}
        >
          <div className="w-7 h-7 rounded-lg bg-[#101622] border border-sky-400/40 flex items-center justify-center shadow-[0_0_16px_rgba(56,189,248,0.18)]">
            <div className="w-3 h-3 rounded-full border-2 border-sky-400 flex items-center justify-center">
              <div className="w-1 h-1 rounded-full bg-sky-300" />
            </div>
          </div>
          <div className="leading-none">
            <div className="text-sm font-bold tracking-[0.18em] text-white">SAMCAM</div>
            <div className="text-[9px] font-medium tracking-[0.22em] text-slate-500 mt-0.5">
              WEBCAM STUDIO
            </div>
          </div>
        </div>

        <div className="h-5 w-px bg-white/10" />

        {/* Connection status pill */}
        <button
          onClick={() => onSelectTab("devices")}
          className="flex items-center gap-2 px-3 py-1 rounded-full bg-white/[0.03] hover:bg-white/[0.07] border border-white/[0.08] transition text-xs"
        >
          <span
            className={`w-2 h-2 rounded-full ${
              telemetry.connected
                ? telemetry.streaming
                  ? "bg-emerald-400 shadow-[0_0_8px_#34d399]"
                  : "bg-sky-400"
                : "bg-amber-400/80"
            }`}
          />
          <span className="font-medium text-slate-200">
            {telemetry.activeDeviceName ?? "No Device Connected"}
          </span>
          {telemetry.connected && (
            <span
              className={`flex items-center gap-1 px-1.5 py-0.5 rounded text-[10px] font-semibold ${
                isUsb
                  ? "bg-sky-500/15 text-sky-300 border border-sky-500/30"
                  : "bg-violet-500/15 text-violet-300 border border-violet-500/30"
              }`}
            >
              {isUsb ? <Usb className="w-3 h-3" /> : <Wifi className="w-3 h-3" />}
              {telemetry.connectionMode}
            </span>
          )}
          {telemetry.connected && telemetry.accessMode !== "disconnected" && (
            <span className="hidden lg:inline-block px-1.5 py-0.5 rounded text-[10px] font-medium bg-emerald-500/12 text-emerald-300 border border-emerald-500/25">
              {telemetry.accessMode === "screen_mirror" ? "Screen Mirror" : "Direct Camera2"}
            </span>
          )}
          {!telemetry.connected && (
            <span className="flex items-center gap-1 text-[10px] text-slate-400">
              <WifiOff className="w-3 h-3" /> Standby
            </span>
          )}
          {telemetry.batteryPct !== null && telemetry.connected && (
            <span className="flex items-center gap-0.5 text-[10px] text-slate-400 ml-1">
              <Battery className="w-3 h-3" />
              {telemetry.batteryPct}%
            </span>
          )}
        </button>
      </div>

      {/* Right Live Telemetry Bar */}
      <div className="flex items-center gap-3">
        <div className="hidden md:flex items-center gap-3 text-[11px] font-mono text-slate-300 bg-white/[0.02] border border-white/[0.06] rounded-lg px-3 py-1">
          <span className="flex items-center gap-1.5">
            <Activity className="w-3.5 h-3.5 text-sky-400" />
            <span>{telemetry.fps > 0 ? `${telemetry.fps.toFixed(1)} FPS` : "0.0 FPS"}</span>
          </span>
          <span className="text-white/15">|</span>
          <span>
            {telemetry.outWidth > 0 ? `${telemetry.outWidth}×${telemetry.outHeight}` : "—"}
          </span>
          <span className="text-white/15">|</span>
          <span>
            {telemetry.throughputKbps > 1
              ? `${(telemetry.throughputKbps / 1000).toFixed(1)} Mbps`
              : `${(telemetry.bitrateKbps / 1000).toFixed(0)} Mbps target`}
          </span>
          {telemetry.gpuUtilPct !== null && (
            <>
              <span className="text-white/15">|</span>
              <span className="flex items-center gap-1 text-emerald-300/90">
                <Cpu className="w-3 h-3" />
                GPU {telemetry.gpuUtilPct.toFixed(0)}%
                {telemetry.gpuTempC !== null ? ` · ${telemetry.gpuTempC.toFixed(0)}°C` : ""}
              </span>
            </>
          )}
        </div>

        {/* Live Stream Health Mini-Graph */}
        {fpsHistory.length > 1 && (
          <div className="hidden xl:flex items-center gap-1.5 px-2 py-1 rounded-lg bg-white/[0.03] border border-white/[0.06]" title={`FPS: ${telemetry.fps.toFixed(1)} | Dropped: ${telemetry.droppedFrames}`}>
            <svg width="42" height="16" className="overflow-visible">
              <polyline fill="none" stroke="#38bdf8" strokeWidth="1.5" points={sparkPoints} />
            </svg>
          </div>
        )}

        {/* Pop-Out Phone Screen Mirror */}
        <button
          onClick={onToggleMirror}
          disabled={!telemetry.connected}
          className="flex items-center gap-1.5 px-2.5 py-1 rounded-lg text-[11px] font-semibold border transition bg-white/[0.03] border-white/[0.07] text-slate-300 hover:text-white hover:bg-white/[0.06] disabled:opacity-40"
          title="Open Pop-Out Phone Screen Mirror (Ctrl+Shift+M) — 60FPS Camera stays uninterrupted"
        >
          <Smartphone className="w-3.5 h-3.5" />
          <span className="hidden md:inline">Mirror Screen</span>
        </button>

        {/* Dim Phone Screen (Thermal Guard) */}
        <button
          onClick={onTogglePhoneDim}
          disabled={!telemetry.connected}
          className={`p-1.5 rounded-lg border transition disabled:opacity-40 ${
            phoneDimmed
              ? "bg-amber-500/15 border-amber-400/40 text-amber-300"
              : "bg-white/[0.03] border-white/[0.07] text-slate-400 hover:text-white"
          }`}
          title="Dim Phone Screen to reduce heat during long streams"
        >
          <Moon className="w-3.5 h-3.5" />
        </button>

        {/* Mini PiP Mode */}
        <button
          onClick={onTogglePip}
          className="p-1.5 rounded-lg bg-white/[0.03] border border-white/[0.07] text-slate-400 hover:text-white transition"
          title="Always-On-Top Mini PiP Mode"
        >
          <PictureInPicture2 className="w-3.5 h-3.5" />
        </button>

        {/* Quick 5-Style Theme Switcher */}
        <button
          onClick={onCycleTheme}
          className="flex items-center gap-1 px-2 py-1 rounded-lg bg-white/[0.03] border border-white/[0.07] text-[11px] text-slate-300 hover:text-white transition capitalize"
          title="Cycle Studio Theme (OLED / Glassmorphism / Neumorphism / Skeuomorphism / Neobrutalism)"
        >
          <Palette className="w-3.5 h-3.5 text-sky-400" />
          <span className="hidden lg:inline">{theme}</span>
        </button>

        {/* Virtual Cam live indicator */}
        <button
          onClick={() => onSelectTab("virtualcam")}
          className={`px-2.5 py-1 rounded-lg text-[11px] font-semibold border transition ${
            telemetry.vcamStatus.active
              ? "bg-emerald-500/12 border-emerald-500/35 text-emerald-300"
              : "bg-white/[0.03] border-white/[0.07] text-slate-400 hover:text-slate-200"
          }`}
          title="SAMCAM Virtual Camera Status"
        >
          {telemetry.vcamStatus.active ? "OBS VCAM LIVE" : "VCAM PAUSED"}
        </button>

        <button
          onClick={onOpenSettings}
          className="p-2 rounded-lg text-slate-400 hover:text-white hover:bg-white/[0.06] transition"
          title="Settings"
        >
          <Settings className="w-4 h-4" />
        </button>
      </div>
    </header>
  );
};
