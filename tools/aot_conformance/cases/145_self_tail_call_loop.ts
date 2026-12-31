function sumTail(n: number, acc: number): number {
  if (n <= 0) {
    return acc;
  }
  return sumTail(n - 1, acc + n);
}

function gcd(a: number, b: number): number {
  if (b === 0) {
    return a;
  }
  return gcd(b, a % b);
}

function fibTail(n: number, a: number, b: number): number {
  if (n <= 0) {
    return a;
  }
  return fibTail(n - 1, b, a + b);
}

export default {
  async fetch(_req: Request): Promise<Response> {
    return Response.json({
      sum1000: sumTail(1000, 0),
      sum2000: sumTail(2000, 0),
      gcdVal: gcd(1071, 462),
      fib30: fibTail(30, 0, 1),
    });
  },
};
