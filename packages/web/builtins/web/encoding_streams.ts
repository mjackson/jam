// WHATWG Encoding Standard Streams (`TextEncoderStream`, `TextDecoderStream`).
// Pure precompiled TypeScript built over `TransformStream`, captured primordials (`ops._`),
// and existing pure-Blood `ops.textEncodeUtf16`, `ops.textDecoderInit`, and `ops.textDecode`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strFromCharCode = W.strFromCharCode;
  const _strSlice = W.strSlice;
  const _defineProperty = W.defineProperty;

  W.ensureLoaded("web/streams");
  const _TransformStream = W.TransformStream;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _toWebIDLString = W.toWebIDLString;
  const _toWebIDLDictionary = W.toWebIDLDictionary;
  const _isAllowSharedBufferSource = W.isAllowSharedBufferSource;
  const _snapshotAllowSharedBufferSource = W.snapshotAllowSharedBufferSource;
  const _encodeUtf16Le = W.encodeUtf16Le;

  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsTextDecoderInit = ops.textDecoderInit;
  const _opsTextDecode = ops.textDecode;

  // ---- TextEncoderStream ----
  const _tesState = new _WeakMap();

  function TextEncoderStream(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'TextEncoderStream': Please use the 'new' operator.");
    }
    let pendingHigh = "";
    const ts = new _TransformStream({
      transform(chunk: any, controller: any): void {
        let s = _toWebIDLString(chunk);
        if (pendingHigh.length > 0) {
          s = pendingHigh + s;
          pendingHigh = "";
        }
        if (s.length === 0) return;
        const lastCu = _strCharCodeAt(s, s.length - 1);
        if (lastCu >= 0xd800 && lastCu <= 0xdbff) {
          pendingHigh = _strFromCharCode(lastCu);
          s = _strSlice(s, 0, s.length - 1);
        }
        if (s.length > 0) {
          const encoded = _opsTextEncodeUtf16(_encodeUtf16Le(s));
          if (encoded.length > 0) {
            controller.enqueue(encoded);
          }
        }
      },
      flush(controller: any): void {
        if (pendingHigh.length > 0) {
          pendingHigh = "";
          controller.enqueue(new _Uint8Array([0xef, 0xbf, 0xbd]));
        }
      },
    });
    _wmSet(_tesState, this, {
      encoding: "utf-8",
      readable: ts.readable,
      writable: ts.writable,
    });
  }
  _defineWebInterface(TextEncoderStream, "TextEncoderStream", _ObjectProto);
  _defineProperty(TextEncoderStream, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });
  _defineWebGetter(TextEncoderStream.prototype, "encoding", function (this: any): string {
    const st = _wmGet(_tesState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.encoding;
  });
  _defineWebGetter(TextEncoderStream.prototype, "readable", function (this: any): any {
    const st = _wmGet(_tesState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.readable;
  });
  _defineWebGetter(TextEncoderStream.prototype, "writable", function (this: any): any {
    const st = _wmGet(_tesState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.writable;
  });

  // ---- TextDecoderStream ----
  const _tdsState = new _WeakMap();

  function TextDecoderStream(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'TextDecoderStream': Please use the 'new' operator.");
    }
    const label =
      arguments.length > 0 && arguments[0] !== undefined ? _toWebIDLString(arguments[0]) : "utf-8";
    const options =
      arguments.length > 1 ? _toWebIDLDictionary(arguments[1], "TextDecoderStream") : null;
    const fatal = !!(options && options.fatal);
    const ignoreBOM = !!(options && options.ignoreBOM);
    const stateBuf = new _Uint8Array(16);
    const canonical = _opsTextDecoderInit(label, fatal, ignoreBOM, stateBuf);
    if (canonical === null) {
      throw new _RangeError(
        "Failed to construct 'TextDecoderStream': The encoding label provided ('" +
          label +
          "') is invalid."
      );
    }

    const ts = new _TransformStream({
      transform(chunk: any, controller: any): void {
        if (!_isAllowSharedBufferSource(chunk)) {
          throw new _TypeError(
            "Failed to decode chunk: The provided value is not of type '(ArrayBuffer or ArrayBufferView)'."
          );
        }
        const bytes = _snapshotAllowSharedBufferSource(chunk);
        const out = _opsTextDecode(stateBuf, bytes, true);
        if (out === null) {
          throw new _TypeError("The encoded data was not valid for encoding " + canonical);
        }
        if (out.length > 0) {
          controller.enqueue(out);
        }
      },
      flush(controller: any): void {
        const out = _opsTextDecode(stateBuf, new _Uint8Array(0), false);
        if (out === null) {
          throw new _TypeError("The encoded data was not valid for encoding " + canonical);
        }
        if (out.length > 0) {
          controller.enqueue(out);
        }
      },
    });
    _wmSet(_tdsState, this, {
      encoding: canonical,
      fatal,
      ignoreBOM,
      readable: ts.readable,
      writable: ts.writable,
    });
  }
  _defineWebInterface(TextDecoderStream, "TextDecoderStream", _ObjectProto);
  _defineProperty(TextDecoderStream, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });
  _defineWebGetter(TextDecoderStream.prototype, "encoding", function (this: any): string {
    const st = _wmGet(_tdsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.encoding;
  });
  _defineWebGetter(TextDecoderStream.prototype, "fatal", function (this: any): boolean {
    const st = _wmGet(_tdsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.fatal;
  });
  _defineWebGetter(TextDecoderStream.prototype, "ignoreBOM", function (this: any): boolean {
    const st = _wmGet(_tdsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.ignoreBOM;
  });
  _defineWebGetter(TextDecoderStream.prototype, "readable", function (this: any): any {
    const st = _wmGet(_tdsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.readable;
  });
  _defineWebGetter(TextDecoderStream.prototype, "writable", function (this: any): any {
    const st = _wmGet(_tdsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.writable;
  });

  W.TextEncoderStream = TextEncoderStream;
  W.TextDecoderStream = TextDecoderStream;
  W.registerNonSerializable(function (v: any): boolean {
    return _wmGet(_tesState, v) !== undefined || _wmGet(_tdsState, v) !== undefined;
  });
});
