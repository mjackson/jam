import { addDays, formatISO } from "date-fns";
import superjson from "superjson";
import { factory } from "ulid";

const ulid = factory(() => {
  const buf = new Uint8Array(1);
  crypto.getRandomValues(buf);
  return buf[0] / 0xff;
});

export default {
  async fetch(): Promise<Response> {
    const base = new Date("2026-01-15T12:00:00.000Z");
    const next = addDays(base, 10);
    const payload = { date: base, set: new Set([1, 2, 3]), map: new Map([["k", "v"]]) };
    const encoded = superjson.stringify(payload);
    const decoded = superjson.parse<typeof payload>(encoded);
    const id = ulid(1700000000000);
    return new Response(
      JSON.stringify({
        nextIso: formatISO(next, { representation: "date" }),
        dateMatch: decoded.date.toISOString() === base.toISOString(),
        setSize: decoded.set.size,
        mapVal: decoded.map.get("k"),
        ulidLen: id.length,
      }),
      { status: 200 },
    );
  },
};
