import React from "react";
import {
  LayoutDashboard,
  Camera,
  Smartphone,
  Sparkles,
  Wand2,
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

const ITEMS: { id: NavTab; label: string; icon: React.ComponentType<{ className?: string }> }[] = [
  { id: "dashboard", label: "Dashboard", icon: LayoutDashboard },
  { id: "studio", label: "Camera Studio", icon: Camera },
  { id: "devices", label: "Devices", icon: Smartphone },
  { id: "effects", label: "Video Effects", icon: Sparkles },
  { id: "profx", label: "Smart AI & Pro FX", icon: Wand2 },
  { id: "recording", label: "Recording", icon: CircleDot },
  { id: "virtualcam", label: "Virtual Camera", icon: MonitorPlay },
  { id: "settings", label: "Settings", icon: Settings },
];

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
      className="shrink-0 bg-[#0A0C11] border-r border-white/[0.07] flex flex-col justify-between py-3 px-2.5"
    >
      <nav className="space-y-1">
        {ITEMS.map((item) => {
          const Icon = item.icon;
          const active = activeTab === item.id;
          return (
            <button
              key={item.id}
              onClick={() => onSelectTab(item.id)}
              className={`w-full flex items-center justify-between px-3 py-2.5 rounded-xl text-[13px] font-medium transition-all ${
                active
                  ? "bg-sky-500/12 text-white border border-sky-400/30 shadow-[inset_0_1px_0_rgba(255,255,255,0.06)]"
                  : "text-slate-400 hover:text-slate-100 hover:bg-white/[0.04] border border-transparent"
              }`}
            >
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
      </nav>

      <div className="px-2.5 py-2.5 rounded-xl bg-white/[0.02] border border-white/[0.06] text-[11px] text-slate-400">
        <div className="font-semibold text-slate-200 mb-0.5">OBS Source Name</div>
        <div className="font-mono text-[10px] text-sky-300 truncate">SAMCAM Virtual Camera</div>
      </div>
    </aside>
  );
};
