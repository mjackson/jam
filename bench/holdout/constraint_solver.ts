export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 200;

const STRENGTH_REQUIRED = 0;
const STRENGTH_STRONG = 1;
const STRENGTH_NORMAL = 2;
const STRENGTH_WEAK = 3;

class Variable {
  value: number;
  walkStrength: number;
  determinedBy: Constraint | null;
  constraints: Constraint[];
  mark: number;

  constructor(value: number) {
    this.value = value | 0;
    this.walkStrength = STRENGTH_WEAK;
    this.determinedBy = null;
    this.constraints = [];
    this.mark = 0;
  }
}

abstract class Constraint {
  strength: number;
  satisfied: boolean;

  constructor(strength: number) {
    this.strength = strength;
    this.satisfied = false;
  }

  abstract output(): Variable;
  abstract inputs(): Variable[];
  abstract execute(): void;
  abstract attach(): void;
  abstract detach(): void;
}

class StayConstraint extends Constraint {
  v: Variable;

  constructor(v: Variable, strength: number) {
    super(strength);
    this.v = v;
  }

  output(): Variable {
    return this.v;
  }

  inputs(): Variable[] {
    return [];
  }

  execute(): void {
    // Keeps current value.
  }

  attach(): void {
    this.v.constraints.push(this);
  }

  detach(): void {
    removeConstraint(this.v, this);
  }
}

class EditConstraint extends Constraint {
  v: Variable;
  editValue: number;

  constructor(v: Variable, strength: number, editValue: number) {
    super(strength);
    this.v = v;
    this.editValue = editValue | 0;
  }

  output(): Variable {
    return this.v;
  }

  inputs(): Variable[] {
    return [];
  }

  execute(): void {
    this.v.value = this.editValue | 0;
  }

  attach(): void {
    this.v.constraints.push(this);
  }

  detach(): void {
    removeConstraint(this.v, this);
  }
}

class EqualityConstraint extends Constraint {
  src: Variable;
  dst: Variable;

  constructor(src: Variable, dst: Variable, strength: number) {
    super(strength);
    this.src = src;
    this.dst = dst;
  }

  output(): Variable {
    return this.dst;
  }

  inputs(): Variable[] {
    return [this.src];
  }

  execute(): void {
    this.dst.value = this.src.value | 0;
  }

  attach(): void {
    this.src.constraints.push(this);
    this.dst.constraints.push(this);
  }

  detach(): void {
    removeConstraint(this.src, this);
    removeConstraint(this.dst, this);
  }
}

class ScaleConstraint extends Constraint {
  src: Variable;
  scale: Variable;
  offset: Variable;
  dst: Variable;

  constructor(
    src: Variable,
    scale: Variable,
    offset: Variable,
    dst: Variable,
    strength: number,
  ) {
    super(strength);
    this.src = src;
    this.scale = scale;
    this.offset = offset;
    this.dst = dst;
  }

  output(): Variable {
    return this.dst;
  }

  inputs(): Variable[] {
    return [this.src, this.scale, this.offset];
  }

  execute(): void {
    this.dst.value = (Math.imul(this.src.value, this.scale.value) + this.offset.value) | 0;
  }

  attach(): void {
    this.src.constraints.push(this);
    this.scale.constraints.push(this);
    this.offset.constraints.push(this);
    this.dst.constraints.push(this);
  }

  detach(): void {
    removeConstraint(this.src, this);
    removeConstraint(this.scale, this);
    removeConstraint(this.offset, this);
    removeConstraint(this.dst, this);
  }
}

function removeConstraint(v: Variable, c: Constraint): void {
  const out: Constraint[] = [];
  for (let i = 0; i < v.constraints.length; i += 1) {
    if (v.constraints[i] !== c) {
      out.push(v.constraints[i]);
    }
  }
  v.constraints = out;
  if (v.determinedBy === c) {
    v.determinedBy = null;
  }
}

class Planner {
  private currentMark: number;

