import { animate } from "./motion";
import { openUrl } from "@tauri-apps/plugin-opener";
import { settings } from "./settings";

export type NotificationType = "error" | "warning" | "info" | "success";

interface NotificationItem {
  id: number;
  type: NotificationType;
  title: string;
  message: string;
  time: Date;
  read: boolean;
  action?: NotificationAction;
  durationMs?: number;
}

export interface NotificationAction {
  label: string;
  /** Opened in the default browser when the button is pressed. */
  url: string;
}

const TOAST_DURATION_MS = 5000;
const TOAST_EXIT_MS = 200;
const MAX_TOASTS = 4;
const TEST_STAGGER_MS = 400;

function buildIcon(paths: string): string {
  return `<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">${paths}</svg>`;
}

const ICONS: Record<NotificationType, string> = {
  error: buildIcon(
    '<circle cx="12" cy="12" r="10" /><path d="m15 9-6 6" /><path d="m9 9 6 6" />'
  ),
  warning: buildIcon(
    '<path d="m21.73 18-8-14a2 2 0 0 0-3.48 0l-8 14A2 2 0 0 0 4 21h16a2 2 0 0 0 1.73-3" /><path d="M12 9v4" /><path d="M12 17h.01" />'
  ),
  info: buildIcon(
    '<circle cx="12" cy="12" r="10" /><path d="M12 16v-4" /><path d="M12 8h.01" />'
  ),
  success: buildIcon(
    '<circle cx="12" cy="12" r="10" /><path d="m9 12 2 2 4-4" />'
  ),
};

const TEST_NOTIFICATIONS: Array<Omit<NotificationItem, "id" | "time" | "read">> = [
  {
    type: "error",
    title: "Execution failed",
    message: "Script error at line 12: attempt to call a nil value.",
  },
  {
    type: "warning",
    title: "Deprecated function",
    message: "The function 'wait' is deprecated. Use 'task.wait' instead.",
  },
  {
    type: "info",
    title: "Volt is ready",
    message: "The editor has finished loading.",
  },
  {
    type: "success",
    title: "Script saved",
    message: "script.lua was saved successfully.",
  },
];

const items: NotificationItem[] = [];

let nextId = 1;
let bell: HTMLButtonElement;
let badge: HTMLElement;
let toastStack: HTMLElement;
let panel: HTMLElement;
let list: HTMLElement;

function createElement(tag: string, className: string, text?: string): HTMLElement {
  const element = document.createElement(tag);
  element.className = className;
  if (text !== undefined) element.textContent = text;
  return element;
}

function buildEntry(item: NotificationItem, className: string): HTMLElement {
  const entry = createElement("div", `${className} type-${item.type}`);

  const icon = createElement("span", "notification-icon");
  icon.innerHTML = ICONS[item.type];

  const body = createElement("div", "notification-body");
  const title = createElement("div", "notification-title", item.title);
  const message = createElement("div", "notification-message", item.message);
  body.append(title, message);

  const { action } = item;
  if (action) {
    const button = createElement("button", "notification-action", action.label) as HTMLButtonElement;
    button.type = "button";
    button.addEventListener("click", (event) => {
      event.stopPropagation();
      openUrl(action.url).catch((error) => {
        // Could not start the browser: keep the link usable by putting it on the clipboard.
        void navigator.clipboard.writeText(action.url).catch(() => {});
        notify("error", "Could not open the link", `${String(error)} The link was copied instead: ${action.url}`);
      });
      const toast = entry.closest<HTMLElement>(".toast");
      if (toast) dismissToast(toast);
    });
    body.append(button);
  }

  entry.append(icon, body);
  return entry;
}

function formatTime(date: Date): string {
  return date.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" });
}

function updateBadge() {
  const unread = items.filter((item) => !item.read).length;
  badge.textContent = unread > 9 ? "9+" : String(unread);
  badge.hidden = unread === 0;
}

function renderPanel() {
  list.replaceChildren();

  if (items.length === 0) {
    list.appendChild(createElement("div", "notification-empty", "No notifications"));
    return;
  }

  [...items].reverse().forEach((item) => {
    const entry = buildEntry(item, "notification-entry");
    const time = createElement("span", "notification-time", formatTime(item.time));
    entry.appendChild(time);
    list.appendChild(entry);
  });
}

