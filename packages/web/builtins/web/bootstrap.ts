// Baseline precompiled Web API bootstrap for Jam's clean 3-tier architecture.
// Receives a private `ops` bridge (never attached to globalThis) backed by pure-Blood
// `@c_fn` primitives in `packages/web/src/`. Captures primordials once before user code runs.

(function (ops: any): void {
  const g = globalThis;
  const _Object = Object;
  const _defineProperty = Object.defineProperty;
  const _getOwnPropertyNames = Object.getOwnPropertyNames;
  const _keys = Object.keys;
  const _Error = Error;
  const _TypeError = TypeError;
  const _RangeError = RangeError;
  const _String = String;
  const _Number = Number;
  const _Array = Array;
  const _isArray = Array.isArray;
  const _Promise = Promise;
  const _promiseResolve = Promise.resolve;
  const _encodeURIComponent = encodeURIComponent;
  const _Uint8Array = Uint8Array;
  const _ArrayBuffer = ArrayBuffer;
  const _isView = ArrayBuffer.isView;
  const _JSON = JSON;
  const _parseJSON = JSON.parse;
  const _stringifyJSON = JSON.stringify;
  const _strCharCodeAt = String.prototype.charCodeAt;
  const _strFromCharCode = String.fromCharCode;
  const _strToLowerCase = String.prototype.toLowerCase;
  const _arrPush = Array.prototype.push;
  const _arrJoin = Array.prototype.join;
  const _arrSlice = Array.prototype.slice;
  const _u8Subarray = Uint8Array.prototype.subarray;
  const _captureStackTrace = (Error as any).captureStackTrace;

  const _bootMonoNs: number = ops.clockMonoNs();

  function defineGlobal(name: string, value: any): void {
    _defineProperty(g, name, {
      value,
      writable: true,
      enumerable: false,
      configurable: true,
    });
  }

  function encodeUtf16Le(str: string): Uint8Array {
    const n = str.length;
    const out = new _Uint8Array(n * 2);
    for (let i = 0; i < n; i++) {
      const cu = _strCharCodeAt.call(str, i);
      out[i * 2] = cu & 0xff;
      out[i * 2 + 1] = (cu >> 8) & 0xff;
    }
    return out;
  }

  function bytesToAsciiString(bytes: Uint8Array): string {
    const n = bytes.length;
    let out = "";
    const chunk = 4096;
    for (let i = 0; i < n; i += chunk) {
      const end = i + chunk < n ? i + chunk : n;
      const codes: number[] = [];
      for (let j = i; j < end; j++) {
        _arrPush.call(codes, bytes[j]);
      }
      out += _strFromCharCode.apply(null, codes);
    }
    return out;
  }

  function decodeUtf8Bytes(bytes: Uint8Array): string {
    const n = bytes.length;
    let out = "";
    let i = 0;
    while (i < n) {
      const b0 = bytes[i++];
      if (b0 < 0x80) {
        out += _strFromCharCode(b0);
      } else if ((b0 & 0xe0) === 0xc0 && i < n) {
        const b1 = bytes[i++];
        if ((b1 & 0xc0) === 0x80) {
          const cp = ((b0 & 0x1f) << 6) | (b1 & 0x3f);
          if (cp >= 0x80) {
            out += _strFromCharCode(cp);
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
          i -= 1;
        }
      } else if ((b0 & 0xf0) === 0xe0 && i + 1 < n) {
        const b1 = bytes[i++];
        const b2 = bytes[i++];
        if ((b1 & 0xc0) === 0x80 && (b2 & 0xc0) === 0x80) {
          const cp = ((b0 & 0x0f) << 12) | ((b1 & 0x3f) << 6) | (b2 & 0x3f);
          if (cp >= 0x800 && (cp < 0xd800 || cp > 0xdfff)) {
            out += _strFromCharCode(cp);
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else if ((b0 & 0xf8) === 0xf0 && i + 2 < n) {
        const b1 = bytes[i++];
        const b2 = bytes[i++];
        const b3 = bytes[i++];
        if ((b1 & 0xc0) === 0x80 && (b2 & 0xc0) === 0x80 && (b3 & 0xc0) === 0x80) {
          const cp = ((b0 & 0x07) << 18) | ((b1 & 0x3f) << 12) | ((b2 & 0x3f) << 6) | (b3 & 0x3f);
          if (cp >= 0x10000 && cp <= 0x10ffff) {
            const adj = cp - 0x10000;
            out += _strFromCharCode(0xd800 | (adj >> 10), 0xdc00 | (adj & 0x3ff));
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

  function readU32Le(bytes: Uint8Array, off: number): number {
    return (
      bytes[off] |
      (bytes[off + 1] << 8) |
      (bytes[off + 2] << 16) |
      (bytes[off + 3] << 24)
    ) >>> 0;
  }

  function toU8(input: any): Uint8Array {
    if (input instanceof _Uint8Array) {
      return input;
    }
    if (input instanceof _ArrayBuffer) {
      return new _Uint8Array(input);
    }
    if (_isView(input)) {
      return new _Uint8Array(input.buffer, input.byteOffset, input.byteLength);
    }
    return new _Uint8Array(0);
  }

  // ---- DOMException ----
  class DOMException extends _Error {
    name: string;
    code: number;
    constructor(message: any = "", name: any = "Error") {
      const msgStr = message === undefined ? "" : _String(message);
      const nameStr = name === undefined ? "Error" : _String(name);
      super(msgStr);
      this.name = nameStr;
      this.code = ops.domExceptionCode(nameStr);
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
  for (const k of _keys(_domCodes)) {
    _defineProperty(DOMException, k, { value: _domCodes[k], enumerable: true });
    _defineProperty(DOMException.prototype, k, { value: _domCodes[k], enumerable: true });
  }
  defineGlobal("DOMException", DOMException);

  // ---- btoa / atob (WHATWG forgiving base64 backed by Blood `jam_web_*_utf16`) ----
  function btoa(data: any): string {
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'btoa': 1 argument required, but only 0 present.");
    }
    const str = _String(data);
    const u16 = encodeUtf16Le(str);
    const out = ops.btoaUtf16(u16);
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
    const str = _String(data);
    const u16 = encodeUtf16Le(str);
    const utf8 = ops.atobUtf16(u16);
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
      const s = input === undefined ? "" : _String(input);
      if (s.length === 0) return new _Uint8Array(0);
      return ops.textEncodeUtf16(encodeUtf16Le(s));
    }
  }
  defineGlobal("TextEncoder", TextEncoder);

  class TextDecoder {
    encoding: string;
    fatal: boolean;
    ignoreBOM: boolean;
    constructor(label: any = "utf-8", options: any = undefined) {
      const l = label === undefined ? "utf-8" : _strToLowerCase.call(_String(label));
      if (l !== "utf-8" && l !== "utf8" && l !== "unicode-1-1-utf-8") {
        throw new _RangeError("Unsupported encoding label: " + l);
      }
      this.encoding = "utf-8";
      this.fatal = Boolean(options && options.fatal);
      this.ignoreBOM = Boolean(options && options.ignoreBOM);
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
    if (packed.length < 4) return pairs;
    const count = readU32Le(packed, 0);
    let off = 4;
    for (let i = 0; i < count; i++) {
      if (off + 4 > packed.length) break;
      const klen = readU32Le(packed, off);
      off += 4;
      const k = decodeUtf8Bytes(_u8Subarray.call(packed, off, off + klen));
      off += klen;
      if (off + 4 > packed.length) break;
      const vlen = readU32Le(packed, off);
      off += 4;
      const v = decodeUtf8Bytes(_u8Subarray.call(packed, off, off + vlen));
      off += vlen;
      _arrPush.call(pairs, [k, v]);
    }
    return pairs;
  }

  class URLSearchParams {
    _pairs: [string, string][];
    constructor(init: any = "") {
      this._pairs = [];
      if (init === undefined || init === null || init === "") return;
      if (typeof init === "string") {
        this._pairs = decodePairs(ops.urlspParse(init));
      } else if (init instanceof URLSearchParams) {
        for (let i = 0; i < init._pairs.length; i++) {
          _arrPush.call(this._pairs, [init._pairs[i][0], init._pairs[i][1]]);
        }
      } else if (_isArray(init)) {
        for (let i = 0; i < init.length; i++) {
          _arrPush.call(this._pairs, [_String(init[i][0]), _String(init[i][1])]);
        }
      } else if (typeof init === "object") {
        const ks = _keys(init);
        for (let i = 0; i < ks.length; i++) {
          const k = ks[i];
          _arrPush.call(this._pairs, [k, _String(init[k])]);
        }
      }
    }
    get(name: any): string | null {
      const k = _String(name);
      for (let i = 0; i < this._pairs.length; i++) {
        if (this._pairs[i][0] === k) return this._pairs[i][1];
      }
      return null;
    }
    getAll(name: any): string[] {
      const k = _String(name);
      const res: string[] = [];
      for (let i = 0; i < this._pairs.length; i++) {
        if (this._pairs[i][0] === k) _arrPush.call(res, this._pairs[i][1]);
      }
      return res;
    }
    has(name: any): boolean {
      const k = _String(name);
      for (let i = 0; i < this._pairs.length; i++) {
        if (this._pairs[i][0] === k) return true;
      }
      return false;
    }
    append(name: any, value: any): void {
      _arrPush.call(this._pairs, [_String(name), _String(value)]);
    }
    toString(): string {
      const parts: string[] = [];
      for (let i = 0; i < this._pairs.length; i++) {
        _arrPush.call(
          parts,
          _encodeURIComponent(this._pairs[i][0]) + "=" + _encodeURIComponent(this._pairs[i][1])
        );
      }
      return _arrJoin.call(parts, "&");
    }
  }
  defineGlobal("URLSearchParams", URLSearchParams);

  function decodeUrlParts(packed: Uint8Array): string[] {
    const out: string[] = [];
    let off = 0;
    for (let i = 0; i < 11; i++) {
      if (off + 4 > packed.length) {
        _arrPush.call(out, "");
        continue;
      }
      const flen = readU32Le(packed, off);
      off += 4;
      _arrPush.call(out, decodeUtf8Bytes(_u8Subarray.call(packed, off, off + flen)));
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
      const packed = ops.urlParse(_String(input), hasBase, hasBase ? _String(base) : "");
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
      return Boolean(ops.urlCanParse(_String(input), hasBase, hasBase ? _String(base) : ""));
    }
  }
  defineGlobal("URL", URL);

  // ---- Response (minimal baseline preserving __jamStreamPull streaming bodies) ----
  class Response {
    status: number;
    statusText: string;
    ok: boolean;
    contentType: string;
    headers: Record<string, string>;
    body: any;
    constructor(body: any = null, init: any = undefined) {
      const status = init && init.status !== undefined ? _Number(init.status) : 200;
      this.status = status;
      this.statusText = init && init.statusText !== undefined ? _String(init.statusText) : "";
      this.ok = status >= 200 && status < 300;
      const hdrs: Record<string, string> = {};
      let ct = "application/json; charset=utf-8";
      if (init && init.headers && typeof init.headers === "object") {
        const ks = _keys(init.headers);
        for (let i = 0; i < ks.length; i++) {
          const k = ks[i];
          const v = _String(init.headers[k]);
          hdrs[_strToLowerCase.call(k)] = v;
        }
        if (hdrs["content-type"] !== undefined) {
          ct = hdrs["content-type"];
        }
      }
      this.headers = hdrs;
      this.contentType = ct;
      if (body === null || body === undefined) {
        this.body = "";
      } else if (typeof body === "object" && typeof body.__jamStreamPull === "function") {
        this.body = body;
      } else if (body instanceof _Uint8Array || body instanceof _ArrayBuffer || _isView(body)) {
        this.body = toU8(body);
      } else {
        this.body = _String(body);
      }
    }
    text(): Promise<string> {
      if (typeof this.body === "string") return _promiseResolve.call(_Promise, this.body);
      if (this.body instanceof _Uint8Array) return _promiseResolve.call(_Promise, decodeUtf8Bytes(this.body));
      return _promiseResolve.call(_Promise, "");
    }
    json(): Promise<any> {
      return this.text().then((t: string) => _parseJSON(t));
    }
    static json(data: any, init: any = undefined): Response {
      const hdrs: Record<string, string> = { "content-type": "application/json" };
      if (init && init.headers && typeof init.headers === "object") {
        const ks = _keys(init.headers);
        for (let i = 0; i < ks.length; i++) {
          const k = ks[i];
          hdrs[_strToLowerCase.call(k)] = _String(init.headers[k]);
        }
      }
      return new Response(_stringifyJSON(data), {
        status: init && init.status !== undefined ? init.status : 200,
        headers: hdrs,
      });
    }
  }
  defineGlobal("Response", Response);

  // ---- crypto (randomUUID + getRandomValues) ----
  const cryptoObj = {
    randomUUID(): string {
      return ops.randomUuid();
    },
    getRandomValues<T>(typedArray: T): T {
      if (!_isView(typedArray)) {
        throw new _TypeError("Expected a TypedArray or DataView");
      }
      const rc = ops.fillRandom(typedArray);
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
      const delta = ops.clockMonoNs() - _bootMonoNs;
      return delta > 0 ? delta / 1000000 : 0;
    },
  };
  defineGlobal("performance", perfObj);

  // ---- HTML timers & queueMicrotask ----
  function setTimeout(cb: any, delay: any = 0): number {
    if (arguments.length < 1) {
      throw new _TypeError("setTimeout requires at least 1 argument");
    }
    const extra = arguments.length > 2 ? _arrSlice.call(arguments, 2) : [];
    const args: any[] = [cb, delay, false];
    for (let i = 0; i < extra.length; i++) _arrPush.call(args, extra[i]);
    return ops.setTimer.apply(null, args);
  }

  function setInterval(cb: any, delay: any = 0): number {
    if (arguments.length < 1) {
      throw new _TypeError("setInterval requires at least 1 argument");
    }
    const extra = arguments.length > 2 ? _arrSlice.call(arguments, 2) : [];
    const args: any[] = [cb, delay, true];
    for (let i = 0; i < extra.length; i++) _arrPush.call(args, extra[i]);
    return ops.setTimer.apply(null, args);
  }

  function clearTimeout(id: any = 0): void {
    const num = _Number(id);
    if (num > 0) ops.clearTimer(num >>> 0);
  }

  function clearInterval(id: any = 0): void {
    const num = _Number(id);
    if (num > 0) ops.clearTimer(num >>> 0);
  }

  function queueMicrotask(cb: any): void {
    if (typeof cb !== "function") {
      throw new _TypeError("queueMicrotask requires a function");
    }
    ops.queueMicrotask(cb);
  }
  defineGlobal("setTimeout", setTimeout);
  defineGlobal("setInterval", setInterval);
  defineGlobal("clearTimeout", clearTimeout);
  defineGlobal("clearInterval", clearInterval);
  defineGlobal("queueMicrotask", queueMicrotask);

  // ---- console (routed to host OP_LOG) ----
  function formatLogArgs(args: any[]): string {
    const parts: string[] = [];
    for (let i = 0; i < args.length; i++) {
      const v = args[i];
      if (typeof v === "string") _arrPush.call(parts, v);
      else if (v === null) _arrPush.call(parts, "null");
      else if (v === undefined) _arrPush.call(parts, "undefined");
      else if (typeof v === "object") {
        try {
          _arrPush.call(parts, _stringifyJSON(v));
        } catch (_e) {
          _arrPush.call(parts, _String(v));
        }
      } else {
        _arrPush.call(parts, _String(v));
      }
    }
    return _arrJoin.call(parts, " ");
  }

  const consoleObj = {
    log(...args: any[]): void { ops.pushLog(0, formatLogArgs(args)); },
    info(...args: any[]): void { ops.pushLog(1, formatLogArgs(args)); },
    warn(...args: any[]): void { ops.pushLog(2, formatLogArgs(args)); },
    error(...args: any[]): void { ops.pushLog(3, formatLogArgs(args)); },
    debug(...args: any[]): void { ops.pushLog(4, formatLogArgs(args)); },
  };
  defineGlobal("console", consoleObj);
  void _Object;
  void _getOwnPropertyNames;
  void _Array;
  void _JSON;
})
