import { parseA, formatA } from "@jam-test/diamond-a";
import { parseB, formatB } from "@jam-test/diamond-b";

export default {
  async fetch(): Promise<Response> {
    const out = {
      aWeek: parseA("1w") ?? null,
      bWeek: parseB("1w") ?? null,
      aHour: parseA("1h"),
      bHour: parseB("1h"),
      fa: formatA(60000),
      fb: formatB(60000),
    };
    return new Response(JSON.stringify(out), { status: 200 });
  },
};
