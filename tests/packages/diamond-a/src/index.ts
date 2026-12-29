import ms from "ms";

export function parseA(input: string): number {
  return ms(input as any) as unknown as number;
}

export function formatA(value: number): string {
  return `a:${ms(value)}`;
}
