function classify(flag: boolean): string {
  switch (flag) {
    case true: {
      const msg = "yes";
      return msg;
    }
    case false: {
      const msg = "no";
      return msg;
    }
  }
  return "never";
}

function fall(n: number): number {
  let out = 0;
  switch (n) {
    default:
      out += 100;
      break;
    case 1:
      out += 1;
    case 2:
      out += 2;
      break;
    case 3:
      out += 3;
  }
  return out;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    return Response.json({
      t: classify(true),
      f: classify(false),
      f1: fall(1),
      f2: fall(2),
      f3: fall(3),
      f9: fall(9),
    });
  },
};
