import "@fontsource/inter/400.css";
import "@fontsource/inter/500.css";
import "@fontsource/space-grotesk/500.css";
import { invoke } from "@tauri-apps/api/core";
import { getCurrentWindow } from "@tauri-apps/api/window";
import { notify, setupNotifications } from "./notifications";
import { createConsolePanel, clearConsole, createStatusPill, initBridgeEvents, isAttached, log, onStatus } from "./console";
import { apiIndex, createLuaDocView } from "./luadoc";
import { createCvarsView } from "./cvars";
import { animate } from "./motion";
import { createSettingsView, loadSettings, registerEditorFrame, settings } from "./settings";
import { askText, confirmUnload } from "./confirm";
import { createFilesPanel, openExternal, saveActive } from "./files";
import { createTerminalPanel } from "./terminal";
import { createDock } from "./dock";
import { createChangelogPanel } from "./changelog";

const appWindow = getCurrentWindow();

const MAXIMIZE_GLYPH = "\uE922";
const RESTORE_GLYPH = "\uE923";

type ViewId = "home" | "editor" | "lua-doc" | "cvars" | "settings";

interface ViewDefinition {
  create: () => HTMLElement;
  onShow?: (element: HTMLElement) => void;
}

interface EditorWindow extends Window {
  GetCode?: () => string;
  ClearCode?: () => void;
  OpenFile?: (path: string | null, name: string, content: string) => void;
  MarkSaved?: (path: string) => void;
  FocusEditor?: () => void;
}

interface PickerHandle {
  name: string;
  getFile: () => Promise<File>;
}

interface FilePickerWindow extends Window {
  showOpenFilePicker?: (options?: object) => Promise<PickerHandle[]>;
}

interface EditorTool {
  id: string;
  label: string;
  icon: string;
  group: "left" | "right";
  action: (editorWindow: EditorWindow) => void | Promise<void>;
}

const LUA_FILE_TYPES = [
  {
    description: "Lua scripts",
    accept: { "text/plain": [".lua", ".luau", ".txt"] },
  },
];

const ICON_ROCKET = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-rocket preview-icon">
  <path d="M12 15v5s3.03-.55 4-2c1.08-1.62 0-5 0-5" />
  <path d="M4.5 16.5c-1.5 1.26-2 5-2 5s3.74-.5 5-2c.71-.84.7-2.13-.09-2.91a2.18 2.18 0 0 0-2.91-.09" />
  <path d="M9 12a22 22 0 0 1 2-3.95A12.88 12.88 0 0 1 22 2c0 2.72-.78 7.5-6 11a22.4 22.4 0 0 1-4 2z" />
  <path d="M9 12H4s.55-3.03 2-4c1.62-1.08 5 .05 5 .05" />
</svg>`;

const ICON_PLAY = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-circle-play preview-icon">
  <path d="M9 9.003a1 1 0 0 1 1.517-.859l4.997 2.997a1 1 0 0 1 0 1.718l-4.997 2.997A1 1 0 0 1 9 14.996z" />
  <circle cx="12" cy="12" r="10" />
</svg>`;

const ICON_LINK = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-cloud-download preview-icon">
  <path d="M12 13v8l-4-4" />
  <path d="m12 21 4-4" />
  <path d="M4.393 15.269A7 7 0 1 1 15.71 8h1.79a4.5 4.5 0 0 1 2.436 8.284" />
</svg>`;

const ICON_ERASER = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-eraser preview-icon">
  <path d="M21 21H8a2 2 0 0 1-1.42-.587l-3.994-3.999a2 2 0 0 1 0-2.828l10-10a2 2 0 0 1 2.829 0l5.999 6a2 2 0 0 1 0 2.828L12.834 21" />
  <path d="m5.082 11.09 8.828 8.828" />
</svg>`;

const ICON_FOLDER_OPEN = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-folder-open preview-icon">
  <path d="m6 14 1.5-2.9A2 2 0 0 1 9.24 10H20a2 2 0 0 1 1.94 2.5l-1.54 6a2 2 0 0 1-1.95 1.5H4a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h3.9a2 2 0 0 1 1.69.9l.81 1.2a2 2 0 0 0 1.67.9H18a2 2 0 0 1 2 2v2" />
</svg>`;

const ICON_SAVE = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-save preview-icon">
  <path d="M15.2 3a2 2 0 0 1 1.4.6l3.8 3.8a2 2 0 0 1 .6 1.4V19a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2z" />
  <path d="M17 21v-7a1 1 0 0 0-1-1H8a1 1 0 0 0-1 1v7" />
  <path d="M7 3v4a1 1 0 0 0 1 1h7" />
</svg>`;

