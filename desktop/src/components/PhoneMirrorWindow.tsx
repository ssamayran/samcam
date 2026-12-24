import React, { useEffect, useRef, useState } from "react";
import { invoke } from "@tauri-apps/api/core";
import { Pin, PinOff, Smartphone, RefreshCw } from "lucide-react";

export const PhoneMirrorWindow: React.FC = () => {
  const [imgUrl, setImgUrl] = useState<string>("");
  const [onTop, setOnTop] = useState(false);
  const [err, setErr] = useState<string | null>(null);
  const [phoneSize, setPhoneSize] = useState({ w: 1080, h: 2400 });
  const imgRef = useRef<HTMLImageElement | null>(null);
  const dragStartRef = useRef<{ x: number; y: number; t: number } | null>(null);
  const prevUrlRef = useRef<string>("");

  useEffect(() => {
    let alive = true;
    const poll = async () => {
      while (alive) {
        try {
          const bytes = await invoke<number[]>("capture_phone_screen");
          if (!alive) break;
          const blob = new Blob([new Uint8Array(bytes)], { type: "image/png" });
          const nextUrl = URL.createObjectURL(blob);
          if (prevUrlRef.current) URL.revokeObjectURL(prevUrlRef.current);
          prevUrlRef.current = nextUrl;
          setImgUrl(nextUrl);
          setErr(null);
        } catch (e) {
          if (!alive) break;
          setErr("Waiting for USB ADB phone screen...");
          await new Promise((r) => setTimeout(r, 600));
        }
        await new Promise((r) => setTimeout(r, 120));
      }
    };
    poll();
    return () => {
      alive = false;
      if (prevUrlRef.current) URL.revokeObjectURL(prevUrlRef.current);
    };
  }, []);

  const toggleOnTop = async () => {
    const next = !onTop;
    setOnTop(next);
    await invoke("set_window_always_on_top", { label: "phone-mirror", onTop: next }).catch(() => {});
  };

  const toPhoneCoords = (clientX: number, clientY: number) => {
    const el = imgRef.current;
    if (!el) return { x: 540, y: 1200 };
    const r = el.getBoundingClientRect();
    const nx = Math.max(0, Math.min(1, (clientX - r.left) / Math.max(1, r.width)));
    const ny = Math.max(0, Math.min(1, (clientY - r.top) / Math.max(1, r.height)));
    return {
      x: Math.round(nx * phoneSize.w),
      y: Math.round(ny * phoneSize.h),
    };
  };

  return (
    <div className="h-screen w-screen bg-[#050608] text-slate-100 flex flex-col select-none overflow-hidden">
      <header className="h-10 px-3 flex items-center justify-between bg-[#0A0C11] border-b border-white/10 shrink-0">
        <div className="flex items-center gap-2 text-xs font-semibold text-white">
          <Smartphone className="w-3.5 h-3.5 text-sky-400" />
          <span>Phone Screen Mirror</span>
          <span className="text-[10px] font-mono text-emerald-400 bg-emerald-500/10 px-1.5 py-0.5 rounded">
            60FPS CAM SAFE
          </span>
        </div>
        <button
          onClick={toggleOnTop}
          className={`flex items-center gap-1 px-2 py-1 rounded text-[11px] font-medium border transition ${
            onTop
              ? "bg-sky-500/20 border-sky-400/40 text-sky-300"
              : "bg-white/[0.04] border-white/10 text-slate-300 hover:text-white"
          }`}
          title="Always on top"
        >
          {onTop ? <Pin className="w-3 h-3" /> : <PinOff className="w-3 h-3" />}
          {onTop ? "Pinned" : "Pin"}
        </button>
      </header>

      <div className="flex-1 flex items-center justify-center p-2 min-h-0 bg-black">
        {imgUrl ? (
          <img
            ref={imgRef}
            src={imgUrl}
            alt="Phone Screen"
            draggable={false}
            onLoad={(e) => {
              const im = e.currentTarget;
              if (im.naturalWidth > 0 && im.naturalHeight > 0) {
                setPhoneSize({ w: im.naturalWidth, h: im.naturalHeight });
              }
            }}
            onMouseDown={(e) => {
              const pt = toPhoneCoords(e.clientX, e.clientY);
              dragStartRef.current = { x: pt.x, y: pt.y, t: Date.now() };
            }}
            onMouseUp={(e) => {
              const start = dragStartRef.current;
              dragStartRef.current = null;
              if (!start) return;
              const end = toPhoneCoords(e.clientX, e.clientY);
              const dur = Math.max(60, Math.min(800, Date.now() - start.t));
              invoke("send_phone_touch", {
                x1: start.x,
                y1: start.y,
                x2: end.x,
                y2: end.y,
                durationMs: dur,
              }).catch(() => {});
            }}
            onWheel={(e) => {
              const cx = Math.round(phoneSize.w / 2);
              const cy = Math.round(phoneSize.h / 2);
              const dy = e.deltaY > 0 ? -280 : 280;
              invoke("send_phone_touch", {
                x1: cx,
                y1: cy,
                x2: cx,
                y2: cy + dy,
                durationMs: 180,
              }).catch(() => {});
            }}
            className="max-w-full max-h-full object-contain rounded-lg border border-white/10 cursor-pointer"
          />
        ) : (
          <div className="text-center space-y-2 text-slate-400 text-xs">
            <RefreshCw className="w-5 h-5 mx-auto animate-spin text-sky-400" />
            <div>{err || "Connecting to phone screen..."}</div>
          </div>
        )}
      </div>
    </div>
  );
};
