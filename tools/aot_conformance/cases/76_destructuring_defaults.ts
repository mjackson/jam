interface Profile {
  name: string;
  role: string;
}

export default {
  async fetch(_req: Request): Promise<Response> {
    let calls = 0;
    const bump = (v: number): number => {
      calls += 1;
      return v;
    };

    const p: Profile = { name: "ada", role: "admin" };
    // Present field must NOT evaluate side-effecting default; missing field runs default.
    const { name = "anon", age = bump(30), role: r = "guest", label: lbl = `${name}:${r}` } = p as Profile;
    const callsAfterObj = calls;

    // Dynamic array destructuring with defaults works on runtime lengths and Uint8Array.
    const nums = [5];
    const [a = bump(1), b = bump(2), ...rest] = nums;
    const callsAfterArr = calls;

    const u8 = new Uint8Array([42]);
    const [u0 = 0, u1 = 99] = u8;

    // Distinct inner binding shadows outer `x` without touching outer `x`.
    const x = 100;
    let shadowed = 0;
    {
      const [x = 1] = [] as number[];
      shadowed = x;
    }

    // for..of object destructuring with defaults over Array<Struct>.
    const profiles: Profile[] = [
      { name: "grace", role: "eng" },
      { name: "linus", role: "ops" },
    ];
    let defSum = 0;
    const labels: string[] = [];
    for (const { name: n = "x", extra = 99 } of profiles) {
      labels.push(n);
      defSum += extra;
    }

    return Response.json({
      name,
      age,
      r,
      lbl,
      callsAfterObj,
      a,
      b,
      rest,
      callsAfterArr,
      u0,
      u1,
      x,
      shadowed,
      defSum,
      labels,
    });
  },
};