const ICON_POWER = `
<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" class="lucide lucide-power preview-icon">
  <path d="M12 2v10" />
  <path d="M18.4 6.6a9 9 0 1 1-12.77.04" />
</svg>`;

const ICON_VOLT = `
<svg class="home-logo" viewBox="88 34 224 332" xmlns="http://www.w3.org/2000/svg" aria-hidden="true">
  <path class="icon-bottom" d="M220.22 262.801C221.805 266.569 217.385 270.008 214.123 267.545L173.837 237.126C172.018 235.753 169.422 236.174 168.13 238.052L98.1015 339.881C95.4433 343.746 89.4502 340.668 91.0435 336.256L161.505 141.132C162.742 137.706 167.542 137.582 168.954 140.939L220.22 262.801Z" fill="currentColor"></path>
  <path d="M175.952 138.528C174.32 134.791 178.672 131.294 181.97 133.693L223.448 163.859C225.254 165.172 227.785 164.752 229.071 162.927L302.095 59.2377C304.787 55.4157 310.728 58.525 309.122 62.9151L236.786 260.652C235.546 264.041 230.807 264.185 229.364 260.878L175.952 138.528Z" fill="currentColor"></path>
</svg>`;

const views = new Map<ViewId, HTMLElement>();

function isAbortError(error: unknown): boolean {
  return error instanceof DOMException && error.name === "AbortError";
}

async function injectEditor() {
  log("info", "Looking for Left 4 Dead 2...");
  try {
    const message = await invoke<string>("inject");
    log("info", message);
  } catch (error) {
    const text = String(error);
    log("error", text);
    notify("error", "Inject failed", text);
  }
}

// Detaches the Lua host (menu.dll) from the game. Asks whether to also close Left 4 Dead 2 itself.
async function unloadEditor() {
  if (!isAttached()) {
    const text = "Not attached to the game.";
    log("warn", text);
    notify("warning", "Not attached", text);
    return;
  }

  const choice = settings.confirmUnload ? await confirmUnload() : "unload";
  if (choice === "cancel") return;

  const quitGame = choice === "unload_and_quit";
  try {
    await invoke("unload", { quitGame });
    log("info", quitGame ? "Unloaded and closed Left 4 Dead 2." : "Unloaded the module from the game.");
  } catch (error) {
    const text = String(error);
    log("error", text);
    notify("error", "Unload failed", text);
  }
}

async function runScript(editorWindow: EditorWindow) {
  const code = editorWindow.GetCode?.();
  if (!code || !code.trim()) return;

  if (!isAttached()) {
    const text = "Not attached to the game. Press Inject first.";
    log("warn", text);
    notify("warning", "Not attached", text);
    return;
  }

  if (settings.clearOnRun) clearConsole();

  try {
    await invoke("execute_script", { code });
  } catch (error) {
    const text = String(error);
    log("error", text);
    notify("error", "Run failed", text);
  }
}

const MAX_REMOTE_BYTES = 512 * 1024;
const REMOTE_TIMEOUT_MS = 10000;

async function runFromUrl(editorWindow: EditorWindow) {
  const answer = await askText("Run from URL", "Link to a .lua file. It is downloaded and run in the game.", "https://");
  if (answer === null) {
    editorWindow.FocusEditor?.();
    return;
  }

  let url: URL;
  try {
    url = new URL(answer.trim());
  } catch {
    notify("error", "Invalid link", "That is not a valid URL.");
    return;
  }
  if (url.protocol !== "https:") {
    notify("error", "Invalid link", "Only https links are allowed.");
    return;
  }

  if (!isAttached()) {
    const text = "Not attached to the game. Press Inject first.";
    log("warn", text);
    notify("warning", "Not attached", text);
    return;
  }

  const controller = new AbortController();
  const timer = window.setTimeout(() => controller.abort(), REMOTE_TIMEOUT_MS);
  try {
    const response = await fetch(url, { cache: "no-cache", signal: controller.signal });
    if (!response.ok) throw new Error(`HTTP ${response.status}`);
    const code = await response.text();
    if (!code.trim()) throw new Error("the file is empty");
    if (code.length > MAX_REMOTE_BYTES) throw new Error("the file is larger than 512 KB");

    if (settings.clearOnRun) clearConsole();
    log("info", `Running ${url.host}${url.pathname} (${code.length} bytes)`);
    await invoke("execute_script", { code });
  } catch (error) {
    const text = isAbortError(error) ? "The download timed out." : `${String(error)}. The site may not allow downloads from apps; raw GitHub links work.`;
    log("error", text);
    notify("error", "Run from URL failed", text);
  } finally {
    window.clearTimeout(timer);
  }
}

