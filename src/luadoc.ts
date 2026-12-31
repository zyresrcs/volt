import { SV_GROUPS } from "./luadoc_sv";
import { CL_GROUPS, ENGINE_SLOTS } from "./luadoc_cl";

interface ApiEntry {
  sig: string;
  desc: string;
}

type ApiScope = "client" | "server";

interface ApiGroup {
  name: string;
  scope: ApiScope;
  entries: ApiEntry[];
}

const API: ApiGroup[] = [
  {
    name: "Globals",
    scope: "client",
    entries: [
      { sig: "print(...)", desc: "Writes to the Output panel (and the in-game log)." },
      { sig: "warn(...)", desc: "Like print, shown as a warning." },
      { sig: 'on(event, fn) -> id', desc: 'Registers a callback. Events: "frame" (every frame while in a map), "map" (once when a map finishes loading) and "createmove" (once per user command, with the command as a table you can read and change; see the ucmd group below). A callback that errors is removed. A callback may call off() on others or on itself.' },
      { sig: "off(id) -> bool", desc: "Removes a callback registered with on()." },
    ],
  },
  {
    name: "game",
    scope: "client",
    entries: [
      { sig: "game.ingame() -> bool", desc: "True while a map is loaded." },
      { sig: "game.local_index() -> int", desc: "Entity index of the local player (0 outside a map)." },
      { sig: "game.max_clients() -> int", desc: "Player slot count of the current map." },
      { sig: "game.frame() -> int", desc: "Monotonic frame counter of the host." },
    ],
  },
  {
    name: "ent  (reads — indexes, never cached pointers: they change per map; ESP/wallhack-style scripts are built on these)",
    scope: "client",
    entries: [
      { sig: "ent.valid(i) -> bool", desc: "True if entity i exists." },
      { sig: "ent.health(i) -> int|nil", desc: "m_iHealth." },
      { sig: "ent.team(i) -> int|nil", desc: "m_iTeamNum (2 = survivors, 3 = infected)." },
      { sig: "ent.alive(i) -> bool|nil", desc: "m_lifeState == 0." },
      { sig: "ent.origin(i) -> x, y, z | nil", desc: "m_vecOrigin (feet). Reading this for every slot + view.w2s is the whole ESP primitive." },
      { sig: "ent.class(i) -> string|nil", desc: 'Client class name, e.g. "CTerrorPlayer".' },
      { sig: "ent.flags(i) -> int|nil", desc: "m_fFlags." },
      { sig: "ent.zombie_class(i) -> int|nil", desc: "m_zombieClass." },
      { sig: "ent.active_weapon(i) -> index | nil", desc: "Entity index of the weapon player i is holding." },
    ],
  },
  {
    name: "view  (reads real engine state; set_punch is a visual-only client write — a no-recoil script, not a server-trusted aim change)",
    scope: "client",
    entries: [
      { sig: "view.angles() -> pitch, yaw, roll", desc: "Current view angles." },
      { sig: "view.w2s(x, y, z) -> sx, sy | nil", desc: "World to screen with the engine view matrix. nil if behind the camera. Needed to draw ESP boxes/names at the right screen position." },
      { sig: "view.screen() -> w, h", desc: "Backbuffer size in pixels." },
      { sig: "view.punch() -> pitch, yaw, roll | nil", desc: "Local player's view punch (the visual recoil kick), m_vecPunchAngle." },
      { sig: "view.set_punch(p, y, r) -> bool", desc: "Overwrites the local view punch. Refuses (false) unless the current value looks like a real angle; values must be within +-90." },
      { sig: "view.set_angles(pitch, yaw[, roll]) -> bool", desc: "EXPERIMENTAL, not live-tested — the aimbot primitive: calls the engine's own IVEngineClient::SetViewAngles (slot 20), the same value CreateMove sends to the server. Refuses unless the current value looks like a real angle. pitch within +-89, yaw within +-360, roll within +-180." },
    ],
  },
  {
    name: "weapon  (client-side copy of spread; the engine movement glitches in docs/L4D2-references.md — bunnyhop timing, surf strafing — are scripted the same way, from view/ent reads + cmd.server inputs)",
    scope: "client",
    entries: [
      { sig: "weapon.spread(w) -> degrees | nil", desc: "Current spread of weapon entity w (client-side value, 0..90)." },
      { sig: "weapon.set_spread(w, degrees) -> bool", desc: "Overwrites it. Only changes the client copy: a server you don't own still decides real bullet paths." },
    ],
  },
  {
    name: "cvar, cmd and netvar  (client actions; how much a server you don't own honors them is up to that server)",
    scope: "client",
    entries: [
      { sig: "cvar.get(name) -> number | nil", desc: "Reads the live numeric value of a console variable. This is the value cvar.set changes, so use it (or cvar.info(name).value) to read back a write." },
      { sig: "cvar.set(name, value) -> bool", desc: "Writes the numeric value of a console variable directly (it does NOT update the string that cvar.get_string / cvar.info().string show, and it skips the variable's change callback; use cmd.client(\"name value\") when you need the engine's normal path) (works on cheat-flagged ones). Returns false if the variable is not found or its layout does not verify. On a server you don't host, a server-side cvar is yours to set locally, but the remote server's own copy decides what actually happens." },
      { sig: "cmd.server(text) -> bool", desc: "Sends one console command to the server as the local player (for example give or setpos), the same as typing it in console. One plain command per call. Works against any server, but cheat-flagged commands still need that server's sv_cheats 1 — on your own host, cvar.set can set that." },
      { sig: "netvar.offset(class, prop) -> int | nil", desc: 'Resolves a networked property offset at runtime, e.g. netvar.offset("CTerrorPlayer", "m_iHealth"). Read-only, client.dll only — see sv below for writing by name on the server side.' },
    ],
  },
  {
    name: "speed  (hooks both sides; only the server half is authoritative)",
    scope: "client",
    entries: [
      { sig: "speed.set(multiplier) -> bool", desc: "Movement speed multiplier, 0.1..5. Patches a client.dll prediction function (always, as any client) and, only if server.dll is loaded in this process (i.e. you are hosting), the authoritative server-side one too. As a plain client on someone else's server, only the client-side visual prediction changes — the remote server still corrects you (rubber-banding), so it is not a real speedhack there." },
      { sig: "speed.get() -> number", desc: "Current multiplier." },
    ],
  },
  {
    name: "draw  (screen-space ESP: queued every frame, rendered through the existing D3D9/ImGui hook — pure reads, no game-state writes)",
    scope: "client",
    entries: [
      { sig: "draw.clear()", desc: "Empties the draw queue. Call this once at the top of your on(\"frame\", ...) callback, then push this frame's shapes — the queue is NOT auto-cleared." },
      { sig: "draw.box(x1, y1, x2, y2, r, g, b[, a]) -> bool", desc: "Outline rectangle in screen pixels, e.g. an ESP box from view.w2s() corners." },
      { sig: "draw.box_filled(x1, y1, x2, y2, r, g, b[, a]) -> bool", desc: "Filled rectangle." },
      { sig: "draw.line(x1, y1, x2, y2, r, g, b[, a]) -> bool", desc: "Line, e.g. a snapline to a target." },
      { sig: "draw.circle(x, y, radius, r, g, b[, a]) -> bool", desc: "Circle outline, radius within 0..4000." },
      { sig: "draw.text(x, y, text, r, g, b[, a]) -> bool", desc: "Text, at most 256 characters, e.g. a name/health label next to an ESP box." },
    ],
  },
  {
    name: "sv  (server / host-only — needs a listen server started with -insecure; no effect as a plain client on someone else's server)",
    scope: "server",
    entries: [
      { sig: "sv.ready() -> bool", desc: "True once server.dll was found and its build verified (0x982000 / 0x6AFCCCA0). False means the sv.* calls below are no-ops — including on a remote server, since server.dll simply isn't loaded in your process then." },
      { sig: "sv.set_health(i, hp) -> bool", desc: "Calls CBaseEntity::SetHealth on entity i directly (0..8000). Not a raw memory write." },
      { sig: "sv.teleport(i, x, y, z) -> bool", desc: "Calls CBaseEntity::SetOrigin (the real teleport, not a position overwrite)." },
      { sig: "sv.set_velocity(i, x, y, z) -> bool", desc: "Calls CBaseEntity::SetAbsVelocity. Components must be finite and within +-8000." },
      { sig: "sv.kill(i) -> bool", desc: "Calls CBaseEntity::Kill on entity i." },
    ],
  },
];

