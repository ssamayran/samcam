import React, { useEffect, useState } from "react";

interface NumericSliderProps {
  label: string;
  value: number;
  min: number;
  max: number;
  step?: number;
  unit?: string;
  decimals?: number;
  disabled?: boolean;
  onChange: (val: number) => void;
}

export const NumericSlider: React.FC<NumericSliderProps> = ({
  label,
  value,
  min,
  max,
  step = 1,
  unit = "",
  decimals = 0,
  disabled = false,
  onChange,
}) => {
  const [draft, setDraft] = useState<string>(value.toFixed(decimals));

  useEffect(() => {
    setDraft(value.toFixed(decimals));
  }, [value, decimals]);

  const commit = (raw: string) => {
    const parsed = parseFloat(raw);
    if (!Number.isFinite(parsed)) {
      setDraft(value.toFixed(decimals));
      return;
    }
    const clamped = Math.max(min, Math.min(max, parsed));
    setDraft(clamped.toFixed(decimals));
    onChange(clamped);
  };

  return (
    <div className="space-y-1">
      <div className="flex items-center justify-between gap-2 text-[11px]">
        <span className="text-slate-300 truncate">{label}</span>
        <div className="flex items-center gap-1 shrink-0">
          <input
            type="number"
            min={min}
            max={max}
            step={step}
            disabled={disabled}
            value={draft}
            onChange={(e) => setDraft(e.target.value)}
            onBlur={(e) => commit(e.target.value)}
            onKeyDown={(e) => {
              if (e.key === "Enter") {
                commit((e.target as HTMLInputElement).value);
                (e.target as HTMLInputElement).blur();
              }
            }}
            className="w-16 px-1.5 py-0.5 rounded bg-black/50 border border-white/15 text-right font-mono text-[11px] text-sky-300 focus:outline-none focus:border-sky-400 disabled:opacity-40"
          />
          {unit && <span className="text-[10px] font-mono text-slate-400">{unit}</span>}
        </div>
      </div>
      <input
        type="range"
        min={min}
        max={max}
        step={step}
        disabled={disabled}
        value={value}
        onChange={(e) => onChange(parseFloat(e.target.value))}
        className="w-full studio-slider disabled:opacity-40"
      />
    </div>
  );
};
