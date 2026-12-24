import React, { useState } from "react";
import {
  Camera,
  Sun,
  Focus,
  Palette,
  Sliders,
  Flashlight,
  RotateCw,
  FlipHorizontal,
  FlipVertical,
  Lock,
  Unlock,
  Minus,
  Plus,
} from "lucide-react";
import {
  CameraCapability,
  CameraUiControls,
  TelemetrySnapshot,
  VideoEffectConfig,
} from "../types/samcam";
import { NumericSlider } from "./NumericSlider";

interface CameraControlPanelProps {
  telemetry: TelemetrySnapshot;
  controls: CameraUiControls;
  effects: VideoEffectConfig;
  onUpdateControls: (patch: Partial<CameraUiControls>, cmdPayload?: Record<string, unknown>) => void;
  onSwitchCamera: (cameraId: string) => void;
  onUpdateStreamFormat: (patch: Partial<CameraUiControls>) => void;
  onUpdateEffects: (patch: Partial<VideoEffectConfig>) => void;
}

type PanelTab = "lens" | "exposure" | "color";

const PRESETS: Record<
  CameraUiControls["qualityPreset"],
  { res: string; fps: number; bitrate: number }
> = {
  low: { res: "854x480", fps: 24, bitrate: 2500 },
  balanced: { res: "1280x720", fps: 30, bitrate: 5000 },
  high: { res: "1920x1080", fps: 30, bitrate: 10000 },
  ultra: { res: "1920x1080", fps: 60, bitrate: 18000 },
};

function formatShutterNs(ns: number): string {
  const sec = ns / 1_000_000_000;
  if (sec >= 0.5) return `${sec.toFixed(1)}s`;
  const denom = Math.round(1 / Math.max(1e-6, sec));
  return `1/${denom}s`;
}

