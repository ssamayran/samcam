import { useEffect, useRef, useState } from "react";

export function usePreviewSocket(
  wsPort: number | undefined,
  canvasRef: React.RefObject<HTMLCanvasElement | null>,
  focusPeaking: boolean
) {
  const [hasFrames, setHasFrames] = useState(false);
  const [frameSize, setFrameSize] = useState<{ w: number; h: number }>({ w: 0, h: 0 });
  const hasFramesRef = useRef(false);
  const focusPeakingRef = useRef(focusPeaking);
  focusPeakingRef.current = focusPeaking;

  useEffect(() => {
    if (!wsPort || wsPort <= 0) return;

    let closed = false;
    let ws: WebSocket | null = null;
    let reconnectTimer: number | null = null;
    let cachedImgData: ImageData | null = null;
    let lastW = 0;
    let lastH = 0;

    const connect = () => {
      if (closed) return;
      ws = new WebSocket(`ws://127.0.0.1:${wsPort}`);
      ws.binaryType = "arraybuffer";

      ws.onmessage = (ev) => {
        if (!(ev.data instanceof ArrayBuffer) || ev.data.byteLength < 8) return;
        const view = new DataView(ev.data);
        const w = view.getUint32(0, true);
        const h = view.getUint32(4, true);
        const expected = 8 + w * h * 4;
        if (w === 0 || h === 0 || ev.data.byteLength < expected) return;

        const canvas = canvasRef.current;
        if (!canvas) return;
        if (canvas.width !== w || canvas.height !== h) {
          canvas.width = w;
          canvas.height = h;
          setFrameSize({ w, h });
        }
        const ctx = canvas.getContext("2d", { alpha: true });
        if (!ctx) return;

        if (!cachedImgData || lastW !== w || lastH !== h) {
          cachedImgData = ctx.createImageData(w, h);
          lastW = w;
          lastH = h;
        }
        const rgba = new Uint8ClampedArray(ev.data, 8, w * h * 4);
        cachedImgData.data.set(rgba);

        // Optional real-time Focus Peaking overlay (Sobel gradient edge highlight on preview only)
        if (focusPeakingRef.current && w > 8 && h > 8) {
          const d = cachedImgData.data;
          const src = rgba;
          const rowStride = w * 4;
          for (let y = 1; y < h - 1; y += 2) {
            const rOff = y * rowStride;
            for (let x = 1; x < w - 1; x += 2) {
              const i = rOff + x * 4;
              const lL = src[i - 4] + src[i - 3] + src[i - 2];
              const lR = src[i + 4] + src[i + 5] + src[i + 6];
              const lU = src[i - rowStride] + src[i - rowStride + 1] + src[i - rowStride + 2];
              const lD = src[i + rowStride] + src[i + rowStride + 1] + src[i + rowStride + 2];
              const grad = Math.abs(lR - lL) + Math.abs(lD - lU);
              if (grad > 170) {
                d[i] = 56;
                d[i + 1] = 248;
                d[i + 2] = 168;
              }
            }
          }
        }

        ctx.putImageData(cachedImgData, 0, 0);
        if (!hasFramesRef.current) {
          hasFramesRef.current = true;
          setHasFrames(true);
        }
      };

      ws.onclose = () => {
        if (!closed) {
          reconnectTimer = window.setTimeout(connect, 1000);
        }
      };
      ws.onerror = () => {
        ws?.close();
      };
    };

    connect();

    return () => {
      closed = true;
      if (reconnectTimer) clearTimeout(reconnectTimer);
      ws?.close();
    };
  }, [wsPort, canvasRef]);

  return { hasFrames, frameSize };
}
