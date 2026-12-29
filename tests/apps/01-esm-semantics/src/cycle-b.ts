import { odd } from "./cycle-a.js";
export function even(n: number): boolean {
  return n === 0 ? true : odd(n - 1);
}
