// The script list next to the editor. Every script lives in the scripts folder (see scripts.rs); Save always writes there.
import { invoke } from "@tauri-apps/api/core";
import { askConfirm, askText } from "./confirm";
import { log } from "./console";
import { notify } from "./notifications";

export interface EditorApi {
  GetCode?: () => string;
  OpenFile?: (path: string | null, name: string, content: string) => void;
  MarkSaved?: (path: string) => void;
  FocusEditor?: () => void;
}

interface ScriptInfo { name: string; size: number }
interface Meta { categories: { cats: string[]; map: Record<string, string> }; autoload: string[] }

const DEFAULT_NAME = "untitled.lua";

let editorApi: () => EditorApi | null = () => null;
let listEl: HTMLElement | null = null;
let titleEl: HTMLElement | null = null;
let files: ScriptInfo[] = [];
let active: string | null = null;      // file name in the scripts folder, null = a new unsaved script
let saved = "";                        // content as last read from / written to disk
let timer = 0;
let syncTimer = 0;
let lastKey = "";
let meta: Meta = { categories: { cats: [], map: {} }, autoload: [] };
let collapsed: Record<string, boolean> = JSON.parse(localStorage.getItem("volt.collapsed") ?? "{}");
let ctxEl: HTMLElement | null = null;

const code = () => editorApi()?.GetCode?.() ?? "";
export const isDirty = () => code() !== saved;

function formatSize(n: number): string {
  return n < 1024 ? `${n} B` : `${(n / 1024).toFixed(1)} KB`;
}

const metaKey = () => `${meta.autoload.join(",")}|${meta.categories.cats.join(",")}|${JSON.stringify(meta.categories.map)}`;
const stateKey = () => `${active}|${isDirty()}|${files.map((f) => f.name + f.size).join(",")}|${metaKey()}|${JSON.stringify(collapsed)}`;

function categoryOf(name: string): string { return meta.categories.map[name] ?? ""; }

function fileRow(file: ScriptInfo, dirty: boolean): HTMLElement {
  const item = document.createElement("div");
  item.className = "file-item" + (file.name === active ? " on" : "");
  item.append(label(file.name));
  if (meta.autoload.includes(file.name)) {
    const badge = document.createElement("span");
    badge.className = "file-auto";
    badge.textContent = "auto";
    badge.title = "Loads by itself when you are in a map";
    item.append(badge);
  }
  const info = document.createElement("span");
  info.className = "file-meta";
  info.textContent = file.name === active && dirty ? "\u25CF" : formatSize(file.size);
  if (file.name === active && dirty) info.classList.add("dirty");
  const remove = document.createElement("button");
  remove.className = "file-del";
  remove.type = "button";
  remove.innerHTML = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M18 6 6 18"/><path d="m6 6 12 12"/></svg>';
  remove.addEventListener("click", (event) => {
    event.stopPropagation();
    void removeFile(file.name);
  });
  item.append(info, remove);
  item.addEventListener("click", () => void openFile(file.name));
  item.addEventListener("contextmenu", (event) => {
    event.preventDefault();
    event.stopPropagation();
    showMenu(event.clientX, event.clientY, fileMenu(file.name));
  });
  return item;
}

function paint() {
  if (!listEl) return;
  const dirty = isDirty();
  lastKey = stateKey();
  const scroll = listEl.scrollTop;
  listEl.replaceChildren();

  if (active === null) {
    const draft = document.createElement("div");
    draft.className = "file-item on draft";
    draft.append(label(DEFAULT_NAME), Object.assign(document.createElement("span"), { className: "file-meta", textContent: dirty ? "unsaved" : "new" }));
    listEl.append(draft);
  }

  const known = new Set(meta.categories.cats);
  for (const f of files) { const c = categoryOf(f.name); if (c) known.add(c); }
  const loose = files.filter((f) => !categoryOf(f.name));
  loose.forEach((file) => listEl!.append(fileRow(file, dirty)));

  [...known].sort((x, y) => (x === "Main" ? -1 : y === "Main" ? 1 : x.localeCompare(y))).forEach((cat) => {
    const inCat = files.filter((f) => categoryOf(f.name) === cat);
    const head = document.createElement("div");
    head.className = "cat-head" + (collapsed[cat] ? " shut" : "");
    head.innerHTML = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="m6 9 6 6 6-6"/></svg>';
    head.append(Object.assign(document.createElement("span"), { className: "cat-name", textContent: cat }), Object.assign(document.createElement("span"), { className: "cat-count", textContent: String(inCat.length) }));
    head.addEventListener("click", () => {
      collapsed[cat] = !collapsed[cat];
      localStorage.setItem("volt.collapsed", JSON.stringify(collapsed));
      paint();
    });
    head.addEventListener("contextmenu", (event) => {
      event.preventDefault();
      event.stopPropagation();
      showMenu(event.clientX, event.clientY, categoryMenu(cat, inCat));
    });
    listEl!.append(head);
    if (!collapsed[cat]) inCat.forEach((file) => listEl!.append(fileRow(file, dirty)));
  });

  if (files.length === 0 && active !== null) {
    const empty = document.createElement("div");
    empty.className = "file-empty";
    empty.textContent = "No scripts yet.";
    listEl.append(empty);
  }
  if (titleEl) titleEl.textContent = String(files.length);
  listEl.scrollTop = scroll;
}

