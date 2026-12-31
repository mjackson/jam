export default {
  async fetch(_req: Request): Promise<Response> {
    const latin = "caf\u00e9";
    const sharp = "\u00df";
    const greek = "\u03b1\u03b2\u03b3";
    const sigma = "\u03a3\u039f\u03a3";
    const cyr = "\u041f\u0440\u0438\u0432\u0435\u0442";
    const iota = "\u0390";
    const longS = "a\u017f";
    const dottedI = "\u0130";
    const emoji = "😀";
    const lone = emoji.slice(0, 1) + "\u03b1" + emoji.slice(1, 2);
    const loneUp = lone.toUpperCase();
    const parts = [
      latin.toUpperCase(),
      latin.toUpperCase().toLowerCase(),
      sharp.toUpperCase(),
      greek.toUpperCase(),
      greek.toUpperCase().toLowerCase(),
      sigma.toLowerCase(),
      "a\u03a3".toLowerCase(),
      "\u03a3".toLowerCase(),
      "\u039f\u0301\u03a3\u0301".toLowerCase(),
      cyr.toUpperCase(),
      cyr.toLowerCase(),
      String(iota.toUpperCase().length),
      longS.toUpperCase(),
      String(dottedI.toLowerCase().length),
      String(loneUp.charCodeAt(0)),
      String(loneUp.charCodeAt(1)),
      String(loneUp.charCodeAt(2)),
    ];
    return new Response(parts.join("|"));
  },
};
