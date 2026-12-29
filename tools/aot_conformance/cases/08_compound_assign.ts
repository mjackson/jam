export default {
  async fetch(req: Request): Promise<Response> {
    let x = 10;
    x += 5;
    x -= 3;
    x *= 4;
    x /= 2;
    x %= 7;
    let b = 3;
    b |= 8;
    b ^= 1;
    b <<= 1;
    let s = "hi";
    s += "!";
    return new Response(x + "," + b + "," + s);
  }
};