const EXAMPLE = `-- list every living player with its screen position
on("frame", function()
  for i = 1, game.max_clients() do
    local x, y, z = ent.origin(i)
    if x and ent.alive(i) then
      local sx, sy = view.w2s(x, y, z)
      -- sx, sy are ready to draw with
    end
  end
end)

print("local player:", game.local_index(), ent.health(game.local_index()))`;

const LIMITS = [
  "Scripts run on the game thread, one run at a time, with an instruction budget (a runaway loop is stopped with an error).",
  "Memory is capped at 64 MB per Lua state. Use Reset Lua to drop everything.",
  "No io, os, package or debug libraries, and no dofile/loadfile/require.",
  "Only attaches to a left4dead2.exe started with -insecure (offline or self-hosted).",
];

function el<K extends keyof HTMLElementTagNameMap>(tag: K, cls: string, text?: string): HTMLElementTagNameMap[K] {
  const e = document.createElement(tag);
  e.className = cls;
  if (text !== undefined) e.textContent = text;
  return e;
}

interface Row {
  sig: string;
  desc: string;
}

interface Section {
  title: string;
  note?: string;
  rows: Row[];
}

// "name  (note)" -> [name, note]
function split(name: string): [string, string | undefined] {
  const [title, note] = name.split(/\s+\((.*)\)$/);
  return [title, note];
}

