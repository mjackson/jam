export function clamp(v: number, min: number, max: number): number {
  return Math.max(min, Math.min(max, v));
}

export function scaleAdd(a: number, b: number, factor: number): number {
  return (a + b) * factor;
}
