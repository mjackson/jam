export default {
  async fetch(_req: Request): Promise<Response> {
    const cafe = "café";
    const bmp3 = "€中";
    const emoji = "😀";
    const mix = "a😀b";
    const empty = "";
    const prefix = cafe.slice(0, 3);
    const suffix = cafe.slice(-1);
    const hi = emoji.slice(0, 1);
    const lo = emoji.slice(1, 2);
    const pair = hi + lo;
    const rev = emoji.slice(1, 0);
    const mid = mix.slice(1, 3);
    const tail = mix.slice(-1);
    const cat = "abc" + emoji;
    const rep = ("a" + cafe).repeat(2);
    const rep0 = emoji.repeat(0);
    const loHiRep = (lo + hi).repeat(2);
    const enc = new TextEncoder().encode(cafe);
    return new Response(
      cafe.length + "," +
      bmp3.length + "," +
      bmp3.slice(1, 2) + "," +
      emoji.length + "," +
      mix.length + "," +
      empty.length + "," +
      prefix + "," +
      prefix.length + "," +
      suffix + "," +
      suffix.length + "," +
      hi.length + "," +
      hi.charCodeAt(0) + "," +
      lo.length + "," +
      lo.charCodeAt(0) + "," +
      (pair === emoji) + "," +
      pair.length + "," +
      loHiRep.length + "," +
      loHiRep.includes(emoji) + "," +
      rev.length + "," +
      mid + "," +
      mid.length + "," +
      tail + "," +
      tail.length + "," +
      cat.length + "," +
      rep.length + "," +
      rep0.length + "," +
      enc.length
    );
  }
};