export const CameraControlPanel: React.FC<CameraControlPanelProps> = ({
  telemetry,
  controls,
  effects,
  onUpdateControls,
  onSwitchCamera,
  onUpdateStreamFormat,
  onUpdateEffects,
}) => {
  const [tab, setTab] = useState<PanelTab>("lens");
  const activeCap: CameraCapability | undefined =
    telemetry.cameras.find((c) => c.id === telemetry.activeCameraId) ?? telemetry.cameras[0];

  const zoomMin = activeCap?.minZoom ?? 1.0;
  const zoomMax = Math.min(10.0, activeCap?.maxZoom ?? 4.0);

  return (
    <aside className="w-full h-full bg-[#0A0C11] flex flex-col overflow-hidden">
      {/* Segmented Inspector Tabs */}
      <div className="p-2.5 border-b border-white/[0.07] grid grid-cols-3 gap-1 bg-[#0D1017]">
        {[
          { id: "lens" as const, label: "Optics", icon: Camera },
          { id: "exposure" as const, label: "Exposure", icon: Sun },
          { id: "color" as const, label: "Color", icon: Palette },
        ].map((t) => {
          const Icon = t.icon;
          const active = tab === t.id;
          return (
            <button
              key={t.id}
              onClick={() => setTab(t.id)}
              className={`flex items-center justify-center gap-1.5 py-1.5 rounded-lg text-xs font-medium transition ${
                active
                  ? "bg-white/[0.09] text-white border border-white/10"
                  : "text-slate-400 hover:text-slate-200"
              }`}
            >
              <Icon className="w-3.5 h-3.5 text-sky-400" />
              <span>{t.label}</span>
            </button>
          );
        })}
      </div>

      {/* Scrollable Inspector Body */}
      <div className="flex-1 overflow-y-auto p-3.5 space-y-5">
        {tab === "lens" && (
          <>
            {/* Camera / Physical Lens Selector */}
            <section className="space-y-2">
              <div className="flex items-center justify-between">
                <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
                  Camera & Lens
                </span>
                {activeCap && (
                  <span className="text-[10px] font-mono text-sky-400">
                    {activeCap.focalLengthMm.toFixed(1)}mm · {activeCap.facing}
                  </span>
                )}
              </div>

              {telemetry.cameras.length > 0 ? (
                <div className="space-y-1.5">
                  {telemetry.cameras.map((cam) => {
                    const selected = cam.id === telemetry.activeCameraId;
                    return (
                      <button
                        key={cam.id}
                        onClick={() => onSwitchCamera(cam.id)}
                        className={`w-full text-left px-3 py-2 rounded-xl border text-xs transition flex items-center justify-between ${
                          selected
                            ? "bg-sky-500/12 border-sky-400/40 text-white"
                            : "bg-white/[0.02] border-white/[0.06] text-slate-300 hover:bg-white/[0.05]"
                        }`}
                      >
                        <span className="font-medium truncate">{cam.label}</span>
                        <span className="text-[10px] uppercase font-mono text-slate-400 shrink-0 ml-2">
                          {cam.lensType}
                        </span>
                      </button>
                    );
                  })}
                </div>
              ) : (
                <div className="p-3 rounded-xl bg-white/[0.02] border border-white/[0.06] text-[11px] text-slate-400">
                  Connect an Android device to inspect Camera2 hardware lenses.
                </div>
              )}
            </section>

            {/* Video Stream Quality & Resolution */}
            <section className="space-y-3 pt-3 border-t border-white/[0.06]">
              <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400 block">
                Stream Quality
              </span>

              <div className="grid grid-cols-2 gap-1.5">
                {(["low", "balanced", "high", "ultra"] as const).map((preset) => (
                  <button
                    key={preset}
                    onClick={() => {
                      const p = PRESETS[preset];
                      const chosenRes =
                        activeCap && !activeCap.resolutions.includes(p.res)
                          ? activeCap.resolutions[0] ?? p.res
                          : p.res;
                      const chosenFps =
                        activeCap && !activeCap.fpsOptions.includes(p.fps)
                          ? activeCap.fpsOptions[activeCap.fpsOptions.length - 1] ?? 30
                          : p.fps;
                      onUpdateStreamFormat({
                        qualityPreset: preset,
                        resolution: chosenRes,
                        fps: chosenFps,
                        bitrateKbps: p.bitrate,
                      });
                    }}
                    className={`py-1.5 px-2.5 rounded-lg text-[11px] font-medium capitalize border transition ${
                      controls.qualityPreset === preset
                        ? "bg-sky-500/15 border-sky-400/40 text-sky-300"
                        : "bg-white/[0.03] border-white/[0.06] text-slate-400 hover:text-white"
                    }`}
                  >
                    {preset === "low" ? "Low Bandwidth" : `${preset}`}
                  </button>
                ))}
              </div>

              <div className="grid grid-cols-2 gap-2">
                <div>
                  <label className="text-[10px] text-slate-400 block mb-1">Resolution</label>
                  <select
                    value={controls.resolution}
                    disabled={!activeCap}
                    onChange={(e) => onUpdateStreamFormat({ resolution: e.target.value })}
                    className="w-full bg-[#131620] border border-white/10 rounded-lg px-2.5 py-1.5 text-xs text-white outline-none disabled:opacity-40"
                  >
                    {(activeCap?.resolutions ?? ["1920x1080", "1280x720"]).map((r) => (
                      <option key={r} value={r}>
                        {r}
                      </option>
                    ))}
                  </select>
                </div>

                <div>
                  <label className="text-[10px] text-slate-400 block mb-1">Frame Rate</label>
                  <select
                    value={controls.fps}
                    disabled={!activeCap}
                    onChange={(e) => onUpdateStreamFormat({ fps: Number(e.target.value) })}
                    className="w-full bg-[#131620] border border-white/10 rounded-lg px-2.5 py-1.5 text-xs text-white outline-none disabled:opacity-40"
                  >
                    {(activeCap?.fpsOptions ?? [30]).map((f) => (
                      <option key={f} value={f}>
                        {f} FPS
                      </option>
                    ))}
                  </select>
                </div>
              </div>

              <div className="grid grid-cols-2 gap-2 items-center">
                <div>
                  <label className="text-[10px] text-slate-400 block mb-1">Video Codec</label>
                  <div className="flex gap-1">
                    <button
                      onClick={() => onUpdateStreamFormat({ useHevc: false })}
                      className={`flex-1 py-1 rounded-lg text-[11px] font-medium border ${
                        !controls.useHevc
                          ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                          : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                      }`}
                    >
                      H.264
                    </button>
                    {activeCap?.supportsHevc && (
                      <button
                        onClick={() => onUpdateStreamFormat({ useHevc: true })}
                        className={`flex-1 py-1 rounded-lg text-[11px] font-medium border ${
                          controls.useHevc
                            ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                            : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                        }`}
                      >
                        HEVC
                      </button>
                    )}
                  </div>
                </div>

                <div>
                  <NumericSlider
                    label="Bitrate"
                    value={Number((controls.bitrateKbps / 1000).toFixed(1))}
                    min={1.5}
                    max={25}
                    step={0.5}
                    decimals={1}
                    unit="Mbps"
                    onChange={(mbps) => onUpdateStreamFormat({ bitrateKbps: Math.round(mbps * 1000) })}
                  />
                </div>
              </div>
            </section>

            {/* Zoom Controls */}
            <section className="space-y-2.5 pt-3 border-t border-white/[0.06]">
              <div className="flex items-center justify-between gap-2">
                <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
                  Optical / Digital Zoom
                </span>
                <div className="flex items-center gap-1">
                  <input
                    type="number"
                    min={zoomMin}
                    max={zoomMax}
                    step={0.05}
                    disabled={!telemetry.connected}
                    value={Number(controls.zoom.toFixed(2))}
                    onChange={(e) => {
                      const v = parseFloat(e.target.value);
                      if (Number.isFinite(v)) {
                        const z = Math.max(zoomMin, Math.min(zoomMax, Number(v.toFixed(2))));
                        onUpdateControls({ zoom: z }, { cmd: "set_zoom", zoom: z });
                      }
                    }}
                    className="w-16 px-1.5 py-0.5 rounded bg-black/50 border border-white/15 text-right font-mono text-xs text-sky-300 focus:outline-none focus:border-sky-400 disabled:opacity-40"
                  />
                  <span className="text-xs font-mono text-slate-400">×</span>
                </div>
              </div>

              <div className="flex items-center gap-2">
                <button
                  disabled={!telemetry.connected}
                  onClick={() => {
                    const z = Math.max(zoomMin, Number((controls.zoom - 0.1).toFixed(2)));
                    onUpdateControls({ zoom: z }, { cmd: "set_zoom", zoom: z });
                  }}
                  className="p-1.5 rounded-lg bg-white/[0.04] hover:bg-white/[0.09] border border-white/[0.07] disabled:opacity-40"
                >
                  <Minus className="w-3.5 h-3.5" />
                </button>
                <input
                  type="range"
                  disabled={!telemetry.connected}
                  min={zoomMin}
                  max={zoomMax}
                  step={0.05}
                  value={controls.zoom}
                  onChange={(e) => {
                    const z = Number(e.target.value);
                    onUpdateControls({ zoom: z }, { cmd: "set_zoom", zoom: z });
                  }}
                  className="flex-1 studio-slider"
                />
                <button
                  disabled={!telemetry.connected}
                  onClick={() => {
                    const z = Math.min(zoomMax, Number((controls.zoom + 0.1).toFixed(2)));
                    onUpdateControls({ zoom: z }, { cmd: "set_zoom", zoom: z });
                  }}
                  className="p-1.5 rounded-lg bg-white/[0.04] hover:bg-white/[0.09] border border-white/[0.07] disabled:opacity-40"
                >
                  <Plus className="w-3.5 h-3.5" />
                </button>
              </div>

              <div className="flex gap-1.5">
                {[0.6, 1.0, 1.5, 2.0, 3.0]
                  .filter((p) => p >= zoomMin - 0.01 && p <= zoomMax)
                  .map((p) => (
                    <button
                      key={p}
                      disabled={!telemetry.connected}
                      onClick={() => onUpdateControls({ zoom: p }, { cmd: "set_zoom", zoom: p })}
                      className={`flex-1 py-1 rounded-lg text-[11px] font-mono border transition ${
                        Math.abs(controls.zoom - p) < 0.05
                          ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                          : "bg-white/[0.03] border-white/[0.06] text-slate-400 hover:text-white"
                      }`}
                    >
                      {p}×
                    </button>
                  ))}
              </div>
            </section>

            {/* Hardware Features & Orientation */}
            <section className="space-y-2.5 pt-3 border-t border-white/[0.06]">
              <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400 block">
                Hardware & Orientation
              </span>

              <div className="grid grid-cols-2 gap-1.5">
                {activeCap?.supportsTorch && (
                  <button
                    onClick={() => {
                      const next = !controls.torch;
                      onUpdateControls(
                        { torch: next },
                        {
                          cmd: "set_extras",
                          torch: next,
                          hdr: controls.hdr,
                          stabilization: controls.stabilization,
                          faceDetect: controls.faceDetect,
                        }
                      );
                    }}
                    className={`flex items-center justify-center gap-1.5 py-2 rounded-xl text-xs border transition ${
                      controls.torch
                        ? "bg-amber-500/20 border-amber-400/40 text-amber-300"
                        : "bg-white/[0.03] border-white/[0.06] text-slate-300"
                    }`}
                  >
                    <Flashlight className="w-3.5 h-3.5" />
                    <span>Torch</span>
                  </button>
                )}

                {activeCap?.supportsHdr && (
                  <button
                    onClick={() => {
                      const next = !controls.hdr;
                      onUpdateControls(
                        { hdr: next },
                        {
                          cmd: "set_extras",
                          torch: controls.torch,
                          hdr: next,
                          stabilization: controls.stabilization,
                          faceDetect: controls.faceDetect,
                        }
                      );
                    }}
                    className={`py-2 rounded-xl text-xs font-medium border transition ${
                      controls.hdr
                        ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                        : "bg-white/[0.03] border-white/[0.06] text-slate-300"
                    }`}
                  >
                    HDR Mode
                  </button>
                )}
              </div>

              {(activeCap?.supportsOis || activeCap?.supportsEis) && (
                <div>
                  <label className="text-[10px] text-slate-400 block mb-1">Stabilization</label>
                  <div className="flex gap-1">
                    {["off", ...(activeCap.supportsOis ? ["ois"] : []), ...(activeCap.supportsEis ? ["eis"] : [])].map(
                      (m) => (
                        <button
                          key={m}
                          onClick={() =>
                            onUpdateControls(
                              { stabilization: m as CameraUiControls["stabilization"] },
                              {
                                cmd: "set_extras",
                                torch: controls.torch,
                                hdr: controls.hdr,
                                stabilization: m,
                                faceDetect: controls.faceDetect,
                              }
                            )
                          }
                          className={`flex-1 py-1.5 rounded-lg text-[11px] uppercase font-medium border ${
                            controls.stabilization === m
                              ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                              : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                          }`}
                        >
                          {m}
                        </button>
                      )
                    )}
                  </div>
                </div>
              )}

              <div className="grid grid-cols-4 gap-1.5 pt-1">
                <button
                  onClick={() => onUpdateEffects({ flipH: !effects.flipH })}
                  className={`py-2 rounded-xl border flex flex-col items-center gap-0.5 text-[10px] ${
                    effects.flipH
                      ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                      : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                  }`}
                >
                  <FlipHorizontal className="w-3.5 h-3.5" />
                  <span>Flip H</span>
                </button>
                <button
                  onClick={() => onUpdateEffects({ flipV: !effects.flipV })}
                  className={`py-2 rounded-xl border flex flex-col items-center gap-0.5 text-[10px] ${
                    effects.flipV
                      ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                      : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                  }`}
                >
                  <FlipVertical className="w-3.5 h-3.5" />
                  <span>Flip V</span>
                </button>
                <button
                  onClick={() => onUpdateEffects({ mirrorPreview: !effects.mirrorPreview })}
                  className={`py-2 rounded-xl border flex flex-col items-center gap-0.5 text-[10px] ${
                    effects.mirrorPreview
                      ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                      : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                  }`}
                >
                  <Sliders className="w-3.5 h-3.5" />
                  <span>Mirror</span>
                </button>
                <button
                  onClick={() => onUpdateEffects({ rotateDeg: (effects.rotateDeg + 90) % 360 })}
                  className="py-2 rounded-xl border bg-white/[0.03] border-white/[0.06] text-slate-300 hover:text-white flex flex-col items-center gap-0.5 text-[10px]"
                >
                  <RotateCw className="w-3.5 h-3.5" />
                  <span>{effects.rotateDeg}°</span>
                </button>
              </div>
            </section>
          </>
        )}

        {tab === "exposure" && (
          <>
            {/* Exposure */}
            <section className="space-y-3">
              <div className="flex items-center justify-between">
                <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
                  Exposure Control
                </span>
                {activeCap?.supportsAeLock && (
                  <button
                    onClick={() => {
                      const next = !controls.aeLock;
                      onUpdateControls(
                        { aeLock: next },
                        {
                          cmd: "set_exposure",
                          aeMode: controls.aeMode,
                          aeLock: next,
                          evIndex: controls.evIndex,
                          iso: controls.iso,
                          shutterNs: controls.shutterNs,
                        }
                      );
                    }}
                    className={`flex items-center gap-1 px-2 py-0.5 rounded text-[10px] font-medium border ${
                      controls.aeLock
                        ? "bg-amber-500/20 border-amber-400/40 text-amber-300"
                        : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                    }`}
                  >
                    {controls.aeLock ? <Lock className="w-3 h-3" /> : <Unlock className="w-3 h-3" />}
                    <span>AE Lock</span>
                  </button>
                )}
              </div>

              <div className="flex gap-1.5">
                <button
                  onClick={() =>
                    onUpdateControls(
                      { aeMode: "auto" },
                      {
                        cmd: "set_exposure",
                        aeMode: "auto",
                        aeLock: controls.aeLock,
                        evIndex: controls.evIndex,
                        iso: controls.iso,
                        shutterNs: controls.shutterNs,
                      }
                    )
                  }
                  className={`flex-1 py-1.5 rounded-lg text-xs font-medium border ${
                    controls.aeMode === "auto"
                      ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                      : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                  }`}
                >
                  Auto Exposure
                </button>
                {activeCap?.supportsManualExposure && (
                  <button
                    onClick={() =>
                      onUpdateControls(
                        { aeMode: "manual" },
                        {
                          cmd: "set_exposure",
                          aeMode: "manual",
                          aeLock: controls.aeLock,
                          evIndex: controls.evIndex,
                          iso: controls.iso,
                          shutterNs: controls.shutterNs,
                        }
                      )
                    }
                    className={`flex-1 py-1.5 rounded-lg text-xs font-medium border ${
                      controls.aeMode === "manual"
                        ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                        : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                    }`}
                  >
                    Manual
                  </button>
                )}
              </div>

              {controls.aeMode === "auto" && activeCap?.supportsExposureComp && (
                <div>
                  <div className="flex justify-between text-[11px] text-slate-300 mb-1">
                    <span>EV Compensation</span>
                    <span className="font-mono text-sky-300">
                      {(controls.evIndex * (activeCap.evStep || 0.1)).toFixed(1)} EV
                    </span>
                  </div>
                  <input
                    type="range"
                    min={activeCap.evMin}
                    max={activeCap.evMax}
                    step={1}
                    value={controls.evIndex}
                    onChange={(e) => {
                      const ev = Number(e.target.value);
                      onUpdateControls(
                        { evIndex: ev },
                        {
                          cmd: "set_exposure",
                          aeMode: "auto",
                          aeLock: controls.aeLock,
                          evIndex: ev,
                          iso: controls.iso,
                          shutterNs: controls.shutterNs,
                        }
                      );
                    }}
                    className="w-full studio-slider"
                  />
                </div>
              )}

              {controls.aeMode === "manual" && activeCap?.supportsManualExposure && (
                <div className="space-y-3">
                  <div>
                    <div className="flex justify-between text-[11px] text-slate-300 mb-1">
                      <span>ISO Sensitivity</span>
                      <span className="font-mono text-sky-300">{controls.iso}</span>
                    </div>
                    <input
                      type="range"
                      min={activeCap.isoMin}
                      max={Math.min(6400, activeCap.isoMax)}
                      step={25}
                      value={controls.iso}
                      onChange={(e) => {
                        const iso = Number(e.target.value);
                        onUpdateControls(
                          { iso },
                          {
                            cmd: "set_exposure",
                            aeMode: "manual",
                            aeLock: controls.aeLock,
                            evIndex: controls.evIndex,
                            iso,
                            shutterNs: controls.shutterNs,
                          }
                        );
                      }}
                      className="w-full studio-slider"
                    />
                  </div>

                  <div>
                    <div className="flex justify-between text-[11px] text-slate-300 mb-1">
                      <span>Shutter Speed</span>
                      <span className="font-mono text-sky-300">{formatShutterNs(controls.shutterNs)}</span>
                    </div>
                    <input
                      type="range"
                      min={Math.max(125_000, activeCap.shutterMinNs)}
                      max={Math.min(100_000_000, activeCap.shutterMaxNs)}
                      step={250_000}
                      value={controls.shutterNs}
                      onChange={(e) => {
                        const shutterNs = Number(e.target.value);
                        onUpdateControls(
                          { shutterNs },
                          {
                            cmd: "set_exposure",
                            aeMode: "manual",
                            aeLock: controls.aeLock,
                            evIndex: controls.evIndex,
                            iso: controls.iso,
                            shutterNs,
                          }
                        );
                      }}
                      className="w-full studio-slider"
                    />
                  </div>
                </div>
              )}
            </section>

            {/* Focus Control */}
            <section className="space-y-3 pt-3 border-t border-white/[0.06]">
              <div className="flex items-center justify-between">
                <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
                  Focus System
                </span>
                <span className="text-[10px] text-slate-500">Click preview to focus</span>
              </div>

              <div className="flex gap-1.5">
                {[
                  ...(activeCap?.supportsContinuousFocus ?? true ? [{ id: "continuous", label: "CAF" }] : []),
                  ...(activeCap?.supportsAutoFocus ?? true ? [{ id: "auto", label: "Single AF" }] : []),
                  ...(activeCap?.supportsManualFocus ? [{ id: "manual", label: "Manual" }] : []),
                ].map((m) => (
                  <button
                    key={m.id}
                    onClick={() =>
                      onUpdateControls(
                        { afMode: m.id as CameraUiControls["afMode"] },
                        { cmd: "set_focus", afMode: m.id, focusDistance: controls.focusDistance }
                      )
                    }
                    className={`flex-1 py-1.5 rounded-lg text-xs font-medium border ${
                      controls.afMode === m.id
                        ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                        : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                    }`}
                  >
                    {m.label}
                  </button>
                ))}
              </div>

              {controls.afMode === "manual" && activeCap?.supportsManualFocus && (
                <div>
                  <div className="flex justify-between text-[11px] text-slate-300 mb-1">
                    <span>Focus Distance (Diopters)</span>
                    <span className="font-mono text-sky-300">{controls.focusDistance.toFixed(2)}</span>
                  </div>
                  <input
                    type="range"
                    min={0}
                    max={activeCap.minFocusDistance}
                    step={0.05}
                    value={controls.focusDistance}
                    onChange={(e) => {
                      const fd = Number(e.target.value);
                      onUpdateControls(
                        { focusDistance: fd },
                        { cmd: "set_focus", afMode: "manual", focusDistance: fd }
                      );
                    }}
                    className="w-full studio-slider"
                  />
                </div>
              )}

              <button
                onClick={() => onUpdateControls({ focusPeaking: !controls.focusPeaking })}
                className={`w-full py-2 rounded-xl text-xs font-medium border flex items-center justify-center gap-1.5 ${
                  controls.focusPeaking
                    ? "bg-emerald-500/20 border-emerald-400/40 text-emerald-300"
                    : "bg-white/[0.03] border-white/[0.06] text-slate-300"
                }`}
              >
                <Focus className="w-3.5 h-3.5" />
                <span>Focus Peaking Assist</span>
              </button>
            </section>
          </>
        )}

        {tab === "color" && (
          <>
            {/* White Balance */}
            <section className="space-y-3">
              <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400 block">
                White Balance
              </span>
              <div className="grid grid-cols-3 gap-1.5">
                {[...(activeCap?.wbModes ?? ["auto"]), ...(activeCap?.supportsManualWb ? ["manual"] : [])].map(
                  (wb) => (
                    <button
                      key={wb}
                      onClick={() =>
                        onUpdateControls(
                          { wbMode: wb },
                          {
                            cmd: "set_white_balance",
                            wbMode: wb,
                            kelvin: controls.wbKelvin,
                            tint: controls.wbTint,
                          }
                        )
                      }
                      className={`py-1.5 rounded-lg text-[11px] capitalize font-medium border ${
                        controls.wbMode === wb
                          ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
                          : "bg-white/[0.03] border-white/[0.06] text-slate-400"
                      }`}
                    >
                      {wb}
                    </button>
                  )
                )}
              </div>

              {controls.wbMode === "manual" && activeCap?.supportsManualWb && (
                <div className="space-y-2.5">
                  <div>
                    <div className="flex justify-between text-[11px] text-slate-300 mb-1">
                      <span>Hardware Kelvin</span>
                      <span className="font-mono text-sky-300">{controls.wbKelvin}K</span>
                    </div>
                    <input
                      type="range"
                      min={2400}
                      max={8500}
                      step={100}
                      value={controls.wbKelvin}
                      onChange={(e) => {
                        const kelvin = Number(e.target.value);
                        onUpdateControls(
                          { wbKelvin: kelvin },
                          { cmd: "set_white_balance", wbMode: "manual", kelvin, tint: controls.wbTint }
                        );
                      }}
                      className="w-full studio-slider"
                    />
                  </div>
                </div>
              )}
            </section>

            {/* Studio Color Grading Adjustments (GPU/Native Pipeline) */}
            <section className="space-y-3 pt-3 border-t border-white/[0.06]">
              <div className="flex items-center justify-between">
                <span className="text-[11px] font-semibold uppercase tracking-wider text-slate-400">
                  Image Grading
                </span>
                <button
                  onClick={() =>
                    onUpdateEffects({
                      brightness: 0,
                      contrast: 1,
                      saturation: 1,
                      gamma: 1,
                      temperature: 0,
                      tint: 0,
                    })
                  }
                  className="text-[10px] text-sky-400 hover:underline"
                >
                  Reset
                </button>
              </div>

              {[
                { key: "brightness" as const, label: "Brightness", min: -0.5, max: 0.5, step: 0.02 },
                { key: "contrast" as const, label: "Contrast", min: 0.5, max: 1.8, step: 0.02 },
                { key: "saturation" as const, label: "Saturation", min: 0.0, max: 2.0, step: 0.02 },
                { key: "gamma" as const, label: "Gamma", min: 0.6, max: 1.6, step: 0.02 },
                { key: "temperature" as const, label: "Temperature", min: -1.0, max: 1.0, step: 0.04 },
                { key: "tint" as const, label: "Tint", min: -1.0, max: 1.0, step: 0.04 },
              ].map((s) => (
                <div key={s.key}>
                  <div className="flex justify-between text-[11px] text-slate-300 mb-1">
                    <span>{s.label}</span>
                    <span className="font-mono text-slate-400">{effects[s.key].toFixed(2)}</span>
                  </div>
                  <input
                    type="range"
                    min={s.min}
                    max={s.max}
                    step={s.step}
                    value={effects[s.key]}
                    onChange={(e) => onUpdateEffects({ [s.key]: Number(e.target.value) })}
                    className="w-full studio-slider"
                  />
                </div>
              ))}
            </section>
          </>
        )}
      </div>
    </aside>
  );
};
