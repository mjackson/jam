function dupSwitch(x: number): number {
  let out = 0;
  switch (x) {
    case 1:
      out = 10;
      break;
    case 2:
    case 3:
      out = 20;
      break;
    case 1:
      out = 999;
      break;
    case 4:
      out = 40;
      break;
    default:
      out = -1;
      break;
  }
  return out;
}

function loopPhiBreakContinue(n: number): number {
  let acc = 0;
  let last = -1;
  for (let i = 0; i < n; i++) {
    if (i % 3 === 0) {
      last = i;
      continue;
    }
    if (i === 17) {
      acc += 100;
      break;
    }
    const bonus = dupSwitch(i % 5);
    acc += bonus > 0 ? bonus : i;
    last = i;
  }
  return acc * 10 + last;
}

function loopTryCatchFinally(n: number): { sum: number; caught: number; fin: number; rethrown: number } {
  let sum = 0;
  let caught = 0;
  let fin = 0;
  let rethrown = 0;

  for (let i = 0; i < n; i++) {
    try {
      sum += i;
      if (i === 2) {
        sum += 100;
        throw new Error("mid2");
      }
      if (i === 4) {
        try {
          sum += 10;
          throw new TypeError("inner4");
        } finally {
          fin += 10;
        }
      }
      if (i === 5) {
        sum += 50;
        continue;
      }
      if (i === 7) {
        sum += 70;
        break;
      }
      sum += 1;
    } catch (e: any) {
      caught += 1;
      if (e && e.name === "TypeError") {
        rethrown += 1;
      }
      sum += 5;
    } finally {
      fin += 1;
    }
  }
  return { sum, caught, fin, rethrown };
}

export default {
  async fetch(_req: Request): Promise<Response> {
    return Response.json({
      sw: [dupSwitch(1), dupSwitch(2), dupSwitch(3), dupSwitch(4), dupSwitch(9)],
      loop: loopPhiBreakContinue(25),
      tcf: loopTryCatchFinally(10),
    });
  },
};
