import { CVARS, type CvarRow } from "./cvars_data";

// Console tab: searchable catalog of every ConVar / ConCommand registered by client.dll, engine.dll and server.dll
// (extracted statically with IDA from the constructor calls). Click a row to copy a ready-to-use Lua call.

const FLAGS: [number, string][] = [
  [1 << 1, "dev"], [1 << 2, "game"], [1 << 3, "client"], [1 << 4, "hidden"], [1 << 5, "protected"], [1 << 6, "sponly"],
  [1 << 7, "archive"], [1 << 8, "notify"], [1 << 9, "userinfo"], [1 << 13, "replicated"], [1 << 14, "cheat"], [1 << 16, "demo"],
];
const FCHEAT = 1 << 14;
const SOURCES: [number, string, string][] = [[1, "client", "client.dll"], [2, "engine", "engine.dll"], [4, "server", "server.dll (host only)"]];
const PAGE = 150;

function el<K extends keyof HTMLElementTagNameMap>(tag: K, cls: string, text?: string): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

function luaFor(row: CvarRow): string {
  const [name, kind, def] = row;
  if (kind === "c") return `cmd.client("${name}")`;
  const num = def !== null && def !== "" && !Number.isNaN(Number(def));
  return num ? `cvar.set("${name}", ${def})` : `cvar.get_string("${name}")`;
}

export function createCvarsView(): HTMLElement {
  const wrap = el("section", "view view-doc");
  const scroll = el("div", "doc-scroll");
  scroll.append(el("h1", "doc-title", "Console"));
  scroll.append(el("p", "doc-lead", `${CVARS.length} console variables and commands. Click a row to copy the Lua call.`));

  const bar = el("div", "doc-bar");
  const input = el("input", "cv-input");
  input.type = "search";
  input.placeholder = "Search";
  bar.append(input);

  const state = { kind: "all" as "all" | "v" | "c", src: 7, cheat: false };
  const chips = el("div", "cv-chips");
  const mkChip = (label: string, on: () => boolean, toggle: () => void) => {
    const b = el("button", "cv-chip", label);
    const sync = () => b.classList.toggle("on", on());
    b.addEventListener("click", () => { toggle(); chips.querySelectorAll<HTMLButtonElement>(".cv-chip").forEach((c) => c.dispatchEvent(new Event("sync"))); render(true); });
    b.addEventListener("sync", sync);
    sync();
    chips.append(b);
  };
  mkChip("Variables", () => state.kind === "v", () => (state.kind = state.kind === "v" ? "all" : "v"));
  mkChip("Commands", () => state.kind === "c", () => (state.kind = state.kind === "c" ? "all" : "c"));
  for (const [bit, , label] of SOURCES) mkChip(label, () => (state.src & bit) !== 0, () => (state.src ^= bit));
  mkChip("Cheat-flagged", () => state.cheat, () => (state.cheat = !state.cheat));
  bar.append(chips);

  const count = el("p", "doc-lead");
  const card = el("div", "doc-flat");
  const more = el("button", "cv-more", "Show more");
  scroll.append(bar, count, card, more);

  let results: CvarRow[] = [];
  let shown = 0;

  function addRows() {
    const frag = document.createDocumentFragment();
    for (const row of results.slice(shown, shown + PAGE)) {
      const [name, kind, def, flags, help, src] = row;
      const sig = el("code", "doc-sig", name);
      sig.append(el("span", "doc-return", kind === "c" ? "command" : `default ${def === "" ? '""' : (def ?? "?")}`));
      const tags = el("span", "cv-tags");
      for (const [bit, short] of SOURCES) if (src & bit) tags.append(el("span", `cv-tag cv-src-${short}`, short));
      if (flags) for (const [bit, label] of FLAGS) if (flags & bit) tags.append(el("span", `cv-tag${bit === FCHEAT ? " cv-cheat" : ""}`, label));
      const r = el("div", "doc-entry cv-row");
      r.append(sig, tags);
      if (help) r.append(el("span", "doc-desc", help));
      r.addEventListener("click", () => { void navigator.clipboard?.writeText(luaFor(row)); r.classList.add("copied"); window.setTimeout(() => r.classList.remove("copied"), 700); });
      frag.append(r);
    }
    shown = Math.min(results.length, shown + PAGE);
    card.append(frag);
    more.style.display = shown < results.length ? "block" : "none";
  }

  function render(reset: boolean) {
    if (reset) {
      const q = input.value.trim().toLowerCase();
      results = CVARS.filter((r) => {
        if (state.kind !== "all" && r[1] !== state.kind) return false;
        if (!(r[5] & state.src)) return false;
        if (state.cheat && !((r[3] ?? 0) & FCHEAT)) return false;
        return !q || r[0].toLowerCase().includes(q) || (r[4] ?? "").toLowerCase().includes(q);
      });
      card.textContent = "";
      shown = 0;
      count.textContent = `${results.length} match${results.length === 1 ? "" : "es"}`;
    }
    addRows();
  }

  let timer = 0;
  input.addEventListener("input", () => { window.clearTimeout(timer); timer = window.setTimeout(() => render(true), 120); });
  more.addEventListener("click", () => render(false));
  render(true);

  wrap.append(scroll);
  return wrap;
}
