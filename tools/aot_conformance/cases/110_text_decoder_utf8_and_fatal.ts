export default {
  async fetch(_req: Request): Promise<Response> {
    const td = new TextDecoder("UTF-8");
    const tdLatin = new TextDecoder("latin1");
    const tdFatal = new TextDecoder("utf-8", { fatal: true });
    const tdBomKeep = new TextDecoder("utf-8", { ignoreBOM: true });

    const utf8 = new Uint8Array([0xEF, 0xBB, 0xBF, 0x68, 0x69, 0x21]);
    const badUtf8 = new Uint8Array([0xFF, 0xFE]);

    let fatalErr = "";
    try {
      fatalErr = tdFatal.decode(badUtf8);
    } catch (e) {
      fatalErr = e.name;
    }

    let badLabel = "";
    try {
      const _x = new TextDecoder("no-such-encoding");
      badLabel = _x.encoding;
    } catch (e) {
      badLabel = e.name;
    }

    const kept = tdBomKeep.decode(utf8);
    return Response.json({
      enc: td.encoding,
      latinEnc: tdLatin.encoding,
      fatal: tdFatal.fatal,
      ignoreBom: tdBomKeep.ignoreBOM,
      stripped: td.decode(utf8),
      keptOk: kept === "\uFEFFhi!",
      keptBytes: new TextEncoder().encode(kept).byteLength,
      empty: td.decode(),
      latin: tdLatin.decode(new Uint8Array([0xE9])),
      fatalErr,
      badLabel,
    });
  },
};
