class Point {
    x: number;
    y: number;
    constructor(x: number, y: number) {
        this.x = x;
        this.y = y;
    }
    sum(): number {
        return this.x + this.y;
    }
}

class Animal {
    base: number;
    constructor(base: number) {
        this.base = base;
    }
    speak(): string {
        return "animal";
    }
    score(): number {
        return this.base;
    }
    tag(): string {
        return "A";
    }
}

class Dog extends Animal {
    bonus: number;
    constructor(base: number, bonus: number) {
        super(base);
        this.bonus = bonus;
    }
    speak(): string {
        return super.speak() + ":dog";
    }
    score(): number {
        return super.score() + this.bonus;
    }
}

class Puppy extends Dog {
    constructor(base: number, bonus: number) {
        super(base, bonus);
    }
    speak(): string {
        return super.speak() + ":pup";
    }
}

class Cat extends Animal {
    lives: number;
    constructor(base: number, lives: number) {
        super(base);
        this.lives = lives;
    }
    speak(): string {
        return "cat";
    }
    score(): number {
        return super.score() + this.lives * 2;
    }
}

function describe(a: Animal): string {
    return a.speak() + "=" + String(a.score()) + ":" + a.tag();
}

function checkKinds(a: Animal): string {
    const isA = a instanceof Animal;
    const isD = a instanceof Dog;
    const isP = a instanceof Puppy;
    const isC = a instanceof Cat;
    return (isA ? "1" : "0") + (isD ? "1" : "0") + (isP ? "1" : "0") + (isC ? "1" : "0");
}

export default {
    async fetch(_req: Request): Promise<Response> {
        const pt = new Point(2, 5);
        const a: Animal = new Animal(1);
        const d: Animal = new Dog(10, 5);
        const p: Animal = new Puppy(2, 3);
        const c: Animal = new Cat(4, 3);
        const out = [
            String(pt.sum()),
            describe(a),
            describe(d),
            describe(p),
            describe(c),
            checkKinds(a),
            checkKinds(d),
            checkKinds(p),
            checkKinds(c),
            (p instanceof Point) ? "1" : "0",
        ].join("|");
        return new Response(out);
    },
};
