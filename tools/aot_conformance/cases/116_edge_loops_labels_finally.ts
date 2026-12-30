function finallyOverride(x: number): number {
  try {
    return x + 1;
  } finally {
    return x + 100;
  }
}

function finallyRethrow(): string {
  try {
    try {
      throw new Error("inner");
    } finally {
      throw new Error("outer");
    }
  } catch (e) {
    return e.message;
  }
}

function finallyBreak(limit: number): number {
  let out = 0;
  for (let i = 0; i < limit; i++) {
    try {
      if (i === 2) break;
      out += i;
    } finally {
      out += 10;
    }
  }
  return out;
}

function finallyContinue(limit: number): number {
  let out = 0;
  for (let i = 0; i < limit; i++) {
    try {
      if (i === 1) continue;
      out += i;
    } finally {
      out += 100;
    }
  }
  return out;
}

function switchFallthrough(n: number): string {
  let out = "";
  switch (n) {
    case 1:
      out += "a";
    case 2:
      out += "b";
      break;
    default:
      out += "d";
  }
  return out;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    let acc = 0;
    for (let i = 0; i < 5; i++) {
      for (let j = 0; j < 5; j++) {
        if (j === 2) continue;
        if (j === 4) break;
        acc += i * 10 + j;
      }
    }
    return Response.json({
      acc,
      ov: finallyOverride(5),
      fb: finallyBreak(5),
      fc: finallyContinue(4),
      rethrow: finallyRethrow(),
      sw1: switchFallthrough(1),
      sw2: switchFallthrough(2),
      sw9: switchFallthrough(9),
    });
  },
};
