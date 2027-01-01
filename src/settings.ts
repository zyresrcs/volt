import { getCurrentWindow } from "@tauri-apps/api/window";
import { apiMarkdown, cvarsJson, everythingMarkdown } from "./docexport";
import { AI_GUIDE } from "./docguide";
import { notify } from "./notifications";
import { createCodePreview } from "./themepreview";
import { COLORS, DEFAULT_THEME_ID, THEMES, THEME_STORAGE_KEY, addCustom, custom, decodeTheme, encodeTheme, findTheme, isLight, mix, removeCustom, rgbChannels, type Theme } from "./themes";

type ToggleKey =
  | "alwaysOnTop" | "animations" | "toasts" | "confirmUnload"
  | "timestamps" | "autoScroll" | "wrapLines" | "clearOnRun"
  | "editorWrap" | "editorMinimap";
type NumberKey = "opacity" | "consoleHeight" | "consoleFont" | "consoleMaxLines" | "editorFont";
type ChoiceKey = "density";

export type Settings = Record<ToggleKey, boolean> & Record<NumberKey, number> & { density: "comfortable" | "compact"; dockSplit: number; mcpPath: string; theme: string };

interface Base { title: string; hint: string }
interface Toggle extends Base { kind: "toggle"; key: ToggleKey }
interface Range extends Base { kind: "range"; key: NumberKey; min: number; max: number; step?: number; unit: string }
interface Choice extends Base { kind: "choice"; key: NumberKey | ChoiceKey; options: [string, string][] }
type Option = Toggle | Range | Choice;

const STORAGE_KEY = "volt-settings";
const DEFAULT_MCP_PATH = "F:\\Projects\\L4D2Lua\\mcp\\volt_mcp.py";
const mcpAdd = () => `claude mcp add volt -- python ${settings.mcpPath || DEFAULT_MCP_PATH}`;
const MCP_PROMPT =
  "Use the volt MCP server to work inside Left 4 Dead 2. Call volt_guide first and follow it, then volt_status. " +
  "Look functions up with volt_api / volt_api_section and console variables with volt_cvars instead of guessing names. " +
  "Test one native at a time and restore every change you make.";
const MCP_TOOLS: [string, string][] = [
  ["volt_guide", "How everything works, safety rules, known traps. Read first."],
  ["volt_status", "Connection, host build, map loaded, player slots."],
  ["volt_run / volt_run_file", "Run Lua in the game, or a saved script by name."],
  ["volt_output", "Tail of everything the game printed."],
  ["volt_api / volt_api_section", "Search or read the function reference (client, server, engine)."],
  ["volt_cvars", "Search the 4,528 console variables and commands."],
  ["volt_inject / volt_unload / volt_reset", "Load, detach or reset the host."],
];

const TAB_ICONS: Record<string, string> = {"Themes": "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><circle cx=\"13.5\" cy=\"6.5\" r=\".5\" fill=\"currentColor\"/><circle cx=\"17.5\" cy=\"10.5\" r=\".5\" fill=\"currentColor\"/><circle cx=\"8.5\" cy=\"7.5\" r=\".5\" fill=\"currentColor\"/><circle cx=\"6.5\" cy=\"12.5\" r=\".5\" fill=\"currentColor\"/><path d=\"M12 2C6.5 2 2 6.5 2 12s4.5 10 10 10c.926 0 1.648-.746 1.648-1.688 0-.437-.18-.835-.437-1.125-.29-.289-.438-.652-.438-1.125a1.64 1.64 0 0 1 1.668-1.668h1.996c3.051 0 5.555-2.503 5.555-5.554C21.965 6.012 17.461 2 12 2z\"/></svg>", "Window": "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><rect x=\"2\" y=\"4\" width=\"20\" height=\"16\" rx=\"2\"/><path d=\"M10 4v4\"/><path d=\"M2 8h20\"/><path d=\"M6 4v4\"/></svg>", "Output": "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"m7 11 2-2-2-2\"/><path d=\"M11 13h4\"/><rect width=\"18\" height=\"18\" x=\"3\" y=\"3\" rx=\"2\" ry=\"2\"/></svg>", "Editor": "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"m18 16 4-4-4-4\"/><path d=\"m6 8-4 4 4 4\"/><path d=\"m14.5 4-5 16\"/></svg>", "AI / MCP": "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><path d=\"M9.937 15.5A2 2 0 0 0 8.5 14.063l-6.135-1.582a.5.5 0 0 1 0-.962L8.5 9.936A2 2 0 0 0 9.937 8.5l1.582-6.135a.5.5 0 0 1 .963 0L14.063 8.5A2 2 0 0 0 15.5 9.937l6.135 1.581a.5.5 0 0 1 0 .964L15.5 14.063a2 2 0 0 0-1.437 1.437l-1.582 6.135a.5.5 0 0 1-.963 0z\"/><path d=\"M20 3v4\"/><path d=\"M22 5h-4\"/><path d=\"M4 17v2\"/><path d=\"M5 18H3\"/></svg>", "Data": "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\" fill=\"none\" stroke=\"currentColor\" stroke-width=\"2\" stroke-linecap=\"round\" stroke-linejoin=\"round\"><ellipse cx=\"12\" cy=\"5\" rx=\"9\" ry=\"3\"/><path d=\"M3 5V19A9 3 0 0 0 21 19V5\"/><path d=\"M3 12A9 3 0 0 0 21 12\"/></svg>"};

