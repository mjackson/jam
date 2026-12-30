export default {
  async fetch(_req: Request): Promise<Response> {
    const mix = "a😀b";
    const emoji = "😀";
    const cafe = "café";
    const bmp3 = "a€中b";
    const hi = emoji.slice(0, 1);
    const lo = emoji.slice(1, 2);
    const pair = hi + lo;
    const loHiRep = (lo + hi).repeat(2);
    const trimmed = "  \u00a0a\u00a0  ".trim();
    return new Response(
      mix.indexOf("b") + "," +
      mix.indexOf(emoji) + "," +
      mix.indexOf("z") + "," +
      mix.indexOf("") + "," +
      cafe.indexOf("é") + "," +
      bmp3.indexOf("中") + "," +
      "abc".indexOf("é") + "," +
      emoji.indexOf(hi) + "," +
      emoji.indexOf(lo) + "," +
      pair.indexOf(emoji) + "," +
      pair.startsWith(emoji) + "," +
      pair.endsWith(emoji) + "," +
      pair.includes(emoji) + "," +
      loHiRep.indexOf(emoji) + "," +
      "😀b".startsWith(emoji) + "," +
      "😀b".startsWith(hi) + "," +
      "a😀".endsWith(emoji) + "," +
      "a😀".endsWith(lo) + "," +
      mix.includes(emoji) + "," +
      mix.includes(lo) + "," +
      (cafe === "café") + "," +
      (cafe === "cafe") + "," +
      trimmed + "," +
      trimmed.length
    );
  }
};
