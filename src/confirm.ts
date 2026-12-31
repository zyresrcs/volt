// A small confirm dialog, built in-page (no extra Tauri plugin dependency) for the unload button's
// "also close Left 4 Dead 2?" question. Returns the chosen action, or "cancel" for Escape/backdrop click.

export type UnloadChoice = "cancel" | "unload" | "unload_and_quit";

export function confirmUnload(): Promise<UnloadChoice> {
  return new Promise((resolve) => {
    const overlay = document.createElement("div");
    overlay.className = "confirm-overlay";

    const box = document.createElement("div");
    box.className = "confirm-box";

    const title = document.createElement("h2");
    title.className = "confirm-title";
    title.textContent = "Unload module";

    const text = document.createElement("p");
    text.className = "confirm-text";
    text.textContent = "Detaches the Lua host (menu.dll) from Left 4 Dead 2. Also close the game?";

    const actions = document.createElement("div");
    actions.className = "confirm-actions";

    function finish(choice: UnloadChoice) {
      overlay.classList.remove("visible");
      window.setTimeout(() => overlay.remove(), 150);
      document.removeEventListener("keydown", onKey);
      resolve(choice);
    }

    function onKey(event: KeyboardEvent) {
      if (event.key === "Escape") finish("cancel");
    }

    const cancelBtn = document.createElement("button");
    cancelBtn.className = "confirm-btn confirm-btn-ghost";
    cancelBtn.textContent = "Cancel";
    cancelBtn.addEventListener("click", () => finish("cancel"));

    const unloadBtn = document.createElement("button");
    unloadBtn.className = "confirm-btn";
    unloadBtn.textContent = "Unload only";
    unloadBtn.addEventListener("click", () => finish("unload"));

    const quitBtn = document.createElement("button");
    quitBtn.className = "confirm-btn confirm-btn-danger";
    quitBtn.textContent = "Unload + quit game";
    quitBtn.addEventListener("click", () => finish("unload_and_quit"));

    actions.append(cancelBtn, unloadBtn, quitBtn);
    box.append(title, text, actions);
    overlay.append(box);

    overlay.addEventListener("mousedown", (event) => {
      if (event.target === overlay) finish("cancel");
    });
    document.addEventListener("keydown", onKey);

    document.body.append(overlay);
    requestAnimationFrame(() => overlay.classList.add("visible"));
  });
}

function dialog(title: string, text: string, body?: HTMLElement): { overlay: HTMLElement; actions: HTMLElement; close: () => void } {
  const overlay = document.createElement("div");
  overlay.className = "confirm-overlay";
  const box = document.createElement("div");
  box.className = "confirm-box";
  const heading = document.createElement("h2");
  heading.className = "confirm-title";
  heading.textContent = title;
  const paragraph = document.createElement("p");
  paragraph.className = "confirm-text";
  paragraph.textContent = text;
  const actions = document.createElement("div");
  actions.className = "confirm-actions";
  box.append(heading, paragraph);
  if (body) box.append(body);
  box.append(actions);
  overlay.append(box);
  document.body.append(overlay);
  requestAnimationFrame(() => overlay.classList.add("visible"));
  const close = () => {
    overlay.classList.remove("visible");
    window.setTimeout(() => overlay.remove(), 150);
  };
  return { overlay, actions, close };
}

function button(label: string, className = ""): HTMLButtonElement {
  const b = document.createElement("button");
  b.className = `confirm-btn ${className}`.trim();
  b.textContent = label;
  b.type = "button";
  return b;
}

/** Yes/no question. Resolves true for the confirm button, false for Cancel, Escape or a click outside. */
export function askConfirm(title: string, text: string, okLabel = "OK", danger = false): Promise<boolean> {
  return new Promise((resolve) => {
    const { overlay, actions, close } = dialog(title, text);
    const finish = (value: boolean) => {
      document.removeEventListener("keydown", onKey);
      close();
      resolve(value);
    };
    const onKey = (event: KeyboardEvent) => {
      if (event.key === "Escape") finish(false);
      if (event.key === "Enter") finish(true);
    };
    const cancel = button("Cancel", "confirm-btn-ghost");
    const ok = button(okLabel, danger ? "confirm-btn-danger" : "");
    cancel.addEventListener("click", () => finish(false));
    ok.addEventListener("click", () => finish(true));
    overlay.addEventListener("mousedown", (event) => { if (event.target === overlay) finish(false); });
    document.addEventListener("keydown", onKey);
    actions.append(cancel, ok);
    ok.focus();
  });
}

/** One-line text prompt. Resolves the trimmed text, or null when cancelled or left empty. */
export function askText(title: string, text: string, initial = "", suffix = ""): Promise<string | null> {
  return new Promise((resolve) => {
    const field = document.createElement("div");
    field.className = "confirm-field";
    const input = document.createElement("input");
    input.className = "confirm-input";
    input.value = initial;
    input.spellcheck = false;
    field.append(input);
    if (suffix) {
      const tail = document.createElement("span");
      tail.className = "confirm-suffix";
      tail.textContent = suffix;
      field.append(tail);
    }
    const { overlay, actions, close } = dialog(title, text, field);
    const finish = (value: string | null) => {
      document.removeEventListener("keydown", onKey);
      close();
      resolve(value && value.trim() ? value.trim() : null);
    };
    const onKey = (event: KeyboardEvent) => {
      if (event.key === "Escape") finish(null);
      if (event.key === "Enter") finish(input.value);
    };
    const cancel = button("Cancel", "confirm-btn-ghost");
    const ok = button("Save");
    cancel.addEventListener("click", () => finish(null));
    ok.addEventListener("click", () => finish(input.value));
    overlay.addEventListener("mousedown", (event) => { if (event.target === overlay) finish(null); });
    document.addEventListener("keydown", onKey);
    actions.append(cancel, ok);
    input.focus();
    input.select();
  });
}