const SECTIONS: { title: string; options: Option[] }[] = [
  {
    title: "Window",
    options: [
      { kind: "toggle", key: "alwaysOnTop", title: "Always on top", hint: "Keep Volt above the game and other windows." },
      { kind: "range", key: "opacity", title: "Opacity", hint: "Makes the whole window see-through.", min: 40, max: 100, unit: "%" },
      { kind: "choice", key: "density", title: "Density", hint: "Spacing of lists and tables.", options: [["comfortable", "Comfortable"], ["compact", "Compact"]] },
      { kind: "toggle", key: "animations", title: "Animations", hint: "Motion across the interface." },
      { kind: "toggle", key: "toasts", title: "Pop-up notifications", hint: "Still listed under the bell when off." },
      { kind: "toggle", key: "confirmUnload", title: "Confirm before unloading", hint: "Ask whether to also close the game." },
    ],
  },
  {
    title: "Output",
    options: [
      { kind: "range", key: "consoleHeight", title: "Panel height", hint: "You can also drag the panel's top edge.", min: 80, max: 600, step: 10, unit: "px" },
      { kind: "range", key: "consoleFont", title: "Text size", hint: "Output and console font.", min: 10, max: 16, unit: "px" },
      { kind: "choice", key: "consoleMaxLines", title: "History", hint: "Lines kept before the oldest are dropped.", options: [["200", "200"], ["600", "600"], ["2000", "2000"]] },
      { kind: "toggle", key: "timestamps", title: "Timestamps", hint: "Time next to each line." },
      { kind: "toggle", key: "autoScroll", title: "Follow new output", hint: "Stay at the bottom while lines arrive." },
      { kind: "toggle", key: "wrapLines", title: "Wrap long lines", hint: "Otherwise scroll sideways." },
      { kind: "toggle", key: "clearOnRun", title: "Clear on run", hint: "Start every run with an empty panel." },
    ],
  },
  {
    title: "Editor",
    options: [
      { kind: "range", key: "editorFont", title: "Font size", hint: "Layout only; colours are never changed.", min: 11, max: 22, unit: "px" },
      { kind: "toggle", key: "editorWrap", title: "Word wrap", hint: "Wrap long lines at the window edge." },
      { kind: "toggle", key: "editorMinimap", title: "Minimap", hint: "Overview strip on the right." },
    ],
  },
];

const DEFAULTS: Settings = {
  alwaysOnTop: false, opacity: 100, animations: true, toasts: true, density: "comfortable", confirmUnload: true,
  consoleHeight: 190, consoleFont: 12, consoleMaxLines: 600, timestamps: true, autoScroll: true, wrapLines: true, clearOnRun: false,
  editorFont: 13, editorWrap: false, editorMinimap: false,
  dockSplit: 50, mcpPath: DEFAULT_MCP_PATH, theme: DEFAULT_THEME_ID,
};