function fromGroups(groups: { name: string; entries: Row[] }[]): Section[] {
  return groups.map((g) => {
    const [title, note] = split(g.name);
    return { title, note, rows: g.entries };
  });
}

function rowElement(row: Row): HTMLElement {
  const [call, result] = row.sig.split(" -> ");
  const sig = el("code", "doc-sig", call);
  if (result) sig.append(el("span", "doc-return", result));
  const node = el("div", "doc-entry");
  node.append(sig, el("span", "doc-desc", row.desc));
  node.dataset.q = `${row.sig} ${row.desc}`.toLowerCase();
  return node;
}

function sectionElement(section: Section, open = false): HTMLDetailsElement {
  const details = el("details", "doc-section");
  details.open = open;
  const summary = el("summary", "");
  summary.append(el("span", "doc-name", section.title), el("span", "doc-count", String(section.rows.length)));
  details.append(summary);
  if (section.note) details.append(el("p", "doc-note", section.note));
  const body = el("div", "doc-body");
  section.rows.forEach((r) => body.append(rowElement(r)));
  details.append(body);
  return details;
}

const QUALITY = ["", "IDA", "wired", "SDK", "shape", "string"];

function engineSections(): Section[] {
  return [{
    title: `VEngineClient013 vtable`,
    note: "IDA = named in the database \u00b7 string = confirmed by a string inside the function \u00b7 shape = SDK order with a distinctive prototype \u00b7 SDK = order only (unverified) \u00b7 wired = used by a Lua function. Unnamed slots show the function body as a hint. RVAs are engine.dll (0x73F000 / 0x6AFCB59C).",
    rows: ENGINE_SLOTS.map(([slot, rva, name, quality, lua, proto]) => ({
      sig: `[${slot}] ${name || "(unnamed)"} -> ${rva}${quality ? " \u00b7 " + QUALITY[quality] : ""}${lua ? " \u00b7 " + lua : ""}`,
      desc: proto,
    })),
  }];
}

function luaSections(): Section[] {
  const core = fromGroups(API.filter((g) => g.scope === "client"));
  const extra = fromGroups(CL_GROUPS);
  const example: Section = { title: "Example", rows: [] };
  const limits: Section = { title: "Limits", rows: [] };
  return [...core, ...extra, example, limits];
}

function serverSections(): Section[] {
  return [...fromGroups(API.filter((g) => g.scope === "server")), ...fromGroups(SV_GROUPS)];
}

// Same sections the Lua Doc tab shows, as plain data (the MCP docs generator in scripts/ reads this).
export function docSections() {
  return { client: luaSections(), server: serverSections(), engine: engineSections() };
}

