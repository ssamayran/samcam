import React from "react";
import {
  LayoutDashboard,
  Camera,
  Smartphone,
  Sparkles,
  Wand2,
  Layers,
  CircleDot,
  MonitorPlay,
  Settings,
} from "lucide-react";
import { NavTab } from "../types/samcam";

interface SidebarProps {
  activeTab: NavTab;
  onSelectTab: (tab: NavTab) => void;
  recActive: boolean;
  connected: boolean;
  width?: number;
  horizontal?: boolean;
}

const ITEMS: {
  id: NavTab;
  label: string;
  group: "STREAM STUDIO" | "AI & OVERLAYS" | "OUTPUT & SYSTEM";
  icon: React.ComponentType<{ className?: string }>;
}[] = [
  { id: "studio", label: "Camera Studio", group: "STREAM STUDIO", icon: Camera },
  { id: "overlays", label: "Stream Overlays", group: "AI & OVERLAYS", icon: Layers },
  { id: "profx", label: "Smart AI & Pro FX", group: "AI & OVERLAYS", icon: Wand2 },
  { id: "effects", label: "Background & AI", group: "AI & OVERLAYS", icon: Sparkles },
  { id: "virtualcam", label: "OBS Virtual Cam", group: "OUTPUT & SYSTEM", icon: MonitorPlay },
  { id: "recording", label: "Recording", group: "OUTPUT & SYSTEM", icon: CircleDot },
  { id: "devices", label: "Devices", group: "OUTPUT & SYSTEM", icon: Smartphone },
  { id: "dashboard", label: "Stream Health", group: "OUTPUT & SYSTEM", icon: LayoutDashboard },
  { id: "settings", label: "Settings", group: "OUTPUT & SYSTEM", icon: Settings },
];

const GROUPS = ["STREAM STUDIO", "AI & OVERLAYS", "OUTPUT & SYSTEM"] as const;

export const Sidebar: React.FC<SidebarProps> = ({
  activeTab,
  onSelectTab,
  recActive,
  connected,
  width = 208,
  horizontal = false,
}) => {
  if (horizontal) {
    return (
      <aside className="w-full shrink-0 bg-[#0A0C11] border-b border-white/[0.07] px-2 py-1.5 overflow-x-auto">
        <nav className="flex items-center gap-1 min-w-max">
          {ITEMS.map((item) => {
            const Icon = item.icon;
            const active = activeTab === item.id;
            return (
              <button
                key={item.id}
                onClick={() => onSelectTab(item.id)}
                className={`flex items-center gap-1.5 px-2.5 py-1.5 rounded-lg text-[11px] font-medium whitespace-nowrap transition-all ${
                  active
                    ? "bg-sky-500/15 text-white border border-sky-400/35"
                    : "text-slate-400 hover:text-slate-100 hover:bg-white/[0.04] border border-transparent"
                }`}
              >
                <Icon className={`w-3.5 h-3.5 ${active ? "text-sky-400" : "text-slate-500"}`} />
                <span>{item.label}</span>
              </button>
            );
          })}
        </nav>
      </aside>
    );
  }

  return (
    <aside
      style={{ width }}
      className="shrink-0 bg-[#0A0C11] border-r border-white/[0.07] flex flex-col justify-between py-3 px-2.5 overflow-y-auto"
    >
      <nav className="space-y-4">
        {GROUPS.map((grp) => (
          <div key={grp} className="space-y-1">
            <div className="px-2.5 text-[10px] font-semibold tracking-[0.14em] text-slate-500">
              {grp}
            </div>
            {ITEMS.filter((i) => i.group === grp).map((item) => {
              const Icon = item.icon;
              const active = activeTab === item.id;
              return (
                <button
                  key={item.id}
                  onClick={() => onSelectTab(item.id)}
                  className={`relative w-full flex items-center justify-between px-3 py-2 rounded-xl text-[12.5px] font-medium transition-all ${
                    active
                      ? "bg-gradient-to-r from-sky-500/18 to-indigo-500/8 text-white border border-sky-400/35 shadow-[0_2px_12px_rgba(56,189,248,0.12)]"
                      : "text-slate-400 hover:text-slate-100 hover:bg-white/[0.04] border border-transparent"
                  }`}
                >
                  {active && (
                    <span className="absolute left-0 top-2 bottom-2 w-0.5 rounded-r bg-sky-400" />
                  )}
                  <span className="flex items-center gap-2.5">
                    <Icon className={`w-4 h-4 ${active ? "text-sky-400" : "text-slate-400"}`} />
                    <span>{item.label}</span>
                  </span>
                  {item.id === "recording" && recActive && (
                    <span className="w-2 h-2 rounded-full bg-red-500 animate-pulse" />
                  )}
                  {item.id === "devices" && connected && (
                    <span className="w-1.5 h-1.5 rounded-full bg-emerald-400" />
                  )}
                </button>
              );
            })}
          </div>
        ))}
      </nav>

      <div className="mt-4 px-3 py-2.5 rounded-2xl bg-gradient-to-br from-sky-500/10 to-transparent border border-sky-400/20 text-[11px] text-slate-400">
        <div className="font-semibold text-slate-200 mb-0.5">OBS Video Source</div>
        <div className="font-mono text-[10px] text-sky-300 truncate">SAMCAM Virtual Camera</div>
      </div>
    </aside>
  );
};
