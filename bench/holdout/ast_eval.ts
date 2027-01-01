export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 80;

type Expr =
  | { kind: "num"; value: number }
  | { kind: "bool"; value: boolean }
  | { kind: "var"; name: string }
  | { kind: "unop"; op: string; arg: Expr }
  | { kind: "binop"; op: string; left: Expr; right: Expr }
  | { kind: "cond"; test: Expr; cons: Expr; alt: Expr };

interface Token {
  kind: "num" | "id" | "op" | "lparen" | "rparen" | "qmark" | "colon" | "eof";
  text: string;
  num: number;
}

function isDigit(code: number): boolean {
  return code >= 48 && code <= 57;
}

function isIdentStart(code: number): boolean {
  return (code >= 65 && code <= 90) || (code >= 97 && code <= 122) || code === 95;
}

function isIdentPart(code: number): boolean {
  return isIdentStart(code) || isDigit(code);
}

function tokenize(src: string): Token[] {
  const tokens: Token[] = [];
  let i = 0;
  const n = src.length;
  while (i < n) {
    const ch = src.charCodeAt(i);
    if (ch === 32 || ch === 9 || ch === 10 || ch === 13) {
      i += 1;
      continue;
    }
    if (isDigit(ch)) {
      let val = 0;
      const start = i;
      while (i < n && isDigit(src.charCodeAt(i))) {
        val = val * 10 + (src.charCodeAt(i) - 48);
        i += 1;
      }
      tokens.push({ kind: "num", text: src.slice(start, i), num: val });
      continue;
    }
    if (isIdentStart(ch)) {
      const start = i;
      while (i < n && isIdentPart(src.charCodeAt(i))) {
        i += 1;
      }
      tokens.push({ kind: "id", text: src.slice(start, i), num: 0 });
      continue;
    }
    if (ch === 40) {
      tokens.push({ kind: "lparen", text: "(", num: 0 });
      i += 1;
      continue;
    }
    if (ch === 41) {
      tokens.push({ kind: "rparen", text: ")", num: 0 });
      i += 1;
      continue;
    }
    if (ch === 63) {
      tokens.push({ kind: "qmark", text: "?", num: 0 });
      i += 1;
      continue;
    }
    if (ch === 58) {
      tokens.push({ kind: "colon", text: ":", num: 0 });
      i += 1;
      continue;
    }
    const two = i + 1 < n ? src.slice(i, i + 2) : "";
    if (
      two === "==" ||
      two === "!=" ||
      two === "<=" ||
      two === ">=" ||
      two === "&&" ||
      two === "||"
    ) {
      tokens.push({ kind: "op", text: two, num: 0 });
      i += 2;
      continue;
    }
    tokens.push({ kind: "op", text: src.charAt(i), num: 0 });
    i += 1;
  }
  tokens.push({ kind: "eof", text: "", num: 0 });
  return tokens;
}

class Parser {
  private tokens: Token[];
  private pos: number;

  constructor(tokens: Token[]) {
    this.tokens = tokens;
    this.pos = 0;
  }

  private peek(): Token {
    return this.tokens[this.pos];
  }

  private advance(): Token {
    const t = this.tokens[this.pos];
    if (this.pos + 1 < this.tokens.length) {
      this.pos += 1;
    }
    return t;
  }

  parse(): Expr {
    return this.parseCond();
  }

  private parseCond(): Expr {
    const test = this.parseOr();
    if (this.peek().kind === "qmark") {
      this.advance();
      const cons = this.parseCond();
      if (this.peek().kind === "colon") {
        this.advance();
      }
      const alt = this.parseCond();
      return { kind: "cond", test, cons, alt };
    }
    return test;
  }

  private parseOr(): Expr {
    let left = this.parseAnd();
    while (this.peek().kind === "op" && this.peek().text === "||") {
      const op = this.advance().text;
      const right = this.parseAnd();
      left = { kind: "binop", op, left, right };
    }
    return left;
  }

  private parseAnd(): Expr {
    let left = this.parseEq();
    while (this.peek().kind === "op" && this.peek().text === "&&") {
      const op = this.advance().text;
      const right = this.parseEq();
      left = { kind: "binop", op, left, right };
    }
    return left;
  }

