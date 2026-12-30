export function computeScore(n: number): number {
  let acc = 0;
  for (let i = 1; i <= n; i++) {
    acc += i * 2;
  }
  return acc;
}