export const settings: Settings = { ...DEFAULTS };

const editorFrames = new Set<HTMLIFrameElement>();
const listeners = new Set<() => void>();

export function onSettingsChange(fn: () => void): () => void {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

// ---- themes ----
const THEME_VARS = ["--app-bg", "--panel", "--surface", "--text", "--mid", "--hi", "--w", "--accent", "--line", "--fill", "--fill-strong", "--grip", "--grip-line", "--grip-hover", "--grip-drag"];
let draft: Theme | null = null;
const themeId = () => (findTheme(settings.theme) ? settings.theme : DEFAULT_THEME_ID);
const currentTheme = (): Theme => draft ?? findTheme(themeId())!;
let appliedSignature = "";
let editingId: string | null = null; // custom theme being edited, null while creating a new one

type EditorThemeWindow = Window & { ApplyTheme?: (theme: Theme & { id: string }) => void };

function pushEditorTheme(frame: HTMLIFrameElement) {
  const theme = { ...currentTheme(), id: draft ? "draft" : themeId() };
  (frame.contentWindow as EditorThemeWindow | null)?.ApplyTheme?.(theme);
}

// While a theme is being edited, the whole app previews it live.
function setThemeDraft(theme: Theme | null) {
  draft = theme;
  if (!theme) editingId = null;
  paintTheme();
}

function paintTheme() {
  const id = draft ? "draft" : themeId();
  const t = currentTheme();
  const signature = id + JSON.stringify(t);
  if (signature === appliedSignature) return;
  appliedSignature = signature;
  const root = document.documentElement;
  if (id === DEFAULT_THEME_ID) {
    THEME_VARS.forEach((name) => root.style.removeProperty(name));
    root.style.removeProperty("color-scheme");
  } else {
    const ramp = (p: number) => mix(t.bg, t.fg, p);
    const vars: Record<string, string> = {
      "--app-bg": t.bg,
      "--panel": ramp(0.035),
      "--surface": ramp(0.06),
      "--text": ramp(0.5),
      "--mid": ramp(0.62),
      "--hi": ramp(0.9),
      "--w": rgbChannels(t.fg),
      "--accent": t.accent,
      "--line": `rgba(${rgbChannels(t.fg)}, 0.1)`,
      "--fill": `rgba(${rgbChannels(t.fg)}, 0.06)`,
      "--fill-strong": `rgba(${rgbChannels(t.fg)}, 0.1)`,
      "--grip": ramp(0.14),
      "--grip-line": ramp(0.2),
      "--grip-hover": ramp(0.34),
      "--grip-drag": ramp(0.6),
    };
    Object.entries(vars).forEach(([name, value]) => root.style.setProperty(name, value));
    root.style.setProperty("color-scheme", t.light ? "light" : "dark");
  }
  if (!draft) {
    try {
      localStorage.setItem(THEME_STORAGE_KEY, JSON.stringify({ ...t, id }));
    } catch {}
  }
  editorFrames.forEach(pushEditorTheme);
}

type EditorWindow = Window & { ApplyEditorOptions?: (o: Record<string, unknown>) => void };

function pushEditorOptions(frame: HTMLIFrameElement) {
  (frame.contentWindow as EditorWindow | null)?.ApplyEditorOptions?.({
    fontSize: settings.editorFont,
    lineHeight: Math.round(settings.editorFont * 1.6),
    wordWrap: settings.editorWrap ? "on" : "off",
    minimap: { enabled: settings.editorMinimap },
  });
}

// The editor page registers its iframe so layout options reach it now and after every change.
export function registerEditorFrame(frame: HTMLIFrameElement) {
  editorFrames.add(frame);
  frame.addEventListener("load", () => {
    pushEditorOptions(frame);
    pushEditorTheme(frame);
  });
  pushEditorOptions(frame);
  pushEditorTheme(frame);
}

export function applySettings() {
  const root = document.documentElement;
  root.classList.toggle("no-motion", !settings.animations);
  root.classList.toggle("no-timestamps", !settings.timestamps);
  root.classList.toggle("no-wrap", !settings.wrapLines);
  root.classList.toggle("compact", settings.density === "compact");
  root.style.setProperty("--window-opacity", String(settings.opacity / 100));
  root.style.setProperty("--console-height", `${settings.consoleHeight}px`);
  root.style.setProperty("--console-font", `${settings.consoleFont}px`);
  root.style.setProperty("--dock-split", `${Math.min(75, Math.max(30, settings.dockSplit))}%`);
  paintTheme();
  editorFrames.forEach(pushEditorOptions);
  listeners.forEach((fn) => fn());
}

function applyAlwaysOnTop() {
  getCurrentWindow()
    .setAlwaysOnTop(settings.alwaysOnTop)
    .catch((error) => console.error("Failed to set always on top:", error));
}

export function loadSettings() {
  try {
    Object.assign(settings, JSON.parse(localStorage.getItem(STORAGE_KEY) ?? "{}"));
  } catch (error) {
    console.error("Failed to load settings:", error);
  }
  applySettings();
  applyAlwaysOnTop();
}

export function saveSettings() {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(settings));
  } catch (error) {
    console.error("Failed to save settings:", error);
  }
}

