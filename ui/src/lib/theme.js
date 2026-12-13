// Canvas drawing reads the same CSS variables as the DOM, so both themes stay in step.
export function cssVars(names) {
  const cs = getComputedStyle(document.documentElement);
  const out = {};
  for (const n of names) out[n] = cs.getPropertyValue(`--${n}`).trim();
  return out;
}