export function createLuaDocView(): HTMLElement {
  const wrap = el("section", "view view-doc");
  const scroll = el("div", "doc-scroll");

  scroll.append(el("h1", "doc-title", "Lua API"));
  scroll.append(el("p", "doc-lead", "Everything available to scripts that run inside Left 4 Dead 2 (offline, -insecure)."));

  const tabs: { id: string; label: string; sections: Section[]; note: string }[] = [
    { id: "lua", label: "Client", sections: luaSections(), note: "Works against any server. A server you do not own can ignore or correct client-side changes." },
    { id: "server", label: "Server", sections: serverSections(), note: "Host only: needs a listen server started with -insecure. sv.<Class>.<Function>(self, ...) calls the game's own natives; vectors are 3 numbers; entities go in and come out as entity indexes (the host converts to and from script handles); helpers sv.index, sv.ptr, sv.list." },
    { id: "engine", label: "Engine", sections: engineSections(), note: "The 180 slots of the client engine interface and what is known about each." },
  ];

  const bar = el("div", "doc-bar");
  const tabRow = el("div", "doc-tabs");
  const search = el("input", "doc-search");
  search.type = "search";
  search.placeholder = "Search";
  bar.append(tabRow, search);

  const note = el("p", "doc-lead");
  scroll.append(bar, note);

  const panes = new Map<string, HTMLElement>();
  const buttons = new Map<string, HTMLButtonElement>();
  let active = tabs[0].id;

  for (const tab of tabs) {
    const pane = el("div", "doc-pane");
    for (const section of tab.sections) {
      const node = sectionElement(section);
      if (section.title === "Example") {
        node.querySelector(".doc-body")?.append(el("pre", "doc-code", EXAMPLE));
        node.querySelector(".doc-count")!.textContent = "";
      }
      if (section.title === "Limits") {
        const ul = el("ul", "doc-list");
        LIMITS.forEach((t) => ul.append(el("li", "", t)));
        node.querySelector(".doc-body")?.append(ul);
        node.querySelector(".doc-count")!.textContent = "";
      }
      pane.append(node);
    }
    pane.append(Object.assign(el("p", "doc-empty", "No matches."), { hidden: true }));
    panes.set(tab.id, pane);
    scroll.append(pane);

    const button = el("button", "doc-tab", tab.label);
    button.addEventListener("click", () => select(tab.id));
    buttons.set(tab.id, button);
    tabRow.append(button);
  }

  function filter() {
    const q = search.value.trim().toLowerCase();
    const pane = panes.get(active)!;
    let any = false;
    pane.querySelectorAll<HTMLDetailsElement>(".doc-section").forEach((section) => {
      const rows = section.querySelectorAll<HTMLElement>(".doc-entry");
      let hits = 0;
      rows.forEach((row) => {
        const match = !q || (row.dataset.q ?? "").includes(q);
        row.hidden = !match;
        if (match) hits++;
      });
      const isText = rows.length === 0;   // Example / Limits
      section.hidden = q ? (isText || hits === 0) : false;
      if (q && hits > 0) section.open = true;
      if (!q) section.open = false;
      if (!section.hidden) any = true;
    });
    (pane.querySelector(".doc-empty") as HTMLElement).hidden = any;
  }

  function select(id: string) {
    active = id;
    panes.forEach((pane, key) => { pane.hidden = key !== id; buttons.get(key)!.classList.toggle("on", key === id); });
    note.textContent = tabs.find((t) => t.id === id)!.note;
    filter();
  }

  search.addEventListener("input", filter);
  select(active);

  wrap.append(scroll);
  return wrap;
}

export interface ApiItem {
  name: string;       // "sv.CBaseEntity.GetHealth"
  params: string[];   // ["self", "arg1"]
  required: number;   // how many of the params are mandatory
  ret: string;
  desc: string;
}

// Flat list of every documented callable, consumed by the editor (autocomplete, hover, signature help).
export function apiIndex(): ApiItem[] {
  const items = new Map<string, ApiItem>();
  for (const section of [...luaSections(), ...serverSections()]) {
    for (const row of section.rows) {
      const [callPart, ret = ""] = row.sig.split(" -> ");
      for (const piece of callPart.split(" / ")) {
        const m = /^([A-Za-z_][\w.]*)\s*\((.*)\)\s*$/.exec(piece.trim());
        if (!m || items.has(m[1])) continue;
        const args = m[2];
        const firstOptional = args.indexOf("[");
        const params = args.replace(/[\[\]]/g, "").split(",").map((x) => x.trim()).filter(Boolean);
        const required = firstOptional < 0 ? params.length : args.slice(0, firstOptional).split(",").map((x) => x.trim()).filter(Boolean).length;
        items.set(m[1], { name: m[1], params, required, ret: ret.trim(), desc: row.desc });
      }
    }
  }
  return [...items.values()];
}

// source by l8z4