function el<K extends keyof HTMLElementTagNameMap>(tag: K, className: string, text?: string): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  element.className = className;
  if (text !== undefined) element.textContent = text;
  return element;
}

function set<K extends keyof Settings>(key: K, value: Settings[K]) {
  settings[key] = value;
  applySettings();
  if (key === "alwaysOnTop") applyAlwaysOnTop();
  saveSettings();
}

function control(option: Option): HTMLElement {
  if (option.kind === "toggle") {
    const input = el("input", "setting-switch");
    input.type = "checkbox";
    input.checked = settings[option.key];
    input.addEventListener("change", () => set(option.key, input.checked));
    return input;
  }

  if (option.kind === "range") {
    const input = el("input", "setting-range");
    input.type = "range";
    input.min = String(option.min);
    input.max = String(option.max);
    input.step = String(option.step ?? 1);
    input.value = String(settings[option.key]);
    const value = el("span", "setting-value", `${input.value}${option.unit}`);
    const fill = () => input.style.setProperty("--p", `${((Number(input.value) - option.min) / (option.max - option.min)) * 100}%`);
    fill();
    input.addEventListener("input", () => {
      fill();
      value.textContent = `${input.value}${option.unit}`;
      set(option.key, Number(input.value));
    });
    const group = el("span", "setting-slider");
    group.append(input, value);
    return group;
  }

  const group = el("span", "seg");
  const current = String(settings[option.key]);
  option.options.forEach(([value, label]) => {
    const button = el("button", "seg-btn", label);
    button.type = "button";
    button.classList.toggle("on", value === current);
    button.addEventListener("click", () => {
      group.querySelectorAll(".seg-btn").forEach((b) => b.classList.remove("on"));
      button.classList.add("on");
      const next = typeof settings[option.key] === "number" ? Number(value) : value;
      set(option.key as keyof Settings, next as never);
    });
    group.append(button);
  });
  return group;
}

function row(option: Option): HTMLElement {
  const tag = option.kind === "toggle" ? "label" : "div";
  const node = el(tag, "pref-row");
  const text = el("span", "pref-text");
  text.append(el("span", "pref-title", option.title), el("span", "pref-hint", option.hint));
  node.append(text, control(option));
  return node;
}

async function copy(button: HTMLElement, text: string, label: string) {
  try {
    await navigator.clipboard.writeText(text);
    button.textContent = "Copied";
  } catch {
    button.textContent = "Copy failed";
  }
  window.setTimeout(() => (button.textContent = label), 1100);
}

function snippet(label: string, text: string | (() => string)): HTMLElement {
  const get = typeof text === "function" ? text : () => text;
  const box = el("div", "snippet");
  const code = el("code", "snippet-text", get());
  const button = el("button", "snippet-copy", "Copy");
  button.type = "button";
  button.addEventListener("click", () => void copy(button, get(), "Copy"));
  box.append(el("span", "snippet-label", label), code, button);
  return box;
}

