import React, { useState } from "react";
import {
  Layers,
  Grid3X3,
  Smartphone,
  Crosshair,
  ShieldCheck,
  ScanFace,
  Focus,
  Activity,
  BookmarkPlus,
  Trash2,
  Sparkles,
} from "lucide-react";
import {
  CameraUiControls,
  FramingPreset,
  StreamOverlayConfig,
  VideoEffectConfig,
} from "../types/samcam";
import { NumericSlider } from "./NumericSlider";

interface OverlaysPanelProps {
  overlays: StreamOverlayConfig;
  controls: CameraUiControls;
  effects: VideoEffectConfig;
  focusPeaking: boolean;
  presets: FramingPreset[];
  onUpdateOverlays: (patch: Partial<StreamOverlayConfig>) => void;
  onToggleFocusPeaking: () => void;
  onUpdateEffects: (patch: Partial<VideoEffectConfig>) => void;
  onApplyPreset: (preset: FramingPreset) => void;
  onSavePreset: (name: string) => void;
  onDeletePreset: (id: string) => void;
}

export const OverlaysPanel: React.FC<OverlaysPanelProps> = ({
  overlays,
  focusPeaking,
  effects,
  presets,
  onUpdateOverlays,
  onToggleFocusPeaking,
  onUpdateEffects,
  onApplyPreset,
  onSavePreset,
  onDeletePreset,
}) => {
  const [newName, setNewName] = useState("");

  const GUIDE_TOGGLES: {
    key?: keyof StreamOverlayConfig;
    label: string;
    desc: string;
    icon: React.ComponentType<{ className?: string }>;
    checked: boolean;
    onToggle: () => void;
  }[] = [
    {
      label: "Rule of Thirds Grid",
      desc: "Classic 3×3 camera composition lines",
      icon: Grid3X3,
      checked: overlays.showGrid,
      onToggle: () => onUpdateOverlays({ showGrid: !overlays.showGrid }),
    },
    {
      label: "9:16 Reels / Shorts Crop",
      desc: "Shows vertical portrait crop inside 16:9 feed",
      icon: Smartphone,
      checked: overlays.showVertical9x16,
      onToggle: () => onUpdateOverlays({ showVertical9x16: !overlays.showVertical9x16 }),
    },
    {
      label: "Center Crosshair",
      desc: "Precision center alignment target",
      icon: Crosshair,
      checked: overlays.showCrosshair,
      onToggle: () => onUpdateOverlays({ showCrosshair: !overlays.showCrosshair }),
    },
    {
      label: "Broadcast Safe Area",
      desc: "5% action-safe & 10% title-safe margins",
      icon: ShieldCheck,
      checked: overlays.showSafeGuides,
      onToggle: () => onUpdateOverlays({ showSafeGuides: !overlays.showSafeGuides }),
    },
    {
      label: "AI Subject Tracking Box",
      desc: "Highlights detected face lock in preview",
      icon: ScanFace,
      checked: overlays.showFaceBox,
      onToggle: () => onUpdateOverlays({ showFaceBox: !overlays.showFaceBox }),
    },
    {
      label: "Focus Peaking Edges",
      desc: "Visual sharpness confirmation assist",
      icon: Focus,
      checked: focusPeaking,
      onToggle: onToggleFocusPeaking,
    },
    {
      label: "Live Telemetry Corner Pill",
      desc: "FPS, resolution, AI & mic state indicator",
      icon: Activity,
      checked: overlays.showCornerStatus,
      onToggle: () => onUpdateOverlays({ showCornerStatus: !overlays.showCornerStatus }),
    },
    {
      label: "Performance GPU HUD",
      desc: "Real-time FPS, latency & GPU usage",
      icon: Sparkles,
      checked: effects.perfOverlay,
      onToggle: () => onUpdateEffects({ perfOverlay: !effects.perfOverlay }),
    },
  ];

  return (
    <div className="flex-1 overflow-y-auto p-4 space-y-4">
      <div className="flex items-center justify-between">
        <div>
          <h2 className="text-sm font-semibold text-white flex items-center gap-2">
            <Layers className="w-4 h-4 text-sky-400" />
            Streaming Overlays &amp; Presets
          </h2>
          <p className="text-[11px] text-slate-400 mt-0.5">
            Preview-only guides — never burned into OBS Virtual Camera
          </p>
        </div>
      </div>

      {/* Preview-Only Composition Guides */}
      <div className="p-3.5 rounded-2xl bg-white/[0.025] border border-white/[0.07] space-y-3">
        <div className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
          Preview Composition Guides
        </div>

        <div className="grid grid-cols-1 gap-1.5">
          {GUIDE_TOGGLES.map((item) => {
            const Icon = item.icon;
            return (
              <button
                key={item.label}
                onClick={item.onToggle}
                className={`w-full flex items-center justify-between px-3 py-2 rounded-xl border text-left transition ${
                  item.checked
                    ? "bg-sky-500/12 border-sky-400/40 text-white"
                    : "bg-white/[0.02] border-white/[0.05] text-slate-300 hover:bg-white/[0.04]"
                }`}
              >
                <div className="flex items-center gap-2.5 min-w-0">
                  <Icon className={`w-4 h-4 shrink-0 ${item.checked ? "text-sky-400" : "text-slate-500"}`} />
                  <div className="min-w-0">
                    <div className="text-xs font-medium truncate">{item.label}</div>
                    <div className="text-[10px] text-slate-400 truncate">{item.desc}</div>
                  </div>
                </div>
                <span
                  className={`px-2 py-0.5 rounded-full text-[10px] font-semibold shrink-0 ${
                    item.checked ? "bg-sky-500/25 text-sky-300" : "bg-white/[0.05] text-slate-500"
                  }`}
                >
                  {item.checked ? "ON" : "OFF"}
                </span>
              </button>
            );
          })}
        </div>

        <NumericSlider
          label="Guide Line Opacity"
          value={Math.round(overlays.guideOpacity * 100)}
          min={15}
          max={100}
          step={5}
          unit="%"
          onChange={(v) => onUpdateOverlays({ guideOpacity: v / 100 })}
        />
      </div>

      {/* Framing & Stream Lighting Presets */}
      <div className="p-3.5 rounded-2xl bg-white/[0.025] border border-white/[0.07] space-y-3">
        <div className="flex items-center justify-between">
          <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
            Framing &amp; Lighting Presets
          </span>
          <span className="text-[10px] text-slate-500">1-Click Recall</span>
        </div>

        <div className="flex gap-1.5">
          <input
            type="text"
            value={newName}
            onChange={(e) => setNewName(e.target.value)}
            placeholder="Save current look as..."
            className="flex-1 px-2.5 py-1.5 rounded-xl bg-black/40 border border-white/10 text-xs text-white placeholder:text-slate-500 focus:outline-none focus:border-sky-400"
          />
          <button
            onClick={() => {
              const trimmed = newName.trim();
              if (!trimmed) return;
              onSavePreset(trimmed);
              setNewName("");
            }}
            className="px-3 py-1.5 rounded-xl bg-sky-500/20 hover:bg-sky-500/30 border border-sky-400/40 text-sky-300 text-xs font-medium flex items-center gap-1 shrink-0"
          >
            <BookmarkPlus className="w-3.5 h-3.5" />
            <span>Save</span>
          </button>
        </div>

        <div className="space-y-1.5">
          {presets.map((p) => (
            <div
              key={p.id}
              className="flex items-center justify-between px-3 py-2 rounded-xl bg-white/[0.02] border border-white/[0.06] hover:border-sky-400/30 transition"
            >
              <button
                onClick={() => onApplyPreset(p)}
                className="flex-1 text-left min-w-0 pr-2"
              >
                <div className="text-xs font-medium text-white truncate">{p.name}</div>
                <div className="text-[10px] font-mono text-slate-400 truncate">
                  {p.zoom.toFixed(1)}× · EV {p.evIndex} · {p.wbMode === "manual" ? `${p.wbKelvin}K` : p.wbMode}
                </div>
              </button>
              <div className="flex items-center gap-1.5 shrink-0">
                <button
                  onClick={() => onApplyPreset(p)}
                  className="px-2 py-1 rounded-lg bg-sky-500/15 text-sky-300 text-[10px] font-semibold hover:bg-sky-500/25"
                >
                  Apply
                </button>
                {!p.id.startsWith("builtin-") && (
                  <button
                    onClick={() => onDeletePreset(p.id)}
                    className="p-1 rounded-lg text-slate-500 hover:text-red-400"
                    title="Delete preset"
                  >
                    <Trash2 className="w-3.5 h-3.5" />
                  </button>
                )}
              </div>
            </div>
          ))}
        </div>
      </div>
    </div>
  );
};
