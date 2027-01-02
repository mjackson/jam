function unusedDynamic(x: string): number {
  return JSON.parse(x) + 1;
}

class UnusedDynamicClass {
  compute(): any {
    return JSON.parse("123");
  }
}

function addTwo(a: number, b: number): number {
  return a + b;
}

export default {
  async fetch(req: Request): Promise<Response> {
    const sum = addTwo(19, 23);
    return Response.json({ sum, ok: true });
  }
};
