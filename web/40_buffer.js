  // ---- Minimal Node Buffer (native Blood codecs) ----
  function bufEncId(enc) {
    const e = _strToLower(enc === undefined || enc === null ? 'utf8' : webidl.DOMString(enc));
    if (e === 'utf8' || e === 'utf-8') return 0;
    if (e === 'hex') return 1;
    if (e === 'base64') return 2;
    if (e === 'base64url') return 3;
    if (e === 'latin1' || e === 'binary') return 4;
    if (e === 'ascii') return 5;
    throw new _TypeError('Unknown encoding: ' + enc);
  }

  function checkBufSize(size) {
    if (typeof size !== 'number') {
      throw new _TypeError('The "size" argument must be of type number');
    }
    if (!_NumberIsFinite(size) || size < 0 || size > 0x7fffffff) {
      throw new _RangeError('The value of "size" is out of range');
    }
    return _MathTrunc(size);
  }

  function clampBufIdx(v, defVal, maxLen) {
    if (v === undefined) return defVal;
    const n = Number(v);
    if (_NumberIsNaN(n)) return defVal;
    if (n <= 0) return 0;
    if (n >= maxLen) return maxLen;
    return _MathTrunc(n);
  }

  class Buffer extends _Uint8Array {
    static from(value, encodingOrOffset, length) {
      if (typeof value === 'string') {
        const id = bufEncId(encodingOrOffset);
        const useUtf16 = (id === 4 || id === 5);
        const sb = useUtf16 ? strToUtf16(value) : strToUtf8(value);
        const w = makeWireWriter(1 + sb.length);
        w.u8(useUtf16 ? 6 : id);
        w.bytes(sb);
        const data = callWeb(OP_BUF_DECODE, w.finish(), 'Buffer.from', 'Buffer.from decode failed');
        const b = new Buffer(data.length);
        _u8Set(b, data);
        return b;
      }
      if (value instanceof _ArrayBuffer) {
        const off = encodingOrOffset || 0;
        const len = length === undefined ? (value.byteLength - off) : length;
        return new Buffer(value, off, len);
      }
      if (_ArrayBufferIsView(value)) {
        const src = new _Uint8Array(value.buffer, value.byteOffset, value.byteLength);
        const b = new Buffer(src.length);
        _u8Set(b, src);
        return b;
      }
      if (_ArrayIsArray(value) || (value && typeof value.length === 'number')) {
        const n = checkBufSize(value.length);
        const b = new Buffer(n);
        for (let i = 0; i < n; i++) b[i] = value[i] & 0xff;
        return b;
      }
      throw new _TypeError('The first argument must be a string, Buffer, ArrayBuffer, or Array');
    }
    static alloc(size, fill, encoding) {
      const n = checkBufSize(size);
      const b = new Buffer(n);
      if (fill !== undefined && n > 0) {
        if (typeof fill === 'number') {
          _u8Fill(b, fill & 0xff);
        } else if (_ArrayBufferIsView(fill)) {
          const f = new _Uint8Array(fill.buffer, fill.byteOffset, fill.byteLength);
          if (f.length > 0) { for (let i = 0; i < n; i++) b[i] = f[i % f.length]; }
        } else {
          const f = Buffer.from(webidl.DOMString(fill), encoding);
          if (f.length > 0) { for (let i = 0; i < n; i++) b[i] = f[i % f.length]; }
        }
      }
      return b;
    }
    static allocUnsafe(size) { return new Buffer(checkBufSize(size)); }
    static isBuffer(obj) { return obj instanceof Buffer; }
    static byteLength(str, encoding) {
      if (_ArrayBufferIsView(str)) return str.byteLength;
      if (str instanceof _ArrayBuffer) return str.byteLength;
      return Buffer.from(webidl.DOMString(str), encoding).byteLength;
    }
    static concat(list, totalLength) {
      if (!_ArrayIsArray(list)) {
        throw new _TypeError('The "list" argument must be an instance of Array');
      }
      let len;
      if (totalLength === undefined) {
        len = 0;
        for (let i = 0; i < list.length; i++) {
          if (!(list[i] instanceof _Uint8Array)) throw new _TypeError('list elements must be Uint8Array');
          len += list[i].length;
        }
      } else {
        len = totalLength;
      }
      len = checkBufSize(len);
      const out = new Buffer(len);
      let off = 0;
      for (let i = 0; i < list.length && off < len; i++) {
        const item = list[i];
        if (!(item instanceof _Uint8Array)) throw new _TypeError('list elements must be Uint8Array');
        const take = _MathMin(item.length, len - off);
        _u8Set(out, _u8Subarray(item, 0, take), off);
        off += take;
      }
      return out;
    }
    static compare(a, b) {
      if (!(a instanceof _Uint8Array) || !(b instanceof _Uint8Array)) {
        throw new _TypeError('The "buf1" and "buf2" arguments must be instances of Buffer or Uint8Array');
      }
      const n = _MathMin(a.length, b.length);
      for (let i = 0; i < n; i++) {
        if (a[i] !== b[i]) return a[i] < b[i] ? -1 : 1;
      }
      return a.length < b.length ? -1 : (a.length > b.length ? 1 : 0);
    }
    toString(encoding = 'utf8', start = 0, end = this.length) {
      if (!(this instanceof _Uint8Array)) throw new _TypeError('Illegal invocation');
      const s = clampBufIdx(start, 0, this.length);
      const e = clampBufIdx(end, this.length, this.length);
      const id = bufEncId(encoding);
      if (e <= s) return '';
      const sub = _u8Subarray(this, s, e);
      const w = makeWireWriter(1 + sub.length);
      w.u8(id);
      w.bytes(sub);
      const data = callWeb(OP_BUF_ENCODE, w.finish(), 'Buffer.toString');
      return utf8ToStr(data);
    }
    equals(other) { return Buffer.compare(this, other) === 0; }
    compare(other) { return Buffer.compare(this, other); }
    subarray(start, end) {
      const v = super.subarray(start, end);
      _ObjectSetProto(v, Buffer.prototype);
      return v;
    }
    slice(start, end) { return this.subarray(start, end); }
  }
  globalThis.Buffer = Buffer;
