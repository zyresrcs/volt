// Colour themes: one palette drives the whole interface (surfaces, text, accent) and the code editor.
// "default" is Volt's original look and leaves the stylesheet untouched.
export type Theme = {
  name: string;
  light?: boolean;
  bg: string; fg: string; accent: string;
  kw: string; type: string; fn: string; text: string; prop: string;
  str: string; num: string; comment: string; op: string;
  cursor: string; sel: string; match: string;
};

type RawTheme = Omit<Theme, "cursor" | "sel" | "match"> & Partial<Pick<Theme, "cursor" | "sel" | "match">>;

const RAW_THEMES: Record<string, RawTheme> = {
  default: { name: "Volt", bg: "#0a0a0a", fg: "#c8c8c8", accent: "#8fbaff",
    kw: "#6f7bd1", type: "#5aa3b3", fn: "#9d8ce0", text: "#b4b4b4", prop: "#b878b6", str: "#6faa86", num: "#bda878", comment: "#5f5f5f", op: "#b58b8b",
    cursor: "#8f8f8f", sel: "#6f7bd1", match: "#6f7bd1" },
  amoled: { name: "AMOLED", bg: "#000000", fg: "#ffffff", accent: "#383838",
    kw: "#C9A7FF", type: "#B29AE0", fn: "#F0ECFF", text: "#C6C4CE", prop: "#A9BBE6", str: "#9FD3CB", num: "#E0A0CC", comment: "#66636F", op: "#AD9BD0" },
  midnight: { name: "Midnight", bg: "#0b1020", fg: "#e8eeff", accent: "#709ee3",
    kw: "#7AA2F7", type: "#7DCFFF", fn: "#C0CAF5", text: "#A9B1D6", prop: "#73DACA", str: "#9ECE6A", num: "#FF9E64", comment: "#565F89", op: "#89DDFF" },
  dracula: { name: "Dracula", bg: "#21222c", fg: "#f8f8f2", accent: "#a98fd6",
    kw: "#FF79C6", type: "#8BE9FD", fn: "#50FA7B", text: "#F8F8F2", prop: "#8BE9FD", str: "#F1FA8C", num: "#BD93F9", comment: "#6272A4", op: "#FF79C6" },
  nord: { name: "Nord", bg: "#242933", fg: "#eceff4", accent: "#84b0bc",
    kw: "#81A1C1", type: "#8FBCBB", fn: "#88C0D0", text: "#D8DEE9", prop: "#8FBCBB", str: "#A3BE8C", num: "#B48EAD", comment: "#616E88", op: "#81A1C1" },
  rose: { name: "Rosé", bg: "#191724", fg: "#e0def4", accent: "#daafae",
    kw: "#C4A7E7", type: "#9CCFD8", fn: "#EBBCBA", text: "#E0DEF4", prop: "#9CCFD8", str: "#F6C177", num: "#EB6F92", comment: "#6E6A86", op: "#908CAA" },
  catppuccin: { name: "Catppuccin Mocha", bg: "#1e1e2e", fg: "#cdd6f4", accent: "#bd9ce4",
    kw: "#CBA6F7", type: "#F9E2AF", fn: "#89B4FA", text: "#BAC2DE", prop: "#B4BEFE", str: "#A6E3A1", num: "#FAB387", comment: "#6C7086", op: "#89DCEB" },
  gruvbox: { name: "Gruvbox", bg: "#282828", fg: "#ebdbb2", accent: "#ad863a",
    kw: "#FB4934", type: "#FABD2F", fn: "#8EC07C", text: "#D5C4A1", prop: "#83A598", str: "#B8BB26", num: "#D3869B", comment: "#928374", op: "#FE8019" },
  onedark: { name: "One Dark", bg: "#282c34", fg: "#abb2bf", accent: "#65a2d3",
    kw: "#C678DD", type: "#E5C07B", fn: "#61AFEF", text: "#ABB2BF", prop: "#E06C75", str: "#98C379", num: "#D19A66", comment: "#5C6370", op: "#56B6C2" },
  monokai: { name: "Monokai", bg: "#272822", fg: "#f8f8f2", accent: "#8aa84a",
    kw: "#F92672", type: "#66D9EF", fn: "#A6E22E", text: "#F8F8F2", prop: "#FD971F", str: "#E6DB74", num: "#AE81FF", comment: "#75715E", op: "#F92672" },
  solarized: { name: "Solarized Dark", bg: "#002b36", fg: "#cfd8d6", accent: "#3d7daa",
    kw: "#859900", type: "#B58900", fn: "#268BD2", text: "#93A1A1", prop: "#6C71C4", str: "#2AA198", num: "#D33682", comment: "#586E75", op: "#CB4B16" },
  github: { name: "GitHub Dark", bg: "#0d1117", fg: "#e6edf3", accent: "#5f9be0",
    kw: "#FF7B72", type: "#E3B341", fn: "#D2A8FF", text: "#C9D1D9", prop: "#79C0FF", str: "#A5D6FF", num: "#FFA657", comment: "#8B949E", op: "#FF7B72" },
  everforest: { name: "Everforest", bg: "#2d353b", fg: "#d3c6aa", accent: "#9aad7c",
    kw: "#E67E80", type: "#DBBC7F", fn: "#A7C080", text: "#D3C6AA", prop: "#7FBBB3", str: "#83C092", num: "#D699B6", comment: "#859289", op: "#E69875" },
  kanagawa: { name: "Kanagawa", bg: "#1f1f28", fg: "#dcd7ba", accent: "#7c93c2",
    kw: "#957FB8", type: "#7AA89F", fn: "#7E9CD8", text: "#DCD7BA", prop: "#7FB4CA", str: "#98BB6C", num: "#D27E99", comment: "#727169", op: "#C0A36E" },
  ayu: { name: "Ayu Mirage", bg: "#1f2430", fg: "#cccac2", accent: "#e3ba69",
    kw: "#FFA759", type: "#73D0FF", fn: "#FFD173", text: "#CCCAC2", prop: "#5CCFE6", str: "#D5FF80", num: "#DFBFFF", comment: "#6C7A8B", op: "#F29E74" },
  ocean: { name: "Deep Ocean", bg: "#0f111a", fg: "#c8d0f0", accent: "#74c3c8",
    kw: "#C792EA", type: "#FFCB6B", fn: "#82AAFF", text: "#A6ACCD", prop: "#F07178", str: "#C3E88D", num: "#F78C6C", comment: "#464B5D", op: "#89DDFF" },
  light: { name: "Light", light: true, bg: "#f7f7f8", fg: "#111114", accent: "#7d7dc8",
    kw: "#7C3AED", type: "#6D28D9", fn: "#1F2937", text: "#374151", prop: "#1D4ED8", str: "#0F766E", num: "#BE185D", comment: "#8A8F98", op: "#6B21A8" },
  ghlight: { name: "GitHub Light", light: true, bg: "#ffffff", fg: "#1f2328", accent: "#3079cf",
    kw: "#CF222E", type: "#953800", fn: "#8250DF", text: "#24292F", prop: "#0550AE", str: "#0A3069", num: "#0550AE", comment: "#6E7781", op: "#CF222E" },
  sollight: { name: "Solarized Light", light: true, bg: "#fdf6e3", fg: "#073642", accent: "#5193c1",
    kw: "#859900", type: "#B58900", fn: "#268BD2", text: "#586E75", prop: "#6C71C4", str: "#2AA198", num: "#D33682", comment: "#93A1A1", op: "#CB4B16" },
  latte: { name: "Catppuccin Latte", light: true, bg: "#eff1f5", fg: "#4c4f69", accent: "#9767d6",
    kw: "#8839EF", type: "#DF8E1D", fn: "#1E66F5", text: "#5C5F77", prop: "#7287FD", str: "#40A02B", num: "#FE640B", comment: "#9CA0B0", op: "#04A5E5" },
};