function clearScript(editorWindow: EditorWindow) {
  editorWindow.ClearCode?.();
}

async function openScript(_editorWindow: EditorWindow) {
  // pick a file from anywhere: it opens as a new script and Save copies it into the scripts folder
  const picker = window as FilePickerWindow;
  if (!picker.showOpenFilePicker) return;

  try {
    const [handle] = await picker.showOpenFilePicker({ types: LUA_FILE_TYPES, multiple: false });
    if (!handle) return;
    const file = await handle.getFile();
    await openExternal(handle.name, await file.text());
  } catch (error) {
    if (!isAbortError(error)) console.error("Failed to open script:", error);
  }
}

async function saveScript(_editorWindow: EditorWindow) {
  await saveActive();
}

const editorTools: EditorTool[] = [
  { id: "inject", label: "Inject", icon: ICON_ROCKET, group: "left", action: injectEditor },
  { id: "run", label: "Run", icon: ICON_PLAY, group: "left", action: runScript },
  { id: "url", label: "Run from URL", icon: ICON_LINK, group: "left", action: runFromUrl },
  { id: "unload", label: "Unload module", icon: ICON_POWER, group: "left", action: unloadEditor },
  { id: "clear", label: "Clear", icon: ICON_ERASER, group: "right", action: clearScript },
  { id: "open", label: "Open", icon: ICON_FOLDER_OPEN, group: "right", action: openScript },
  { id: "save", label: "Save", icon: ICON_SAVE, group: "right", action: saveScript },
];

const editorShortcuts: Record<string, EditorTool["action"]> = {
  "editor-run": runScript,
  "editor-save": saveScript,
};

function createHomeView(): HTMLElement {
  const wrapper = document.createElement("section");
  wrapper.className = "view view-placeholder";

  const logo = document.createElement("div");
  logo.innerHTML = ICON_VOLT;

  const heading = document.createElement("h1");
  heading.className = "placeholder-title";
  heading.textContent = "Volt";

  const text = document.createElement("p");
  text.className = "placeholder-text";
  text.textContent = "Lua scripting for Left 4 Dead 2 (offline).";

  const state = document.createElement("div");
  state.className = "home-status";
  state.append(createStatusPill());

  const steps = document.createElement("ol");
  steps.className = "home-steps";
  ["Start Left 4 Dead 2 and load a map.", "Open the Editor and press Inject.", "Write a script and press Run. Output appears below the editor."].forEach((t) => {
    const li = document.createElement("li");
    li.textContent = t;
    steps.append(li);
  });

  const hint = document.createElement("p");
  hint.className = "placeholder-text";
  onStatus((s) => {
    hint.textContent = s.connected ? (s.ingame ? "Ready: scripts run on the game thread." : "Attached. Load a map to run scripts against the game.") : "";
  });

  const main = document.createElement("div");
  main.className = "home-main";
  main.append(logo, heading, text, state, steps, hint);
  wrapper.append(main, createChangelogPanel());
  window.setTimeout(() => wrapper.classList.add("settled"), 2600);
  return wrapper;
}

function createToolButton(tool: EditorTool, frame: HTMLIFrameElement): HTMLButtonElement {
  const button = document.createElement("button");
  button.className = "tool-btn";
  button.dataset.tool = tool.id;
  button.setAttribute("aria-label", tool.label);
  button.innerHTML = tool.icon;

  button.addEventListener("click", async () => {
    const editorWindow = frame.contentWindow as EditorWindow | null;
    if (!editorWindow) return;

    animate(
      button.querySelector("svg"),
      [{ transform: "scale(0.7)" }, { transform: "scale(1.15)" }, { transform: "scale(1)" }],
      360,
    );

    await tool.action(editorWindow);
    editorWindow.FocusEditor?.();
  });

  return button;
}


function createEditorToolbar(frame: HTMLIFrameElement): HTMLElement {
  const toolbar = document.createElement("div");
  toolbar.className = "editor-toolbar";

  const groups = {
    left: document.createElement("div"),
    right: document.createElement("div"),
  };

  groups.left.className = "tool-group";
  groups.right.className = "tool-group";

  editorTools.forEach((tool) => {
    groups[tool.group].appendChild(createToolButton(tool, frame));
  });

  toolbar.append(groups.left, groups.right);
  return toolbar;
}

