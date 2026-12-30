// W3C File API (`Blob`, `File`).
// Pure precompiled TypeScript built on captured primordials (`ops._`),
// `ReadableStream` (type: "bytes"), and Blood UTF-8 encoding/decoding ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _Number = W.Number;
  const _isNaN = _Number.isNaN;
  const _isFinite = _Number.isFinite;
  const _Promise = W.Promise;
  const _ArrayBuffer = W.ArrayBuffer;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _mapSet = W.mapSet;
  const _DateNow = W.Date.now;
  const _defineProperty = W.defineProperty;
  const _objectCreate = W.objectCreate;
  const _fnCall = W.fnCall;
  const _symIterator = W.symIterator;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strFromCharCode = W.strFromCharCode;
  const _mathFloor = Math.floor;
  const _mathMin = Math.min;
  const _mathMax = Math.max;

  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _isTypedArray = W.isTypedArray;
  const _isDataView = W.isDataView;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;
  const _taSet: any = W.uncurry(_Uint8Array.prototype.set);
  const _taSubarray: any = W.uncurry(_Uint8Array.prototype.subarray);

  const _ReadableStream = W.ReadableStream;
  const _TextDecoderStream = W.TextDecoderStream;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;
  const _encodeUtf16Le = W.encodeUtf16Le;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;

  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsTextDecoderInit = ops.textDecoderInit;
  const _opsTextDecode = ops.textDecode;

  const _blobState = new _WeakMap();
  const _fileState = new _WeakMap();
  const _tok = _objectCreate(null);

  function promiseResolvedWith(v: any): any {
    return new _Promise((res: any) => {
      res(v);
    });
  }

  function promiseRejectedWith(r: any): any {
    return new _Promise((_res: any, rej: any) => {
      rej(r);
    });
  }

  function normalizeMimeType(raw: string): string {
    const len = raw.length;
    if (len === 0) return "";
    let hasUpper = false;
    for (let i = 0; i < len; i++) {
      const c = _strCharCodeAt(raw, i);
      if (c < 0x20 || c > 0x7e) return "";
      if (c >= 0x41 && c <= 0x5a) hasUpper = true;
    }
    if (!hasUpper) return raw;
    let out = "";
    for (let i = 0; i < len; i++) {
      const c = _strCharCodeAt(raw, i);
      if (c >= 0x41 && c <= 0x5a) out += _strFromCharCode(c + 32);
      else out += _strFromCharCode(c);
    }
    return out;
  }

  function convertLineEndingsToNative(s: string): string {
    const len = s.length;
    let needs = false;
    for (let i = 0; i < len; i++) {
      if (_strCharCodeAt(s, i) === 0x0d) {
        needs = true;
        break;
      }
    }
    if (!needs) return s;
    let out = "";
    let i = 0;
    while (i < len) {
      const c = _strCharCodeAt(s, i);
      if (c === 0x0d) {
        out += "\n";
        if (i + 1 < len && _strCharCodeAt(s, i + 1) === 0x0a) i += 2;
        else i += 1;
      } else {
        out += _strFromCharCode(c);
        i += 1;
      }
    }
    return out;
  }

  function toClampLongLong(v: any): number {
    if (typeof v === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    const n = _Number(v);
    if (_isNaN(n) || n === 0) return 0;
    if (!_isFinite(n)) return n > 0 ? 9007199254740991 : -9007199254740991;
    // WebIDL [Clamp] long long uses round-half-to-even (ECMA-262 ToIntegerOrInfinity? No: WebIDL §3.2.8).
    const f = _mathFloor(n);
    const diff = n - f;
    let r: number;
    if (diff < 0.5) r = f;
    else if (diff > 0.5) r = f + 1;
    else r = f % 2 === 0 ? f : f + 1;
    if (r === 0) return 0;
    if (r > 9007199254740991) return 9007199254740991;
    if (r < -9007199254740991) return -9007199254740991;
    return r;
  }

  function toLongLong(v: any): number {
    if (typeof v === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    const n = _Number(v);
    if (!_isFinite(n) || n === 0) return 0;
    const t = n < 0 ? -_mathFloor(-n) : _mathFloor(n);
    return t === 0 ? 0 : t;
  }

  function collectBlobPartsRaw(partsArg: any): { items: any; count: number } {
    const items = _arrNew();
    if (partsArg === undefined) return { items, count: 0 };
    if (partsArg === null || (typeof partsArg !== "object" && typeof partsArg !== "function")) {
      throw new _TypeError("The provided value cannot be converted to a sequence.");
    }
    const iterMethod = partsArg[_symIterator];
    if (typeof iterMethod !== "function") {
      throw new _TypeError("The object must have a callable @@iterator property.");
    }
    const iter = _fnCall.call(iterMethod, partsArg);
    if (iter === null || (typeof iter !== "object" && typeof iter !== "function")) {
      throw new _TypeError("Iterator must be an object.");
    }
    const nextMethod = iter.next;
    if (typeof nextMethod !== "function") {
      throw new _TypeError("Iterator next is not callable.");
    }
    let count = 0;
    while (true) {
      const step = _fnCall.call(nextMethod, iter);
      if (step === null || (typeof step !== "object" && typeof step !== "function")) {
        throw new _TypeError("Iterator result must be an object.");
      }
      if (step.done) break;
      const part = step.value;
      const bSt = _wmGet(_blobState, part);
      if (bSt) {
        _arrSet(items, count++, { kind: "bytes", bytes: bSt.bytes });
      } else if (_isArrayBuffer(part)) {
        if (_isDetachedArrayBuffer(part)) {
          _arrSet(items, count++, { kind: "bytes", bytes: new _Uint8Array(0) });
        } else {
          const src = new _Uint8Array(part);
          const bytes = new _Uint8Array(src.byteLength);
          if (bytes.byteLength > 0) _taSet(bytes, src);
          _arrSet(items, count++, { kind: "bytes", bytes });
        }
      } else if (_isSharedArrayBuffer(part)) {
        throw new _TypeError("Cannot construct a Blob from a SharedArrayBuffer.");
      } else if (_isTypedArray(part)) {
        const buf = _taBuffer(part);
        if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
          _arrSet(items, count++, { kind: "bytes", bytes: new _Uint8Array(0) });
        } else if (_isSharedArrayBuffer(buf)) {
          throw new _TypeError("Cannot construct a Blob from a SharedArrayBuffer view.");
        } else {
          const len = _taByteLength(part);
          const bytes = new _Uint8Array(len);
          if (len > 0) _taSet(bytes, new _Uint8Array(buf, _taByteOffset(part), len));
          _arrSet(items, count++, { kind: "bytes", bytes });
        }
      } else if (_isDataView(part)) {
        const buf = _dvBuffer(part);
        if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
          _arrSet(items, count++, { kind: "bytes", bytes: new _Uint8Array(0) });
        } else if (_isSharedArrayBuffer(buf)) {
          throw new _TypeError("Cannot construct a Blob from a SharedArrayBuffer DataView.");
        } else {
          const len = _dvByteLength(part);
          const bytes = new _Uint8Array(len);
          if (len > 0) _taSet(bytes, new _Uint8Array(buf, _dvByteOffset(part), len));
          _arrSet(items, count++, { kind: "bytes", bytes });
        }
      } else {
        _arrSet(items, count++, { kind: "str", str: _toWebIDLString(part) });
      }
    }
    return { items, count };
  }

  function finalizeBlobParts(raw: { items: any; count: number }, endings: string): Uint8Array {
    if (raw.count === 0) return new _Uint8Array(0);
    const chunks = _arrNew();
    let total = 0;
    for (let i = 0; i < raw.count; i++) {
      const entry = raw.items[i];
      let bytes: Uint8Array;
      if (entry.kind === "bytes") {
        bytes = entry.bytes;
      } else {
        const s = endings === "native" ? convertLineEndingsToNative(entry.str) : entry.str;
        bytes = _opsTextEncodeUtf16(_encodeUtf16Le(s));
      }
      _arrSet(chunks, i, bytes);
      total += bytes.byteLength;
    }
    if (raw.count === 1) {
      const only: Uint8Array = chunks[0];
      const copy = new _Uint8Array(only.byteLength);
      if (copy.byteLength > 0) _taSet(copy, only);
      return copy;
    }
    const out = new _Uint8Array(total);
    let offset = 0;
    for (let i = 0; i < raw.count; i++) {
      const c: Uint8Array = chunks[i];
      if (c.byteLength > 0) {
        _taSet(_taSubarray(out, offset, offset + c.byteLength), c);
        offset += c.byteLength;
      }
    }
    return out;
  }

  function readBlobOptions(options: any): { endings: string; type: string } {
    if (options === undefined || options === null) {
      return { endings: "transparent", type: "" };
    }
    if (typeof options !== "object" && typeof options !== "function") {
      throw new _TypeError("Blob options must be an object.");
    }
    // WebIDL dictionary member alphabetical order: endings, type.
    const rawEndings = options.endings;
    let endings = "transparent";
    if (rawEndings !== undefined) {
      const s = _toWebIDLString(rawEndings);
      if (s !== "transparent" && s !== "native") {
        throw new _TypeError("Invalid endings value: " + s);
      }
      endings = s;
    }
    const rawType = options.type;
    const type = rawType === undefined ? "" : normalizeMimeType(_toWebIDLString(rawType));
    return { endings, type };
  }

  function createBlobRaw(bytes: Uint8Array, type: string): any {
    const obj = new Blob(_tok);
    _wmSet(_blobState, obj, { bytes, type });
    return obj;
  }

  function createFileRaw(bytes: Uint8Array, type: string, name: string, lastModified: number): any {
    const obj = new File(_tok);
    _wmSet(_blobState, obj, { bytes, type });
    _wmSet(_fileState, obj, { name, lastModified });
    return obj;
  }

  function cloneBytes(src: Uint8Array): Uint8Array {
    const copy = new _Uint8Array(src.byteLength);
    if (src.byteLength > 0) _taSet(copy, src);
    return copy;
  }

  function Blob(this: any, blobParts?: any, options?: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'Blob': Please use the 'new' operator.");
    }
    if (arguments.length === 1 && arguments[0] === _tok) return;
    // Per WebIDL, convert arguments strictly left-to-right: blobParts before options.
    const rawParts = collectBlobPartsRaw(blobParts);
    const opts = readBlobOptions(options);
    const bytes = finalizeBlobParts(rawParts, opts.endings);
    _wmSet(_blobState, this, { bytes, type: opts.type });
  }
  _defineWebInterface(Blob, "Blob", _ObjectProto);
  _defineProperty(Blob, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(Blob.prototype, "size", function (this: any): number {
    const st = _wmGet(_blobState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.bytes.byteLength;
  });
  _defineWebGetter(Blob.prototype, "type", function (this: any): string {
    const st = _wmGet(_blobState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.type;
  });
  _defineWebMethod(Blob.prototype, "slice", function (this: any, start?: any, end?: any, contentType?: any): any {
    const st = _wmGet(_blobState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    const size = st.bytes.byteLength;
    let relativeStart: number;
    if (start === undefined) {
      relativeStart = 0;
    } else {
      const s = toClampLongLong(start);
      relativeStart = s < 0 ? _mathMax(size + s, 0) : _mathMin(s, size);
    }
    let relativeEnd: number;
    if (end === undefined) {
      relativeEnd = size;
    } else {
      const e = toClampLongLong(end);
      relativeEnd = e < 0 ? _mathMax(size + e, 0) : _mathMin(e, size);
    }
    const span = _mathMax(relativeEnd - relativeStart, 0);
    const sliced = new _Uint8Array(span);
    if (span > 0) _taSet(sliced, _taSubarray(st.bytes, relativeStart, relativeStart + span));
    const relType = contentType === undefined ? "" : normalizeMimeType(_toWebIDLString(contentType));
    return createBlobRaw(sliced, relType);
  }, 0);
  function createBlobStream(bytes: Uint8Array): any {
    let sent = false;
    return new _ReadableStream({
      type: "bytes",
      pull(controller: any): void {
        if (sent) return;
        sent = true;
        if (bytes.byteLength > 0) {
          const copy = cloneBytes(bytes);
          controller.enqueue(copy);
        }
        controller.close();
        if (controller.byobRequest) {
          controller.byobRequest.respond(0);
        }
      },
    });
  }
  _defineWebMethod(Blob.prototype, "stream", function (this: any): any {
    const st = _wmGet(_blobState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return createBlobStream(st.bytes);
  }, 0);
  _defineWebMethod(Blob.prototype, "textStream", function (this: any): any {
    const st = _wmGet(_blobState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return createBlobStream(st.bytes).pipeThrough(new _TextDecoderStream("utf-8"));
  }, 0);
  _defineWebMethod(Blob.prototype, "text", function (this: any): any {
    const st = _wmGet(_blobState, this);
    if (!st) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    const stateBuf = new _Uint8Array(16);
    _opsTextDecoderInit("utf-8", false, false, stateBuf);
    const text = _opsTextDecode(stateBuf, st.bytes, false);
    return promiseResolvedWith(text === null ? "" : text);
  }, 0);
  _defineWebMethod(Blob.prototype, "arrayBuffer", function (this: any): any {
    const st = _wmGet(_blobState, this);
    if (!st) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    const ab = new _ArrayBuffer(st.bytes.byteLength);
    if (st.bytes.byteLength > 0) _taSet(new _Uint8Array(ab), st.bytes);
    return promiseResolvedWith(ab);
  }, 0);
  _defineWebMethod(Blob.prototype, "bytes", function (this: any): any {
    const st = _wmGet(_blobState, this);
    if (!st) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    return promiseResolvedWith(cloneBytes(st.bytes));
  }, 0);

  function File(this: any, fileBits: any, fileName: any, options?: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'File': Please use the 'new' operator.");
    }
    if (arguments.length === 1 && arguments[0] === _tok) return;
    if (arguments.length < 2) {
      throw new _TypeError(
        "Failed to construct 'File': 2 arguments required, but only " + arguments.length + " present."
      );
    }
    if (options !== undefined && options !== null && typeof options !== "object" && typeof options !== "function") {
      throw new _TypeError("File options must be an object.");
    }
    const rawParts = collectBlobPartsRaw(fileBits);
    const name = _toWebIDLString(fileName);
    const opts = options !== undefined && options !== null ? options : _objectCreate(null);
    // WebIDL FilePropertyBag alphabetical order: endings, lastModified, type.
    const rawEndings = opts.endings;
    let endings = "transparent";
    if (rawEndings !== undefined) {
      const s = _toWebIDLString(rawEndings);
      if (s !== "transparent" && s !== "native") {
        throw new _TypeError("Invalid endings value: " + s);
      }
      endings = s;
    }
    const rawLm = opts.lastModified;
    const lastModified = rawLm === undefined ? _DateNow() : toLongLong(rawLm);
    const rawType = opts.type;
    const type = rawType === undefined ? "" : normalizeMimeType(_toWebIDLString(rawType));
    const bytes = finalizeBlobParts(rawParts, endings);
    _wmSet(_blobState, this, { bytes, type });
    _wmSet(_fileState, this, { name, lastModified });
  }
  _defineWebInterface(File, "File", Blob.prototype);
  _defineProperty(File, "length", { value: 2, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(File.prototype, "name", function (this: any): string {
    const fst = _wmGet(_fileState, this);
    if (!fst) throw new _TypeError("Illegal invocation");
    return fst.name;
  });
  _defineWebGetter(File.prototype, "lastModified", function (this: any): number {
    const fst = _wmGet(_fileState, this);
    if (!fst) throw new _TypeError("Illegal invocation");
    return fst.lastModified;
  });

  // Register structuredClone handlers (File checked before Blob since File extends Blob).
  W.registerCloneHandler(function (v: any, memory: any): any {
    const fst = _wmGet(_fileState, v);
    if (fst) {
      const bst = _wmGet(_blobState, v);
      const out = createFileRaw(cloneBytes(bst.bytes), bst.type, fst.name, fst.lastModified);
      _mapSet(memory, v, out);
      return out;
    }
    const bst = _wmGet(_blobState, v);
    if (bst) {
      const out = createBlobRaw(cloneBytes(bst.bytes), bst.type);
      _mapSet(memory, v, out);
      return out;
    }
    return undefined;
  });

  // Export on private `ops._` for FormData / Fetch.
  W.Blob = Blob;
  W.File = File;
  W.createBlobRaw = createBlobRaw;
  W.createFileRaw = createFileRaw;
  W.isBlob = (v: any): boolean => _wmGet(_blobState, v) !== undefined;
  W.isFile = (v: any): boolean => _wmGet(_fileState, v) !== undefined;
  W.blobBytes = (v: any): Uint8Array => {
    const st = _wmGet(_blobState, v);
    return st ? cloneBytes(st.bytes) : new _Uint8Array(0);
  };
  W.blobType = (v: any): string => {
    const st = _wmGet(_blobState, v);
    return st ? st.type : "";
  };
  W.fileName = (v: any): string => {
    const st = _wmGet(_fileState, v);
    return st ? st.name : "";
  };
  W.fileLastModified = (v: any): number => {
    const st = _wmGet(_fileState, v);
    return st ? st.lastModified : 0;
  };
});