export const THEMES: Record<string, Theme> = Object.fromEntries(
  Object.entries(RAW_THEMES).map(([id, t]) => [id, { cursor: t.fn, sel: t.kw, match: t.kw, ...t }]),
);

export const DEFAULT_THEME_ID = "default";
export const THEME_STORAGE_KEY = "volt_theme";

const channels = (hex: string) => [1, 3, 5].map((i) => parseInt(hex.slice(i, i + 2), 16));

/** Blend two #rrggbb colours: p = 0 gives a, p = 1 gives b. */
export function mix(a: string, b: string, p: number): string {
  const x = channels(a);
  const y = channels(b);
  return `rgb(${x.map((c, i) => Math.round(c + (y[i] - c) * p)).join(", ")})`;
}

export const rgbChannels = (hex: string) => channels(hex).join(", ");

// ---- your own themes ----
export const COLORS = [
  ["bg", "Background"], ["fg", "Text and UI"], ["accent", "Accent"], ["kw", "Keywords"],
  ["fn", "Functions"], ["str", "Strings"], ["num", "Numbers"], ["comment", "Comments"],
  ["text", "Variables"], ["prop", "Properties"], ["type", "Types"], ["op", "Operators"],
  ["cursor", "Cursor"], ["sel", "Selection"], ["match", "Bracket match"],
] as const;

