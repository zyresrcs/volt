import { invoke } from "@tauri-apps/api/core";
import { listen } from "@tauri-apps/api/event";
import { notify } from "./notifications";
import { animate } from "./motion";
import { settings } from "./settings";

export type Level = "info" | "warn" | "error" | "success";

interface Line {
  level: Level;
  text: string;
  time: Date;
  count: number;
  element: HTMLElement;
  badge: HTMLElement;
}

interface Status {
  connected: boolean;
  ingame: boolean;
  maxclients: number;
}

const status: Status = { connected: false, ingame: false, maxclients: 0 };
const lines: Line[] = [];
const statusListeners = new Set<(s: Readonly<Status>) => void>();
const logListeners = new Set<(level: Level, text: string) => void>();

let listEl: HTMLElement | null = null;
const pills = new Set<HTMLElement>();

export function onStatus(fn: (s: Readonly<Status>) => void): () => void {
  statusListeners.add(fn);
  fn(status);
  return () => statusListeners.delete(fn);
}

/** Every message that reaches the Output panel is also offered here (the terminal shows the replies to its commands). */
export function onLog(fn: (level: Level, text: string) => void): () => void {
  logListeners.add(fn);
  return () => logListeners.delete(fn);
}

export function currentStatus(): Readonly<Status> {
  return status;
}

export function isAttached(): boolean {
  return status.connected;
}

function statusText(): { text: string; cls: string } {
  if (!status.connected) return { text: "Not attached", cls: "off" };
  return status.ingame
    ? { text: `In game (${status.maxclients} slots)`, cls: "game" }
    : { text: "Attached (menu)", cls: "on" };
}

function paintPills() {
  const { text, cls } = statusText();
  pills.forEach((pill) => {
    pill.textContent = text;
    pill.className = `status-pill ${cls}`;
  });
  statusListeners.forEach((fn) => fn(status));
}

function formatTime(date: Date): string {
  return date.toLocaleTimeString([], { hour12: false });
}

function normalizeLevel(level: string): Level {
  return level === "warn" || level === "error" || level === "success" ? level : "info";
}

export function log(level: Level | string, text: string) {
  const lvl = normalizeLevel(level);
  logListeners.forEach((fn) => fn(lvl, text));
  const last = lines[lines.length - 1];
  if (last && last.level === lvl && last.text === text) {
    last.count += 1;
    last.badge.textContent = `\u00d7${last.count}`;
    last.badge.hidden = false;
    animate(last.badge, [{ transform: "scale(1.4)", color: "#ffffff" }, { transform: "scale(1)" }], 280);
    return;
  }

  const element = document.createElement("div");
  element.className = `console-line level-${lvl}`;
  const time = document.createElement("span");
  time.className = "console-time";
  const now = new Date();
  time.textContent = formatTime(now);
  const body = document.createElement("span");
  body.className = "console-text";
  body.textContent = text;
  const badge = document.createElement("span");
  badge.className = "console-count";
  badge.hidden = true;
  element.append(time, body, badge);

  lines.push({ level: lvl, text, time: now, count: 1, element, badge });
  if (listEl) {
    const stick = settings.autoScroll && listEl.scrollTop + listEl.clientHeight >= listEl.scrollHeight - 24;
    listEl.appendChild(element);
    animate(element, [{ opacity: 0, transform: "translateX(-8px)" }, { opacity: 1, transform: "none" }], 260);
    while (lines.length > settings.consoleMaxLines) lines.shift()?.element.remove();
    if (stick) listEl.scrollTop = listEl.scrollHeight;
  } else {
    while (lines.length > settings.consoleMaxLines) lines.shift();
  }
}

export function clearConsole() {
  lines.splice(0).forEach((l) => l.element.remove());
}

export function createStatusPill(): HTMLElement {
  const pill = document.createElement("span");
  pills.add(pill);
  paintPills();
  return pill;
}

export function createConsolePanel(): HTMLElement {
  const panel = document.createElement("div");
  panel.className = "console-panel";

  const header = document.createElement("div");
  header.className = "console-header";
  const title = document.createElement("span");
  title.className = "console-title";
  title.textContent = "Output";
  const spacer = document.createElement("span");
  spacer.className = "console-spacer";

  const resetBtn = document.createElement("button");
  resetBtn.className = "console-btn";
  resetBtn.textContent = "Reset Lua";
  resetBtn.addEventListener("click", async () => {
    try {
      await invoke("reset_lua");
    } catch (error) {
      notify("error", "Reset failed", String(error));
    }
  });

  const clearBtn = document.createElement("button");
  clearBtn.className = "console-btn";
  clearBtn.textContent = "Clear";
  clearBtn.addEventListener("click", clearConsole);

  const FILTERS: [string, string][] = [["all", "All"], ["warn", "Warnings+"], ["error", "Errors"]];
  let filterIndex = 0;
  const filterBtn = document.createElement("button");
  filterBtn.className = "console-btn";
  filterBtn.textContent = FILTERS[0][1];

  const copyBtn = document.createElement("button");
  copyBtn.className = "console-btn";
  copyBtn.textContent = "Copy";
  copyBtn.addEventListener("click", async () => {
    const mode = FILTERS[filterIndex][0];
    const keep = (l: Line) => mode === "all" || l.level === "error" || (mode === "warn" && l.level === "warn");
    const text = lines.filter(keep).map((l) => `${formatTime(l.time)} ${l.text}${l.count > 1 ? ` (x${l.count})` : ""}`).join("\n");
    try {
      await navigator.clipboard.writeText(text);
      copyBtn.textContent = "Copied";
      window.setTimeout(() => (copyBtn.textContent = "Copy"), 900);
    } catch (error) {
      notify("error", "Copy failed", String(error));
    }
  });

  header.append(title, createStatusPill(), spacer, filterBtn, copyBtn, resetBtn, clearBtn);

  const list = document.createElement("div");
  list.className = "console-list";
  list.append(...lines.map((l) => l.element));
  listEl = list;
  list.scrollTop = list.scrollHeight;

  filterBtn.addEventListener("click", () => {
    filterIndex = (filterIndex + 1) % FILTERS.length;
    list.dataset.filter = FILTERS[filterIndex][0];
    filterBtn.textContent = FILTERS[filterIndex][1];
    list.scrollTop = list.scrollHeight;
  });

  panel.append(header, list);
  return panel;
}

let initialized = false;

export async function initBridgeEvents() {
  if (initialized) return;
  initialized = true;

  await listen<{ level: string; text: string }>("volt-message", (event) => {
    log(event.payload.level, event.payload.text);
  });

  await listen<{ connected: boolean }>("volt-status", (event) => {
    const was = status.connected;
    status.connected = event.payload.connected;
    if (!status.connected) status.ingame = false;
    paintPills();
    if (was !== status.connected) {
      if (status.connected) notify("success", "Attached", "Volt is connected to Left 4 Dead 2.");
      else notify("warning", "Detached", "The game closed or the host was unloaded.");
    }
  });

  await listen<{ ingame: boolean; maxclients: number }>("volt-state", (event) => {
    status.ingame = event.payload.ingame;
    status.maxclients = event.payload.maxclients ?? 0;
    paintPills();
  });

  await listen<{ id: number; ok: boolean; err: string }>("volt-result", (event) => {
    if (event.payload.ok) return;
    const firstLine = (event.payload.err || "Script failed").split("\n")[0];
    notify("error", "Execution failed", firstLine);
  });

  try {
    status.connected = await invoke<boolean>("bridge_connected");
    paintPills();
  } catch {
  }
}

// source by l8z4