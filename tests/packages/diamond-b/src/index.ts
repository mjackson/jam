import ms from "ms";

export function parseB(input: string): number {
  return ms(input as any) as unknown as number;
}

export function formatB(value: number): string {
  return `b:${ms(value)}`;
}
