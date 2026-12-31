class Box {
    _v: number;
    constructor(v: number = 7) {
        this._v = v;
    }
    add(x: number = 3, y: number = x * 2): number {
        return this._v + x + y;
    }
    static combine(a: number = 10, b: number = a + 5): number {
        return a + b;
    }
}

class Base {
    base: number;
    constructor(base: number = 11) {
        this.base = base;
    }
}

class Sub extends Base {
    extra: number;
    constructor(base: number = 12, extra: number = 4) {
        super(base);
        this.extra = extra;
    }
    total(): number {
        return this.base + this.extra;
    }
}

function makeClosure(k: number): () => number {
    const x = k;
    return (): number => {
        const x = 5, y = x * 2;
        return x + y;
    };
}

function makeClosureFor(k: number): () => number {
    const x = k;
    return (): number => {
        let sum = 0;
        for (let x = 2, y = x + 3; x < 4; x++) {
            sum = sum + x + y;
        }
        return sum;
    };
}

function makeClosureOuter(k: number): () => number {
    const x = k;
    return (): number => {
        const z = x + 1, x2 = z * 2;
        return x2;
    };
}

export default {
    async fetch(_req: Request): Promise<Response> {
        const b = new Box(undefined);
        const maybe: number | undefined = undefined;
        const someVal: number | undefined = 5;
        const r0 = b.add(undefined, undefined);
        const r1 = b.add(maybe, 2);
        const r2 = b.add(4, undefined);
        const r3 = b.add(someVal, undefined);
        const r4 = Box.combine(undefined, undefined);
        const sub = new Sub(undefined, undefined);
        const r5 = sub.total();
        const r6 = makeClosure(99)();
        const r7 = makeClosureFor(99)();
        const r8 = makeClosureOuter(6)();
        const out = [
            String(r0),
            String(r1),
            String(r2),
            String(r3),
            String(r4),
            String(r5),
            String(r6),
            String(r7),
            String(r8),
        ].join(",");
        return new Response(out);
    },
};
