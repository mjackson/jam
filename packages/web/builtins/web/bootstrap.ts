// Baseline precompiled Web API bootstrap for Jam's clean 3-tier architecture.
// Receives a private `ops` bridge (never attached to globalThis) backed by pure-Blood
// `@c_fn` primitives in `packages/web/src/`. Captures and uncurries all primordials
// once before user code executes so user prototype pollution cannot hijack built-ins.

(function (ops: any): void {
  "use strict";
  const g = globalThis;

  // Capture core intrinsics & uncurry helper BEFORE user code runs.
  const _defineProperty = Object.defineProperty;
  const _objectCreate = Object.create;
  const _getOwnPropDesc = Object.getOwnPropertyDescriptor;
  const _getProtoOf = Object.getPrototypeOf;
  const _keys = Object.keys;
  const _reflectApply = Reflect.apply;
  const _fnBind = Function.prototype.bind;
  const _fnCall = Function.prototype.call;
  const _uncurry: any = _fnBind.bind(_fnCall);

  const _hasOwn: any = _uncurry(Object.prototype.hasOwnProperty);
  const _Error = Error;
  const _TypeError = TypeError;
  const _RangeError = RangeError;
  const _String = String;
  const _Number = Number;
  const _isArray = Array.isArray;
  const _Promise = Promise;
  const _promiseResolve: any = _uncurry(Promise.resolve);
  const _promiseThen: any = _uncurry(Promise.prototype.then);
  const _encodeURIComponent = encodeURIComponent;
  const _Uint8Array = Uint8Array;
  const _ArrayBuffer = ArrayBuffer;
  const _isView = ArrayBuffer.isView;
  const _parseJSON = JSON.parse;
  const _stringifyJSON = JSON.stringify;
  const _WeakMap = WeakMap;
  const _wmGet: any = _uncurry(WeakMap.prototype.get);
  const _wmSet: any = _uncurry(WeakMap.prototype.set);

  const _strCharCodeAt: any = _uncurry(String.prototype.charCodeAt);
  const _strFromCharCode = String.fromCharCode;
  const _strToLowerCase: any = _uncurry(String.prototype.toLowerCase);
  const _arrJoin: any = _uncurry(Array.prototype.join);
  const _captureStackTrace = (Error as any).captureStackTrace;

  // Capture brand-checking TypedArray / ArrayBuffer / DataView getters.
  const _taProto = _getProtoOf(_Uint8Array.prototype);
  const _taLengthDesc = _getOwnPropDesc(_taProto, "length");
  const _taBufferDesc = _getOwnPropDesc(_taProto, "buffer");
  const _taByteOffsetDesc = _getOwnPropDesc(_taProto, "byteOffset");
  const _taByteLengthDesc = _getOwnPropDesc(_taProto, "byteLength");
  const _taLength: any = _uncurry(_taLengthDesc && _taLengthDesc.get);
  const _taBuffer: any = _uncurry(_taBufferDesc && _taBufferDesc.get);
  const _taByteOffset: any = _uncurry(_taByteOffsetDesc && _taByteOffsetDesc.get);
  const _taByteLength: any = _uncurry(_taByteLengthDesc && _taByteLengthDesc.get);
  const _abByteLengthDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "byteLength");
  const _abByteLength: any = _uncurry(_abByteLengthDesc && _abByteLengthDesc.get);
  const _dvBufferDesc = _getOwnPropDesc(DataView.prototype, "buffer");
  const _dvByteOffsetDesc = _getOwnPropDesc(DataView.prototype, "byteOffset");
  const _dvByteLengthDesc = _getOwnPropDesc(DataView.prototype, "byteLength");
  const _dvBuffer: any = _uncurry(_dvBufferDesc && _dvBufferDesc.get);
  const _dvByteOffset: any = _uncurry(_dvByteOffsetDesc && _dvByteOffsetDesc.get);
  const _dvByteLength: any = _uncurry(_dvByteLengthDesc && _dvByteLengthDesc.get);

  // Capture every private `ops` function locally; never expose `ops`.
  const _opsClockMonoNs = ops.clockMonoNs;
  const _opsRandomUuid = ops.randomUuid;
  const _opsFillRandom = ops.fillRandom;
  const _opsSetTimer = ops.setTimer;
  const _opsClearTimer = ops.clearTimer;
  const _opsQueueMicrotask = ops.queueMicrotask;
  const _opsPushLog = ops.pushLog;
  const _opsDomExceptionCode = ops.domExceptionCode;
  const _opsUrlParse = ops.urlParse;
  const _opsUrlCanParse = ops.urlCanParse;
  const _opsUrlspParse = ops.urlspParse;
  const _opsBtoaUtf16 = ops.btoaUtf16;
  const _opsAtobUtf16 = ops.atobUtf16;
  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;

  const _bootMonoNs: number = _opsClockMonoNs();
  const _uspPairsMap = new _WeakMap();

  function defineGlobal(name: string, value: any): void {
    _defineProperty(g, name, {
      value,
      writable: true,
      enumerable: false,
      configurable: true,
    });
  }

  function arrNew(): any[] {
    return _objectCreate(null);
  }

  function arrSet(arr: any, idx: number, val: any): void {
    _defineProperty(arr, idx, {
      value: val,
      writable: true,
      enumerable: true,
      configurable: true,
    });
  }

  function toWebIDLString(v: any): string {
    if (typeof v === "symbol") {
      throw new _TypeError("Cannot convert a Symbol value to a string");
    }
    return _String(v);
  }

  function isArrayBufferBrand(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    try {
      _abByteLength(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isUint8ArrayBrand(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    try {
      _taLength(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function encodeUtf16Le(str: string): Uint8Array {
    const n = str.length;
    const out = new _Uint8Array(n * 2);
    for (let i = 0; i < n; i++) {
      const cu = _strCharCodeAt(str, i);
      out[i * 2] = cu & 0xff;
      out[i * 2 + 1] = (cu >> 8) & 0xff;
    }
    return out;
  }

  function bytesToAsciiString(bytes: Uint8Array): string {
    const n = _taLength(bytes);
    let out = "";
    const chunk = 4096;
    for (let i = 0; i < n; i += chunk) {
      const end = i + chunk < n ? i + chunk : n;
      const len = end - i;
      const codes = arrNew();
      codes.length = len;
      for (let j = 0; j < len; j++) {
        arrSet(codes, j, bytes[i + j]);
      }
      out += _reflectApply(_strFromCharCode, null, codes);
    }
    return out;
  }

  function decodeUtf8Bytes(bytes: Uint8Array): string {
    const n = _taLength(bytes);
    let out = "";
    let i = 0;
    while (i < n) {
      const b0 = bytes[i++];
      if (b0 < 0x80) {
        out += _strFromCharCode(b0);
      } else if ((b0 & 0xe0) === 0xc0) {
        if (i < n && (bytes[i] & 0xc0) === 0x80) {
          const b1 = bytes[i++];
          const cp = ((b0 & 0x1f) << 6) | (b1 & 0x3f);
          if (cp >= 0x80) {
            out += _strFromCharCode(cp);
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else if ((b0 & 0xf0) === 0xe0) {
        if (i < n && (bytes[i] & 0xc0) === 0x80) {
          const b1 = bytes[i];
          const minB1 = b0 === 0xe0 ? 0xa0 : 0x80;
          const maxB1 = b0 === 0xed ? 0x9f : 0xbf;
          if (b1 >= minB1 && b1 <= maxB1) {
            if (i + 1 < n && (bytes[i + 1] & 0xc0) === 0x80) {
              const b2 = bytes[i + 1];
              i += 2;
              const cp = ((b0 & 0x0f) << 12) | ((b1 & 0x3f) << 6) | (b2 & 0x3f);
              out += _strFromCharCode(cp);
            } else {
              i += 1;
              out += "\uFFFD";
            }
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else if ((b0 & 0xf8) === 0xf0) {
        if (i < n && (bytes[i] & 0xc0) === 0x80) {
          const b1 = bytes[i];
          const minB1 = b0 === 0xf0 ? 0x90 : 0x80;
          const maxB1 = b0 === 0xf4 ? 0x8f : 0xbf;
          if (b1 >= minB1 && b1 <= maxB1) {
            if (i + 1 < n && (bytes[i + 1] & 0xc0) === 0x80) {
              if (i + 2 < n && (bytes[i + 2] & 0xc0) === 0x80) {
                const b2 = bytes[i + 1];
                const b3 = bytes[i + 2];
                i += 3;
                const cp =
                  ((b0 & 0x07) << 18) |
                  ((b1 & 0x3f) << 12) |
                  ((b2 & 0x3f) << 6) |
                  (b3 & 0x3f);
                const adj = cp - 0x10000;
                out += _strFromCharCode(0xd800 | (adj >> 10), 0xdc00 | (adj & 0x3ff));
              } else {
                i += 2;
                out += "\uFFFD";
              }
            } else {
              i += 1;
              out += "\uFFFD";
            }
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else {
        out += "\uFFFD";
      }
    }
    return out;
  }

  function decodeUtf8Slice(bytes: Uint8Array, start: number, end: number): string {
    const buf = _taBuffer(bytes);
    const baseOff = _taByteOffset(bytes);
    return decodeUtf8Bytes(new _Uint8Array(buf, baseOff + start, end - start));
  }

  function readU32Le(bytes: Uint8Array, off: number): number {
    return (
      bytes[off] |
      (bytes[off + 1] << 8) |
      (bytes[off + 2] << 16) |
      (bytes[off + 3] << 24)
    ) >>> 0;
  }

  function toU8(input: any): Uint8Array {
    if (isUint8ArrayBrand(input)) {
      return new _Uint8Array(_taBuffer(input), _taByteOffset(input), _taByteLength(input));
    }
    if (isArrayBufferBrand(input)) {
      return new _Uint8Array(input);
    }
    if (_isView(input)) {
      return new _Uint8Array(_dvBuffer(input), _dvByteOffset(input), _dvByteLength(input));
    }
    return new _Uint8Array(0);
  }

  // ---- DOMException ----
  class DOMException extends _Error {
    name: string;
    code: number;
    constructor(message: any = "", name: any = "Error") {
      const msgStr = message === undefined ? "" : toWebIDLString(message);
      const nameStr = name === undefined ? "Error" : toWebIDLString(name);
      super(msgStr);
      this.name = nameStr;
      this.code = _opsDomExceptionCode(nameStr);
      if (typeof _captureStackTrace === "function") {
        _captureStackTrace(this, DOMException);
      }
    }
  }
  const _DOMException = DOMException;
  const _domCodes: Record<string, number> = {
    INDEX_SIZE_ERR: 1,
    DOMSTRING_SIZE_ERR: 2,
    HIERARCHY_REQUEST_ERR: 3,
    WRONG_DOCUMENT_ERR: 4,
    INVALID_CHARACTER_ERR: 5,
    NO_DATA_ALLOWED_ERR: 6,
    NO_MODIFICATION_ALLOWED_ERR: 7,
    NOT_FOUND_ERR: 8,
    NOT_SUPPORTED_ERR: 9,
    INUSE_ATTRIBUTE_ERR: 10,
    INVALID_STATE_ERR: 11,
    SYNTAX_ERR: 12,
    INVALID_MODIFICATION_ERR: 13,
    NAMESPACE_ERR: 14,
    INVALID_ACCESS_ERR: 15,
    VALIDATION_ERR: 16,
    TYPE_MISMATCH_ERR: 17,
    SECURITY_ERR: 18,
    NETWORK_ERR: 19,
    ABORT_ERR: 20,
    URL_MISMATCH_ERR: 21,
    QUOTA_EXCEEDED_ERR: 22,
    TIMEOUT_ERR: 23,
    INVALID_NODE_TYPE_ERR: 24,
    DATA_CLONE_ERR: 25,
  };
  const _domKeys = _keys(_domCodes);
  for (let i = 0; i < _domKeys.length; i++) {
    const k = _domKeys[i];
    _defineProperty(DOMException, k, { value: _domCodes[k], enumerable: true });
    _defineProperty(DOMException.prototype, k, { value: _domCodes[k], enumerable: true });
  }
  defineGlobal("DOMException", DOMException);

  // ---- btoa / atob (WHATWG forgiving base64 backed by Blood `jam_web_*_utf16`) ----
  function btoa(data: any): string {
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'btoa': 1 argument required, but only 0 present.");
    }
    const str = toWebIDLString(data);
    const u16 = encodeUtf16Le(str);
    const out = _opsBtoaUtf16(u16);
    if (out === null) {
      throw new _DOMException(
        "The string to be encoded contains characters outside of the Latin1 range.",
        "InvalidCharacterError"
      );
    }
    return bytesToAsciiString(out);
  }

  function atob(data: any): string {
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'atob': 1 argument required, but only 0 present.");
    }
    const str = toWebIDLString(data);
    const u16 = encodeUtf16Le(str);
    const utf8 = _opsAtobUtf16(u16);
    if (utf8 === null) {
      throw new _DOMException(
        "The string to be decoded is not correctly encoded.",
        "InvalidCharacterError"
      );
    }
    return decodeUtf8Bytes(utf8);
  }
  defineGlobal("btoa", btoa);
  defineGlobal("atob", atob);

  // ---- TextEncoder / minimal UTF-8 TextDecoder ----
  class TextEncoder {
    encoding: string;
    constructor() {
      this.encoding = "utf-8";
    }
    encode(input: any = ""): Uint8Array {
      const s = input === undefined ? "" : toWebIDLString(input);
      if (s.length === 0) return new _Uint8Array(0);
      return _opsTextEncodeUtf16(encodeUtf16Le(s));
    }
  }
  defineGlobal("TextEncoder", TextEncoder);

  class TextDecoder {
    encoding: string;
    fatal: boolean;
    ignoreBOM: boolean;
    constructor(label: any = "utf-8", options: any = undefined) {
      const l = label === undefined ? "utf-8" : _strToLowerCase(toWebIDLString(label));
      if (l !== "utf-8" && l !== "utf8" && l !== "unicode-1-1-utf-8") {
        throw new _RangeError("Unsupported encoding label: " + l);
      }
      this.encoding = "utf-8";
      this.fatal = !!(options && options.fatal);
      this.ignoreBOM = !!(options && options.ignoreBOM);
    }
    decode(input: any = undefined): string {
      if (input === undefined) return "";
      return decodeUtf8Bytes(toU8(input));
    }
  }
  defineGlobal("TextDecoder", TextDecoder);

  // ---- URL / URLSearchParams (backed by Blood `jam_web_url*`) ----
  function decodePairs(packed: Uint8Array): [string, string][] {
    const pairs: [string, string][] = [];
    const plen = _taLength(packed);
    if (plen < 4) return pairs;
    const count = readU32Le(packed, 0);
    let off = 4;
    let outIdx = 0;
    for (let i = 0; i < count; i++) {
      if (off + 4 > plen) break;
      const klen = readU32Le(packed, off);
      off += 4;
      if (off + klen > plen) break;
      const k = decodeUtf8Slice(packed, off, off + klen);
      off += klen;
      if (off + 4 > plen) break;
      const vlen = readU32Le(packed, off);
      off += 4;
      if (off + vlen > plen) break;
      const v = decodeUtf8Slice(packed, off, off + vlen);
      off += vlen;
      arrSet(pairs, outIdx++, [k, v]);
    }
    return pairs;
  }

  class URLSearchParams {
    constructor(init: any = "") {
      const pairs: [string, string][] = [];
      if (init !== undefined && init !== null && init !== "") {
        if (typeof init === "string") {
          const decoded = decodePairs(_opsUrlspParse(init));
          _wmSet(_uspPairsMap, this, decoded);
          return;
        }
        const existing = _wmGet(_uspPairsMap, init);
        if (existing !== undefined) {
          for (let i = 0; i < existing.length; i++) {
            arrSet(pairs, i, [existing[i][0], existing[i][1]]);
          }
        } else if (_isArray(init)) {
          for (let i = 0; i < init.length; i++) {
            arrSet(pairs, i, [toWebIDLString(init[i][0]), toWebIDLString(init[i][1])]);
          }
        } else if (typeof init === "object") {
          const ks = _keys(init);
          for (let i = 0; i < ks.length; i++) {
            const k = ks[i];
            arrSet(pairs, i, [k, toWebIDLString(init[k])]);
          }
        }
      }
      _wmSet(_uspPairsMap, this, pairs);
    }
    get(name: any): string | null {
      const pairs = _wmGet(_uspPairsMap, this);
      if (pairs === undefined) throw new _TypeError("Illegal invocation");
      const k = toWebIDLString(name);
      for (let i = 0; i < pairs.length; i++) {
        if (pairs[i][0] === k) return pairs[i][1];
      }
      return null;
    }
    getAll(name: any): string[] {
      const pairs = _wmGet(_uspPairsMap, this);
      if (pairs === undefined) throw new _TypeError("Illegal invocation");
      const k = toWebIDLString(name);
      const res: string[] = [];
      let n = 0;
      for (let i = 0; i < pairs.length; i++) {
        if (pairs[i][0] === k) arrSet(res, n++, pairs[i][1]);
      }
      return res;
    }
    has(name: any): boolean {
      const pairs = _wmGet(_uspPairsMap, this);
      if (pairs === undefined) throw new _TypeError("Illegal invocation");
      const k = toWebIDLString(name);
      for (let i = 0; i < pairs.length; i++) {
        if (pairs[i][0] === k) return true;
      }
      return false;
    }
    append(name: any, value: any): void {
      const pairs = _wmGet(_uspPairsMap, this);
      if (pairs === undefined) throw new _TypeError("Illegal invocation");
      arrSet(pairs, pairs.length, [toWebIDLString(name), toWebIDLString(value)]);
    }
    toString(): string {
      const pairs = _wmGet(_uspPairsMap, this);
      if (pairs === undefined) throw new _TypeError("Illegal invocation");
      const parts: string[] = [];
      for (let i = 0; i < pairs.length; i++) {
        arrSet(
          parts,
          i,
          _encodeURIComponent(pairs[i][0]) + "=" + _encodeURIComponent(pairs[i][1])
        );
      }
      return _arrJoin(parts, "&");
    }
  }
  defineGlobal("URLSearchParams", URLSearchParams);

  function decodeUrlParts(packed: Uint8Array): string[] {
    const out: string[] = [];
    const plen = _taLength(packed);
    let off = 0;
    for (let i = 0; i < 11; i++) {
      if (off + 4 > plen) {
        arrSet(out, i, "");
        continue;
      }
      const flen = readU32Le(packed, off);
      off += 4;
      if (off + flen > plen) {
        arrSet(out, i, "");
        break;
      }
      arrSet(out, i, decodeUtf8Slice(packed, off, off + flen));
      off += flen;
    }
    return out;
  }

  class URL {
    href: string;
    origin: string;
    protocol: string;
    username: string;
    password: string;
    host: string;
    hostname: string;
    port: string;
    pathname: string;
    search: string;
    hash: string;
    searchParams: URLSearchParams;
    constructor(input: any, base: any = undefined) {
      const hasBase = base !== undefined;
      const packed = _opsUrlParse(
        toWebIDLString(input),
        hasBase,
        hasBase ? toWebIDLString(base) : ""
      );
      if (packed === null) {
        throw new _TypeError("Invalid URL");
      }
      const p = decodeUrlParts(packed);
      this.href = p[0];
      this.origin = p[1];
      this.protocol = p[2];
      this.username = p[3];
      this.password = p[4];
      this.host = p[5];
      this.hostname = p[6];
      this.port = p[7];
      this.pathname = p[8];
      this.search = p[9];
      this.hash = p[10];
      this.searchParams = new URLSearchParams(this.search);
    }
    toString(): string {
      return this.href;
    }
    toJSON(): string {
      return this.href;
    }
    static canParse(input: any, base: any = undefined): boolean {
      const hasBase = base !== undefined;
      return !!_opsUrlCanParse(
        toWebIDLString(input),
        hasBase,
        hasBase ? toWebIDLString(base) : ""
      );
    }
  }
  defineGlobal("URL", URL);

  // ---- Response (null-proto headers; preserves binary & __jamStreamPull bodies) ----
  class Response {
    status: number;
    statusText: string;
    ok: boolean;
    contentType: string;
    headers: Record<string, string>;
    body: any;
    constructor(body: any = null, init: any = undefined) {
      const status =
        init && typeof init === "object" && init.status !== undefined ? _Number(init.status) : 200;
      this.status = status;
      this.statusText =
        init && typeof init === "object" && init.statusText !== undefined
          ? toWebIDLString(init.statusText)
          : "";
      this.ok = status >= 200 && status < 300;
      const hdrs: Record<string, string> = _objectCreate(null);
      let ct = "application/json; charset=utf-8";
      if (init && typeof init === "object" && init.headers && typeof init.headers === "object") {
        const ks = _keys(init.headers);
        for (let i = 0; i < ks.length; i++) {
          const k = ks[i];
          const v = toWebIDLString(init.headers[k]);
          _defineProperty(hdrs, _strToLowerCase(k), {
            value: v,
            writable: true,
            enumerable: true,
            configurable: true,
          });
        }
        if (_hasOwn(hdrs, "content-type")) {
          ct = hdrs["content-type"];
        }
      }
      this.headers = hdrs;
      this.contentType = ct;
      if (body === null || body === undefined) {
        this.body = "";
      } else if (isUint8ArrayBrand(body) || isArrayBufferBrand(body) || _isView(body)) {
        this.body = toU8(body);
      } else if (
        typeof body === "object" &&
        _hasOwn(body, "__jamStreamPull") &&
        typeof body.__jamStreamPull === "function"
      ) {
        this.body = body;
      } else {
        this.body = toWebIDLString(body);
      }
    }
    text(): Promise<string> {
      if (typeof this.body === "string") return _promiseResolve(_Promise, this.body);
      if (isUint8ArrayBrand(this.body)) {
        return _promiseResolve(_Promise, decodeUtf8Bytes(this.body));
      }
      return _promiseResolve(_Promise, "");
    }
    json(): Promise<any> {
      return _promiseThen(this.text(), (t: string) => _parseJSON(t));
    }
    static json(data: any, init: any = undefined): Response {
      const encoded = _stringifyJSON(data);
      if (encoded === undefined) {
        throw new _TypeError("Response.json data is not JSON-serializable");
      }
      const hdrs: Record<string, string> = _objectCreate(null);
      hdrs["content-type"] = "application/json";
      if (init && typeof init === "object" && init.headers && typeof init.headers === "object") {
        const ks = _keys(init.headers);
        for (let i = 0; i < ks.length; i++) {
          const k = ks[i];
          _defineProperty(hdrs, _strToLowerCase(k), {
            value: toWebIDLString(init.headers[k]),
            writable: true,
            enumerable: true,
            configurable: true,
          });
        }
      }
      return new Response(encoded, {
        status:
          init && typeof init === "object" && init.status !== undefined ? init.status : 200,
        statusText:
          init && typeof init === "object" && init.statusText !== undefined
            ? init.statusText
            : "",
        headers: hdrs,
      });
    }
  }
  defineGlobal("Response", Response);

  // ---- crypto (randomUUID + getRandomValues) ----
  const cryptoObj = {
    randomUUID(): string {
      return _opsRandomUuid();
    },
    getRandomValues<T>(typedArray: T): T {
      if (!_isView(typedArray)) {
        throw new _DOMException(
          "The provided value is not of type '(ArrayBufferView or null)'.",
          "TypeMismatchError"
        );
      }
      const rc = _opsFillRandom(typedArray);
      if (rc === -3) {
        throw new _DOMException(
          "The provided ArrayBufferView is not an integer TypedArray.",
          "TypeMismatchError"
        );
      }
      if (rc === -2) {
        throw new _DOMException(
          "The ArrayBufferView's byte length exceeds 65536.",
          "QuotaExceededError"
        );
      }
      if (rc !== 0) {
        throw new _Error("CSPRNG failure");
      }
      return typedArray;
    },
  };
  defineGlobal("crypto", cryptoObj);

  // ---- performance.now() ----
  const perfObj = {
    now(): number {
      const delta = _opsClockMonoNs() - _bootMonoNs;
      return delta > 0 ? delta / 1000000 : 0;
    },
  };
  defineGlobal("performance", perfObj);

  // ---- HTML timers & queueMicrotask (Reflect.apply + null-proto args) ----
  function invokeSetTimer(argsObj: IArguments, isInterval: boolean): number {
    const argc = argsObj.length;
    const args = arrNew();
    const total = argc > 2 ? argc + 1 : 3;
    args.length = total;
    arrSet(args, 0, argsObj[0]);
    arrSet(args, 1, argc > 1 ? argsObj[1] : 0);
    arrSet(args, 2, isInterval);
    for (let i = 2; i < argc; i++) {
      arrSet(args, i + 1, argsObj[i]);
    }
    return _reflectApply(_opsSetTimer, null, args);
  }

  function setTimeout(cb: any, delay: any = 0): number {
    void cb;
    void delay;
    if (arguments.length < 1) {
      throw new _TypeError("setTimeout requires at least 1 argument");
    }
    return invokeSetTimer(arguments, false);
  }

  function setInterval(cb: any, delay: any = 0): number {
    void cb;
    void delay;
    if (arguments.length < 1) {
      throw new _TypeError("setInterval requires at least 1 argument");
    }
    return invokeSetTimer(arguments, true);
  }

  function clearTimeout(id: any = 0): void {
    if (typeof id === "bigint") {
      throw new _TypeError("Cannot convert a BigInt value to a number");
    }
    const num = _Number(id);
    if (num > 0) _opsClearTimer(num >>> 0);
  }

  function clearInterval(id: any = 0): void {
    if (typeof id === "bigint") {
      throw new _TypeError("Cannot convert a BigInt value to a number");
    }
    const num = _Number(id);
    if (num > 0) _opsClearTimer(num >>> 0);
  }

  function queueMicrotask(cb: any): void {
    if (typeof cb !== "function") {
      throw new _TypeError("queueMicrotask requires a function");
    }
    _opsQueueMicrotask(cb);
  }
  defineGlobal("setTimeout", setTimeout);
  defineGlobal("setInterval", setInterval);
  defineGlobal("clearTimeout", clearTimeout);
  defineGlobal("clearInterval", clearInterval);
  defineGlobal("queueMicrotask", queueMicrotask);

  // ---- console (routed to host OP_LOG) ----
  function formatLogArgs(args: IArguments): string {
    const n = args.length;
    const parts: string[] = [];
    for (let i = 0; i < n; i++) {
      const v = args[i];
      if (typeof v === "string") {
        arrSet(parts, i, v);
      } else if (v === null) {
        arrSet(parts, i, "null");
      } else if (v === undefined) {
        arrSet(parts, i, "undefined");
      } else if (typeof v === "object") {
        try {
          const j = _stringifyJSON(v);
          arrSet(parts, i, j === undefined ? "undefined" : j);
        } catch (_e) {
          try {
            arrSet(parts, i, _String(v));
          } catch (_e2) {
            arrSet(parts, i, "[Object: null prototype]");
          }
        }
      } else {
        arrSet(parts, i, _String(v));
      }
    }
    return _arrJoin(parts, " ");
  }

  const consoleObj = {
    log(): void { _opsPushLog(0, formatLogArgs(arguments)); },
    info(): void { _opsPushLog(1, formatLogArgs(arguments)); },
    warn(): void { _opsPushLog(2, formatLogArgs(arguments)); },
    error(): void { _opsPushLog(3, formatLogArgs(arguments)); },
    debug(): void { _opsPushLog(4, formatLogArgs(arguments)); },
  };
  defineGlobal("console", consoleObj);
});