function download(button: HTMLElement, fileName: string, text: string, mime: string) {
  const url = URL.createObjectURL(new Blob([text], { type: mime }));
  const link = document.createElement("a");
  link.href = url;
  link.download = fileName;
  document.body.append(link);
  link.click();
  link.remove();
  window.setTimeout(() => URL.revokeObjectURL(url), 4000);
  const label = button.dataset.label ?? button.textContent ?? "";
  button.dataset.label = label;
  button.textContent = "Downloaded";
  window.setTimeout(() => (button.textContent = label), 1300);
}

function mcpSection(): HTMLElement {
  const rows = el("div", "pref-rows");

  const register = snippet("Register once", mcpAdd);
  const registerText = register.querySelector<HTMLElement>(".snippet-text")!;

  const pathRow = el("div", "pref-row");
  const pathText = el("span", "pref-text");
  pathText.append(el("span", "pref-title", "Server path"), el("span", "pref-hint", "Where volt_mcp.py lives on this computer."));
  const pathInput = el("input", "pref-input");
  pathInput.type = "text";
  pathInput.spellcheck = false;
  pathInput.value = settings.mcpPath;
  pathInput.addEventListener("input", () => {
    settings.mcpPath = pathInput.value.trim() || DEFAULT_MCP_PATH;
    saveSettings();
    registerText.textContent = mcpAdd();
  });
  pathRow.append(pathText, pathInput);

  rows.append(
    el("p", "pref-note", "The volt MCP server lets an AI assistant run Lua in the game through the same bridge Volt uses, and read the whole API and console reference. It is meant for offline use only."),
    pathRow,
    register,
    snippet("Prompt to give the AI", MCP_PROMPT),
  );

  const downloads = el("div", "downloads");
  downloads.append(el("span", "downloads-label", "Download for any AI or offline reading"));
  const buttons = el("div", "downloads-row");
  const items: [string, string, () => string, string][] = [
    ["AI guide", "volt-ai-guide.md", () => AI_GUIDE, "text/markdown"],
    ["API docs", "volt-api-docs.md", () => ["client", "server", "engine"].map((k) => apiMarkdown(k as "client" | "server" | "engine")).join("\n\n---\n\n"), "text/markdown"],
    ["Console catalog", "volt-console-catalog.json", cvarsJson, "application/json"],
    ["Everything (one file)", "volt-everything.md", () => everythingMarkdown(AI_GUIDE), "text/markdown"],
  ];
  items.forEach(([label, file, make, mime]) => {
    const b = el("button", "snippet-copy download-btn", label);
    b.type = "button";
    b.addEventListener("click", () => download(b, file, make(), mime));
    buttons.append(b);
  });
  downloads.append(buttons);
  rows.append(downloads);

  const tools = el("div", "tool-list");
  MCP_TOOLS.forEach(([name, what]) => {
    const line = el("div", "tool-line");
    line.append(el("code", "tool-name", name), el("span", "tool-what", what));
    tools.append(line);
  });
  rows.append(tools);
  return rows;
}

