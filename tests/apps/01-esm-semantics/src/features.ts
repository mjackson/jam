export const { alpha, beta: [gamma] } = { alpha: 10, beta: [20] };
export enum Mode { Fast = 1, Safe = 2 }
export namespace Calc {
  export function dbl(n: number): number {
    return n * 2;
  }
}
export class Box {
  constructor(public readonly tag: string, private readonly value: number) {}
  show(): string {
    return `${this.tag}:${this.value}`;
  }
}
