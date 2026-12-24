import React, { useRef, useState } from "react";
import {
  Grid3X3,
  Maximize2,
  Minimize2,
  Focus,
  ShieldCheck,
  Smartphone,
  Usb,
  Wifi,
  AlertTriangle,
  ScanFace,
  Crosshair,
} from "lucide-react";
import { DiscoveredDevice, StreamOverlayConfig, TelemetrySnapshot, VideoEffectConfig } from "../types/samcam";
import { usePreviewSocket } from "../hooks/usePreviewSocket";

interface PreviewCanvasProps {
  telemetry: TelemetrySnapshot;
  effects: VideoEffectConfig;
  overlays: StreamOverlayConfig;
  audioEnabled: boolean;
  devices: DiscoveredDevice[];
  focusPeaking: boolean;
  onUpdateOverlays: (patch: Partial<StreamOverlayConfig>) => void;
  onToggleFocusPeaking: () => void;
  onTapToFocus: (nx: number, ny: number) => void;
  onMirrorTouch?: (nx: number, ny: number, act: "down" | "move" | "up") => void;
  onConnectDevice: (deviceId: string) => void;
  onZoomWheel: (delta: number) => void;
}

type AspectMode = "fit" | "16:9" | "4:3" | "9:16" | "1:1";

export const PreviewCanvas: React.FC<PreviewCanvasProps> = ({
  telemetry,
  effects,
  overlays,
  audioEnabled,
  devices,
  focusPeaking,
  onUpdateOverlays,
  onToggleFocusPeaking,
  onTapToFocus,
  onMirrorTouch,
  onConnectDevice,
  onZoomWheel,
}) => {
  const containerRef = useRef<HTMLDivElement>(null);
  const canvasRef = useRef<HTMLCanvasElement>(null);
  const [aspect, setAspect] = useState<AspectMode>("fit");
  const [isFullscreen, setIsFullscreen] = useState(false);
  const [focusReticle, setFocusReticle] = useState<{ x: number; y: number } | null>(null);

  const { hasFrames, frameSize } = usePreviewSocket(
    telemetry.previewWsPort,
    canvasRef,
    focusPeaking
  );

  const toggleFullscreen = async () => {
    if (!containerRef.current) return;
    if (!document.fullscreenElement) {
      await containerRef.current.requestFullscreen();
      setIsFullscreen(true);
    } else {
      await document.exitFullscreen();
      setIsFullscreen(false);
    }
  };

  const handleCanvasClick = (e: React.MouseEvent<HTMLCanvasElement>) => {
    if (!telemetry.streaming || !canvasRef.current) return;
    const rect = canvasRef.current.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    const nx = Math.max(0, Math.min(1, (e.clientX - rect.left) / rect.width));
    const ny = Math.max(0, Math.min(1, (e.clientY - rect.top) / rect.height));
    setFocusReticle({ x: nx * 100, y: ny * 100 });
    onTapToFocus(nx, ny);
    setTimeout(() => setFocusReticle(null), 1100);
  };

  const aspectClass =
    aspect === "16:9"
      ? "aspect-video max-h-full max-w-full"
      : aspect === "4:3"
      ? "aspect-[4/3] max-h-full max-w-full"
      : aspect === "9:16"
      ? "aspect-[9/16] max-h-full"
      : aspect === "1:1"
      ? "aspect-square max-h-full"
      : "max-h-full max-w-full";

  const showLiveFeed = telemetry.connected && telemetry.streaming && hasFrames;

  return (
    <div
      ref={containerRef}
      className="flex-1 flex flex-col bg-[#07080B] relative overflow-hidden p-3"
    >
      {/* Top Preview Toolbar */}
      <div className="flex items-center justify-between mb-2.5 px-1">
        <div className="flex items-center gap-1.5">
          {(["fit", "16:9", "4:3", "9:16", "1:1"] as AspectMode[]).map((m) => (
            <button
              key={m}
              onClick={() => setAspect(m)}
              className={`px-2 py-1 rounded-lg text-[11px] font-medium uppercase transition ${
                aspect === m
                  ? "bg-sky-500/20 text-sky-300 border border-sky-400/40"
                  : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border border-white/[0.06]"
              }`}
            >
              {m}
            </button>
          ))}
        </div>

        <div className="flex items-center gap-1.5">
          <button
            onClick={() => onUpdateOverlays({ showGrid: !overlays.showGrid })}
            className={`flex items-center gap-1 px-2.5 py-1 rounded-lg text-[11px] font-medium border transition ${
              overlays.showGrid
                ? "bg-sky-500/20 text-sky-300 border-sky-400/40"
                : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border-white/[0.06]"
            }`}
            title="Rule of Thirds Grid"
          >
            <Grid3X3 className="w-3.5 h-3.5" />
            <span className="hidden sm:inline">Grid</span>
          </button>

          <button
            onClick={() => onUpdateOverlays({ showVertical9x16: !overlays.showVertical9x16 })}
            className={`flex items-center gap-1 px-2.5 py-1 rounded-lg text-[11px] font-medium border transition ${
              overlays.showVertical9x16
                ? "bg-fuchsia-500/20 text-fuchsia-300 border-fuchsia-400/40"
                : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border-white/[0.06]"
            }`}
            title="9:16 Reels / Shorts Crop Guide"
          >
            <Smartphone className="w-3.5 h-3.5" />
            <span className="hidden sm:inline">9:16</span>
          </button>

          <button
            onClick={() => onUpdateOverlays({ showCrosshair: !overlays.showCrosshair })}
            className={`flex items-center gap-1 px-2 py-1 rounded-lg text-[11px] font-medium border transition ${
              overlays.showCrosshair
                ? "bg-sky-500/20 text-sky-300 border-sky-400/40"
                : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border-white/[0.06]"
            }`}
            title="Center Crosshair"
          >
            <Crosshair className="w-3.5 h-3.5" />
          </button>

          <button
            onClick={() => onUpdateOverlays({ showSafeGuides: !overlays.showSafeGuides })}
            className={`flex items-center gap-1 px-2.5 py-1 rounded-lg text-[11px] font-medium border transition ${
              overlays.showSafeGuides
                ? "bg-sky-500/20 text-sky-300 border-sky-400/40"
                : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border-white/[0.06]"
            }`}
            title="Action & Title Safe Guides"
          >
            <ShieldCheck className="w-3.5 h-3.5" />
            <span className="hidden sm:inline">Safe Area</span>
          </button>

          <button
            onClick={onToggleFocusPeaking}
            className={`flex items-center gap-1 px-2.5 py-1 rounded-lg text-[11px] font-medium border transition ${
              focusPeaking
                ? "bg-emerald-500/20 text-emerald-300 border-emerald-400/40"
                : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border-white/[0.06]"
            }`}
            title="Focus Peaking Overlay"
          >
            <Focus className="w-3.5 h-3.5" />
            <span className="hidden sm:inline">Peaking</span>
          </button>

          <button
            onClick={() => onUpdateOverlays({ showFaceBox: !overlays.showFaceBox })}
            className={`flex items-center gap-1 px-2 py-1 rounded-lg text-[11px] font-medium border transition ${
              overlays.showFaceBox
                ? "bg-sky-500/20 text-sky-300 border-sky-400/40"
                : "text-slate-400 hover:text-slate-200 bg-white/[0.03] border-white/[0.06]"
            }`}
            title="Face Tracking Overlay"
          >
            <ScanFace className="w-3.5 h-3.5" />
          </button>

          <button
            onClick={toggleFullscreen}
            className="p-1.5 rounded-lg text-slate-400 hover:text-white bg-white/[0.03] border border-white/[0.06] transition"
            title="Fullscreen Preview"
          >
            {isFullscreen ? <Minimize2 className="w-3.5 h-3.5" /> : <Maximize2 className="w-3.5 h-3.5" />}
          </button>
        </div>
      </div>

      {/* Center Stage Monitor */}
      <div className="flex-1 rounded-2xl bg-[#0B0D13] border border-white/[0.07] relative flex items-center justify-center overflow-hidden shadow-2xl">
        {/* Live Video Canvas */}
        <div
          className={`relative flex items-center justify-center overflow-hidden ${aspectClass} ${
            effects.bgMode === "transparent" ? "checkerboard-bg" : ""
          } ${showLiveFeed ? "block" : "hidden"}`}
          onWheel={(e) => {
            if (telemetry.streaming) {
              onZoomWheel(e.deltaY < 0 ? 0.1 : -0.1);
            }
          }}
        >
          <canvas
            ref={canvasRef}
            onClick={(e) => {
              if (telemetry.accessMode !== "screen_mirror") {
                handleCanvasClick(e);
              }
            }}
            onMouseDown={(e) => {
              if (telemetry.accessMode === "screen_mirror" && onMirrorTouch && canvasRef.current) {
                const r = canvasRef.current.getBoundingClientRect();
                const nx = Math.max(0, Math.min(1, (e.clientX - r.left) / Math.max(1, r.width)));
                const ny = Math.max(0, Math.min(1, (e.clientY - r.top) / Math.max(1, r.height)));
                onMirrorTouch(nx, ny, "down");
              }
            }}
            onMouseMove={(e) => {
              if (telemetry.accessMode === "screen_mirror" && e.buttons === 1 && onMirrorTouch && canvasRef.current) {
                const r = canvasRef.current.getBoundingClientRect();
                const nx = Math.max(0, Math.min(1, (e.clientX - r.left) / Math.max(1, r.width)));
                const ny = Math.max(0, Math.min(1, (e.clientY - r.top) / Math.max(1, r.height)));
                onMirrorTouch(nx, ny, "move");
              }
            }}
            onMouseUp={(e) => {
              if (telemetry.accessMode === "screen_mirror" && onMirrorTouch && canvasRef.current) {
                const r = canvasRef.current.getBoundingClientRect();
                const nx = Math.max(0, Math.min(1, (e.clientX - r.left) / Math.max(1, r.width)));
                const ny = Math.max(0, Math.min(1, (e.clientY - r.top) / Math.max(1, r.height)));
                onMirrorTouch(nx, ny, "up");
              }
            }}
            className={`max-w-full max-h-full object-contain block ${
              telemetry.accessMode === "screen_mirror" ? "cursor-pointer" : "cursor-crosshair"
            }`}
          />

          {/* Rule of Thirds Grid Overlay */}
          {overlays.showGrid && (
            <div className="absolute inset-0 pointer-events-none" style={{ opacity: overlays.guideOpacity }}>
              <div className="absolute left-1/3 top-0 bottom-0 w-px bg-white/60" />
              <div className="absolute left-2/3 top-0 bottom-0 w-px bg-white/60" />
              <div className="absolute top-1/3 left-0 right-0 h-px bg-white/60" />
              <div className="absolute top-2/3 left-0 right-0 h-px bg-white/60" />
            </div>
          )}

          {/* 9:16 Vertical Reels/Shorts Crop Guide */}
          {overlays.showVertical9x16 && (
            <div className="absolute inset-0 pointer-events-none flex items-center justify-center" style={{ opacity: overlays.guideOpacity }}>
              <div className="h-full aspect-[9/16] border-2 border-dashed border-fuchsia-400/80 shadow-[0_0_0_9999px_rgba(0,0,0,0.45)] relative">
                <span className="absolute top-2 left-2 px-1.5 py-0.5 rounded bg-fuchsia-500/80 text-[9px] font-mono text-white">
                  9:16 SHORTS
                </span>
              </div>
            </div>
          )}

          {/* Center Crosshair */}
          {overlays.showCrosshair && (
            <div className="absolute inset-0 pointer-events-none flex items-center justify-center" style={{ opacity: overlays.guideOpacity }}>
              <div className="w-6 h-px bg-sky-400" />
              <div className="h-6 w-px bg-sky-400 absolute" />
              <div className="w-2 h-2 rounded-full border border-sky-400 absolute" />
            </div>
          )}

          {/* Broadcast Safe-Area Guides */}
          {overlays.showSafeGuides && (
            <div className="absolute inset-0 pointer-events-none" style={{ opacity: overlays.guideOpacity }}>
              <div className="absolute inset-[5%] border border-dashed border-amber-400/70 rounded-sm" />
              <div className="absolute inset-[10%] border border-dashed border-sky-400/70 rounded-sm" />
            </div>
          )}

          {/* AI Face Detection Overlay */}
          {overlays.showFaceBox && telemetry.faceDetected && (
            <div
              className="absolute pointer-events-none border border-sky-400/80 rounded-md shadow-[0_0_12px_rgba(56,189,248,0.4)] transition-all duration-75"
              style={{
                left: `${telemetry.faceBox[0] * 100}%`,
                top: `${telemetry.faceBox[1] * 100}%`,
                width: `${telemetry.faceBox[2] * 100}%`,
                height: `${telemetry.faceBox[3] * 100}%`,
              }}
            >
              <span className="absolute -top-4 left-0 text-[9px] font-mono bg-sky-500 text-slate-950 px-1 rounded">
                SUBJECT
              </span>
            </div>
          )}

          {/* Tap-to-Focus Reticle */}
          {focusReticle && (
            <div
              className="absolute w-12 h-12 -ml-6 -mt-6 rounded-lg border-2 border-amber-400 pointer-events-none animate-ping"
              style={{ left: `${focusReticle.x}%`, top: `${focusReticle.y}%` }}
            />
          )}

          {/* Top-Left Compact Floating Status Badge */}
          {overlays.showCornerStatus && (
            <div className="absolute top-3 left-3 flex items-center gap-2 px-2.5 py-1 rounded-lg bg-black/70 backdrop-blur-md border border-white/10 text-[10px] font-mono text-slate-200 pointer-events-none">
            <span>{telemetry.inWidth > 0 ? `${telemetry.inWidth}×${telemetry.inHeight}` : "—"} · {telemetry.fps ? `${telemetry.fps.toFixed(0)} FPS` : "—"}</span>
            <span className="text-white/25">|</span>
            <span className={effects.autoFrameEnabled ? "text-emerald-400" : "text-slate-400"}>
              {effects.autoFrameEnabled ? "AI TRACK ON" : "AI TRACK OFF"}
            </span>
            <span className="text-white/25">|</span>
            <span className={audioEnabled ? "text-sky-400" : "text-amber-300"}>
              {audioEnabled ? "MIC ON" : "MIC OFF"}
            </span>
          </div>
          )}

          {/* Top-Right Toggleable Live Performance Overlay */}
          {effects.perfOverlay && (
            <div className="absolute top-3 right-3 flex items-center gap-2.5 px-2.5 py-1 rounded-lg bg-black/75 backdrop-blur-md border border-sky-400/25 text-[10px] font-mono text-slate-200 pointer-events-none">
              <span className="text-sky-300">{telemetry.fps.toFixed(1)} FPS</span>
              <span className="text-white/25">·</span>
              <span className="text-amber-300">{telemetry.latencyMs.toFixed(0)} ms</span>
              <span className="text-white/25">·</span>
              <span className="text-emerald-300">GPU {(telemetry.gpuUtilPct ?? 0).toFixed(0)}%</span>
            </div>
          )}

          {/* Bottom-Left Overlay Diagnostics Pill */}
          <div className="absolute bottom-3 left-3 flex items-center gap-2 px-2.5 py-1 rounded-lg bg-black/65 backdrop-blur-md border border-white/10 text-[10px] font-mono text-slate-300 pointer-events-none">
            <span className="text-sky-300">{telemetry.decoderName || "Decoder"}</span>
            {effects.bgMode !== "off" && (
              <>
                <span className="text-white/25">·</span>
                <span className="text-emerald-300">
                  AI {telemetry.aiProvider} ({telemetry.aiMs.toFixed(1)}ms)
                </span>
              </>
            )}
            {frameSize.w > 0 && (
              <>
                <span className="text-white/25">·</span>
                <span>Preview {frameSize.w}×{frameSize.h}</span>
              </>
            )}
          </div>
        </div>

        {/* Standby Viewfinder (Honest state when disconnected/idle — zero fake camera feed!) */}
        {!showLiveFeed && (
          <div className="max-w-lg w-full px-6 py-8 text-center space-y-5">
            <div className="w-16 h-16 mx-auto rounded-2xl bg-white/[0.03] border border-white/[0.08] flex items-center justify-center">
              <Smartphone className="w-8 h-8 text-sky-400" />
            </div>
            <div>
              <h2 className="text-lg font-semibold text-white">
                {telemetry.connected
                  ? "Connected — Waiting for Video Frames"
                  : "Connect Your Android Camera"}
              </h2>
              <p className="text-xs text-slate-400 mt-1.5 leading-relaxed">
                {telemetry.connected
                  ? "Press Start Stream in the bottom bar or switch camera lens to begin streaming."
                  : "Plug in your Android phone via USB (with USB Debugging enabled) — zero phone app needed."}
              </p>
            </div>

            {devices.length > 0 ? (
              <div className="space-y-2 text-left">
                <div className="text-[11px] font-semibold uppercase tracking-wider text-slate-400 px-1">
                  Detected Android Devices (App-Free ADB)
                </div>
                {devices.map((d) => (
                  <div
                    key={d.id}
                    className="flex items-center justify-between p-3 rounded-xl bg-white/[0.03] border border-white/[0.08]"
                  >
                    <div className="flex items-center gap-3 min-w-0">
                      {d.transportKind === "usb" ? (
                        <Usb className="w-4 h-4 text-sky-400 shrink-0" />
                      ) : (
                        <Wifi className="w-4 h-4 text-violet-400 shrink-0" />
                      )}
                      <div className="min-w-0">
                        <div className="text-sm font-medium text-white truncate flex items-center gap-2">
                          <span>{d.name}</span>
                          {d.androidVersion && d.androidVersion !== "Unknown" && (
                            <span className="text-[10px] px-1.5 py-0.5 rounded bg-white/[0.06] text-slate-300">
                              Android {d.androidVersion}
                            </span>
                          )}
                        </div>
                        <div className="text-[11px] text-slate-400">
                          {d.usbStatus === "unauthorized"
                            ? "USB Debugging Authorization Pending — Tap Allow on Phone"
                            : d.usbStatus !== "ready"
                            ? `Device Status: ${d.usbStatus}`
                            : d.accessMode === "direct_camera"
                            ? `${d.transportKind === "usb" ? "USB" : "Wireless ADB"} · Direct Camera2 (App-Free)`
                            : d.accessMode === "screen_mirror"
                            ? `${d.transportKind === "usb" ? "USB" : "Wireless ADB"} · Screen Mirror Fallback`
                            : "ADB Ready"}
                        </div>
                      </div>
                    </div>

                    {d.usbStatus === "unauthorized" ? (
                      <span className="flex items-center gap-1 text-[11px] text-amber-300 font-medium px-2.5 py-1 bg-amber-500/10 rounded-lg border border-amber-500/25">
                        <AlertTriangle className="w-3.5 h-3.5" /> Authorize Phone
                      </span>
                    ) : d.usbStatus !== "ready" ? (
                      <span className="text-[11px] text-slate-400 px-2.5 py-1 rounded-lg bg-white/[0.04]">
                        {d.usbStatus}
                      </span>
                    ) : (
                      <button
                        onClick={() => onConnectDevice(d.id)}
                        className="px-3.5 py-1.5 rounded-lg bg-sky-500 hover:bg-sky-400 text-slate-950 text-xs font-semibold transition"
                      >
                        Connect
                      </button>
                    )}
                  </div>
                ))}
              </div>
            ) : (
              <div className="p-3.5 rounded-xl bg-white/[0.02] border border-white/[0.06] text-xs text-slate-400">
                No Android devices detected yet. Connect via USB (USB Debugging enabled) or pair Wireless ADB in Devices.
              </div>
            )}
          </div>
        )}
      </div>
    </div>
  );
};
