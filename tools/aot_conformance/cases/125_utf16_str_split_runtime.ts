export default {
  async fetch(req: Request): Promise<Response> {
    const csv = "café,😀,€中,ok".split(",");
    const cafeChars = "café".split("");
    const emoUnits = "😀".split("");
    const byEmo = "a😀b".split("😀");
    const hi = "😀".slice(0, 1);
    const lo = "😀".slice(1, 2);
    const pair = hi + lo;
    const pairSplit = pair.split("😀");
    const byHi = "a😀b".split(hi);
    const noHit = "abc".split("é");
    const body = req.body + " café 😀";
    const bodyParts = body.split(" ");
    const lat = atob("w6k=");
    const j = JSON.stringify("😀");
    return new Response(
      csv.length + "," +
      csv[0].length + "," +
      csv[1].length + "," +
      csv[2].length + "," +
      csv[3].length + "," +
      csv.join("|") + "," +
      cafeChars.length + "," +
      cafeChars[3] + "," +
      emoUnits.length + "," +
      emoUnits[0].charCodeAt(0) + "," +
      emoUnits[1].charCodeAt(0) + "," +
      byEmo.join(":") + "," +
      pairSplit.length + "," +
      pairSplit[0].length + "," +
      pairSplit[1].length + "," +
      byHi.length + "," +
      byHi[1].charCodeAt(0) + "," +
      byHi[1].charCodeAt(1) + "," +
      noHit.length + "," +
      noHit[0] + "," +
      body.length + "," +
      body.indexOf("😀") + "," +
      body.slice(6, 10) + "," +
      bodyParts.length + "," +
      lat.length + "," +
      j.length
    );
  }
};
