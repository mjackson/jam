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
  const _fnBind = Function.prototype.bind;
  const _fnCall = Function.prototype.call;
  const _uncurry: any = _fnBind.bind(_fnCall);

  const _hasOwn: any = _uncurry(Object.prototype.hasOwnProperty);
  const _Error = Error;
  const _TypeError = TypeError;
  const _DOMException = ops._.DOMException;
  const _String = String;
  const _Number = Number;
  const _Promise = Promise;
  const _promiseResolve: any = _uncurry(Promise.resolve);
  const _promiseThen: any = _uncurry(Promise.prototype.then);
  const _Uint8Array = Uint8Array;
  const _ArrayBuffer = ArrayBuffer;
  const _isView = ArrayBuffer.isView;
  const _parseJSON = JSON.parse;
  const _stringifyJSON = JSON.stringify;

  const _strFromCharCode = String.fromCharCode;
  const _strToLowerCase: any = _uncurry(String.prototype.toLowerCase);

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
  const _opsRandomUuid = ops.randomUuid;
  const _opsFillRandom = ops.fillRandom;

  function defineGlobal(name: string, value: any): void {
    _defineProperty(g, name, {
      value,
      writable: true,
      enumerable: false,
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

  // ---- Response (null-proto headers; preserves binary & __jamStreamPull bodies) ----
  const _responseInstances = new ops._.WeakSet();
  const _wsAdd = ops._.wsAdd;
  const _wsHas = ops._.wsHas;
  class Response {
    status: number;
    statusText: string;
    ok: boolean;
    contentType: string;
    headers: Record<string, string>;
    body: any;
    constructor(body: any = null, init: any = undefined) {
      _wsAdd(_responseInstances, this);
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
  ops._.registerNonSerializable(function (v: any): boolean {
    return _wsHas(_responseInstances, v);
  });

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
});