function createEditorView(): HTMLElement {
  const wrapper = document.createElement("section");
  wrapper.className = "view view-editor";

  const frame = document.createElement("iframe");
  frame.className = "editor-frame";
  frame.src = "/editor.html";
  // hand the documented API to the editor (autocomplete / hover / signature help)
  frame.addEventListener("load", () => {
    (frame.contentWindow as (Window & { VOLT_API?: unknown }) | null)!.VOLT_API = apiIndex();
  });
  registerEditorFrame(frame);

  window.addEventListener("message", async (event: MessageEvent) => {
    if (event.source !== frame.contentWindow) return;

    const action = editorShortcuts[event.data?.type];
    const editorWindow = frame.contentWindow as EditorWindow | null;
    if (!action || !editorWindow) return;

    await action(editorWindow);
    editorWindow.FocusEditor?.();
  });

  const sidebar = createFilesPanel(() => frame.contentWindow as EditorWindow | null);

  // toolbar on top; below it the script list on the left and, on the right, the editor over the dock (Output | Terminal)
  const stage = document.createElement("div");
  stage.className = "editor-stage";
  stage.append(frame);
  const work = document.createElement("div");
  work.className = "editor-work";
  work.append(stage, createDock(createConsolePanel(), createTerminalPanel()));
  const main = document.createElement("div");
  main.className = "editor-main";
  main.append(sidebar, work);

  wrapper.append(createEditorToolbar(frame), main);
  return wrapper;
}

const viewDefinitions: Record<ViewId, ViewDefinition> = {
  home: {
    create: createHomeView,
  },
  editor: {
    create: createEditorView,
    onShow: (element) => {
      const frame = element.querySelector<HTMLIFrameElement>(".editor-frame");
      frame?.contentWindow?.focus();
    },
  },
  "lua-doc": {
    create: createLuaDocView,
  },
  cvars: {
    create: createCvarsView,
  },
  settings: {
    create: createSettingsView,
  },
};

function showView(content: HTMLElement, id: ViewId) {
  let element = views.get(id);

  if (!element) {
    element = viewDefinitions[id].create();
    views.set(id, element);
    content.appendChild(element);
  }

  views.forEach((view) => view.classList.remove("active"));
  element.classList.add("active");

  viewDefinitions[id].onShow?.(element);
}

async function syncMaximizeButton(button: HTMLButtonElement) {
  const maximized = await appWindow.isMaximized();
  button.textContent = maximized ? RESTORE_GLYPH : MAXIMIZE_GLYPH;
  button.setAttribute("aria-label", maximized ? "Restore" : "Maximize");
}

function setupNavigation() {
  const content = document.querySelector<HTMLElement>(".content");
  const buttons = document.querySelectorAll<HTMLButtonElement>(".nav-btn");
  if (!content) return;

  buttons.forEach((button) => {
    button.addEventListener("click", () => {
      const id = button.dataset.view as ViewId | undefined;
      if (!id || !(id in viewDefinitions)) return;

      buttons.forEach((other) => other.classList.remove("active"));
      button.classList.add("active");
      showView(content, id);
    });
  });

  const initial = document.querySelector<HTMLButtonElement>(".nav-btn.active");
  showView(content, (initial?.dataset.view as ViewId | undefined) ?? "home");
}

window.addEventListener("DOMContentLoaded", () => {
  const titlebar = document.querySelector<HTMLElement>(".titlebar");
  const btnMin = document.querySelector<HTMLButtonElement>("#btn-min");
  const btnMax = document.querySelector<HTMLButtonElement>("#btn-max");
  const btnClose = document.querySelector<HTMLButtonElement>("#btn-close");
  if (!titlebar || !btnMin || !btnMax || !btnClose) return;

  titlebar.addEventListener("mousedown", (e) => {
    if (e.button !== 0) return;
    if ((e.target as HTMLElement).closest(".ctrl, .nav-btn")) return;
    if (e.detail === 2) {
      appWindow.toggleMaximize();
    } else {
      appWindow.startDragging();
    }
  });

  btnMin.addEventListener("click", () => appWindow.minimize());
  btnMax.addEventListener("click", () => appWindow.toggleMaximize());
  btnClose.addEventListener("click", () => appWindow.close());

  appWindow.onResized(() => syncMaximizeButton(btnMax));
  syncMaximizeButton(btnMax);

  loadSettings();
  setupNavigation();
  setupNotifications();

  document.addEventListener("contextmenu", (event) => {
    const target = event.target as Element | null;
    if (target?.closest(".files-list, .ctx-menu, .editor-stage")) return;
    event.preventDefault();
  });
  void initBridgeEvents();
});

// source by l8z4