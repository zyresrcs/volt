import { settings } from "./settings";

const reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)");

export function animate(element: Element | null, keyframes: Keyframe[], duration: number) {
  if (!element || reducedMotion.matches || !settings.animations) return;

  element.animate(keyframes, { duration, easing: "cubic-bezier(0.22, 1, 0.36, 1)" });
}

// source by l8z4