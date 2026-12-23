/** @type {import('tailwindcss').Config} */
export default {
  content: ["./index.html", "./src/**/*.{js,ts,jsx,tsx}"],
  theme: {
    extend: {
      colors: {
        obsidian: "#07080B",
        studio: "#0C0E14",
        panel: "#12151E",
        elevated: "#181C28",
        borderSubtle: "rgba(255,255,255,0.07)",
        accent: "#38BDF8",
        accentBright: "#60A5FA",
        live: "#22C55E",
        rec: "#EF4444",
      },
      fontFamily: {
        sans: ['"Inter"', '"Segoe UI"', "system-ui", "sans-serif"],
        mono: ['"JetBrains Mono"', '"Cascadia Code"', "monospace"],
      },
    },
  },
  plugins: [],
};
