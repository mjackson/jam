// WHATWG Compression Streams Standard: `CompressionStream` and `DecompressionStream`.
// Supports `deflate-raw`, `deflate` (zlib), and `gzip` via pure-Blood `ops.compressDispatch`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _toWebIDLString = W.toWebIDLString;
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
  const _TransformStream = W.g.TransformStream;
  const _opsCompressDispatch = ops.compressDispatch;

  function parseFormat(v: any): number {
    const s = _toWebIDLString(v);
    if (s === "deflate-raw") return 0;
    if (s === "deflate") return 1;
    if (s === "gzip") return 2;
    throw new _TypeError("Unsupported compression format: " + s);
  }

  function extractChunk(chunk: any): Uint8Array {
    if (_isArrayBuffer(chunk)) {
      if (_isDetachedArrayBuffer(chunk)) throw new _TypeError("ArrayBuffer is detached.");
      return new _Uint8Array(chunk);
    }
    if (_isSharedArrayBuffer(chunk)) {
      throw new _TypeError("SharedArrayBuffer is not supported.");
    }
    if (_isTypedArray(chunk)) {
      const b = _taBuffer(chunk);
      if (_isSharedArrayBuffer(b)) throw new _TypeError("SharedArrayBuffer view is not supported.");
      if (_isArrayBuffer(b) && _isDetachedArrayBuffer(b)) throw new _TypeError("ArrayBuffer is detached.");
      return new _Uint8Array(b, _taByteOffset(chunk), _taByteLength(chunk));
    }
    if (_isDataView(chunk)) {
      const b = _dvBuffer(chunk);
      if (_isSharedArrayBuffer(b)) throw new _TypeError("SharedArrayBuffer view is not supported.");
      if (_isArrayBuffer(b) && _isDetachedArrayBuffer(b)) throw new _TypeError("ArrayBuffer is detached.");
      return new _Uint8Array(b, _dvByteOffset(chunk), _dvByteLength(chunk));
    }
    throw new _TypeError("Chunk must be a BufferSource.");
  }

  function runStep(op: number, state: Uint8Array, chunk: Uint8Array, controller: any): Uint8Array {
    const slen = state.byteLength;
    const req = new _Uint8Array(4 + slen + chunk.byteLength);
    req[0] = slen & 0xff;
    req[1] = (slen >>> 8) & 0xff;
    req[2] = (slen >>> 16) & 0xff;
    req[3] = (slen >>> 24) & 0xff;
    if (slen > 0) _taSet(_taSubarray(req, 4, 4 + slen), state);
    if (chunk.byteLength > 0) _taSet(_taSubarray(req, 4 + slen, 4 + slen + chunk.byteLength), chunk);
    const res = _opsCompressDispatch(op, req);
    if (typeof res === "number" || !res || res.byteLength < 5) {
      throw new _TypeError("Compression stream error.");
    }
    const trailing = res[0];
    const olen = (res[1] | (res[2] << 8) | (res[3] << 16) | (res[4] << 24)) >>> 0;
    if (5 + olen > res.byteLength) {
      throw new _TypeError("Malformed compression response.");
    }
    if (olen > 0) {
      const out = new _Uint8Array(olen);
      _taSet(out, _taSubarray(res, 5, 5 + olen));
      controller.enqueue(out);
    }
    if (trailing !== 0) {
      throw new _TypeError("Unexpected extra input after end of compressed stream.");
    }
    const nextStateLen = res.byteLength - (5 + olen);
    const nextState = new _Uint8Array(nextStateLen);
    if (nextStateLen > 0) {
      _taSet(nextState, _taSubarray(res, 5 + olen, res.byteLength));
    }
    return nextState;
  }

  const _csState = new _WeakMap();
  const _dsState = new _WeakMap();
  const _emptyU8 = new _Uint8Array(0);

  function initStream(self: any, map: any, fmt: number, isDecomp: boolean): void {
    const baseOp = fmt | (isDecomp ? 4 : 0);
    let state: Uint8Array | null = _emptyU8;
    const ts = new _TransformStream({
      transform(chunk: any, controller: any): void {
        if (state === null) throw new _TypeError("Stream is closed.");
        const bytes = extractChunk(chunk);
        try {
          state = runStep(baseOp, state, bytes, controller);
        } catch (e) {
          state = null;
          throw e;
        }
      },
      flush(controller: any): void {
        if (state === null) return;
        const st = state;
        state = null;
        runStep(baseOp | 8, st, _emptyU8, controller);
      },
    });
    _wmSet(map, self, ts);
  }

  function CompressionStream(this: any, format: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const fmt = parseFormat(format);
    initStream(this, _csState, fmt, false);
  }
  _defineWebInterface(CompressionStream, "CompressionStream", _ObjectProto);
  _defineProperty(CompressionStream, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(CompressionStream.prototype, "readable", function (this: any): any {
    const ts = _wmGet(_csState, this);
    if (!ts) throw new _TypeError("Illegal invocation");
    return ts.readable;
  });
  _defineWebGetter(CompressionStream.prototype, "writable", function (this: any): any {
    const ts = _wmGet(_csState, this);
    if (!ts) throw new _TypeError("Illegal invocation");
    return ts.writable;
  });

  function DecompressionStream(this: any, format: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const fmt = parseFormat(format);
    initStream(this, _dsState, fmt, true);
  }
  _defineWebInterface(DecompressionStream, "DecompressionStream", _ObjectProto);
  _defineProperty(DecompressionStream, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(DecompressionStream.prototype, "readable", function (this: any): any {
    const ts = _wmGet(_dsState, this);
    if (!ts) throw new _TypeError("Illegal invocation");
    return ts.readable;
  });
  _defineWebGetter(DecompressionStream.prototype, "writable", function (this: any): any {
    const ts = _wmGet(_dsState, this);
    if (!ts) throw new _TypeError("Illegal invocation");
    return ts.writable;
  });

  W.defineGlobal("CompressionStream", CompressionStream);
  W.defineGlobal("DecompressionStream", DecompressionStream);
});
