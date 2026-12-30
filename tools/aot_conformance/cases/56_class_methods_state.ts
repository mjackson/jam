class Counter {
  label: string = "cnt";
  constructor(public value: number) {}
  inc(delta: number): number {
    this.value += delta;
    return this.value;
  }
  double(): number {
    return this.inc(this.value);
  }
  static fromDouble(v: number): Counter {
    return new Counter(v * 2);
  }
}

export default {
  async fetch(req: Request): Promise<Response> {
    const c = new Counter(5);
    const a = c.inc(3);
    const b = c.double();
    const s = Counter.fromDouble(7);
    return Response.json({ a, b, c, s, sVal: s.value });
  }
};