  constructor() {
    this.currentMark = 0;
  }

  private nextMark(): number {
    this.currentMark += 1;
    return this.currentMark;
  }

  addConstraint(c: Constraint): void {
    c.attach();
    const out = c.output();
    if (out.determinedBy === null || c.strength < out.determinedBy.strength) {
      if (out.determinedBy !== null) {
        out.determinedBy.satisfied = false;
      }
      out.determinedBy = c;
      out.walkStrength = c.strength;
      c.satisfied = true;
    }
  }

  propagateFrom(sources: Variable[]): Constraint[] {
    const plan: Constraint[] = [];
    const mark = this.nextMark();
    const worklist: Variable[] = [];
    for (let i = 0; i < sources.length; i += 1) {
      const s = sources[i];
      if (s.mark !== mark) {
        s.mark = mark;
        if (s.determinedBy !== null && s.determinedBy.satisfied) {
          plan.push(s.determinedBy);
        }
        worklist.push(s);
      }
    }

    let head = 0;
    while (head < worklist.length) {
      const v = worklist[head];
      head += 1;
      for (let i = 0; i < v.constraints.length; i += 1) {
        const c = v.constraints[i];
        if (!c.satisfied) continue;
        const out = c.output();
        if (out === v) continue;
        if (out.determinedBy !== c) continue;
        if (out.mark === mark) continue;
        out.mark = mark;
        plan.push(c);
        worklist.push(out);
      }
    }
    return plan;
  }

  executePlan(plan: Constraint[]): void {
    for (let i = 0; i < plan.length; i += 1) {
      plan[i].execute();
    }
  }
}

function runConstraintSolver(iters: number): number {
  let hash = 2166136261;
  const planner = new Planner();

  for (let it = 0; it < iters; it += 1) {
    // Chain of equality constraints.
    const chainLen = 12;
    const chain: Variable[] = [];
    for (let i = 0; i < chainLen; i += 1) {
      chain.push(new Variable(i + it));
    }
    const editHead = new EditConstraint(chain[0], STRENGTH_STRONG, it + 7);
    planner.addConstraint(editHead);
    for (let i = 1; i < chainLen; i += 1) {
      planner.addConstraint(new EqualityConstraint(chain[i - 1], chain[i], STRENGTH_REQUIRED));
    }

    // Projection network with Scale + Stay constraints.
    const scale = new Variable((it % 5) + 2);
    const offset = new Variable((it % 11) - 3);
    planner.addConstraint(new StayConstraint(scale, STRENGTH_NORMAL));
    planner.addConstraint(new StayConstraint(offset, STRENGTH_NORMAL));

    const projected: Variable[] = [];
    for (let i = 0; i < 6; i += 1) {
      const dst = new Variable(0);
      projected.push(dst);
      planner.addConstraint(
        new ScaleConstraint(chain[i * 2], scale, offset, dst, STRENGTH_REQUIRED),
      );
    }

    const plan = planner.propagateFrom([chain[0], scale, offset]);
    planner.executePlan(plan);

    let sum = 0;
    for (let i = 0; i < projected.length; i += 1) {
      sum = (sum + projected[i].value) | 0;
    }

    // Second pass with updated edit value reusing the same graph and plan.
    editHead.editValue = (it * 3 + 19) | 0;
    planner.executePlan(plan);
    let sum2 = 0;
    for (let i = 0; i < projected.length; i += 1) {
      sum2 = (sum2 + projected[i].value) | 0;
    }

    hash = Math.imul(hash ^ sum, 16777619) | 0;
    hash = Math.imul(hash ^ (sum2 + plan.length), 16777619) | 0;
  }

  return hash >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 100_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runConstraintSolver(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "constraint_solver", iters, checksum, elapsedMs };
}

export default {
  async fetch(req: Request): Promise<Response> {
    const res = runMicro(parseIters(req.url));
    return new Response(JSON.stringify(res), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
