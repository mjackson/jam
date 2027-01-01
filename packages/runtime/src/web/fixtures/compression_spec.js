// Comprehensive gzip / deflate / deflate-raw / brotli CompressionStream & DecompressionStream spec tests.
(async () => {
  async function drain(readable) {
    const r = readable.getReader();
    const parts = [];
    let total = 0;
    while (true) {
      const { value, done } = await r.read();
      if (done) break;
      if (!(value instanceof Uint8Array)) throw new Error("chunk must be Uint8Array");
      parts.push(value);
      total += value.byteLength;
    }
    const out = new Uint8Array(total);
    let off = 0;
    for (const p of parts) {
      out.set(p, off);
      off += p.byteLength;
    }
    return out;
  }

  function eqBytes(a, b) {
    if (a.byteLength !== b.byteLength) return false;
    for (let i = 0; i < a.byteLength; i++) {
      if (a[i] !== b[i]) return false;
    }
    return true;
  }

  // Unsupported formats must throw TypeError.
  for (const bad of ["zstd", "a", "", "gzip2"]) {
    let t1 = false, t2 = false;
    try { new CompressionStream(bad); } catch (e) { t1 = e instanceof TypeError; }
    try { new DecompressionStream(bad); } catch (e) { t2 = e instanceof TypeError; }
    if (!t1 || !t2) return "BAD_FORMAT_CHECK_" + bad;
  }

  const te = new TextEncoder();
  const td = new TextDecoder();
  const vectors = [
    ["deflate", new Uint8Array([120, 156, 75, 173, 40, 72, 77, 46, 73, 77, 81, 200, 47, 45, 41, 40, 45, 1, 0, 48, 173, 6, 36])],
    ["gzip", new Uint8Array([31, 139, 8, 0, 0, 0, 0, 0, 0, 3, 75, 173, 40, 72, 77, 46, 73, 77, 81, 200, 47, 45, 41, 40, 45, 1, 0, 176, 1, 57, 179, 15, 0, 0, 0])],
    ["deflate-raw", new Uint8Array([0x4b, 0xad, 0x28, 0x48, 0x4d, 0x2e, 0x49, 0x4d, 0x51, 0xc8, 0x2f, 0x2d, 0x29, 0x28, 0x2d, 0x01, 0x00])],
    ["brotli", new Uint8Array([0x21, 0x38, 0x00, 0x04, 0x65, 0x78, 0x70, 0x65, 0x63, 0x74, 0x65, 0x64, 0x20, 0x6f, 0x75, 0x74, 0x70, 0x75, 0x74, 0x03])],
  ];
  const empties = [
    ["gzip", new Uint8Array([31, 139, 8, 0, 0, 0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0])],
    ["deflate", new Uint8Array([120, 156, 3, 0, 0, 0, 0, 1])],
    ["deflate-raw", new Uint8Array([1, 0, 0, 255, 255])],
    ["brotli", new Uint8Array([0xa1, 0x01])],
  ];

  // 1. Reference vectors + split-chunk (1..15 bytes) + BufferSource variants.
  for (const [fmt, vec] of vectors) {
    for (let cs = 1; cs <= 15; cs++) {
      const ds = new DecompressionStream(fmt);
      const w = ds.writable.getWriter();
      for (let i = 0; i < vec.length; i += cs) w.write(vec.slice(i, i + cs));
      w.close();
      const got = await drain(ds.readable);
      if (td.decode(got) !== "expected output") return "SPLIT_FAIL_" + fmt + "_" + cs;
    }
    // ArrayBuffer + DataView input
    const dsAb = new DecompressionStream(fmt);
    const wAb = dsAb.writable.getWriter();
    wAb.write(new DataView(vec.buffer, vec.byteOffset, vec.byteLength));
    wAb.close();
    if (td.decode(await drain(dsAb.readable)) !== "expected output") return "DV_FAIL_" + fmt;

    // Extra trailing byte -> decoded value first, then TypeError
    const extra = new Uint8Array(vec.length + 1);
    extra.set(vec);
    const dsEx = new DecompressionStream(fmt);
    const rEx = dsEx.readable.getReader();
    const wEx = dsEx.writable.getWriter();
    wEx.write(extra).catch(() => {});
    const first = await rEx.read();
    if (first.done || td.decode(first.value) !== "expected output") return "EXTRA_VAL_" + fmt;
    let exThrew = false;
    try { await rEx.read(); } catch (e) { exThrew = e instanceof TypeError; }
    if (!exThrew) return "EXTRA_ERR_" + fmt;

    // Truncated input -> TypeError on flush
    const dsTr = new DecompressionStream(fmt);
    const wTr = dsTr.writable.getWriter();
    const rTr = dsTr.readable.getReader();
    wTr.write(vec.slice(0, vec.length - 1)).catch(() => {});
    wTr.close().catch(() => {});
    let trThrew = false;
    try {
      while (true) {
        const { done } = await rTr.read();
        if (done) break;
      }
    } catch (e) {
      trThrew = e instanceof TypeError;
    }
    if (!trThrew) return "TRUNC_ERR_" + fmt;
  }

  // 2. Empty inputs.
  for (const [fmt, vec] of empties) {
    const ds = new DecompressionStream(fmt);
    const w = ds.writable.getWriter();
    w.write(vec);
    w.close();
    const out = await drain(ds.readable);
    if (out.byteLength !== 0) return "EMPTY_FAIL_" + fmt;
  }

  // 3. Round-trip compress -> decompress (empty chunk, multiple chunks, large repetitive input).
  const big = te.encode("Jam Web Compression Stream Test! ".repeat(500));
  for (const fmt of ["deflate", "deflate-raw", "gzip", "brotli"]) {
    const cs = new CompressionStream(fmt);
    const w = cs.writable.getWriter();
    w.write(new Uint8Array(0));
    w.write(big.subarray(0, 5000));
    w.write(new Uint8Array(0));
    w.write(big.subarray(5000));
    w.close();
    const comp = await drain(cs.readable);
    if (comp.byteLength >= big.byteLength) return "NO_RATIO_" + fmt;

    const ds = new DecompressionStream(fmt);
    const dw = ds.writable.getWriter();
    dw.write(comp);
    dw.close();
    const back = await drain(ds.readable);
    if (!eqBytes(back, big)) return "ROUNDTRIP_FAIL_" + fmt;
  }

  // 4. Corrupt checksums/headers must reject with TypeError.
  const badGzip = vectors[1][1].slice();
  badGzip[badGzip.length - 5] ^= 0xff;
  let badGzipThrew = false;
  try {
    const ds = new DecompressionStream("gzip");
    const w = ds.writable.getWriter();
    w.write(badGzip).catch(() => {});
    w.close().catch(() => {});
    await drain(ds.readable);
  } catch (e) { badGzipThrew = e instanceof TypeError; }
  if (!badGzipThrew) return "BAD_GZIP_CRC";

  const badZlib = vectors[0][1].slice();
  badZlib[badZlib.length - 1] ^= 0xff;
  let badZlibThrew = false;
  try {
    const ds = new DecompressionStream("deflate");
    const w = ds.writable.getWriter();
    w.write(badZlib).catch(() => {});
    w.close().catch(() => {});
    await drain(ds.readable);
  } catch (e) { badZlibThrew = e instanceof TypeError; }
  if (!badZlibThrew) return "BAD_ZLIB_ADLER";

  // 5. Bad non-BufferSource chunk must reject both write and read with TypeError.
  for (const fmt of ["deflate", "deflate-raw", "gzip", "brotli"]) {
    const cs = new CompressionStream(fmt);
    const cr = cs.readable.getReader();
    const cw = cs.writable.getWriter();
    const cwp = cw.write("not-bytes");
    const crp = cr.read();
    let cWriteThrew = false;
    let cReadThrew = false;
    try { await cwp; } catch (e) { cWriteThrew = e instanceof TypeError; }
    try { await crp; } catch (e) { cReadThrew = e instanceof TypeError; }
    if (!cWriteThrew || !cReadThrew) return "BAD_CHUNK_CS_" + fmt;

    const ds = new DecompressionStream(fmt);
    const dr = ds.readable.getReader();
    const dw = ds.writable.getWriter();
    const dwp = dw.write("not-bytes");
    const drp = dr.read();
    let dWriteThrew = false;
    let dReadThrew = false;
    try { await dwp; } catch (e) { dWriteThrew = e instanceof TypeError; }
    try { await drp; } catch (e) { dReadThrew = e instanceof TypeError; }
    if (!dWriteThrew || !dReadThrew) return "BAD_CHUNK_DS_" + fmt;
  }

  return "OK";
})()
