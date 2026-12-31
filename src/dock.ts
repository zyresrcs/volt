// Bottom dock of the editor view: Output on the left, Terminal on the right.
// Drag the top edge to change the height; drag the middle bar to change the split. Double-click either one to reset.
import { applySettings, saveSettings, settings } from "./settings";

function drag(handle: HTMLElement, onMove: (event: PointerEvent) => void, cursorClass: string) {
  handle.addEventListener("pointerdown", (event) => {
    event.preventDefault();
    handle.setPointerCapture(event.pointerId);
    document.documentElement.classList.add("resizing", cursorClass);
    const move = (e: PointerEvent) => onMove(e);
    const up = () => {
      handle.removeEventListener("pointermove", move);
      handle.removeEventListener("pointerup", up);
      handle.removeEventListener("pointercancel", up);
      document.documentElement.classList.remove("resizing", cursorClass);
      saveSettings();
    };
    handle.addEventListener("pointermove", move);
    handle.addEventListener("pointerup", up);
    handle.addEventListener("pointercancel", up);
  });
}

export function createDock(output: HTMLElement, terminal: HTMLElement): HTMLElement {
  const dock = document.createElement("div");
  dock.className = "dock";

  const grip = document.createElement("div");
  grip.className = "dock-grip";

  const body = document.createElement("div");
  body.className = "dock-body";
  const split = document.createElement("div");
  split.className = "dock-split";
  body.append(output, split, terminal);
  dock.append(grip, body);

  let startY = 0;
  let startH = 0;
  grip.addEventListener("pointerdown", () => {
    startY = -1;
    startH = dock.getBoundingClientRect().height;
  });
  drag(grip, (e) => {
    if (startY === -1) startY = e.clientY;
    const max = Math.max(140, window.innerHeight - 240);
    settings.consoleHeight = Math.round(Math.min(max, Math.max(70, startH + (startY - e.clientY))));
    applySettings();
  }, "resizing-y");
  grip.addEventListener("dblclick", () => {
    settings.consoleHeight = 190;
    applySettings();
    saveSettings();
  });

  drag(split, (e) => {
    const box = body.getBoundingClientRect();
    settings.dockSplit = Math.round(Math.min(75, Math.max(30, ((e.clientX - box.left) / box.width) * 100)));
    applySettings();
  }, "resizing-x");
  split.addEventListener("dblclick", () => {
    settings.dockSplit = 50;
    applySettings();
    saveSettings();
  });

  return dock;
}