function dismissToast(toast: HTMLElement) {
  if (!toast.isConnected) return;
  toast.classList.remove("visible");
  window.setTimeout(() => toast.remove(), TOAST_EXIT_MS);
}

function showToast(item: NotificationItem) {
  const toast = buildEntry(item, "toast");
  // Pressing a toast closes it and opens the notification list.
  toast.addEventListener("click", () => {
    dismissToast(toast);
    setPanelOpen(true);
  });
  toastStack.appendChild(toast);

  while (toastStack.children.length > MAX_TOASTS) {
    toastStack.firstElementChild?.remove();
  }

  const duration = item.durationMs ?? TOAST_DURATION_MS;
  toast.style.setProperty("--toast-ms", `${duration}ms`);
  requestAnimationFrame(() => toast.classList.add("visible"));
  window.setTimeout(() => dismissToast(toast), duration);
}

function setPanelOpen(open: boolean) {
  panel.classList.toggle("open", open);

  if (open) {
    items.forEach((item) => {
      item.read = true;
    });
    updateBadge();
    renderPanel();
  }
}

function clearAll() {
  items.length = 0;
  updateBadge();
  renderPanel();
}

export function notify(type: NotificationType, title: string, message: string, options: { action?: NotificationAction; durationMs?: number } = {}) {
  const item: NotificationItem = {
    id: nextId++,
    type,
    title,
    message,
    time: new Date(),
    read: panel.classList.contains("open"),
    ...options,
  };

  items.push(item);
  updateBadge();
  animate(
    bell.querySelector("svg"),
    [0, 16, -13, 8, -4, 0].map((angle) => ({ transform: `rotate(${angle}deg)`, transformOrigin: "50% 10%" })),
    700,
  );
  animate(badge, [{ transform: "scale(0.4)" }, { transform: "scale(1.25)" }, { transform: "scale(1)" }], 420);
  renderPanel();
  if (settings.toasts) showToast(item);
}

export function loadTestNotifications() {
  TEST_NOTIFICATIONS.forEach((item, index) => {
    window.setTimeout(
      () => notify(item.type, item.title, item.message),
      index * TEST_STAGGER_MS
    );
  });
}

export function setupNotifications() {
  const bellButton = document.querySelector<HTMLButtonElement>("#btn-notifications");
  const badgeElement = document.querySelector<HTMLElement>(".notification-badge");
  if (!bellButton || !badgeElement) return;

  bell = bellButton;
  badge = badgeElement;

  toastStack = createElement("div", "toast-stack");

  panel = createElement("div", "notification-panel");
  const header = createElement("div", "notification-header");
  const heading = createElement("span", "notification-heading", "Notifications");
  const clearButton = createElement("button", "notification-clear", "Clear all");
  header.append(heading, clearButton);

  list = createElement("div", "notification-list");
  panel.append(header, list);

  document.body.append(toastStack, panel);

  bell.addEventListener("click", () => setPanelOpen(!panel.classList.contains("open")));
  clearButton.addEventListener("click", clearAll);

  document.addEventListener("mousedown", (event) => {
    const target = event.target as Node;
    if (panel.contains(target) || bell.contains(target)) return;
    setPanelOpen(false);
  });

  updateBadge();
  renderPanel();
  startDiscordReminder();
}

// Once at start-up and then every few minutes, a toast with a button that opens the Discord invite in the browser.
const DISCORD_URL = "https://discord.gg/cs7Jhuqaxd";
const DISCORD_EVERY_MS = 5 * 60 * 1000;
const DISCORD_FIRST_MS = 4000; // once shortly after the app starts
const DISCORD_TOAST_MS = 15000;
let discordTimer = 0;

function showDiscordReminder() {
  // Do not pile up: skip this round if the previous reminder is still on screen.
  if (toastStack.querySelector(".toast .notification-action")) return;
  notify("info", "Enjoying Volt?", "Join my Discord.", {
    action: { label: "Join now", url: DISCORD_URL },
    durationMs: DISCORD_TOAST_MS,
  });
}

function startDiscordReminder() {
  if (discordTimer) return;
  window.setTimeout(showDiscordReminder, DISCORD_FIRST_MS);
  discordTimer = window.setInterval(showDiscordReminder, DISCORD_EVERY_MS);
}

// source by l8z4