  private parseEq(): Expr {
    let left = this.parseCmp();
    while (
      this.peek().kind === "op" &&
      (this.peek().text === "==" || this.peek().text === "!=")
    ) {
      const op = this.advance().text;
      const right = this.parseCmp();
      left = { kind: "binop", op, left, right };
    }
    return left;
  }

  private parseCmp(): Expr {
    let left = this.parseAdd();
    while (this.peek().kind === "op") {
      const op = this.peek().text;
      if (op === "<" || op === ">" || op === "<=" || op === ">=") {
        this.advance();
        const right = this.parseAdd();
        left = { kind: "binop", op, left, right };
      } else {
        break;
      }
    }
    return left;
  }

  private parseAdd(): Expr {
    let left = this.parseMul();
    while (
      this.peek().kind === "op" &&
      (this.peek().text === "+" || this.peek().text === "-")
    ) {
      const op = this.advance().text;
      const right = this.parseMul();
      left = { kind: "binop", op, left, right };
    }
    return left;
  }

  private parseMul(): Expr {
    let left = this.parseUnary();
    while (
      this.peek().kind === "op" &&
      (this.peek().text === "*" || this.peek().text === "%")
    ) {
      const op = this.advance().text;
      const right = this.parseUnary();
      left = { kind: "binop", op, left, right };
    }
    return left;
  }

  private parseUnary(): Expr {
    const t = this.peek();
    if (t.kind === "op" && (t.text === "-" || t.text === "!")) {
      this.advance();
      return { kind: "unop", op: t.text, arg: this.parseUnary() };
    }
    return this.parsePrimary();
  }

  private parsePrimary(): Expr {
    const t = this.advance();
    if (t.kind === "num") {
      return { kind: "num", value: t.num | 0 };
    }
    if (t.kind === "id") {
      if (t.text === "true") return { kind: "bool", value: true };
      if (t.text === "false") return { kind: "bool", value: false };
      return { kind: "var", name: t.text };
    }
    if (t.kind === "lparen") {
      const inner = this.parseCond();
      if (this.peek().kind === "rparen") {
        this.advance();
      }
      return inner;
    }
    return { kind: "num", value: 0 };
  }
}

function foldExpr(e: Expr): Expr {
  if (e.kind === "num" || e.kind === "bool" || e.kind === "var") {
    return e;
  }
  if (e.kind === "unop") {
    const arg = foldExpr(e.arg);
    if (e.op === "-" && arg.kind === "num") {
      return { kind: "num", value: (-arg.value) | 0 };
    }
    if (e.op === "!" && arg.kind === "bool") {
      return { kind: "bool", value: !arg.value };
    }
    return { kind: "unop", op: e.op, arg };
  }
  if (e.kind === "binop") {
    const left = foldExpr(e.left);
    const right = foldExpr(e.right);
    if (left.kind === "num" && right.kind === "num") {
      if (e.op === "+") return { kind: "num", value: (left.value + right.value) | 0 };
      if (e.op === "-") return { kind: "num", value: (left.value - right.value) | 0 };
      if (e.op === "*") return { kind: "num", value: Math.imul(left.value, right.value) };
      if (e.op === "%") {
        const d = right.value | 0;
        return { kind: "num", value: d === 0 ? 0 : (left.value % d) | 0 };
      }
      if (e.op === "<") return { kind: "bool", value: left.value < right.value };
      if (e.op === ">") return { kind: "bool", value: left.value > right.value };
      if (e.op === "<=") return { kind: "bool", value: left.value <= right.value };
      if (e.op === ">=") return { kind: "bool", value: left.value >= right.value };
      if (e.op === "==") return { kind: "bool", value: left.value === right.value };
      if (e.op === "!=") return { kind: "bool", value: left.value !== right.value };
    }
    if (left.kind === "bool" && right.kind === "bool") {
      if (e.op === "&&") return { kind: "bool", value: left.value && right.value };
      if (e.op === "||") return { kind: "bool", value: left.value || right.value };
      if (e.op === "==") return { kind: "bool", value: left.value === right.value };
      if (e.op === "!=") return { kind: "bool", value: left.value !== right.value };
    }
    if (e.op === "+" && right.kind === "num" && right.value === 0) return left;
    if (e.op === "+" && left.kind === "num" && left.value === 0) return right;
    if (e.op === "*" && right.kind === "num" && right.value === 1) return left;
    if (e.op === "*" && right.kind === "num" && right.value === 0) {
      return { kind: "num", value: 0 };
    }
    return { kind: "binop", op: e.op, left, right };
  }
  const test = foldExpr(e.test);
  const cons = foldExpr(e.cons);
  const alt = foldExpr(e.alt);
  if (test.kind === "bool") {
    return test.value ? cons : alt;
  }
  return { kind: "cond", test, cons, alt };
}