function themeSection(refresh: () => void): HTMLElement[] {
  const cards = new Map<string, HTMLElement>();

  const icon = (path: string) =>
    `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${path}</svg>`;
  const ICONS = {
    edit: icon('<path d="M21.174 6.812a1 1 0 0 0-3.986-3.987L3.842 16.174a2 2 0 0 0-.5.83l-1.321 4.352a.5.5 0 0 0 .623.622l4.353-1.32a2 2 0 0 0 .83-.497z"/>'),
    trash: icon('<path d="M3 6h18"/><path d="M19 6v14c0 1-1 2-2 2H7c-1 0-2-1-2-2V6"/><path d="M8 6V4c0-1 1-2 2-2h4c1 0 2 1 2 2v2"/>'),
    share: icon('<rect width="14" height="14" x="8" y="8" rx="2" ry="2"/><path d="M4 16c-1.1 0-2-.9-2-2V4c0-1.1.9-2 2-2h10c1.1 0 2 .9 2 2"/>'),
  };

  const iconButton = (svg: string, label: string, action: () => void) => {
    const b = el("button", "theme-tool");
    b.type = "button";
    b.innerHTML = svg;
    b.setAttribute("aria-label", label);
    b.title = label;
    b.addEventListener("click", (event) => {
      event.stopPropagation();
      action();
    });
    return b;
  };

  const select = (id: string) => {
    set("theme", id);
    cards.forEach((c, key) => c.classList.toggle("on", key === id));
  };

  const card = (id: string, t: Theme) => {
    const wrap = el("div", "theme-card");
    const pick = el("button", "theme-pick");
    pick.type = "button";
    const preview = el("span", "theme-preview");
    preview.style.background = t.bg;
    [[t.kw, 34], [t.fn, 52], [t.str, 64], [t.comment, 44]].forEach(([color, width]) => {
      const bar = el("i", "theme-bar");
      bar.style.background = String(color);
      bar.style.width = `${width}%`;
      preview.append(bar);
    });
    const dot = el("span", "theme-accent");
    dot.style.background = t.accent;
    preview.append(dot);
    pick.append(preview, el("span", "theme-name", t.name));
    pick.addEventListener("click", () => select(id));
    wrap.append(pick);

    if (custom[id]) {
      const tools = el("span", "theme-tools");
      tools.append(
        iconButton(ICONS.share, "Copy share code", () => {
          void navigator.clipboard.writeText(encodeTheme(custom[id])).then(
            () => notify("success", "Copied", `Share code for "${custom[id].name}" is in your clipboard.`),
            () => notify("error", "Copy failed", "The clipboard is not available."),
          );
        }),
        iconButton(ICONS.edit, "Edit theme", () => startEdit(id)),
        iconButton(ICONS.trash, "Delete theme", () => {
          const name = custom[id].name;
          removeCustom(id);
          if (settings.theme === id) set("theme", DEFAULT_THEME_ID);
          notify("info", "Theme deleted", `"${name}" was removed.`);
          refresh();
        }),
      );
      wrap.append(tools);
    }
    cards.set(id, wrap);
    return wrap;
  };

  const group = (title: string, list: [string, Theme][]) => {
    const wrap = el("div", "theme-group");
    const grid = el("div", "theme-grid");
    list.forEach(([id, t]) => grid.append(card(id, t)));
    wrap.append(el("p", "pref-note", title), grid);
    return wrap;
  };

  function startEdit(id: string | null) {
    const base = id ? custom[id] : currentTheme();
    editingId = id;
    setThemeDraft({ ...base, name: id ? base.name : "My theme" });
    refresh();
  }

  function finishEdit() {
    editingId = null;
    setThemeDraft(null);
    refresh();
  }

  function form(): HTMLElement {
    const box = el("div", "theme-form");
    const name = el("input", "pref-input theme-name-input");
    name.type = "text";
    name.maxLength = 24;
    name.spellcheck = false;
    name.placeholder = "Theme name";
    name.value = draft!.name;
    name.addEventListener("input", () => {
      if (draft) draft.name = name.value;
    });

    const preview = createCodePreview(draft!);
    const fields = el("div", "theme-fields");
    COLORS.forEach(([key, label]) => {
      const row = el("label", "theme-field");
      const input = el("input", "theme-color");
      input.type = "color";
      input.value = draft![key];
      input.addEventListener("input", () => {
        if (!draft) return;
        draft[key] = input.value;
        draft.light = isLight(draft.bg);
        preview.tint(draft);
        setThemeDraft({ ...draft });
      });
      row.append(input, el("span", "theme-field-label", label));
      fields.append(row);
    });
    const editor = el("div", "theme-editor");
    editor.append(fields, preview.element);

    const actions = el("div", "pref-actions");
    const save = el("button", "settings-reset", "Save theme");
    save.type = "button";
    save.addEventListener("click", () => {
      if (!draft) return;
      const id = addCustom({ ...draft, name: name.value }, editingId ?? undefined);
      editingId = null;
      setThemeDraft(null);
      set("theme", id);
      notify("success", "Theme saved", `"${custom[id].name}" is now active.`);
      refresh();
    });
    const cancel = el("button", "settings-reset", "Cancel");
    cancel.type = "button";
    cancel.addEventListener("click", finishEdit);
    actions.append(save, cancel);

    box.append(el("p", "pref-note", editingId ? "Editing theme. The whole app previews your changes." : "New theme, starting from the current colours. The whole app previews your changes."), name, editor, actions);
    return box;
  }

  function tools(): HTMLElement {
    const bar = el("div", "theme-toolbar");
    const create = el("button", "settings-reset", "New theme");
    create.type = "button";
    create.addEventListener("click", () => startEdit(null));

    const importBox = el("span", "theme-import");
    const code = el("input", "pref-input");
    code.type = "text";
    code.spellcheck = false;
    code.placeholder = "Paste a volt-theme: code";
    const run = el("button", "settings-reset", "Import");
    run.type = "button";
    const doImport = () => {
      const theme = decodeTheme(code.value);
      if (!theme) {
        notify("error", "Import failed", "That is not a valid Volt theme code.");
        return;
      }
      const id = addCustom(theme);
      set("theme", id);
      notify("success", "Theme imported", `"${theme.name}" was added and applied.`);
      refresh();
    };
    run.addEventListener("click", doImport);
    code.addEventListener("keydown", (event) => {
      if (event.key === "Enter") doImport();
    });
    importBox.append(code, run);
    bar.append(create, importBox);
    return bar;
  }

  if (draft) return [form()];

  const mine = Object.entries(custom);
  const entries = Object.entries(THEMES);
  const out: HTMLElement[] = [
    el("p", "pref-note", "Colours the whole interface and the code editor. Volt is the original look."),
    tools(),
  ];
  if (mine.length) out.push(group("Your themes", mine));
  out.push(group("Dark", entries.filter(([, t]) => !t.light)), group("Light", entries.filter(([, t]) => t.light)));
  cards.get(themeId())?.classList.add("on");
  return out;
}