const CUSTOM_KEY = "volt_custom_themes";
const SHARE_PREFIX = "volt-theme:";

export const isHex = (value: unknown): value is string => typeof value === "string" && /^#[0-9a-f]{6}$/i.test(value);

export const isLight = (hex: string) => {
  const [r, g, b] = channels(hex);
  return 0.299 * r + 0.587 * g + 0.114 * b > 140;
};

function clean(raw: any, fallbackName: string): Theme | null {
  if (!raw || typeof raw !== "object") return null;
  if (isHex(raw.fn) && !isHex(raw.cursor)) raw.cursor = raw.fn;
  if (isHex(raw.kw) && !isHex(raw.sel)) raw.sel = raw.kw;
  if (isHex(raw.kw) && !isHex(raw.match)) raw.match = raw.kw;
  if (!COLORS.every(([key]) => isHex(raw[key]))) return null;
  const theme: Record<string, unknown> = { name: String(raw.name ?? "").trim().slice(0, 24) || fallbackName };
  for (const [key] of COLORS) theme[key] = String(raw[key]).toLowerCase();
  theme.light = isLight(theme.bg as string);
  return theme as Theme;
}

export const custom: Record<string, Theme> = (() => {
  const out: Record<string, Theme> = {};
  try {
    for (const [id, raw] of Object.entries<any>(JSON.parse(localStorage.getItem(CUSTOM_KEY) || "{}"))) {
      const theme = id.startsWith("custom-") ? clean(raw, "My theme") : null;
      if (theme) out[id] = theme;
    }
  } catch {}
  return out;
})();

export const findTheme = (id: string): Theme | undefined => THEMES[id] ?? custom[id];

export function saveCustom(): boolean {
  try {
    localStorage.setItem(CUSTOM_KEY, JSON.stringify(custom));
    return true;
  } catch {
    return false;
  }
}

export const newCustomId = () => `custom-${Date.now().toString(36)}${Math.random().toString(36).slice(2, 5)}`;

export function addCustom(theme: Theme, id = newCustomId()): string {
  custom[id] = { ...theme, name: theme.name.trim().slice(0, 24) || "My theme", light: isLight(theme.bg) };
  saveCustom();
  return id;
}

export function removeCustom(id: string) {
  delete custom[id];
  saveCustom();
}

export function encodeTheme(theme: Theme): string {
  const data: Record<string, string> = { name: theme.name };
  for (const [key] of COLORS) data[key] = theme[key];
  let binary = "";
  new TextEncoder().encode(JSON.stringify(data)).forEach((b) => (binary += String.fromCharCode(b)));
  return SHARE_PREFIX + btoa(binary);
}

export function decodeTheme(code: string): Theme | null {
  try {
    const raw = code.replace(/\s/g, "").replace(/^volt-theme:/i, "");
    const json = new TextDecoder().decode(Uint8Array.from(atob(raw), (c) => c.charCodeAt(0)));
    return clean(JSON.parse(json), "Imported theme");
  } catch {
    return null;
  }
}