function lookupVar(name: string, x: number, y: number, z: number): number {
  if (name === "x") return x | 0;
  if (name === "y") return y | 0;
  if (name === "z") return z | 0;
  return 0;
}

function evalInt(e: Expr, x: number, y: number, z: number): number {
  if (e.kind === "num") return e.value | 0;
  if (e.kind === "bool") return e.value ? 1 : 0;
  if (e.kind === "var") return lookupVar(e.name, x, y, z);
  if (e.kind === "unop") {
    const v = evalInt(e.arg, x, y, z);
    if (e.op === "-") return (-v) | 0;
    return v === 0 ? 1 : 0;
  }
  if (e.kind === "cond") {
    return evalInt(e.test, x, y, z) !== 0
      ? evalInt(e.cons, x, y, z)
      : evalInt(e.alt, x, y, z);
  }
  if (e.op === "&&") {
    return evalInt(e.left, x, y, z) !== 0 && evalInt(e.right, x, y, z) !== 0 ? 1 : 0;
  }
  if (e.op === "||") {
    return evalInt(e.left, x, y, z) !== 0 || evalInt(e.right, x, y, z) !== 0 ? 1 : 0;
  }
  const l = evalInt(e.left, x, y, z);
  const r = evalInt(e.right, x, y, z);
  if (e.op === "+") return (l + r) | 0;
  if (e.op === "-") return (l - r) | 0;
  if (e.op === "*") return Math.imul(l, r);
  if (e.op === "%") return r === 0 ? 0 : (l % r) | 0;
  if (e.op === "<") return l < r ? 1 : 0;
  if (e.op === ">") return l > r ? 1 : 0;
  if (e.op === "<=") return l <= r ? 1 : 0;
  if (e.op === ">=") return l >= r ? 1 : 0;
  if (e.op === "==") return l === r ? 1 : 0;
  if (e.op === "!=") return l !== r ? 1 : 0;
  return 0;
}

function countNodes(e: Expr): number {
  if (e.kind === "num" || e.kind === "bool" || e.kind === "var") return 1;
  if (e.kind === "unop") return 1 + countNodes(e.arg);
  if (e.kind === "binop") return 1 + countNodes(e.left) + countNodes(e.right);
  return 1 + countNodes(e.test) + countNodes(e.cons) + countNodes(e.alt);
}

const PROGRAMS: string[] = [
  "((x + (2 * 3)) * (y - (4 - 1)) + z * 0) > (10 + 5) ? (x * 7 + y * 3) : (z + 9 * 2)",
  "!(false || (3 > 7)) && (x % 5 <= 2) ? ((y + 0) * 1 + (z - 3)) : -(x + y)",
  "(x + y > z && z != 0) ? (x * (y + 2) % 97) : (y * (z + 3) % 89)",
  "((2 + 3) * (4 + 5) == 45) ? (x + y * 2 - (z % 7)) : (999 + x)",
];

function runAstEval(iters: number): number {
  let hash = 2166136261;
  for (let i = 0; i < iters; i += 1) {
    const src = PROGRAMS[i & 3];
    const tokens = tokenize(src);
    const parsed = new Parser(tokens).parse();
    const folded = foldExpr(parsed);
    const nodes = countNodes(folded);
    const x = (i * 3 + 5) & 63;
    const y = (i * 7 + 11) & 63;
    const z = (i * 11 + 13) & 31;
    const v1 = evalInt(parsed, x, y, z);
    const v2 = evalInt(folded, x, y, z);
    const mix = (v1 ^ v2 ^ (nodes << 16)) | 0;
    hash = Math.imul(hash ^ (v2 + nodes), 16777619) | 0;
    hash = Math.imul(hash ^ mix, 16777619) | 0;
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
  const checksum = runAstEval(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "ast_eval", iters, checksum, elapsedMs };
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
