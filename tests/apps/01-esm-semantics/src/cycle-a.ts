import { even } from "./cycle-b.js";
export function odd(n: number): boolean {
  return n === 0 ? false : even(n - 1);
}
