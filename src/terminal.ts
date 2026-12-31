// Terminal next to the Output panel: runs console commands in the game, suggests names from the catalog (4,528 entries)
// and knows which ones only exist on the server (server.dll = host only) so they go through cmd.server and are checked first.
import { invoke } from "@tauri-apps/api/core";
import { CVARS, type CvarRow } from "./cvars_data";
import { currentStatus, isAttached, onLog, onStatus, type Level } from "./console";

const FCHEAT = 1 << 14;
const HISTORY_KEY = "volt-terminal-history";
const MAX_LINES = 300;
const REPLY_WINDOW_MS = 700;
const SUGGESTIONS = 8;

const byName = new Map<string, CvarRow>();
for (const row of CVARS) byName.set(row[0].toLowerCase(), row);

const isHostOnly = (row: CvarRow | undefined) => !!row && row[5] === 4;
const isCheat = (row: CvarRow | undefined) => !!row && !!row[3] && (row[3] & FCHEAT) !== 0;

function luaString(text: string): string {
  return `"${text.replace(/\\/g, "\\\\").replace(/"/g, '\\"').replace(/\n/g, "\\n").replace(/\r/g, "")}"`;
}

function suggest(prefix: string): CvarRow[] {
  const p = prefix.toLowerCase();
  if (!p) return [];
  const starts: CvarRow[] = [];
  const contains: CvarRow[] = [];
  for (const row of CVARS) {
    const name = row[0].toLowerCase();
    if (name.startsWith(p)) {
      starts.push(row);
      if (starts.length >= SUGGESTIONS) break;
    } else if (contains.length < SUGGESTIONS && p.length >= 3 && name.includes(p)) {
      contains.push(row);
    }
  }
  return [...starts, ...contains].slice(0, SUGGESTIONS);
}

function loadHistory(): string[] {
  try {
    const parsed = JSON.parse(localStorage.getItem(HISTORY_KEY) ?? "[]");
    return Array.isArray(parsed) ? parsed.filter((x) => typeof x === "string").slice(-100) : [];
  } catch {
    return [];
  }
}

function el<K extends keyof HTMLElementTagNameMap>(tag: K, className: string, text?: string): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

