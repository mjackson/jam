export default {
  async fetch(_req: Request): Promise<Response> {
    const mix = "a😀b";
    const emoji = "😀";
    const cafe = "café";
    const hi = emoji.slice(0, 1);
    const lo = emoji.slice(1, 2);
    const trimmed = "  \u00a0a\u00a0  ".trim();
    return new Response(
      mix.indexOf("b") + "," +
      mix.indexOf(emoji) + "," +
      mix.indexOf("z") + "," +
      mix.indexOf("") + "," +
      cafe.indexOf("é") + "," +
      "abc".indexOf("é") + "," +
      emoji.indexOf(hi) + "," +
      emoji.indexOf(lo) + "," +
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
