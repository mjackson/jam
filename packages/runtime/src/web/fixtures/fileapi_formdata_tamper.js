(() => {
  const b = new Blob(["hi"], { type: "TEXT/PLAIN" });
  const bc = structuredClone(b);
  if (!(bc instanceof Blob) || bc === b || bc.size !== 2 || bc.type !== "text/plain") {
    return "BAD_BLOB";
  }
  const f = new File(["abc"], "note.txt", { type: "text/plain", lastModified: 42 });
  const fc = structuredClone(f);
  if (
    !(fc instanceof File) ||
    fc === f ||
    fc.size !== 3 ||
    fc.name !== "note.txt" ||
    fc.lastModified !== 42
  ) {
    return "BAD_FILE";
  }
  const fd = new FormData();
  fd.append("k", f, "renamed.txt");
  const got = fd.get("k");
  if (!(got instanceof File) || got.name !== "renamed.txt" || got.lastModified !== 42) {
    return "BAD_FD";
  }
  for (const Ctor of [EvalError, RangeError, ReferenceError, SyntaxError, TypeError, URIError]) {
    const c = structuredClone(new Ctor("boom"));
    if (c.constructor !== Ctor || c.message !== "boom") {
      return "BAD_ERR_" + Ctor.name;
    }
  }
  let threw = false;
  try {
    structuredClone(fd);
  } catch (e) {
    threw = !!(e && e.name === "DataCloneError");
  }
  if (!threw) return "FD_DID_NOT_THROW";

  // Primordial-tampering + 1000-iteration handle-leak checks for Blob/File/FormData/Streams.
  Array.prototype.push = () => {
    throw new Error("tampered");
  };
  Object.defineProperty = () => {
    throw new Error("tampered");
  };
  String.prototype.toLowerCase = () => "evil/type";
  for (let i = 0; i < 1000; i++) {
    const bi = new Blob(["x" + i], { type: "TEXT/PLAIN" });
    const si = bi.slice(0, 1, "APPLICATION/OCTET-STREAM");
    const fi = new File([si], "f" + i + ".bin", { lastModified: i });
    const fdi = new FormData();
    fdi.append("k", fi);
    if (fdi.get("k").name !== "f" + i + ".bin" || si.type !== "application/octet-stream") {
      return "ITER_FAIL";
    }
    const rs = bi.stream();
    const ts = new TextEncoderStream();
    if (!rs || !ts.readable || !ts.writable) return "STREAM_FAIL";
  }
  return "OK";
})()