function label(text: string): HTMLElement {
  const span = document.createElement("span");
  span.className = "file-name";
  span.textContent = text;
  return span;
}

export async function refreshFiles(quiet = false) {
  try {
    files = await invoke<ScriptInfo[]>("list_scripts");
    meta = await invoke<Meta>("script_meta");
  } catch (error) {
    files = [];
    if (!quiet) notify("error", "Scripts folder", String(error));
  }
  if (!quiet || lastKey !== stateKey()) paint();
}

type MenuItem = { label: string; run?: () => void; check?: boolean; danger?: boolean; head?: boolean; sep?: boolean };

function closeMenu() {
  ctxEl?.remove();
  ctxEl = null;
  document.removeEventListener("mousedown", onOutside, true);
  document.removeEventListener("keydown", onMenuKey, true);
}
function onOutside(event: MouseEvent) { if (ctxEl && !ctxEl.contains(event.target as Node)) closeMenu(); }
function onMenuKey(event: KeyboardEvent) { if (event.key === "Escape") closeMenu(); }

function showMenu(x: number, y: number, items: MenuItem[]) {
  closeMenu();
  const menu = document.createElement("div");
  menu.className = "ctx-menu";
  for (const it of items) {
    if (it.sep) { menu.append(Object.assign(document.createElement("div"), { className: "ctx-sep" })); continue; }
    const row = document.createElement("div");
    row.className = "ctx-item" + (it.head ? " head" : "") + (it.danger ? " danger" : "");
    row.append(Object.assign(document.createElement("span"), { className: "ctx-check", textContent: it.check ? "\u2713" : "" }), Object.assign(document.createElement("span"), { textContent: it.label }));
    if (it.run && !it.head) row.addEventListener("click", () => { closeMenu(); it.run!(); });
    menu.append(row);
  }
  document.body.append(menu);
  const r = menu.getBoundingClientRect();
  menu.style.left = `${Math.max(4, Math.min(x, window.innerWidth - r.width - 4))}px`;
  menu.style.top = `${Math.max(4, Math.min(y, window.innerHeight - r.height - 4))}px`;
  ctxEl = menu;
  document.addEventListener("mousedown", onOutside, true);
  document.addEventListener("keydown", onMenuKey, true);
}

async function guard(action: () => Promise<unknown>, what: string) {
  try {
    await action();
  } catch (error) {
    notify("error", what, String(error));
  }
  await refreshFiles(true);
}

function fileMenu(name: string): MenuItem[] {
  const cur = categoryOf(name);
  const cats = new Set(meta.categories.cats);
  for (const f of files) { const c = categoryOf(f.name); if (c) cats.add(c); }
  const on = meta.autoload.includes(name);
  const items: MenuItem[] = [
    { label: "Run in game", run: () => void runScript(name) },
    { label: "Load automatically", check: on, run: () => void guard(() => invoke("set_autoload", { name, on: !on }), "Autoload") },
    { sep: true, label: "" },
    { label: "Category", head: true },
    ...[...cats].sort().map((c) => ({ label: c, check: c === cur, run: () => void guard(() => invoke("set_category", { name, category: c }), "Category") })),
    { label: "No category", check: cur === "", run: () => void guard(() => invoke("set_category", { name, category: "" }), "Category") },
    { label: "New category\u2026", run: () => void newCategory(name) },
    { sep: true, label: "" },
    { label: "Rename\u2026", run: () => void renameFile(name) },
    { label: "Duplicate", run: () => void guard(() => invoke("duplicate_script", { name }), "Duplicate") },
    { label: "Delete", danger: true, run: () => void removeFile(name) },
  ];
  return items;
}

