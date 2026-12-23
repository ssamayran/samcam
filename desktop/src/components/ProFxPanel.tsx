import React from "react";
import {
  Sparkles,
  Eye,
  Sun,
  Focus,
  Palette,
  Shield,
  RotateCcw,
  Activity,
  PauseCircle,
  EyeOff,
  FlipHorizontal,
} from "lucide-react";
import { VideoEffectConfig } from "../types/samcam";

interface ProFxPanelProps {
  effects: VideoEffectConfig;
  onUpdateEffects: (patch: Partial<VideoEffectConfig>) => void;
}

const LUT_PRESETS: { id: VideoEffectConfig["lutPreset"]; label: string }[] = [
  { id: "none", label: "Natural (Off)" },
  { id: "clean_studio", label: "Clean Studio" },
  { id: "moody_film", label: "Moody Film" },
  { id: "cyberpunk_cool", label: "Cyberpunk Cool" },
  { id: "warm_creator", label: "Warm Creator" },
  { id: "monochrome", label: "Monochrome" },
];

export const ProFxPanel: React.FC<ProFxPanelProps> = ({ effects, onUpdateEffects }) => {
  return (
    <div className="flex-1 overflow-y-auto p-4 space-y-4 bg-[#0A0C11]">
      <div className="flex items-center justify-between">
        <div>
          <h2 className="text-sm font-semibold text-white">Smart AI &amp; Pro FX</h2>
          <p className="text-[11px] text-slate-400">Real-time GPU webcam enhancements</p>
        </div>
        <button
          onClick={() =>
            onUpdateEffects({
              skinSmoothEnabled: false,
              skinSmoothIntensity: 0.45,
              skinSmoothDetail: 0.65,
              eyeContactEnabled: false,
              eyeContactStrength: 0.5,
              autoLightEnabled: false,
              autoLightStrength: 0.45,
              autoLightWarmth: 0.1,
              autoFrameEnabled: false,
              autoFrameZoom: 1.35,
              autoFrameSmoothness: 0.55,
              autoFrameDeadzone: 0.04,
              lutPreset: "none",
              filmGrain: 0,
              privacyMode: "off",
              autoPauseAwaySec: 0,
            })
          }
          className="flex items-center gap-1 px-2.5 py-1 rounded-lg bg-white/[0.04] hover:bg-white/[0.09] border border-white/10 text-[11px] text-slate-300"
        >
          <RotateCcw className="w-3 h-3" /> Reset All
        </button>
      </div>

      {/* 1. Skin Smoothing (Beauty Filter) */}
      <div className="p-3.5 rounded-xl bg-[#0F131C] border border-white/[0.07] space-y-3">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-2">
            <Sparkles className="w-4 h-4 text-sky-400" />
            <span className="text-xs font-semibold text-white">Skin Smoothing (Beauty)</span>
          </div>
          <input
            type="checkbox"
            checked={effects.skinSmoothEnabled}
            onChange={(e) => onUpdateEffects({ skinSmoothEnabled: e.target.checked })}
            className="w-4 h-4 accent-sky-400 cursor-pointer"
          />
        </div>
        <div className="space-y-2">
          <div>
            <div className="flex justify-between text-[11px] text-slate-300 mb-1">
              <span>Smoothing Intensity</span>
              <span className="font-mono text-sky-300">{Math.round(effects.skinSmoothIntensity * 100)}%</span>
            </div>
            <input
              type="range"
              min={0}
              max={1}
              step={0.05}
              value={effects.skinSmoothIntensity}
              onChange={(e) => onUpdateEffects({ skinSmoothIntensity: Number(e.target.value) })}
              className="w-full studio-slider"
            />
          </div>
          <div>
            <div className="flex justify-between text-[11px] text-slate-300 mb-1">
              <span>Sharpness / Detail Preservation</span>
              <span className="font-mono text-sky-300">{Math.round(effects.skinSmoothDetail * 100)}%</span>
            </div>
            <input
              type="range"
              min={0}
              max={1}
              step={0.05}
              value={effects.skinSmoothDetail}
              onChange={(e) => onUpdateEffects({ skinSmoothDetail: Number(e.target.value) })}
              className="w-full studio-slider"
            />
          </div>
        </div>
      </div>

      {/* 2. AI Eye Contact Correction */}
      <div className="p-3.5 rounded-xl bg-[#0F131C] border border-white/[0.07] space-y-2.5">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-2">
            <Eye className="w-4 h-4 text-emerald-400" />
            <span className="text-xs font-semibold text-white">AI Eye Contact Correction</span>
          </div>
          <input
            type="checkbox"
            checked={effects.eyeContactEnabled}
            onChange={(e) => onUpdateEffects({ eyeContactEnabled: e.target.checked })}
            className="w-4 h-4 accent-emerald-400 cursor-pointer"
          />
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Gaze Redirection Strength</span>
            <span className="font-mono text-emerald-300">{Math.round(effects.eyeContactStrength * 100)}%</span>
          </div>
          <input
            type="range"
            min={0}
            max={1}
            step={0.05}
            value={effects.eyeContactStrength}
            onChange={(e) => onUpdateEffects({ eyeContactStrength: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
      </div>

      {/* 3. Smart Auto-Lighting & Studio Relight */}
      <div className="p-3.5 rounded-xl bg-[#0F131C] border border-white/[0.07] space-y-2.5">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-2">
            <Sun className="w-4 h-4 text-amber-400" />
            <span className="text-xs font-semibold text-white">Smart Auto-Lighting &amp; Relight</span>
          </div>
          <input
            type="checkbox"
            checked={effects.autoLightEnabled}
            onChange={(e) => onUpdateEffects({ autoLightEnabled: e.target.checked })}
            className="w-4 h-4 accent-amber-400 cursor-pointer"
          />
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Key-Light Brightness</span>
            <span className="font-mono text-amber-300">{Math.round(effects.autoLightStrength * 100)}%</span>
          </div>
          <input
            type="range"
            min={0}
            max={1}
            step={0.05}
            value={effects.autoLightStrength}
            onChange={(e) => onUpdateEffects({ autoLightStrength: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Studio Warmth</span>
            <span className="font-mono text-amber-300">{Math.round(effects.autoLightWarmth * 100)}%</span>
          </div>
          <input
            type="range"
            min={-1}
            max={1}
            step={0.05}
            value={effects.autoLightWarmth}
            onChange={(e) => onUpdateEffects({ autoLightWarmth: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
      </div>

      {/* 4. Virtual PTZ & AI Auto-Framing */}
      <div className="p-3.5 rounded-xl bg-[#0F131C] border border-white/[0.07] space-y-2.5">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-2">
            <Focus className="w-4 h-4 text-violet-400" />
            <span className="text-xs font-semibold text-white">Virtual PTZ &amp; Auto-Framing</span>
          </div>
          <input
            type="checkbox"
            checked={effects.autoFrameEnabled}
            onChange={(e) => onUpdateEffects({ autoFrameEnabled: e.target.checked })}
            className="w-4 h-4 accent-violet-400 cursor-pointer"
          />
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>PTZ Zoom Level</span>
            <span className="font-mono text-violet-300">{effects.autoFrameZoom.toFixed(2)}×</span>
          </div>
          <input
            type="range"
            min={1.0}
            max={2.0}
            step={0.05}
            value={effects.autoFrameZoom}
            onChange={(e) => onUpdateEffects({ autoFrameZoom: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Tracking Smoothness</span>
            <span className="font-mono text-violet-300">{Math.round(effects.autoFrameSmoothness * 100)}%</span>
          </div>
          <input
            type="range"
            min={0}
            max={1}
            step={0.05}
            value={effects.autoFrameSmoothness}
            onChange={(e) => onUpdateEffects({ autoFrameSmoothness: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Center Deadzone</span>
            <span className="font-mono text-violet-300">{Math.round(effects.autoFrameDeadzone * 100)}%</span>
          </div>
          <input
            type="range"
            min={0}
            max={0.2}
            step={0.01}
            value={effects.autoFrameDeadzone}
            onChange={(e) => onUpdateEffects({ autoFrameDeadzone: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
      </div>

      {/* 5. Color Grading / LUT Presets */}
      <div className="p-3.5 rounded-xl bg-[#0F131C] border border-white/[0.07] space-y-2.5">
        <div className="flex items-center gap-2">
          <Palette className="w-4 h-4 text-pink-400" />
          <span className="text-xs font-semibold text-white">Color Grading &amp; LUT Presets</span>
        </div>
        <div className="grid grid-cols-2 gap-1.5">
          {LUT_PRESETS.map((p) => (
            <button
              key={p.id}
              onClick={() => onUpdateEffects({ lutPreset: p.id })}
              className={`px-2.5 py-1.5 rounded-lg text-[11px] font-medium border transition ${
                effects.lutPreset === p.id
                  ? "bg-pink-500/15 border-pink-400/50 text-white"
                  : "bg-white/[0.02] border-white/[0.06] text-slate-300 hover:bg-white/[0.05]"
              }`}
            >
              {p.label}
            </button>
          ))}
        </div>
        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Subtle Film Grain</span>
            <span className="font-mono text-pink-300">{Math.round(effects.filmGrain * 100)}%</span>
          </div>
          <input
            type="range"
            min={0}
            max={1}
            step={0.05}
            value={effects.filmGrain}
            onChange={(e) => onUpdateEffects({ filmGrain: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
      </div>

      {/* 6. Privacy & Quick Controls */}
      <div className="p-3.5 rounded-xl bg-[#0F131C] border border-white/[0.07] space-y-2.5">
        <div className="flex items-center justify-between">
          <div className="flex items-center gap-2">
            <Shield className="w-4 h-4 text-rose-400" />
            <span className="text-xs font-semibold text-white">Privacy &amp; Quick Controls</span>
          </div>
          <span className="text-[10px] font-mono text-slate-400">Ctrl+Shift+B</span>
        </div>
        <div className="grid grid-cols-3 gap-1.5">
          {[
            { id: "off" as const, label: "Live", icon: Activity },
            { id: "freeze" as const, label: "Freeze", icon: PauseCircle },
            { id: "brb" as const, label: "BRB Slate", icon: EyeOff },
          ].map((m) => {
            const Icon = m.icon;
            const active = effects.privacyMode === m.id;
            return (
              <button
                key={m.id}
                onClick={() => onUpdateEffects({ privacyMode: m.id })}
                className={`flex items-center justify-center gap-1 py-1.5 rounded-lg text-[11px] font-medium border transition ${
                  active
                    ? "bg-rose-500/20 border-rose-400/50 text-white"
                    : "bg-white/[0.02] border-white/[0.06] text-slate-300 hover:bg-white/[0.05]"
                }`}
              >
                <Icon className="w-3 h-3" />
                <span>{m.label}</span>
              </button>
            );
          })}
        </div>

        <div className="flex items-center justify-between pt-1">
          <button
            onClick={() => onUpdateEffects({ flipH: !effects.flipH })}
            className={`flex items-center gap-1.5 px-2.5 py-1.5 rounded-lg text-[11px] border ${
              effects.flipH
                ? "bg-sky-500/15 border-sky-400/40 text-sky-300"
                : "bg-white/[0.02] border-white/[0.06] text-slate-300"
            }`}
          >
            <FlipHorizontal className="w-3.5 h-3.5" /> Mirror / Flip H
          </button>

          <label className="flex items-center gap-1.5 text-[11px] text-slate-300 cursor-pointer">
            <input
              type="checkbox"
              checked={effects.perfOverlay}
              onChange={(e) => onUpdateEffects({ perfOverlay: e.target.checked })}
              className="accent-sky-400"
            />
            <span>Perf Overlay</span>
          </label>
        </div>

        <div>
          <div className="flex justify-between text-[11px] text-slate-300 mb-1">
            <span>Auto-Dim When Away (0 = Off)</span>
            <span className="font-mono text-slate-300">{effects.autoPauseAwaySec}s</span>
          </div>
          <input
            type="range"
            min={0}
            max={30}
            step={5}
            value={effects.autoPauseAwaySec}
            onChange={(e) => onUpdateEffects({ autoPauseAwaySec: Number(e.target.value) })}
            className="w-full studio-slider"
          />
        </div>
      </div>
    </div>
  );
};
