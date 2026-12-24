import React from "react";
import {
  Play,
  Square,
  Circle,
  Pause,
  Camera,
  Mic,
  MicOff,
  Gauge,
  Radio,
} from "lucide-react";
import { TelemetrySnapshot, VideoEffectConfig } from "../types/samcam";

interface BottomBarProps {
  telemetry: TelemetrySnapshot;
  effects: VideoEffectConfig;
  onToggleStream: () => void;
  onToggleRecord: () => void;
  onTogglePauseRecord: () => void;
  onScreenshot: () => void;
  onToggleFreeze: () => void;
  onToggleMute: () => void;
  onChangePreviewQuality: (q: VideoEffectConfig["previewQuality"]) => void;
  onToggleVirtualCam: () => void;
}

function formatTimer(sec: number): string {
  const s = Math.floor(sec);
  const h = Math.floor(s / 3600);
  const m = Math.floor((s % 3600) / 60);
  const rem = s % 60;
  if (h > 0) {
    return `${String(h).padStart(2, "0")}:${String(m).padStart(2, "0")}:${String(rem).padStart(2, "0")}`;
  }
  return `${String(m).padStart(2, "0")}:${String(rem).padStart(2, "0")}`;
}

export const BottomBar: React.FC<BottomBarProps> = ({
  telemetry,
  effects,
  onToggleStream,
  onToggleRecord,
  onTogglePauseRecord,
  onScreenshot,
  onToggleFreeze,
  onToggleMute,
  onChangePreviewQuality,
  onToggleVirtualCam,
}) => {
  const dbNorm = Math.max(0, Math.min(100, ((telemetry.audioLevelDb + 60) / 60) * 100));

  return (
    <footer className="h-14 px-4 bg-[#0A0C11] border-t border-white/[0.07] flex items-center justify-between gap-4 shrink-0">
      {/* Left: Stream & Record */}
      <div className="flex items-center gap-2.5">
        <button
          onClick={onToggleStream}
          disabled={!telemetry.connected}
          className={`flex items-center gap-2 px-4 py-2 rounded-xl text-xs font-semibold transition ${
            !telemetry.connected
              ? "bg-white/5 text-slate-500 cursor-not-allowed border border-white/5"
              : telemetry.streaming
              ? "bg-red-500/15 text-red-300 border border-red-500/40 hover:bg-red-500/25"
              : "bg-sky-500 text-slate-950 hover:bg-sky-400 shadow-[0_0_20px_rgba(56,189,248,0.35)]"
          }`}
        >
          {telemetry.streaming ? <Square className="w-3.5 h-3.5 fill-current" /> : <Play className="w-3.5 h-3.5 fill-current" />}
          <span>{telemetry.streaming ? "Stop Stream" : "Start Stream"}</span>
        </button>

        <button
          onClick={onToggleRecord}
          className={`flex items-center gap-2 px-3.5 py-2 rounded-xl text-xs font-semibold border transition ${
            telemetry.recActive
              ? "bg-red-600 text-white border-red-400 shadow-[0_0_16px_rgba(239,68,68,0.4)]"
              : "bg-white/[0.04] text-slate-200 border-white/[0.09] hover:bg-white/[0.08]"
          }`}
        >
          <Circle className={`w-3.5 h-3.5 ${telemetry.recActive ? "fill-white animate-pulse" : "text-red-400 fill-red-400"}`} />
          <span>{telemetry.recActive ? formatTimer(telemetry.recSeconds) : "Record"}</span>
        </button>

        {telemetry.recActive && (
          <button
            onClick={onTogglePauseRecord}
            className="p-2 rounded-xl bg-white/[0.05] hover:bg-white/[0.1] border border-white/[0.08] text-slate-200 transition"
            title={telemetry.recPaused ? "Resume Recording" : "Pause Recording"}
          >
            {telemetry.recPaused ? <Play className="w-3.5 h-3.5" /> : <Pause className="w-3.5 h-3.5" />}
          </button>
        )}

        <button
          onClick={onScreenshot}
          className="flex items-center gap-1.5 px-3 py-2 rounded-xl bg-white/[0.04] hover:bg-white/[0.09] border border-white/[0.08] text-xs font-medium text-slate-200 transition"
          title="Capture Screenshot (F9)"
        >
          <Camera className="w-3.5 h-3.5 text-sky-400" />
          <span>Snapshot</span>
        </button>

        <button
          onClick={onToggleFreeze}
          className={`flex items-center gap-1.5 px-3 py-2 rounded-xl border text-xs font-medium transition ${
            effects.privacyMode === "freeze"
              ? "bg-amber-500/20 border-amber-400/50 text-amber-300"
              : "bg-white/[0.04] hover:bg-white/[0.09] border-white/[0.08] text-slate-200"
          }`}
          title="Freeze / Pause Virtual Cam Frame (F10)"
        >
          <Pause className="w-3.5 h-3.5" />
          <span>{effects.privacyMode === "freeze" ? "Frozen" : "Freeze"}</span>
        </button>
      </div>

      {/* Center: Audio Mute & Meter */}
      <div className="flex items-center gap-2.5 bg-white/[0.02] border border-white/[0.06] rounded-xl px-3 py-1.5">
        <button
          onClick={onToggleMute}
          className={`p-1.5 rounded-lg transition ${
            effects.micMuted
              ? "bg-red-500/20 text-red-300"
              : "bg-white/[0.05] text-slate-200 hover:bg-white/[0.1]"
          }`}
          title={effects.micMuted ? "Unmute Microphone" : "Mute Microphone"}
        >
          {effects.micMuted ? <MicOff className="w-3.5 h-3.5" /> : <Mic className="w-3.5 h-3.5 text-emerald-400" />}
        </button>
        <div className="w-24 h-1.5 bg-white/10 rounded-full overflow-hidden">
          <div
            className={`h-full transition-all duration-75 ${
              dbNorm > 85 ? "bg-red-400" : dbNorm > 65 ? "bg-amber-400" : "bg-emerald-400"
            }`}
            style={{ width: `${effects.micMuted ? 0 : dbNorm}%` }}
          />
        </div>
        <span className="text-[10px] font-mono text-slate-400 w-12 text-right">
          {effects.micMuted ? "MUTED" : `${telemetry.audioLevelDb.toFixed(0)} dB`}
        </span>
      </div>

      {/* Right: Virtual Cam, Preview Quality & Latency */}
      <div className="flex items-center gap-2.5">
        <button
          onClick={onToggleVirtualCam}
          className={`flex items-center gap-1.5 px-3 py-1.5 rounded-xl text-xs font-medium border transition ${
            effects.virtualCamEnabled
              ? "bg-emerald-500/15 text-emerald-300 border-emerald-500/35 hover:bg-emerald-500/25"
              : "bg-white/[0.03] text-slate-400 border-white/[0.08] hover:text-white"
          }`}
        >
          <Radio className="w-3.5 h-3.5" />
          <span>{effects.virtualCamEnabled ? "Virtual Cam On" : "Virtual Cam Off"}</span>
        </button>

        <div className="flex items-center gap-1.5 bg-white/[0.03] border border-white/[0.07] rounded-xl px-2.5 py-1">
          <span className="text-[10px] uppercase tracking-wider text-slate-400">Preview</span>
          <select
            value={effects.previewQuality}
            onChange={(e) => onChangePreviewQuality(e.target.value as VideoEffectConfig["previewQuality"])}
            className="bg-transparent text-xs text-slate-200 font-medium outline-none cursor-pointer"
          >
            <option value="low" className="bg-[#12151E]">Low (360p)</option>
            <option value="medium" className="bg-[#12151E]">Med (540p)</option>
            <option value="high" className="bg-[#12151E]">High (720p)</option>
            <option value="native" className="bg-[#12151E]">Native</option>
          </select>
        </div>

        <div className="flex items-center gap-1.5 px-2.5 py-1.5 rounded-xl bg-white/[0.03] border border-white/[0.07] text-[11px] font-mono text-slate-300">
          <Gauge className="w-3.5 h-3.5 text-sky-400" />
          <span>{telemetry.latencyMs > 0 ? `${telemetry.latencyMs.toFixed(1)} ms` : "— ms"}</span>
        </div>
      </div>
    </footer>
  );
};