function categoryMenu(cat: string, inCat: ScriptInfo[]): MenuItem[] {
  const allOn = inCat.length > 0 && inCat.every((f) => meta.autoload.includes(f.name));
  return [
    { label: cat, head: true },
    { label: allOn ? "Stop loading all automatically" : "Load all automatically", run: () => void guard(async () => { for (const f of inCat) await invoke("set_autoload", { name: f.name, on: !allOn }); }, "Autoload") },
    { label: "Run all in game", run: () => void (async () => { for (const f of inCat) await runScript(f.name); })() },
    { sep: true, label: "" },
    { label: "Delete category (scripts stay)", danger: true, run: () => void guard(() => invoke("delete_category", { category: cat }), "Category") },
  ];
}

async function runScript(name: string) {
  try {
    const content = await invoke<string>("read_script", { name });
    await invoke("execute_script", { code: content });
    log("info", `Ran ${name}`);
  } catch (error) {
    notify("error", `Could not run ${name}`, String(error));
  }
}

async function newCategory(name?: string) {
  const picked = await askText("New category", name ? `Category for ${name}.` : "Name of the category.", "", "");
  if (!picked) return;
  if (name) await guard(() => invoke("set_category", { name, category: picked }), "Category");
  else await guard(() => invoke("create_category", { category: picked }), "Category");
}

async function renameFile(name: string) {
  const picked = await askText("Rename script", `New name for ${name}.`, name.replace(/\.luau?$/i, ""), ".lua");
  if (!picked) return;
  try {
    const stored = await invoke<string>("rename_script", { name, newName: picked });
    if (name === active) {
      active = stored;
      editorApi()?.MarkSaved?.(stored);
    }
  } catch (error) {
    notify("error", "Rename", String(error) === "EXISTS" ? "A script with that name already exists." : String(error));
  }
  await refreshFiles(true);
}

async function discardOk(): Promise<boolean> {
  if (!isDirty()) return true;
  return askConfirm("Unsaved changes", `${active ?? DEFAULT_NAME} has changes that were not saved. Open another script and lose them?`, "Discard", true);
}

export async function openFile(name: string) {
  if (name === active) return;
  if (!(await discardOk())) return;
  try {
    const content = await invoke<string>("read_script", { name });
    active = name;
    saved = content;
    editorApi()?.OpenFile?.(name, name, content);
    editorApi()?.FocusEditor?.();
    paint();
  } catch (error) {
    notify("error", "Could not open script", String(error));
  }
}

export async function newFile() {
  if (!(await discardOk())) return;
  active = null;
  saved = "";
  editorApi()?.OpenFile?.(null, DEFAULT_NAME, "");
  editorApi()?.FocusEditor?.();
  paint();
}

/** A file picked from anywhere on disk is opened as a new script; saving copies it into the scripts folder. */
export async function openExternal(name: string, content: string) {
  if (!(await discardOk())) return;
  active = null;
  saved = "";
  editorApi()?.OpenFile?.(null, name, content);
  editorApi()?.FocusEditor?.();
  paint();
}

async function removeFile(name: string) {
  if (!(await askConfirm("Delete script", `Delete ${name} from the scripts folder? This cannot be undone.`, "Delete", true))) return;
  try {
    await invoke("delete_script", { name });
    log("info", `Deleted ${name}`);
    if (name === active) {
      active = null;
      saved = code();
    }
    await refreshFiles();
  } catch (error) {
    notify("error", "Could not delete", String(error));
  }
}

