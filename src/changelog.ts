// Changelog view. Tries the live CHANGELOG.md on GitHub first and falls back to the copy bundled in docs/.
import { openUrl } from "@tauri-apps/plugin-opener";
import bundled from "../docs/CHANGELOG.md?raw";

const PAGE = "https://github.com/zyresrcs/volt/blob/main/CHANGELOG.md";
const REMOTE = "https://raw.githubusercontent.com/zyresrcs/volt/refs/heads/main/CHANGELOG.md";

function el<K extends keyof HTMLElementTagNameMap>(tag: K, className?: string, text?: string): HTMLElementTagNameMap[K] {
  const node = document.createElement(tag);
  if (className) node.className = className;
  if (text !== undefined) node.textContent = text;
  return node;
}

// `code` spans only; everything else is plain text (set through textContent, never innerHTML).
function inline(target: HTMLElement, text: string) {
  text.split(/(`[^`]+`)/g).forEach((part) => {
    if (!part) return;
    if (part.length > 2 && part.startsWith("`") && part.endsWith("`")) target.append(el("code", "cl-code", part.slice(1, -1)));
    else target.append(document.createTextNode(part));
  });
}

function render(markdown: string, into: HTMLElement) {
  into.replaceChildren();
  let release: HTMLElement | null = null;
  let list: HTMLUListElement | null = null;
  let n = 0;
  const stagger = <T extends HTMLElement>(node: T): T => {
    node.style.setProperty("--n", String(Math.min(n++, 18)));
    return node;
  };

  for (const raw of markdown.split(/\r?\n/)) {
    const line = raw.trimEnd();
    if (!line.trim() || /^#\s/.test(line)) continue;

    if (line.startsWith("## ")) {
      release = stagger(el("section", "cl-release"));
      release.append(el("h2", "cl-version", line.slice(3).trim()));
      into.append(release);
      list = null;
    } else if (line.startsWith("### ")) {
      list = null;
      (release ?? into).append(stagger(el("h3", "cl-kind", line.slice(4).trim())));
    } else if (/^\s*[-*]\s+/.test(line)) {
      if (!list) {
        list = el("ul", "cl-list");
        (release ?? into).append(list);
      }
      const item = stagger(el("li", "cl-item"));
      inline(item, line.replace(/^\s*[-*]\s+/, ""));
      list.append(item);
    } else {
      list = null;
      const para = el("p", "cl-text");
      inline(para, line.trim());
      (release ?? into).append(para);
    }
  }
}

// Compact panel for the home screen: newest release open, older ones behind a toggle.
export function createChangelogPanel(): HTMLElement {
  const panel = el("section", "home-changelog");
  const head = el("div", "cl-head");
  const title = el("span", "cl-title", "Changelog");
  // Says where the text came from; pressing it opens the changelog on GitHub.
  const source = el("button", "cl-source", "Bundled copy");
  source.type = "button";
  source.title = "Open the changelog on GitHub";
  source.addEventListener("click", () => {
    void openUrl(PAGE).catch(() => {
      void navigator.clipboard.writeText(PAGE).catch(() => {});
    });
  });
  head.append(title, source);

  const body = el("div", "cl-body");
  const toggle = el("button", "cl-toggle");
  toggle.type = "button";
  panel.append(head, body, toggle);

  let expanded = false;
  const sync = () => {
    const releases = Array.from(body.querySelectorAll<HTMLElement>(".cl-release"));
    releases.forEach((release, index) => release.classList.toggle("cl-old", index > 0 && !expanded));
    toggle.hidden = releases.length < 2;
    toggle.textContent = expanded ? "Hide older versions" : "Show older versions";
  };
  toggle.addEventListener("click", () => {
    expanded = !expanded;
    sync();
  });

  render(bundled, body);
  sync();

  const timer = new AbortController();
  const timeout = window.setTimeout(() => timer.abort(), 8000);
  fetch(REMOTE, { cache: "no-cache", signal: timer.signal })
    .then((response) => (response.ok ? response.text() : Promise.reject(new Error(String(response.status)))))
    .then((text) => {
      if (!text.includes("## ")) return;
      render(text, body);
      source.textContent = "From GitHub";
      sync();
    })
    .catch(() => {})
    .finally(() => window.clearTimeout(timeout));

  return panel;
}