export function createTerminalPanel(): HTMLElement {
  const panel = el("div", "terminal-panel");

  const header = el("div", "console-header terminal-header");
  const title = el("span", "console-title", "Terminal");
  const pill = el("span", "term-host", "");
  const spacer = el("span", "console-spacer");
  const helpBtn = el("button", "console-btn", "Help");
  const clearBtn = el("button", "console-btn", "Clear");
  header.append(title, pill, spacer, helpBtn, clearBtn);

  const log = el("div", "term-log");
  const suggestBox = el("div", "term-suggest");
  suggestBox.hidden = true;
  const hint = el("div", "term-hint");
  const row = el("div", "term-row");
  const prompt = el("span", "term-prompt", ">");
  const input = el("input", "term-input");
  input.type = "text";
  input.spellcheck = false;
  input.autocomplete = "off";
  input.placeholder = "command, or: lua <code>";
  row.append(prompt, input);
  panel.append(header, log, hint, row, suggestBox);

  const history = loadHistory();
  let historyIndex = history.length;
  let options: CvarRow[] = [];
  let selected = -1;
  let captureUntil = 0;

  onStatus((s) => {
    pill.textContent = !s.connected ? "not attached" : s.ingame ? "host commands: ready" : "host commands: load a map";
    pill.dataset.state = !s.connected ? "off" : s.ingame ? "ok" : "wait";
  });

  function line(kind: "in" | "out" | "warn" | "error" | "note", text: string) {
    const stick = log.scrollTop + log.clientHeight >= log.scrollHeight - 24;
    const node = el("div", `term-line term-${kind}`, text);
    log.append(node);
    while (log.childElementCount > MAX_LINES) log.firstElementChild?.remove();
    if (stick) log.scrollTop = log.scrollHeight;
  }

  // replies printed by the game right after a command are shown here too (they also stay in Output)
  onLog((level: Level, text: string) => {
    if (Date.now() > captureUntil) return;
    line(level === "error" ? "error" : level === "warn" ? "warn" : "out", text);
  });

  async function runLua(code: string) {
    captureUntil = Date.now() + REPLY_WINDOW_MS;
    try {
      await invoke("execute_script", { code });
    } catch (error) {
      line("error", String(error));
    }
  }

  async function exec(commandLine: string) {
    const space = commandLine.indexOf(" ");
    const name = (space < 0 ? commandLine : commandLine.slice(0, space)).trim();
    const args = space < 0 ? "" : commandLine.slice(space + 1).trim();
    const meta = byName.get(name.toLowerCase());

    if (!isAttached()) {
      line("warn", "Not attached to the game. Use Inject first.");
      return;
    }
    if (commandLine.length > 200) {
      line("error", "A command can be at most 200 characters.");
      return;
    }

    const hostOnly = isHostOnly(meta);
    if (hostOnly && !currentStatus().ingame) {
      line("warn", `${name} only exists on the server (host only). Load a map you host first.`);
      return;
    }
    if (isCheat(meta)) line("note", `${name} is cheat-flagged: it needs sv_cheats 1.`);
    if (!meta) line("note", `${name} is not in the catalog; sending it to the client console anyway.`);
    if (hostOnly) line("note", "host only: sent through cmd.server");

    // a variable typed without a value prints its current value instead of being "run"
    if (meta && meta[1] === "v" && args === "") {
      const n = luaString(meta[0]);
      await runLua(`local i = cvar.info(${n}); if i then local v = tonumber(i.string) and i.value or i.string; print(${n} .. " = " .. tostring(v) .. "   (default " .. tostring(i.default) .. ")") else print(${n} .. ": not available right now") end`);
      return;
    }

    const send = hostOnly ? "cmd.server" : "cmd.client";
    await runLua(`if not ${send}(${luaString(commandLine)}) then print("refused: empty, too long, or not allowed") end`);
  }

  async function run(text: string) {
    const trimmed = text.trim();
    if (!trimmed) return;
    if (history[history.length - 1] !== trimmed) history.push(trimmed);
    if (history.length > 100) history.shift();
    historyIndex = history.length;
    try {
      localStorage.setItem(HISTORY_KEY, JSON.stringify(history));
    } catch {
      /* history is a convenience */
    }

    line("in", `> ${trimmed}`);
    if (trimmed === "clear") return void log.replaceChildren();
    if (trimmed === "help") return showHelp();
    if (/^lua\s/i.test(trimmed)) {
      if (!isAttached()) return line("warn", "Not attached to the game. Use Inject first.");
      return void (await runLua(trimmed.slice(4)));
    }
    for (const part of trimmed.split(";").map((p) => p.trim()).filter(Boolean)) await exec(part);
  }

  function showHelp() {
    [
      "name [value]        run a console command, or set a variable",
      "name                (a variable alone) print its current value",
      "a; b; c             several commands, one after another",
      "lua <code>          run a Lua line in the game",
      "clear               empty this terminal",
      "Tab accepts a suggestion, Up/Down walk the history.",
      "Commands tagged host only exist in server.dll: they need a map you host and go through cmd.server.",
    ].forEach((t) => line("note", t));
  }

  function closeSuggest() {
    suggestBox.hidden = true;
    options = [];
    selected = -1;
  }

  function paintSuggest() {
    suggestBox.replaceChildren();
    options.forEach((r, i) => {
      const item = el("div", "term-option" + (i === selected ? " on" : ""));
      item.append(el("span", "term-opt-name", r[0]));
      const tags = el("span", "term-opt-tags");
      tags.append(el("span", "term-tag", r[1] === "c" ? "command" : `var = ${r[2] === "" ? '""' : (r[2] ?? "?")}`));
      if (isHostOnly(r)) tags.append(el("span", "term-tag term-tag-host", "host only"));
      if (isCheat(r)) tags.append(el("span", "term-tag", "cheat"));
      item.append(tags);
      item.addEventListener("mousedown", (event) => {
        event.preventDefault();
        accept(r);
      });
      suggestBox.append(item);
    });
    suggestBox.hidden = options.length === 0;
  }

  function accept(r: CvarRow) {
    input.value = `${r[0]} `;
    closeSuggest();
    refresh();
    input.focus();
  }

  // hint line under the log: what the command in the input does
  function paintHint() {
    const word = input.value.trim().split(/\s+/)[0] ?? "";
    const r = word ? byName.get(word.toLowerCase()) : undefined;
    if (!r) return void (hint.textContent = "");
    const bits = [r[1] === "c" ? "command" : `variable, default ${r[2] === "" ? '""' : (r[2] ?? "?")}`];
    if (isHostOnly(r)) bits.push("host only (server.dll)");
    if (isCheat(r)) bits.push("needs sv_cheats 1");
    hint.textContent = `${bits.join(" \u00B7 ")}${r[4] ? ` \u2014 ${r[4]}` : ""}`;
  }

  function refresh() {
    paintHint();
    const value = input.value;
    const firstWord = value.trimStart();
    if (/\s/.test(firstWord) || !firstWord) return closeSuggest();
    options = suggest(firstWord);
    // a suggestion that is exactly what was typed adds nothing
    if (options.length === 1 && options[0][0].toLowerCase() === firstWord.toLowerCase()) options = [];
    selected = -1;
    paintSuggest();
  }

  input.addEventListener("input", refresh);
  input.addEventListener("blur", () => window.setTimeout(closeSuggest, 120));
  input.addEventListener("keydown", (event) => {
    if (event.key === "Tab") {
      event.preventDefault();
      if (options.length) accept(options[Math.max(0, selected)]);
    } else if (event.key === "ArrowDown" || event.key === "ArrowUp") {
      event.preventDefault();
      const dir = event.key === "ArrowDown" ? 1 : -1;
      if (options.length) {
        selected = (selected + dir + options.length) % options.length;
        paintSuggest();
      } else if (history.length) {
        historyIndex = Math.min(history.length, Math.max(0, historyIndex + dir));
        input.value = history[historyIndex] ?? "";
        paintHint();
      }
    } else if (event.key === "Escape") {
      closeSuggest();
    } else if (event.key === "Enter") {
      event.preventDefault();
      if (options.length && selected >= 0) return accept(options[selected]);
      const text = input.value;
      input.value = "";
      closeSuggest();
      paintHint();
      void run(text);
    }
  });

  helpBtn.addEventListener("click", showHelp);
  clearBtn.addEventListener("click", () => log.replaceChildren());
  panel.addEventListener("mousedown", (event) => {
    if (event.target === log || event.target === panel) window.setTimeout(() => input.focus(), 0);
  });

  line("note", `Type a console command. ${CVARS.length} are known; Tab completes. \u201Chelp\u201D lists what else it understands.`);
  return panel;
}
