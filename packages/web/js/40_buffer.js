  const {
    _ObjectCreate, _strToLower, _TypeError, _NumberIsFinite, _RangeError,
    _MathTrunc, _NumberIsNaN, _Uint8Array, _u8Set, _ArrayBufferIsView,
    _ArrayIsArray, _u8Fill, _MathMin, _MathMax, _ObjectSetProto, _Number,
    _isU8, _isAB, _taLength, _taBuffer, _taByteOffset, _taByteLength, _taTag,
    _abByteLength, _dvBuffer, _dvByteOffset, _dvByteLength, _u8View,
  } = rt.I;
  const { strToUtf16, strToUtf8, utf8ToStr } = rt.bridge;
  const { makeWireWriter, webidl, callWeb } = rt;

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
    const n = _Number(v);
    if (_NumberIsNaN(n)) return defVal;
    if (n <= 0) return 0;
    if (n >= maxLen) return maxLen;
    return _MathTrunc(n);
  }

  function viewBytes(view) {
    const isTa = _taTag(view) !== undefined;
    const b = isTa ? _taBuffer(view) : _dvBuffer(view);
    const off = isTa ? _taByteOffset(view) : _dvByteOffset(view);
    const len = isTa ? _taByteLength(view) : _dvByteLength(view);
    return new _Uint8Array(b, off, len);
  }

  function bufFrom(value, encodingOrOffset, length) {
    if (typeof value === 'string') {
      const id = bufEncId(encodingOrOffset);
      const useUtf16 = (id === 4 || id === 5);
      const sb = useUtf16 ? strToUtf16(value) : strToUtf8(value);
      const w = makeWireWriter(1 + _taLength(sb));
      w.u8(useUtf16 ? 6 : id);
      w.bytes(sb);
      const data = callWeb(OP_BUF_DECODE, w.finish(), 'Buffer.from', 'Buffer.from decode failed');
      const b = new Buffer(_taLength(data));
      _u8Set(b, data);
      return b;
    }
    if (_isAB(value)) {
      const off = encodingOrOffset || 0;
      const len = length === undefined ? (_abByteLength(value) - off) : length;
      return new Buffer(value, off, len);
    }
    if (_ArrayBufferIsView(value)) {
      const src = viewBytes(value);
      const b = new Buffer(_taLength(src));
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

  function bufCompare(a, b) {
    if (!_isU8(a) || !_isU8(b)) {
      throw new _TypeError('The "buf1" and "buf2" arguments must be instances of Buffer or Uint8Array');
    }
    const la = _taLength(a);
    const lb = _taLength(b);
    const n = _MathMin(la, lb);
    for (let i = 0; i < n; i++) {
      if (a[i] !== b[i]) return a[i] < b[i] ? -1 : 1;
    }
    return la < lb ? -1 : (la > lb ? 1 : 0);
  }

  class Buffer extends _Uint8Array {
    static from(value, encodingOrOffset, length) {
      return bufFrom(value, encodingOrOffset, length);
    }
    static alloc(size, fill, encoding) {
      const n = checkBufSize(size);
      const b = new Buffer(n);
      if (fill !== undefined && n > 0) {
        if (typeof fill === 'number') {
          _u8Fill(b, fill & 0xff);
        } else if (_ArrayBufferIsView(fill)) {
          const f = viewBytes(fill);
          const fl = _taLength(f);
          if (fl > 0) { for (let i = 0; i < n; i++) b[i] = f[i % fl]; }
        } else {
          const f = bufFrom(webidl.DOMString(fill), encoding);
          const fl = _taLength(f);
          if (fl > 0) { for (let i = 0; i < n; i++) b[i] = f[i % fl]; }
        }
      }
      return b;
    }
    static allocUnsafe(size) { return new Buffer(checkBufSize(size)); }
    static isBuffer(obj) { return obj instanceof Buffer; }
    static byteLength(str, encoding) {
      if (_ArrayBufferIsView(str)) return _taTag(str) !== undefined ? _taByteLength(str) : _dvByteLength(str);
      if (_isAB(str)) return _abByteLength(str);
      return _taLength(bufFrom(webidl.DOMString(str), encoding));
    }
    static concat(list, totalLength) {
      if (!_ArrayIsArray(list)) {
        throw new _TypeError('The "list" argument must be an instance of Array');
      }
      let len;
      if (totalLength === undefined) {
        len = 0;
        for (let i = 0; i < list.length; i++) {
          if (!_isU8(list[i])) throw new _TypeError('list elements must be Uint8Array');
          len += _taLength(list[i]);
        }
      } else {
        len = totalLength;
      }
      len = checkBufSize(len);
      const out = new Buffer(len);
      let off = 0;
      for (let i = 0; i < list.length && off < len; i++) {
        const item = list[i];
        if (!_isU8(item)) throw new _TypeError('list elements must be Uint8Array');
        const take = _MathMin(_taLength(item), len - off);
        _u8Set(out, _u8View(item, 0, take), off);
        off += take;
      }
      return out;
    }
    static compare(a, b) {
      return bufCompare(a, b);
    }
    toString(encoding = 'utf8', start = 0, end = undefined) {
      if (!_isU8(this)) throw new _TypeError('Illegal invocation');
      const len = _taLength(this);
      const s = clampBufIdx(start, 0, len);
      const e = clampBufIdx(end, len, len);
      const id = bufEncId(encoding);
      if (e <= s) return '';
      const sub = _u8View(this, s, e);
      const w = makeWireWriter(1 + _taLength(sub));
      w.u8(id);
      w.bytes(sub);
      const data = callWeb(OP_BUF_ENCODE, w.finish(), 'Buffer.toString');
      return utf8ToStr(data);
    }
    equals(other) { return bufCompare(this, other) === 0; }
    compare(other) { return bufCompare(this, other); }
    subarray(start, end) {
      if (!_isU8(this)) throw new _TypeError('Illegal invocation');
      const len = _taLength(this);
      const sRaw = start === undefined ? 0 : _Number(start);
      const eRaw = end === undefined ? len : _Number(end);
      const sInt = _NumberIsNaN(sRaw) ? 0 : (_NumberIsFinite(sRaw) ? _MathTrunc(sRaw) : (sRaw < 0 ? -len : len));
      const eInt = _NumberIsNaN(eRaw) ? 0 : (_NumberIsFinite(eRaw) ? _MathTrunc(eRaw) : (eRaw < 0 ? -len : len));
      const s = sInt < 0 ? _MathMax(len + sInt, 0) : _MathMin(sInt, len);
      const e = eInt < 0 ? _MathMax(len + eInt, 0) : _MathMin(eInt, len);
      const v = _u8View(this, s, e > s ? e : s);
      _ObjectSetProto(v, Buffer.prototype);
      return v;
    }
    slice(start, end) { return this.subarray(start, end); }
  }

  const exp = _ObjectCreate(null);
  exp.Buffer = Buffer;
  return exp;
