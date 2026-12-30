// WHATWG Encoding Standard & HTML forgiving base64 (`btoa`/`atob`, `TextEncoder`, `TextDecoder`).
// Backed by pure-Blood `@c_fn` primitives in `packages/web/src/web_encoding.blood`
// exposed via `ops` and shared primordials captured in `webidl.ts` (`ops._`).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _DOMException = W.DOMException;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _WeakSet = W.WeakSet;
  const _wsAdd = W.wsAdd;
  const _wsHas = W.wsHas;
  const _taByteLength = W.taByteLength;
  const _emptyU8 = W.emptyU8;

  const _defineGlobal = W.defineGlobal;
  const _setFnMeta = W.setFnMeta;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;
  const _toWebIDLDictionary = W.toWebIDLDictionary;
  const _isUint8Array = W.isUint8Array;
  const _isAllowSharedBufferSource = W.isAllowSharedBufferSource;
  const _snapshotAllowSharedBufferSource = W.snapshotAllowSharedBufferSource;
  const _encodeUtf16Le = W.encodeUtf16Le;
  const _bytesToAsciiString = W.bytesToAsciiString;
  const _decodeUtf8Bytes = W.decodeUtf8Bytes;

  const _opsBtoaUtf16 = ops.btoaUtf16;
  const _opsAtobUtf16 = ops.atobUtf16;
  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsTextEncodeIntoUtf16 = ops.textEncodeIntoUtf16;
  const _opsTextDecoderInit = ops.textDecoderInit;
  const _opsTextDecode = ops.textDecode;

  // ---- btoa / atob ----
  function btoa(data: any): string {
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'btoa': 1 argument required, but only 0 present.");
    }
    const str = _toWebIDLString(data);
    const u16 = _encodeUtf16Le(str);
    const out = _opsBtoaUtf16(u16);
    if (out === null) {
      throw new _DOMException(
        "The string to be encoded contains characters outside of the Latin1 range.",
        "InvalidCharacterError"
      );
    }
    return _bytesToAsciiString(out);
  }
  _setFnMeta(btoa, "btoa", 1);

  function atob(data: any): string {
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'atob': 1 argument required, but only 0 present.");
    }
    const str = _toWebIDLString(data);
    const u16 = _encodeUtf16Le(str);
    const utf8 = _opsAtobUtf16(u16);
    if (utf8 === null) {
      throw new _DOMException(
        "The string to be decoded is not correctly encoded.",
        "InvalidCharacterError"
      );
    }
    return _decodeUtf8Bytes(utf8);
  }
  _setFnMeta(atob, "atob", 1);

  _defineGlobal("btoa", btoa);
  _defineGlobal("atob", atob);

  // ---- TextEncoder ----
  const _encoderBrand = new _WeakSet();

  function TextEncoder(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'TextEncoder': Please use the 'new' operator.");
    }
    _wsAdd(_encoderBrand, this);
  }
  _defineWebInterface(TextEncoder, "TextEncoder", _ObjectProto);

  _defineWebGetter(TextEncoder.prototype, "encoding", function (this: any): string {
    if (!_wsHas(_encoderBrand, this)) {
      throw new _TypeError("Illegal invocation");
    }
    return "utf-8";
  });

  _defineWebMethod(
    TextEncoder.prototype,
    "encode",
    function (this: any): Uint8Array {
      if (!_wsHas(_encoderBrand, this)) {
        throw new _TypeError("Illegal invocation");
      }
      const s =
        arguments.length > 0 && arguments[0] !== undefined ? _toWebIDLString(arguments[0]) : "";
      if (s.length === 0) return new _Uint8Array(0);
      return _opsTextEncodeUtf16(_encodeUtf16Le(s));
    },
    0
  );

  _defineWebMethod(
    TextEncoder.prototype,
    "encodeInto",
    function (this: any, source: any, destination: any): { read: number; written: number } {
      if (!_wsHas(_encoderBrand, this)) {
        throw new _TypeError("Illegal invocation");
      }
      if (arguments.length < 2) {
        throw new _TypeError(
          "Failed to execute 'encodeInto' on 'TextEncoder': 2 arguments required, but only " +
            arguments.length +
            " present."
        );
      }
      const srcStr = _toWebIDLString(source);
      if (!_isUint8Array(destination)) {
        throw new _TypeError(
          "Failed to execute 'encodeInto' on 'TextEncoder': parameter 2 is not of type 'Uint8Array'."
        );
      }
      let dstLen = 0;
      try {
        dstLen = _taByteLength(destination);
      } catch (_e) {
        return { read: 0, written: 0 };
      }
      if (dstLen === 0 || srcStr.length === 0) {
        return { read: 0, written: 0 };
      }
      const res = _opsTextEncodeIntoUtf16(_encodeUtf16Le(srcStr), destination);
      return { read: res[0], written: res[1] };
    },
    2
  );

  // ---- TextDecoder ----
  const _decoderState = new _WeakMap();

  function TextDecoder(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'TextDecoder': Please use the 'new' operator.");
    }
    const label =
      arguments.length > 0 && arguments[0] !== undefined ? _toWebIDLString(arguments[0]) : "utf-8";
    const options = arguments.length > 1 ? _toWebIDLDictionary(arguments[1], "TextDecoder") : null;
    const fatal = !!(options && options.fatal);
    const ignoreBOM = !!(options && options.ignoreBOM);
    const state = new _Uint8Array(16);
    const canonical = _opsTextDecoderInit(label, fatal, ignoreBOM, state);
    if (canonical === null) {
      throw new _RangeError("The encoding label provided ('" + label + "') is invalid.");
    }
    _wmSet(_decoderState, this, {
      encoding: canonical,
      fatal,
      ignoreBOM,
      state,
    });
  }
  _defineWebInterface(TextDecoder, "TextDecoder", _ObjectProto);

  _defineWebGetter(TextDecoder.prototype, "encoding", function (this: any): string {
    const st = _wmGet(_decoderState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.encoding;
  });

  _defineWebGetter(TextDecoder.prototype, "fatal", function (this: any): boolean {
    const st = _wmGet(_decoderState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.fatal;
  });

  _defineWebGetter(TextDecoder.prototype, "ignoreBOM", function (this: any): boolean {
    const st = _wmGet(_decoderState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.ignoreBOM;
  });

  _defineWebMethod(
    TextDecoder.prototype,
    "decode",
    function (this: any): string {
      const st = _wmGet(_decoderState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      const hasInput = arguments.length > 0 && arguments[0] !== undefined;
      if (hasInput && !_isAllowSharedBufferSource(arguments[0])) {
        throw new _TypeError(
          "Failed to execute 'decode' on 'TextDecoder': parameter 1 is not of type 'ArrayBuffer or ArrayBufferView'."
        );
      }
      const opts = arguments.length > 1 ? _toWebIDLDictionary(arguments[1], "decode") : null;
      const stream = !!(opts && opts.stream);
      const bytes = hasInput ? _snapshotAllowSharedBufferSource(arguments[0]) : _emptyU8;
      const out = _opsTextDecode(st.state, bytes, stream);
      if (out === null) {
        throw new _TypeError("The encoded data was not valid for encoding " + st.encoding);
      }
      return out;
    },
    0
  );
});