export function createSettingsView(): HTMLElement {
  const wrapper = el("section", "view view-settings");
  const shell = el("div", "set-shell");
  const nav = el("nav", "set-nav");
  const mark = el("span", "set-mark");
  const pane = el("div", "set-pane");
  const heading = el("h1", "set-heading");
  const body = el("div", "set-body");

  const groups: { title: string; build: () => HTMLElement[] }[] = [
    ...SECTIONS.map((section) => ({ title: section.title, build: () => section.options.map(row) })),
    { title: "Themes", build: () => themeSection(() => body.replaceChildren(...groups[current].build())) },
    { title: "AI / MCP", build: () => [mcpSection()] },
    { title: "Data", build: dataSection },
  ];
  let current = 0;

  function dataSection(): HTMLElement[] {
    const actions = el("div", "pref-actions");
    const reset = el("button", "settings-reset", "Reset to defaults");
    reset.type = "button";
    reset.addEventListener("click", () => {
      Object.assign(settings, DEFAULTS);
      applySettings();
      applyAlwaysOnTop();
      saveSettings();
      show(current);
    });
    actions.append(reset);
    const note = el("p", "pref-note", "Puts every preference back to its original value. Scripts and files are not touched.");
    return [note, actions];
  }

  const tabs = groups.map((group, index) => {
    const tab = el("button", "set-tab");
    tab.innerHTML = TAB_ICONS[group.title] ?? "";
    tab.append(el("span", "set-tab-text", group.title));
    tab.type = "button";
    tab.addEventListener("click", () => show(index));
    return tab;
  });

  function show(index: number) {
    if (draft) setThemeDraft(null);
    current = index;
    tabs.forEach((tab, i) => tab.classList.toggle("on", i === index));
    nav.style.setProperty("--i", String(index));
    nav.style.setProperty("--x", `${tabs[index].offsetLeft}px`);
    nav.style.setProperty("--w", `${tabs[index].offsetWidth}px`);
    heading.textContent = groups[index].title;
    body.replaceChildren(...groups[index].build());
    Array.from(body.children).forEach((child, i) => (child as HTMLElement).style.setProperty("--d", `${i * 40}ms`));
    pane.scrollTop = 0;
    heading.classList.remove("enter");
    void heading.offsetWidth;
    heading.classList.add("enter");
  }

  nav.append(mark, ...tabs);
  pane.append(heading, body);
  shell.append(nav, pane);
  wrapper.append(shell);
  show(0);
  requestAnimationFrame(() => show(current));
  return wrapper;
}

// source by l8z4