/** Save the editor's content into the scripts folder (asks for a name when the script is new). */
export async function saveActive() {
  const content = code();
  let name = active;
  let overwrite = true;

  if (name === null) {
    const picked = await askText("Save script", "It will be saved in the scripts folder.", DEFAULT_NAME.replace(/\.lua$/, ""), ".lua");
    if (!picked) return;
    name = picked;
    overwrite = false;
  }

  try {
    let stored: string;
    try {
      stored = await invoke<string>("save_script", { name, content, overwrite });
    } catch (error) {
      if (String(error) !== "EXISTS") throw error;
      const sure = await askConfirm("Replace script", `${name} already exists in the scripts folder. Replace it?`, "Replace", true);
      if (!sure) return;
      stored = await invoke<string>("save_script", { name, content, overwrite: true });
    }
    active = stored;
    saved = content;
    editorApi()?.MarkSaved?.(stored);
    await refreshFiles();
    notify("success", "Saved", `${stored} is in the scripts folder.`);
  } catch (error) {
    notify("error", "Save failed", String(error));
  }
}

// Drag the right edge of the script list to resize it; double-click resets. Width is remembered.
const FILES_W_KEY = "volt_files_w";
const FILES_W_DEFAULT = 208;
function attachFilesGrip(panel: HTMLElement) {
  const grip = document.createElement("div");
  grip.className = "files-grip";
  panel.append(grip);

  let width = FILES_W_DEFAULT;
  try {
    width = Number(localStorage.getItem(FILES_W_KEY)) || FILES_W_DEFAULT;
  } catch {}
  const clamp = (w: number) => Math.round(Math.max(150, Math.min(w, window.innerWidth - 360)));
  const apply = () => panel.style.setProperty("--files-w", `${clamp(width)}px`);
  const save = () => {
    try {
      localStorage.setItem(FILES_W_KEY, String(clamp(width)));
    } catch {}
  };

  grip.addEventListener("pointerdown", (event) => {
    if (event.button !== 0) return;
    event.preventDefault();
    const startX = event.clientX;
    const startW = panel.getBoundingClientRect().width;
    grip.setPointerCapture(event.pointerId);
    document.documentElement.classList.add("resizing", "resizing-x");
    const move = (e: PointerEvent) => {
      width = clamp(startW + e.clientX - startX);
      apply();
    };
    const up = () => {
      grip.removeEventListener("pointermove", move);
      grip.removeEventListener("pointerup", up);
      grip.removeEventListener("pointercancel", up);
      document.documentElement.classList.remove("resizing", "resizing-x");
      save();
    };
    grip.addEventListener("pointermove", move);
    grip.addEventListener("pointerup", up);
    grip.addEventListener("pointercancel", up);
  });
  grip.addEventListener("dblclick", () => {
    width = FILES_W_DEFAULT;
    apply();
    save();
  });
  window.addEventListener("resize", apply);
  apply();
}

export function createFilesPanel(getEditor: () => EditorApi | null): HTMLElement {
  editorApi = getEditor;
  const panel = document.createElement("aside");
  panel.className = "files-panel";
  attachFilesGrip(panel);

  const header = document.createElement("div");
  header.className = "files-header";
  const title = document.createElement("span");
  title.className = "files-title";
  title.textContent = "Scripts";
  titleEl = document.createElement("span");
  titleEl.className = "files-count";
  const spacer = document.createElement("span");
  spacer.className = "console-spacer";
  const add = document.createElement("button");
  add.className = "console-btn files-btn";
  add.type = "button";
  add.innerHTML = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round"><path d="M5 12h14"/><path d="M12 5v14"/></svg>';
  add.addEventListener("click", () => void newFile());
  header.append(title, titleEl, spacer, add);

  listEl = document.createElement("div");
  listEl.className = "files-list";
  listEl.addEventListener("contextmenu", (event) => {
    event.preventDefault();
    showMenu(event.clientX, event.clientY, [
      { label: "New script", run: () => void newFile() },
      { label: "New category\u2026", run: () => void newCategory() },
    ]);
  });
  panel.append(header, listEl);

  active = null;
  saved = "";
  void refreshFiles();
  // the dirty dot follows the editor content; cheap enough to poll while the panel exists
  window.clearInterval(timer);
  timer = window.setInterval(() => {
    if (!panel.isConnected || !panel.offsetParent) return;
    if (lastKey !== stateKey()) paint();
  }, 500);
  // the folder and the autoload / category files are read again by themselves (no refresh button)
  window.clearInterval(syncTimer);
  syncTimer = window.setInterval(() => {
    if (panel.isConnected && panel.offsetParent && !ctxEl) void refreshFiles(true);
  }, 1500);
  return panel;
}

// source by l8z4
