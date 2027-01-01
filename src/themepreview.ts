// Small syntax-highlighted code sample shown while editing a theme, coloured live from the draft palette.
import { COLORS, type Theme } from "./themes";

const SAMPLE = `-- Comments look like this
local counter: number = 0xFF

local config = {
    title = "Volt",
    enabled = true,
    colors = { 1, 2.5, 3 },
}

local function format(prefix: string, count: number)
    local text = prefix .. " -> " .. tostring(count + 1)
    if count > 0 and #text ~= 0 then
        return text
    end
end

function config:run()
    for i = 1, 3 do
        print(config.title, format("Run", i))
    end
end`;

const PATTERN = /(?<comment>--.*)|(?<str>"[^"]*"|'[^']*')|(?<num>0x[0-9a-f]+|\d+(?:\.\d+)?(?:e\d+)?)|(?<concat>\.\.\.?)|\.(?<method>[a-z_]\w*)(?=\s*[({"'])|\.(?<prop>[a-z_]\w*)|:\s*(?<type>number|string|boolean|any)\b|(?<word>[a-z_]\w*)|(?<bracket>[()[\]{}])|(?<delim>[;,.])|(?<op>[=+\-*/#<>~:]+)/gi;
const KEYWORDS = new Set("and break do else elseif end for function if in local not or repeat return then until while".split(" "));

interface Token { kind: string; text: string; match?: boolean }

function tokenize(code: string, caretLine: number): Token[][] {
  const open: Token[] = [];
  return code.split("\n").map((line, n) => {
    const out: Token[] = [];
    const push = (kind: string, text: string) => {
      const token: Token = { kind, text };
      if (text) out.push(token);
      return token;
    };
    let last = 0;
    let pair: Token[] = [];
    for (const m of line.matchAll(PATTERN)) {
      push("text", line.slice(last, m.index));
      last = m.index! + m[0].length;
      const g = m.groups!;
      const after = line.slice(last);
      if (g.method ?? g.prop) {
        push("delim", ".");
        push(g.method ? "fn" : "prop", g.method ?? g.prop);
      } else if (g.type) {
        push("op", ":");
        push("text", m[0].slice(1, -g.type.length));
        push("type", g.type);
      } else if (g.word) {
        const key = open[open.length - 1]?.text === "{" && /^\s*=(?!=)/.test(after);
        push(
          KEYWORDS.has(g.word) ? "kw" : /^(true|false|nil)$/.test(g.word) ? "num" : g.word === "self" ? "comment"
            : key ? "prop" : /^\s*[({"']/.test(after) ? "fn" : "text",
          g.word,
        );
      } else if (g.bracket) {
        if ("([{".includes(g.bracket)) open.push(push("bracket", g.bracket));
        else {
          const start = open.pop();
          pair = [push("bracket", g.bracket), ...(start ? [start] : [])];
        }
      } else push(g.comment ? "comment" : g.str ? "str" : g.num ? "num" : g.delim ? "delim" : "op", m[0]);
    }
    push("text", line.slice(last));
    if (n === caretLine) for (const token of pair) token.match = true;
    return out;
  });
}

export interface CodePreview {
  element: HTMLElement;
  tint: (theme: Theme) => void;
}

export function createCodePreview(theme: Theme, selectedLines = 2, caretLine = 18): CodePreview {
  const box = document.createElement("div");
  box.className = "tp-box";

  const tab = document.createElement("div");
  tab.className = "tp-tab";
  const tabName = document.createElement("span");
  tabName.textContent = "preview.lua";
  tab.append(tabName);

  const code = document.createElement("div");
  code.className = "tp-code";
  tokenize(SAMPLE, caretLine).forEach((tokens, n) => {
    const line = document.createElement("div");
    line.className = "tp-line" + (n < selectedLines ? " sel" : "");
    tokens.forEach((token) => {
      const span = document.createElement("span");
      span.className = `tp-${token.kind}${token.match ? " match" : ""}`;
      span.textContent = token.text;
      line.append(span);
    });
    if (n === caretLine) {
      const caret = document.createElement("i");
      caret.className = "tp-caret";
      line.append(caret);
    }
    code.append(line);
  });
  box.append(tab, code);

  const tint = (t: Theme) => {
    box.style.background = t.bg;
    for (const [key] of COLORS) box.style.setProperty(`--c-${key}`, t[key]);
  };
  tint(theme);
  return { element: box, tint };
}
