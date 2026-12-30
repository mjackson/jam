export default {
  async fetch(req: Request): Promise<Response> {
    let i = 0;
    let acc = 0;
    do {
      i += 1;
      if (i === 2) continue;
      acc += i * 10;
      if (i === 4) break;
    } while (i < 10);
    let nested = "";
    try {
      nested += "a";
      try {
        nested += "b";
        throw new Error("x");
      } catch (e) {
        nested += e.message;
      }
      nested += "c";
    } catch {
      nested += "BAD";
    }
    return Response.json({ i, acc, nested });
  }
};
