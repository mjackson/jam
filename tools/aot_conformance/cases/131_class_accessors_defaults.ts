class Counter {
    _n: number;
    constructor(start: number = 10) {
        this._n = start;
    }
    get value(): number {
        return this._n;
    }
    set value(v: number) {
        this._n = v;
    }
    add(a: number = 2, b: number = a * 3): number {
        this._n = this._n + a + b;
        return this._n;
    }
    static combine(x: number, y: number = 5): number {
        return x + y;
    }
}

class ScaledCounter extends Counter {
    factor: number;
    constructor(start: number = 5, factor: number = 2) {
        super(start);
        this.factor = factor;
    }
    get value(): number {
        return super.value * this.factor;
    }
    set value(v: number) {
        super.value = v;
    }
}

function readVal(c: Counter): number {
    return c.value;
}

export default {
    async fetch(_req: Request): Promise<Response> {
        const c = new Counter();
        const r0 = c.value;
        c.value = 12;
        const r1 = c.add();
        const r2 = c.add(3);
        const r3 = c.add(1, 2);
        const sc: Counter = new ScaledCounter(4, 3);
        const r4 = readVal(sc);
        sc.value = 7;
        const r5 = readVal(sc);
        const r6 = Counter.combine(10);
        const r7 = Counter.combine(10, 20);
        const out = [
            String(r0),
            String(r1),
            String(r2),
            String(r3),
            String(r4),
            String(r5),
            String(r6),
            String(r7),
        ].join(",");
        return new Response(out);
    },
};
