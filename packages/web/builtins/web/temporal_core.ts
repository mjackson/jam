// TC39 Temporal core: Temporal namespace, Now, Instant, Duration, Date.prototype.toTemporalInstant.
// Exposes internal hooks on private `ops._` as `W.TemporalInternal` (never on globalThis).
// Delegates parsing, formatting, I128 rounding, and TZ lookups to pure-Blood ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _Object = W.Object;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _Number = W.Number;
  const _String = W.String;
  const _Boolean = W.Boolean;
  const _BigInt = W.BigInt;
  const _Date = W.Date;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _Symbol = W.Symbol;
  const _symToStringTag = W.symToStringTag;
  const _symToPrimitive = _Symbol.toPrimitive;
  const _isFinite = W.isFinite;
  const _isNaN = W.isNaN;
  const _mathTrunc = W.mathTrunc;
  const _mathFloor = W.mathFloor;
  const _objectCreate = W.objectCreate;
  const _defineProperty = W.defineProperty;
  const _setFnMeta = W.setFnMeta;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _wmHas = W.wmHas;
  const _arrPush = W.arrPush;
  const _call = W.call;
  const _reflectApply = W.reflectApply;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _taSet = W.taSet;
  const _taByteLength = W.taByteLength;
  const _dateGetTime = W.dateGetTime;
  const _encodeUtf16Le = W.encodeUtf16Le;
  const _decodeUtf8Slice = W.decodeUtf8Slice;
  const _decodeUtf8Bytes = W.decodeUtf8Bytes;
  const _registerNonSerializable = W.registerNonSerializable;
  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsClockWallMs = ops.clockWallMs;
  const _opsTzDispatch = ops.tzDispatch;
  const _opsTemporalDispatch = ops.temporalDispatch;

  // BigInt constants (captured via primordial BigInt)
  const _bi0 = _BigInt(0);
  const _bi1 = _BigInt(1);
  const _bi8 = _BigInt(8);
  const _bi255 = _BigInt(255);
  const _bi63m = _bi1 << _BigInt(63);
  const _bi64m = _bi1 << _BigInt(64);
  const _bi127m = _bi1 << _BigInt(127);
  const _bi128m = _bi1 << _BigInt(128);
  const _biUsNs = _BigInt(1000);
  const _biMsNs = _BigInt(1000000);
  const _biSNs = _BigInt(1000000000);
  const _biMinNs = _BigInt("60000000000");
  const _biHrNs = _BigInt("3600000000000");
  const _biDayNs = _BigInt("86400000000000");
  const _MAX_EPOCH_NS = _BigInt("8640000000000000000000");
  const _MIN_EPOCH_NS = -_MAX_EPOCH_NS;
  const _MAX_DUR_INT = 4294967295; // 2^32 - 1
  const _MAX_DUR_TIME_NS = _BigInt("9007199254740992000000000"); // 2^53 * 1e9

  // Blood op codes
  const TZ_OP_LOOKUP = 1;
  const TZ_OP_CANONICAL_NAME = 3;
  const TZ_OP_PARSE_OFFSET = 5;
  const TZ_OP_OFFSET_AT = 6;

  const T_OP_I128_ROUND = 5;
  const T_OP_EPOCH_DAYS_TO_ISO = 11;
  const T_OP_PARSE_ISO = 20;
  const T_OP_FORMAT_ISO = 21;
  const T_OP_PARSE_DURATION = 22;
  const T_OP_FORMAT_DURATION = 23;

  const KIND_INSTANT = 1;
  const OFFSET_Z = 1;
  const OFFSET_NUMERIC = 2;

  // Unit indices matching Blood TEMPORAL_UNIT_*
  const UNIT_NAMES: string[] = [
    "year", "month", "week", "day", "hour",
    "minute", "second", "millisecond", "microsecond", "nanosecond",
  ];
  const UNIT_NS: any[] = [
    null, null, null, _biDayNs, _biHrNs,
    _biMinNs, _biSNs, _biMsNs, _biUsNs, _bi1,
  ];
  const UNIT_MAX_INC: number[] = [
    0, 0, 0, 0, 24, 60, 60, 1000, 1000, 1000,
  ];
  const UNIT_INDEX: any = _objectCreate(null);
  for (let i = 0; i < 10; i++) {
    UNIT_INDEX[UNIT_NAMES[i]] = i;
    UNIT_INDEX[UNIT_NAMES[i] + "s"] = i;
  }

  const ROUNDING_MODES: any = _objectCreate(null);
  const RM_LIST: string[] = [
    "ceil", "floor", "expand", "trunc",
    "halfCeil", "halfFloor", "halfExpand", "halfTrunc", "halfEven",
  ];
  for (let i = 0; i < 9; i++) ROUNDING_MODES[RM_LIST[i]] = i;

  const DISAMBIG_MODES: any = _objectCreate(null);
  DISAMBIG_MODES.compatible = 0;
  DISAMBIG_MODES.earlier = 1;
  DISAMBIG_MODES.later = 2;
  DISAMBIG_MODES.reject = 3;

  const OVERFLOW_MODES: any = _objectCreate(null);
  OVERFLOW_MODES.constrain = 0;
  OVERFLOW_MODES.reject = 1;

  const OFFSET_MODES: any = _objectCreate(null);
  OFFSET_MODES.prefer = 0;
  OFFSET_MODES.use = 1;
  OFFSET_MODES.ignore = 2;
  OFFSET_MODES.reject = 3;

  // ---- Descriptor helpers (non-enumerable, non-constructible ES built-ins) ----

  function defineData(obj: any, name: string, val: any): void {
    _defineProperty(obj, name, {
      value: val,
      writable: true,
      enumerable: false,
      configurable: true,
    });
  }

  function defineTag(obj: any, tag: string): void {
    _defineProperty(obj, _symToStringTag, {
      value: tag,
      writable: false,
      enumerable: false,
      configurable: true,
    });
  }

  function defineMethod(obj: any, name: string, fn: any, len: number): void {
    const wrapped = {
      m(this: any): any {
        return _reflectApply(fn, this, arguments);
      },
    }.m;
    _setFnMeta(wrapped, name, len);
    defineData(obj, name, wrapped);
  }

  function defineGetter(proto: any, name: string, fn: any): void {
    const wrapped = {
      g(this: any): any {
        return _call(fn, this);
      },
    }.g;
    _setFnMeta(wrapped, "get " + name, 0);
    _defineProperty(proto, name, {
      get: wrapped,
      set: undefined,
      enumerable: false,
      configurable: true,
    });
  }

  function defineCtor(parent: any, ctor: any, name: string, len: number): void {
    const proto = ctor.prototype;
    _defineProperty(ctor, "prototype", {
      value: proto,
      writable: false,
      enumerable: false,
      configurable: false,
    });
    defineData(proto, "constructor", ctor);
    defineTag(proto, "Temporal." + name);
    _setFnMeta(ctor, name, len);
    defineData(parent, name, ctor);
  }

  function createFromCtor(nt: any, defaultProto: any): any {
    const p = nt.prototype;
    return _objectCreate(p !== null && (typeof p === "object" || typeof p === "function") ? p : defaultProto);
  }

  // ---- Binary LE codec & Blood dispatch ----

  function encodeUtf8(s: string): Uint8Array {
    return _opsTextEncodeUtf16(_encodeUtf16Le(s));
  }

  function packI128(v: bigint, buf: Uint8Array, off: number): void {
    if (v < -_bi127m || v >= _bi127m) {
      throw new _RangeError("I128 value out of range");
    }
    let u = v < _bi0 ? v + _bi128m : v;
    for (let i = 0; i < 16; i++) {
      buf[off + i] = _Number(u & _bi255);
      u >>= _bi8;
    }
  }

  function unpackI128(buf: Uint8Array, off: number): bigint {
    let u = _bi0;
    for (let i = 15; i >= 0; i--) u = (u << _bi8) | _BigInt(buf[off + i]);
    return u >= _bi127m ? u - _bi128m : u;
  }

  function packI64(v: number | bigint, buf: Uint8Array, off: number): void {
    const bi = typeof v === "bigint" ? v : _BigInt(v === 0 ? 0 : v);
    let u = bi < _bi0 ? bi + _bi64m : bi;
    for (let i = 0; i < 8; i++) {
      buf[off + i] = _Number(u & _bi255);
      u >>= _bi8;
    }
  }

  function unpackI64Big(buf: Uint8Array, off: number): bigint {
    let u = _bi0;
    for (let i = 7; i >= 0; i--) u = (u << _bi8) | _BigInt(buf[off + i]);
    return u >= _bi63m ? u - _bi64m : u;
  }

  function unpackI64(buf: Uint8Array, off: number): number {
    return _Number(unpackI64Big(buf, off));
  }

  function packU32(v: number, buf: Uint8Array, off: number): void {
    const u = v >>> 0;
    buf[off] = u & 0xff;
    buf[off + 1] = (u >>> 8) & 0xff;
    buf[off + 2] = (u >>> 16) & 0xff;
    buf[off + 3] = (u >>> 24) & 0xff;
  }

  function unpackU32(buf: Uint8Array, off: number): number {
    return (buf[off] | (buf[off + 1] << 8) | (buf[off + 2] << 16) | (buf[off + 3] << 24)) >>> 0;
  }

  function packStrBytes(bytes: Uint8Array, buf: Uint8Array, off: number): number {
    const len = _taByteLength(bytes);
    packU32(len, buf, off);
    if (len > 0) _taSet(buf, bytes, off + 4);
    return off + 4 + len;
  }

  function unpackStr(buf: Uint8Array, off: number): any {
    const len = unpackU32(buf, off);
    return { s: len > 0 ? _decodeUtf8Slice(buf, off + 4, off + 4 + len) : "", next: off + 4 + len };
  }

  function checkDispatch(res: any, label: string): Uint8Array {
    if (typeof res === "number") {
      if (res === -3) throw new _TypeError(label);
      throw new _RangeError(label);
    }
    return res;
  }

  function tzCall(op: number, req: Uint8Array): Uint8Array {
    return checkDispatch(_opsTzDispatch(op, req), "Invalid time zone");
  }

  function temporalCall(op: number, req: Uint8Array): Uint8Array {
    return checkDispatch(_opsTemporalDispatch(op, req), "Invalid Temporal value");
  }

  // ---- Time zone helpers (normalizing -00:00 per TC39 Temporal) ----

  function isNegZeroOffset(s: string): boolean {
    const n = s.length;
    if (n < 3 || _strCharCodeAt(s, 0) !== 45) return false; // '-'
    for (let i = 1; i < n; i++) {
      const c = _strCharCodeAt(s, i);
      if (c === 48 || c === 58 || c === 46 || c === 44) continue; // '0' ':' '.' ','
      return false;
    }
    return true;
  }

  function normalizeOffsetZero(s: string): string {
    return isNegZeroOffset(s) ? "+" + _strSlice(s, 1) : s;
  }

  function parseOffsetString(s: string): number {
    const norm = normalizeOffsetZero(s);
    const res = tzCall(TZ_OP_PARSE_OFFSET, encodeUtf8(norm));
    return unpackI64(res, 0);
  }

  function pad2(n: number): string {
    return n < 10 ? "0" + n : "" + n;
  }

  function formatOffsetNs(ns: number): string {
    const neg = ns < 0;
    const rem = neg ? -ns : ns;
    const totalS = _mathTrunc(rem / 1000000000);
    const hh = _mathTrunc(totalS / 3600);
    const mm = _mathTrunc((totalS % 3600) / 60);
    return (neg ? "-" : "+") + pad2(hh) + ":" + pad2(mm);
  }

  function isStrictOffsetTzId(s: string): boolean {
    const n = s.length;
    if (n !== 3 && n !== 5 && n !== 6) return false;
    const c0 = _strCharCodeAt(s, 0);
    if (c0 !== 43 && c0 !== 45) return false;
    const d1 = _strCharCodeAt(s, 1);
    const d2 = _strCharCodeAt(s, 2);
    if (d1 < 48 || d1 > 57 || d2 < 48 || d2 > 57) return false;
    const hh = (d1 - 48) * 10 + (d2 - 48);
    if (hh > 23) return false;
    if (n === 3) return true;
    let p = 3;
    if (n === 6) {
      if (_strCharCodeAt(s, 3) !== 58) return false;
      p = 4;
    }
    const m1 = _strCharCodeAt(s, p);
    const m2 = _strCharCodeAt(s, p + 1);
    if (m1 < 48 || m1 > 57 || m2 < 48 || m2 > 57) return false;
    return (m1 - 48) * 10 + (m2 - 48) <= 59;
  }

  function canonicalizeTimeZoneId(raw: string): string {
    const c0 = raw.length > 0 ? _strCharCodeAt(raw, 0) : 0;
    if (c0 === 43 || c0 === 45) {
      if (!isStrictOffsetTzId(raw)) throw new _RangeError("Invalid time zone offset: " + raw);
      const ns = parseOffsetString(raw);
      return formatOffsetNs(ns);
    }
    const res = tzCall(TZ_OP_LOOKUP, encodeUtf8(raw));
    const idxBuf = new _Uint8Array(4);
    for (let i = 0; i < 4; i++) idxBuf[i] = res[4 + i]; // canonical_idx
    return _decodeUtf8Bytes(tzCall(TZ_OP_CANONICAL_NAME, idxBuf));
  }

  function offsetAtEpochSec(tzId: string, epochSec: bigint): number {
    const c0 = tzId.length > 0 ? _strCharCodeAt(tzId, 0) : 0;
    if (c0 === 43 || c0 === 45) {
      return parseOffsetString(tzId);
    }
    const lk = tzCall(TZ_OP_LOOKUP, encodeUtf8(tzId));
    const req = new _Uint8Array(12);
    for (let i = 0; i < 4; i++) req[i] = lk[i];
    packI64(epochSec, req, 4);
    const res = tzCall(TZ_OP_OFFSET_AT, req);
    const utoffS = (res[0] | (res[1] << 8) | (res[2] << 16) | (res[3] << 24)) | 0;
    return utoffS * 1000000000;
  }

  // ---- Coercion & option helpers ----

  function toIntegerWithTruncation(v: any): number {
    if (typeof v === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    const n = _Number(v);
    if (!_isFinite(n)) throw new _RangeError("Number must be finite");
    const t = _mathTrunc(n);
    return t === 0 ? 0 : t;
  }

  function toIntegerIfIntegral(v: any): number {
    if (typeof v === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    const n = _Number(v);
    if (!_isFinite(n)) throw new _RangeError("Number must be finite");
    if (_mathTrunc(n) !== n) throw new _RangeError("Number must be an integer");
    return n === 0 ? 0 : n;
  }

  function toBigInt(v: any): bigint {
    if (typeof v === "bigint") return v;
    if (typeof v === "number" || typeof v === "symbol" || v === undefined || v === null) {
      throw new _TypeError("Cannot convert value to BigInt");
    }
    return _BigInt(v);
  }

  function toStringStrict(v: any): string {
    if (typeof v === "symbol") throw new _TypeError("Cannot convert a Symbol value to a string");
    return _String(v);
  }

  function getOptionsObject(opts: any): any {
    if (opts === undefined) return _objectCreate(null);
    if (opts === null || (typeof opts !== "object" && typeof opts !== "function")) {
      throw new _TypeError("Options must be an object");
    }
    return opts;
  }

  function getOption(opts: any, name: string, type: string, values: any, defVal: any): any {
    const val = opts[name];
    if (val === undefined) return defVal;
    if (type === "boolean") return _Boolean(val);
    const s = toStringStrict(val);
    if (values !== null && values[s] === undefined) {
      throw new _RangeError("Invalid value for " + name + ": " + s);
    }
    return s;
  }

  function getTemporalUnit(
    opts: any,
    name: string,
    group: string,
    defVal: any,
    extra: any,
  ): any {
    const raw = opts[name];
    if (raw === undefined) {
      if (defVal === "REQUIRED") throw new _RangeError(name + " is required");
      return defVal;
    }
    const s = toStringStrict(raw);
    if (extra && extra === s) return s;
    const idx = UNIT_INDEX[s];
    if (idx === undefined) throw new _RangeError("Invalid unit: " + s);
    if (group === "date" && idx > 3) throw new _RangeError("Invalid date unit: " + s);
    if (group === "time" && idx < 4) throw new _RangeError("Invalid time unit: " + s);
    return UNIT_NAMES[idx];
  }

  function getRoundingMode(opts: any, defVal: string): number {
    const s = getOption(opts, "roundingMode", "string", ROUNDING_MODES, defVal);
    return ROUNDING_MODES[s];
  }

  function negateRoundingMode(mode: number): number {
    if (mode === 0) return 1; // ceil -> floor
    if (mode === 1) return 0; // floor -> ceil
    if (mode === 4) return 5; // halfCeil -> halfFloor
    if (mode === 5) return 4; // halfFloor -> halfCeil
    return mode;
  }

  function getRoundingIncrement(opts: any): number {
    const val = opts.roundingIncrement;
    if (val === undefined) return 1;
    if (typeof val === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    const n = _Number(val);
    if (!_isFinite(n)) throw new _RangeError("Invalid roundingIncrement");
    const inc = _mathTrunc(n);
    if (inc < 1 || inc > 1000000000) throw new _RangeError("roundingIncrement out of range");
    return inc;
  }

  function validateRoundingIncrement(inc: number, dividend: number, inclusive: boolean): void {
    const max = inclusive ? dividend : dividend - 1;
    if (inc > max || dividend % inc !== 0) {
      throw new _RangeError("Invalid roundingIncrement: " + inc);
    }
  }

  function getOverflow(opts: any): number {
    return OVERFLOW_MODES[getOption(opts, "overflow", "string", OVERFLOW_MODES, "constrain")];
  }

  function getDisambiguation(opts: any): number {
    return DISAMBIG_MODES[getOption(opts, "disambiguation", "string", DISAMBIG_MODES, "compatible")];
  }

  function getOffsetOption(opts: any, defVal: string): string {
    return getOption(opts, "offset", "string", OFFSET_MODES, defVal);
  }

  function getFractionalSecondDigits(opts: any): number {
    const v = opts.fractionalSecondDigits;
    if (v === undefined) return -1;
    if (typeof v !== "number") {
      if (toStringStrict(v) === "auto") return -1;
      throw new _RangeError("Invalid fractionalSecondDigits");
    }
    if (!_isFinite(v)) {
      throw new _RangeError("fractionalSecondDigits out of range");
    }
    const f = _mathFloor(v);
    if (f < 0 || f > 9) {
      throw new _RangeError("fractionalSecondDigits out of range");
    }
    return f;
  }

  function toSecondsStringPrecision(smallestUnit: any, fsd: number): any {
    if (smallestUnit === "minute") {
      return { precision: -2, unit: "minute", increment: 1 };
    }
    if (smallestUnit === "second") {
      return { precision: 0, unit: "second", increment: 1 };
    }
    if (smallestUnit === "millisecond") {
      return { precision: 3, unit: "millisecond", increment: 1 };
    }
    if (smallestUnit === "microsecond") {
      return { precision: 6, unit: "microsecond", increment: 1 };
    }
    if (smallestUnit === "nanosecond") {
      return { precision: 9, unit: "nanosecond", increment: 1 };
    }
    if (fsd === -1) return { precision: -1, unit: "nanosecond", increment: 1 };
    if (fsd === 0) return { precision: 0, unit: "second", increment: 1 };
    if (fsd <= 3) return { precision: fsd, unit: "millisecond", increment: 10 ** (3 - fsd) };
    if (fsd <= 6) return { precision: fsd, unit: "microsecond", increment: 10 ** (6 - fsd) };
    return { precision: fsd, unit: "nanosecond", increment: 10 ** (9 - fsd) };
  }

  function roundI128(v: bigint, incNs: bigint, mode: number): bigint {
    if (incNs === _bi1) return v;
    if (incNs >= _bi64m) {
      const q = v / incNs;
      const r = v % incNs;
      if (r === _bi0) return v;
      const neg = r < _bi0;
      const absR = neg ? -r : r;
      const compl = incNs - absR;
      const cmpHalf = absR < compl ? -1 : absR > compl ? 1 : 0;
      const qOdd = (q & _bi1) !== _bi0;
      let away = false;
      if (mode === 0) away = !neg;
      else if (mode === 1) away = neg;
      else if (mode === 2) away = true;
      else if (mode === 3) away = false;
      else if (mode === 4) away = cmpHalf > 0 || (cmpHalf === 0 && !neg);
      else if (mode === 5) away = cmpHalf > 0 || (cmpHalf === 0 && neg);
      else if (mode === 6) away = cmpHalf >= 0;
      else if (mode === 7) away = cmpHalf > 0;
      else if (mode === 8) away = cmpHalf > 0 || (cmpHalf === 0 && qOdd);
      return (away ? (neg ? q - _bi1 : q + _bi1) : q) * incNs;
    }
    const req = new _Uint8Array(28);
    packI128(v, req, 0);
    packI64(incNs, req, 16);
    packU32(mode, req, 24);
    const res = temporalCall(T_OP_I128_ROUND, req);
    return unpackI128(res, 0);
  }

  // TC39 RoundNumberToIncrementAsIfPositive: for Instants, trunc->floor and expand->ceil.
  function roundI128AsIfPositive(v: bigint, incNs: bigint, mode: number): bigint {
    let m = mode;
    if (m === 2) m = 0;      // expand -> ceil
    else if (m === 3) m = 1; // trunc -> floor
    else if (m === 6) m = 4; // halfExpand -> halfCeil
    else if (m === 7) m = 5; // halfTrunc -> halfFloor
    return roundI128(v, incNs, m);
  }

  // Exact IEEE-754 round-to-nearest-even quotient num / den for BigInt numerator & denominator.
  function exactDivToNumber(num: bigint, den: bigint): number {
    if (num === _bi0) return 0;
    const neg = num < _bi0;
    const a = neg ? -num : num;
    const q = a / den;
    const r = a % den;
    if (r === _bi0) return neg ? -_Number(q) : _Number(q);
    let tmp = a;
    let aBits = 0;
    while (tmp > _bi0) { tmp >>= _bi1; aBits++; }
    let dBits = 0;
    tmp = den;
    while (tmp > _bi0) { tmp >>= _bi1; dBits++; }
    // Target 54 significant bits of quotient (53 IEEE-754 bits + 1 guard bit).
    const shift = 54 - (aBits - dBits);
    let sq: bigint;
    let sr: bigint;
    if (shift >= 0) {
      const sc = a << _BigInt(shift);
      sq = sc / den;
      sr = sc % den;
    } else {
      const dsc = den << _BigInt(-shift);
      sq = a / dsc;
      sr = a % dsc;
    }
    // Check if sq has >= 55 bits (carry from bit alignment).
    let adj = shift;
    if (sq >= (_bi1 << _BigInt(54))) {
      const lo = sq & _bi1;
      sr = (sr > _bi0 || lo !== _bi0) ? _bi1 : _bi0;
      sq >>= _bi1;
      adj -= 1;
    }
    const q53 = sq >> _bi1;
    const guard = sq & _bi1;
    const sticky = sr > _bi0;
    const roundUp = guard !== _bi0 && (sticky || (q53 & _bi1) !== _bi0);
    const mant = roundUp ? q53 + _bi1 : q53;
    const scalePow = 1 - adj;
    const val = _Number(mant) * (2 ** scalePow);
    return neg ? -val : val;
  }

  function floorDivBig(a: bigint, b: bigint): bigint {
    const q = a / b;
    const r = a % b;
    return r < _bi0 ? q - _bi1 : q;
  }

  function parseIsoStr(kind: number, s: string): any {
    const bytes = encodeUtf8(s);
    const req = new _Uint8Array(8 + _taByteLength(bytes));
    packU32(kind, req, 0);
    packStrBytes(bytes, req, 4);
    const res = temporalCall(T_OP_PARSE_ISO, req);
    let p = 0;
    const hasDate = res[p++] !== 0;
    const year = unpackI64(res, p); p += 8;
    const month = unpackI64(res, p); p += 8;
    const day = unpackI64(res, p); p += 8;
    const hasTime = res[p++] !== 0;
    const hour = unpackI64(res, p); p += 8;
    const minute = unpackI64(res, p); p += 8;
    const second = unpackI64(res, p); p += 8;
    const ms = unpackI64(res, p); p += 8;
    const us = unpackI64(res, p); p += 8;
    const ns = unpackI64(res, p); p += 8;
    const hasZ = res[p++] !== 0;
    const hasOff = res[p++] !== 0;
    const offNs = unpackI64Big(res, p); p += 8;
    const offSubmin = res[p++] !== 0;
    const tzObj = unpackStr(res, p); p = tzObj.next;
    const tzCrit = res[p++] !== 0;
    const tzIsOff = res[p++] !== 0;
    const calObj = unpackStr(res, p); p = calObj.next;
    const calCrit = res[p++] !== 0;
    return {
      hasDate, year, month, day,
      hasTime, hour, minute, second, ms, us, ns,
      hasZ, hasOff, offNs, offSubmin,
      tzName: tzObj.s, tzCrit, tzIsOff,
      calendar: calObj.s, calCrit,
    };
  }

  function isoToEpochDays(y: number, m: number, d: number): bigint {
    const req = new _Uint8Array(24);
    packI64(y, req, 0);
    packI64(m, req, 8);
    packI64(d, req, 16);
    const res = temporalCall(10, req);
    return unpackI64Big(res, 0);
  }

  function epochDaysToIso(ed: bigint): any {
    const req = new _Uint8Array(8);
    packI64(ed, req, 0);
    const res = temporalCall(T_OP_EPOCH_DAYS_TO_ISO, req);
    return { year: unpackI64(res, 0), month: unpackI64(res, 8), day: unpackI64(res, 16) };
  }

  function formatIsoInstant(
    epochNs: bigint,
    hasZ: boolean,
    offsetNs: number,
    fracDigits: number,
  ): string {
    const localNs = hasZ ? epochNs : epochNs + _BigInt(offsetNs);
    const ed = floorDivBig(localNs, _biDayNs);
    let rem = localNs - ed * _biDayNs;
    const h = _Number(rem / _biHrNs); rem %= _biHrNs;
    const min = _Number(rem / _biMinNs); rem %= _biMinNs;
    const s = _Number(rem / _biSNs); rem %= _biSNs;
    const ms = _Number(rem / _biMsNs); rem %= _biMsNs;
    const us = _Number(rem / _biUsNs); rem %= _biUsNs;
    const ns = _Number(rem);
    const dt = epochDaysToIso(ed);
    const req = new _Uint8Array(4 + 9 * 8 + 2 + 8 + 8 + 4);
    let p = 0;
    packU32(KIND_INSTANT, req, p); p += 4;
    packI64(dt.year, req, p); p += 8;
    packI64(dt.month, req, p); p += 8;
    packI64(dt.day, req, p); p += 8;
    packI64(h, req, p); p += 8;
    packI64(min, req, p); p += 8;
    packI64(s, req, p); p += 8;
    packI64(ms, req, p); p += 8;
    packI64(us, req, p); p += 8;
    packI64(ns, req, p); p += 8;
    req[p++] = hasZ ? OFFSET_Z : 0;
    req[p++] = hasZ ? 0 : OFFSET_NUMERIC;
    packI64(hasZ ? 0 : offsetNs, req, p); p += 8;
    packU32(0, req, p); p += 4; // tz_name len
    packU32(0, req, p); p += 4; // cal len
    packU32(fracDigits, req, p);
    const res = temporalCall(T_OP_FORMAT_ISO, req);
    return unpackStr(res, 0).s;
  }

  function checkEpochNs(ns: bigint): bigint {
    if (ns < _MIN_EPOCH_NS || ns > _MAX_EPOCH_NS) {
      throw new _RangeError("Instant epochNanoseconds out of range");
    }
    return ns;
  }

  // ---- Internal slot maps & extensible Stage 4.1 hooks ----

  const _instantSlots = new _WeakMap();
  const _durationSlots = new _WeakMap();
  const _extraInspectors: any[] = [];
  const _extraBrands: any[] = [];
  let _nowHooks: any = null;
  let _instantToZdtHook: any = null;
  let _zdtToEpochNsHook: any = null;
  let _zdtToTzIdHook: any = null;
  let _durRelativeHooks: any = null;

  function parseTimeZoneId(item: any): string {
    if (typeof item === "string") {
      // Allow RFC 9557 strings with a [tz] annotation, Z, or non-subminute offset.
      const c0 = item.length > 0 ? _strCharCodeAt(item, 0) : 0;
      const isDateStr = (c0 >= 48 && c0 <= 57) || ((c0 === 43 || c0 === 45) && item.length > 6);
      if (_strIndexOf(item, "[") >= 0 || isDateStr) {
        if (_strIndexOf(item, "\u2212") >= 0) throw new _RangeError("Invalid minus sign");
        const pt = parseIsoStr(0, item);
        if (pt.tzName.length > 0) return canonicalizeTimeZoneId(pt.tzName);
        if (pt.hasZ) return "UTC";
        if (pt.hasOff) {
          if (pt.offSubmin) throw new _RangeError("Sub-minute offset is not a valid time zone");
          return formatOffsetNs(_Number(pt.offNs));
        }
        throw new _RangeError("Invalid time zone string: " + item);
      }
      if (item === "Z" || item === "z") throw new _RangeError("Invalid time zone identifier: " + item);
      return canonicalizeTimeZoneId(item);
    }
    if (item !== null && typeof item === "object") {
      if (_zdtToTzIdHook) {
        const tz = _zdtToTzIdHook(item);
        if (tz !== null) return tz;
      }
    }
    throw new _TypeError("Invalid time zone identifier");
  }

  function requireInstant(self: any): bigint {
    const ns = _wmGet(_instantSlots, self);
    if (ns === undefined) throw new _TypeError("Illegal invocation");
    return ns;
  }

  function requireDuration(self: any): any {
    const st = _wmGet(_durationSlots, self);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st;
  }

  function makeInstant(epochNs: bigint): any {
    checkEpochNs(epochNs);
    const obj = _objectCreate(InstantProto);
    _wmSet(_instantSlots, obj, epochNs);
    return obj;
  }

  function toPrimitiveString(obj: any): any {
    const prim = obj[_symToPrimitive];
    if (prim !== undefined && prim !== null) {
      const r = _call(prim, obj, "string");
      if (r !== null && (typeof r === "object" || typeof r === "function")) {
        throw new _TypeError("Cannot convert object to primitive value");
      }
      return r;
    }
    const ts = obj.toString;
    if (typeof ts === "function") {
      const r = _call(ts, obj);
      if (r === null || (typeof r !== "object" && typeof r !== "function")) return r;
    }
    const vo = obj.valueOf;
    if (typeof vo === "function") {
      const r = _call(vo, obj);
      if (r === null || (typeof r !== "object" && typeof r !== "function")) return r;
    }
    throw new _TypeError("Cannot convert object to primitive value");
  }

  function toTemporalInstant(item: any): bigint {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const ns = _wmGet(_instantSlots, item);
      if (ns !== undefined) return ns;
      if (_zdtToEpochNsHook) {
        const zns = _zdtToEpochNsHook(item);
        if (zns !== null) return zns;
      }
      item = toPrimitiveString(item);
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or Temporal.Instant");
    if (_strIndexOf(item, "\u2212") >= 0) throw new _RangeError("Invalid minus sign");
    const pt = parseIsoStr(KIND_INSTANT, item);
    const ed = isoToEpochDays(pt.year, pt.month, pt.day);
    const todNs =
      _BigInt(pt.hour) * _biHrNs +
      _BigInt(pt.minute) * _biMinNs +
      _BigInt(pt.second) * _biSNs +
      _BigInt(pt.ms) * _biMsNs +
      _BigInt(pt.us) * _biUsNs +
      _BigInt(pt.ns);
    const utcNs = ed * _biDayNs + todNs - (pt.hasOff ? pt.offNs : _bi0);
    return checkEpochNs(utcNs);
  }

  // ---- Temporal.Instant ----

  function Instant(this: any, epochNanoseconds: any): any {
    if (!new.target) throw new _TypeError("Temporal.Instant requires 'new'");
    const ns = checkEpochNs(toBigInt(epochNanoseconds));
    const self = createFromCtor(new.target, InstantProto);
    _wmSet(_instantSlots, self, ns);
    return self;
  }
  const InstantProto = Instant.prototype;

  defineMethod(Instant, "from", function (item: any): any {
    return makeInstant(toTemporalInstant(item));
  }, 1);

  defineMethod(Instant, "fromEpochMilliseconds", function (epochMilliseconds: any): any {
    if (typeof epochMilliseconds === "bigint") {
      throw new _TypeError("Cannot convert a BigInt value to a number");
    }
    const ms = _Number(epochMilliseconds);
    if (!_isFinite(ms) || _mathTrunc(ms) !== ms) {
      throw new _RangeError("Invalid epochMilliseconds");
    }
    return makeInstant(_BigInt(ms === 0 ? 0 : ms) * _biMsNs);
  }, 1);

  defineMethod(Instant, "fromEpochNanoseconds", function (epochNanoseconds: any): any {
    return makeInstant(toBigInt(epochNanoseconds));
  }, 1);

  defineMethod(Instant, "compare", function (one: any, two: any): number {
    const a = toTemporalInstant(one);
    const b = toTemporalInstant(two);
    return a < b ? -1 : a > b ? 1 : 0;
  }, 2);

  defineGetter(InstantProto, "epochNanoseconds", function (this: any): bigint {
    return requireInstant(this);
  });

  defineGetter(InstantProto, "epochMilliseconds", function (this: any): number {
    const ns = requireInstant(this);
    const q = floorDivBig(ns, _biMsNs);
    const n = _Number(q);
    return n === 0 ? 0 : n;
  });

  function addDurationToInstant(ns: bigint, durLike: any, sign: bigint): any {
    const d = toDurationRecord(durLike);
    if (d.years !== 0 || d.months !== 0 || d.weeks !== 0 || d.days !== 0) {
      throw new _RangeError("Cannot add years, months, weeks, or days to Temporal.Instant");
    }
    const delta = durationTimeNs(d) * sign;
    return makeInstant(ns + delta);
  }

  defineMethod(InstantProto, "add", function (this: any, durLike: any): any {
    return addDurationToInstant(requireInstant(this), durLike, _bi1);
  }, 1);

  defineMethod(InstantProto, "subtract", function (this: any, durLike: any): any {
    return addDurationToInstant(requireInstant(this), durLike, -_bi1);
  }, 1);

  function diffInstant(isSince: boolean, ns: bigint, other: any, options: any): any {
    const otherNs = toTemporalInstant(other);
    const opts = getOptionsObject(options);
    // Read all 4 options in TC39 alphabetical order before algorithmic validation.
    const largestOpt = getTemporalUnit(opts, "largestUnit", "datetime", "auto", "auto");
    const inc = getRoundingIncrement(opts);
    const rawMode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "datetime", "nanosecond", null);
    const sIdx = UNIT_INDEX[smallest];
    if (sIdx < 4) throw new _RangeError("Invalid time unit: " + smallest);
    const lIdx = largestOpt === "auto" ? (sIdx < 6 ? sIdx : 6) : UNIT_INDEX[largestOpt];
    if (lIdx < 4) throw new _RangeError("Invalid time unit: " + largestOpt);
    if (lIdx > sIdx) throw new _RangeError("largestUnit must be >= smallestUnit");
    validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const mode = isSince ? negateRoundingMode(rawMode) : rawMode;
    const rawDiff = otherNs - ns;
    const unitNs = UNIT_NS[sIdx];
    const rounded = roundI128(rawDiff, _BigInt(inc) * unitNs, mode);
    const signed = isSince ? -rounded : rounded;
    return balanceTimeDurationToObj(signed, lIdx);
  }

  defineMethod(InstantProto, "until", function (this: any, other: any, options?: any): any {
    return diffInstant(false, requireInstant(this), other, options);
  }, 1);

  defineMethod(InstantProto, "since", function (this: any, other: any, options?: any): any {
    return diffInstant(true, requireInstant(this), other, options);
  }, 1);

  defineMethod(InstantProto, "round", function (this: any, roundTo: any): any {
    const ns = requireInstant(this);
    if (roundTo === undefined) throw new _TypeError("roundTo is required");
    let opts: any;
    if (typeof roundTo === "string") {
      opts = _objectCreate(null);
      opts.smallestUnit = roundTo;
    } else {
      opts = getOptionsObject(roundTo);
    }
    const inc = getRoundingIncrement(opts);
    const mode = getRoundingMode(opts, "halfExpand");
    const smallest = getTemporalUnit(opts, "smallestUnit", "time", "REQUIRED", null);
    const sIdx = UNIT_INDEX[smallest];
    const maxDiv = _Number(_biDayNs / UNIT_NS[sIdx]);
    validateRoundingIncrement(inc, maxDiv, true);
    const incNs = _BigInt(inc) * UNIT_NS[sIdx];
    return makeInstant(roundI128AsIfPositive(ns, incNs, mode));
  }, 1);

  defineMethod(InstantProto, "equals", function (this: any, other: any): boolean {
    return requireInstant(this) === toTemporalInstant(other);
  }, 1);

  defineMethod(InstantProto, "toString", function (this: any, options?: any): string {
    const ns = requireInstant(this);
    const opts = getOptionsObject(options);
    // Read all 4 options in TC39 alphabetical order before validation.
    const fsd = getFractionalSecondDigits(opts);
    const mode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "datetime", undefined, null);
    const tzOpt = opts.timeZone;
    if (smallest !== undefined && UNIT_INDEX[smallest] < 5) {
      throw new _RangeError("Invalid smallestUnit for Instant.toString: " + smallest);
    }
    const prec = toSecondsStringPrecision(smallest, fsd);
    const unitNs = UNIT_NS[UNIT_INDEX[prec.unit]];
    const rounded = roundI128AsIfPositive(ns, _BigInt(prec.increment) * unitNs, mode);
    const hasZ = tzOpt === undefined;
    const tzId = hasZ ? "" : parseTimeZoneId(tzOpt);
    const formatted = hasZ
      ? formatIsoInstant(rounded, true, 0, prec.precision === -2 ? 0 : prec.precision)
      : formatIsoInstant(rounded, false, offsetAtEpochSec(tzId, floorDivBig(rounded, _biSNs)), prec.precision === -2 ? 0 : prec.precision);
    if (prec.precision === -2) {
      const tPos = _strIndexOf(formatted, "T");
      if (tPos >= 0 && formatted.length >= tPos + 9) {
        return _strSlice(formatted, 0, tPos + 6) + _strSlice(formatted, tPos + 9);
      }
    }
    return formatted;
  }, 0);

  defineMethod(InstantProto, "toJSON", function (this: any): string {
    return formatIsoInstant(requireInstant(this), true, 0, -1);
  }, 0);

  defineMethod(InstantProto, "toLocaleString", function (this: any): string {
    return formatIsoInstant(requireInstant(this), true, 0, -1);
  }, 0);

  defineMethod(InstantProto, "toZonedDateTimeISO", function (this: any, tzLike: any): any {
    const ns = requireInstant(this);
    const tzId = parseTimeZoneId(tzLike);
    if (!_instantToZdtHook) throw new _TypeError("Temporal.ZonedDateTime is not installed");
    return _instantToZdtHook(ns, tzId);
  }, 1);

  defineMethod(InstantProto, "valueOf", function (this: any): void {
    throw new _TypeError("Cannot convert Temporal.Instant to a primitive value");
  }, 0);

  // ---- Temporal.Duration ----

  function normZero(n: number): number {
    return n === 0 ? 0 : n;
  }

  function durationSign(d: any): number {
    const fields = [
      d.years, d.months, d.weeks, d.days, d.hours,
      d.minutes, d.seconds, d.milliseconds, d.microseconds, d.nanoseconds,
    ];
    for (let i = 0; i < 10; i++) {
      if (fields[i] < 0) return -1;
      if (fields[i] > 0) return 1;
    }
    return 0;
  }

  function durationTimeNs(d: any): bigint {
    return (
      _BigInt(d.days) * _biDayNs +
      _BigInt(d.hours) * _biHrNs +
      _BigInt(d.minutes) * _biMinNs +
      _BigInt(d.seconds) * _biSNs +
      _BigInt(d.milliseconds) * _biMsNs +
      _BigInt(d.microseconds) * _biUsNs +
      _BigInt(d.nanoseconds)
    );
  }

  function absBig(v: bigint): bigint {
    return v < _bi0 ? -v : v;
  }

  function validateDuration(d: any): any {
    let sign = 0;
    const fields = [
      d.years, d.months, d.weeks, d.days, d.hours,
      d.minutes, d.seconds, d.milliseconds, d.microseconds, d.nanoseconds,
    ];
    for (let i = 0; i < 10; i++) {
      const f = fields[i];
      if (!_isFinite(f)) throw new _RangeError("Duration field must be finite");
      if (f !== 0) {
        const s = f < 0 ? -1 : 1;
        if (sign !== 0 && sign !== s) {
          throw new _RangeError("Duration fields must have consistent signs");
        }
        sign = s;
      }
    }
    const y = d.years < 0 ? -d.years : d.years;
    const mo = d.months < 0 ? -d.months : d.months;
    const w = d.weeks < 0 ? -d.weeks : d.weeks;
    if (y > _MAX_DUR_INT || mo > _MAX_DUR_INT || w > _MAX_DUR_INT) {
      throw new _RangeError("Duration calendar field out of range");
    }
    if (absBig(durationTimeNs(d)) >= _MAX_DUR_TIME_NS) {
      throw new _RangeError("Duration time value out of range");
    }
    return d;
  }

  function makeDurationObj(
    years: number, months: number, weeks: number, days: number,
    hours: number, minutes: number, seconds: number,
    milliseconds: number, microseconds: number, nanoseconds: number,
    targetProto?: any,
  ): any {
    const slot = validateDuration({
      years: normZero(years),
      months: normZero(months),
      weeks: normZero(weeks),
      days: normZero(days),
      hours: normZero(hours),
      minutes: normZero(minutes),
      seconds: normZero(seconds),
      milliseconds: normZero(milliseconds),
      microseconds: normZero(microseconds),
      nanoseconds: normZero(nanoseconds),
    });
    const obj = _objectCreate(targetProto || DurationProto);
    _wmSet(_durationSlots, obj, slot);
    return obj;
  }

  function balanceTimeDurationToObj(totalNs: bigint, largestIdx: number): any {
    if (absBig(totalNs) >= _MAX_DUR_TIME_NS) {
      throw new _RangeError("Duration time value out of range");
    }
    let rem = totalNs;
    let d = 0, h = 0, min = 0, s = 0, ms = 0, us = 0;
    if (largestIdx <= 3) { d = _Number(rem / _biDayNs); rem %= _biDayNs; }
    if (largestIdx <= 4) { h = _Number(rem / _biHrNs); rem %= _biHrNs; }
    if (largestIdx <= 5) { min = _Number(rem / _biMinNs); rem %= _biMinNs; }
    if (largestIdx <= 6) { s = _Number(rem / _biSNs); rem %= _biSNs; }
    if (largestIdx <= 7) { ms = _Number(rem / _biMsNs); rem %= _biMsNs; }
    if (largestIdx <= 8) { us = _Number(rem / _biUsNs); rem %= _biUsNs; }
    return makeDurationObj(0, 0, 0, d, h, min, s, ms, us, _Number(rem));
  }

  function defaultLargestUnit(d: any): number {
    if (d.years !== 0) return 0;
    if (d.months !== 0) return 1;
    if (d.weeks !== 0) return 2;
    if (d.days !== 0) return 3;
    if (d.hours !== 0) return 4;
    if (d.minutes !== 0) return 5;
    if (d.seconds !== 0) return 6;
    if (d.milliseconds !== 0) return 7;
    if (d.microseconds !== 0) return 8;
    return 9;
  }

  function readPartialDuration(obj: any): any {
    // TC39 alphabetical property read order
    const keys = [
      "days", "hours", "microseconds", "milliseconds", "minutes",
      "months", "nanoseconds", "seconds", "weeks", "years",
    ];
    const out: any = _objectCreate(null);
    let any = false;
    for (let i = 0; i < 10; i++) {
      const k = keys[i];
      const v = obj[k];
      if (v !== undefined) {
        any = true;
        out[k] = toIntegerIfIntegral(v);
      }
    }
    if (!any) throw new _TypeError("Duration-like object must specify at least one unit");
    return out;
  }

  function toDurationRecord(item: any): any {
    if (typeof item === "string") {
      if (_strIndexOf(item, "\u2212") >= 0) throw new _RangeError("Invalid minus sign");
      const bytes = encodeUtf8(item);
      const req = new _Uint8Array(4 + _taByteLength(bytes));
      packStrBytes(bytes, req, 0);
      const res = temporalCall(T_OP_PARSE_DURATION, req);
      const neg = res[0] !== 0 ? -1 : 1;
      return validateDuration({
        years: normZero(neg * unpackI64(res, 1)),
        months: normZero(neg * unpackI64(res, 9)),
        weeks: normZero(neg * unpackI64(res, 17)),
        days: normZero(neg * unpackI64(res, 25)),
        hours: normZero(neg * unpackI64(res, 33)),
        minutes: normZero(neg * unpackI64(res, 41)),
        seconds: normZero(neg * unpackI64(res, 49)),
        milliseconds: normZero(neg * unpackI64(res, 57)),
        microseconds: normZero(neg * unpackI64(res, 65)),
        nanoseconds: normZero(neg * unpackI64(res, 73)),
      });
    }
    if (item === null || typeof item !== "object") {
      throw new _TypeError("Invalid Temporal.Duration argument");
    }
    const existing = _wmGet(_durationSlots, item);
    if (existing !== undefined) return existing;
    const part = readPartialDuration(item);
    return validateDuration({
      years: part.years || 0,
      months: part.months || 0,
      weeks: part.weeks || 0,
      days: part.days || 0,
      hours: part.hours || 0,
      minutes: part.minutes || 0,
      seconds: part.seconds || 0,
      milliseconds: part.milliseconds || 0,
      microseconds: part.microseconds || 0,
      nanoseconds: part.nanoseconds || 0,
    });
  }

  function Duration(this: any): any {
    if (!new.target) throw new _TypeError("Temporal.Duration requires 'new'");
    const args = arguments;
    const f: number[] = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
    for (let i = 0; i < 10; i++) {
      f[i] = i < args.length && args[i] !== undefined ? toIntegerIfIntegral(args[i]) : 0;
    }
    const proto = new.target.prototype;
    const targetProto = proto !== null && (typeof proto === "object" || typeof proto === "function") ? proto : DurationProto;
    return makeDurationObj(f[0], f[1], f[2], f[3], f[4], f[5], f[6], f[7], f[8], f[9], targetProto);
  }
  const DurationProto = Duration.prototype;

  defineMethod(Duration, "from", function (item: any): any {
    const d = toDurationRecord(item);
    return makeDurationObj(
      d.years, d.months, d.weeks, d.days, d.hours,
      d.minutes, d.seconds, d.milliseconds, d.microseconds, d.nanoseconds,
    );
  }, 1);

  defineMethod(Duration, "compare", function (one: any, two: any, options?: any): number {
    const d1 = toDurationRecord(one);
    const d2 = toDurationRecord(two);
    const opts = getOptionsObject(options);
    const rel = opts.relativeTo;
    if (rel !== undefined && _durRelativeHooks && _durRelativeHooks.compare) {
      return _durRelativeHooks.compare(d1, d2, rel);
    }
    if (
      d1.years === d2.years && d1.months === d2.months && d1.weeks === d2.weeks &&
      d1.days === d2.days && d1.hours === d2.hours && d1.minutes === d2.minutes &&
      d1.seconds === d2.seconds && d1.milliseconds === d2.milliseconds &&
      d1.microseconds === d2.microseconds && d1.nanoseconds === d2.nanoseconds
    ) {
      return 0;
    }
    if (
      d1.years !== 0 || d1.months !== 0 || d1.weeks !== 0 ||
      d2.years !== 0 || d2.months !== 0 || d2.weeks !== 0
    ) {
      throw new _RangeError("relativeTo is required for comparing calendar durations");
    }
    const t1 = durationTimeNs(d1);
    const t2 = durationTimeNs(d2);
    return t1 < t2 ? -1 : t1 > t2 ? 1 : 0;
  }, 2);

  const DUR_FIELDS: string[] = [
    "years", "months", "weeks", "days", "hours",
    "minutes", "seconds", "milliseconds", "microseconds", "nanoseconds",
  ];
  for (let i = 0; i < 10; i++) {
    const fname = DUR_FIELDS[i];
    defineGetter(DurationProto, fname, function (this: any): number {
      return requireDuration(this)[fname];
    });
  }
  defineGetter(DurationProto, "sign", function (this: any): number {
    return durationSign(requireDuration(this));
  });
  defineGetter(DurationProto, "blank", function (this: any): boolean {
    return durationSign(requireDuration(this)) === 0;
  });

  defineMethod(DurationProto, "with", function (this: any, durLike: any): any {
    const cur = requireDuration(this);
    if (durLike === null || typeof durLike !== "object") {
      throw new _TypeError("Expected a duration-like object");
    }
    const part = readPartialDuration(durLike);
    return makeDurationObj(
      part.years !== undefined ? part.years : cur.years,
      part.months !== undefined ? part.months : cur.months,
      part.weeks !== undefined ? part.weeks : cur.weeks,
      part.days !== undefined ? part.days : cur.days,
      part.hours !== undefined ? part.hours : cur.hours,
      part.minutes !== undefined ? part.minutes : cur.minutes,
      part.seconds !== undefined ? part.seconds : cur.seconds,
      part.milliseconds !== undefined ? part.milliseconds : cur.milliseconds,
      part.microseconds !== undefined ? part.microseconds : cur.microseconds,
      part.nanoseconds !== undefined ? part.nanoseconds : cur.nanoseconds,
    );
  }, 1);

  defineMethod(DurationProto, "negated", function (this: any): any {
    const d = requireDuration(this);
    return makeDurationObj(
      -d.years, -d.months, -d.weeks, -d.days, -d.hours,
      -d.minutes, -d.seconds, -d.milliseconds, -d.microseconds, -d.nanoseconds,
    );
  }, 0);

  defineMethod(DurationProto, "abs", function (this: any): any {
    const d = requireDuration(this);
    return makeDurationObj(
      d.years < 0 ? -d.years : d.years,
      d.months < 0 ? -d.months : d.months,
      d.weeks < 0 ? -d.weeks : d.weeks,
      d.days < 0 ? -d.days : d.days,
      d.hours < 0 ? -d.hours : d.hours,
      d.minutes < 0 ? -d.minutes : d.minutes,
      d.seconds < 0 ? -d.seconds : d.seconds,
      d.milliseconds < 0 ? -d.milliseconds : d.milliseconds,
      d.microseconds < 0 ? -d.microseconds : d.microseconds,
      d.nanoseconds < 0 ? -d.nanoseconds : d.nanoseconds,
    );
  }, 0);

  function addDuration(d: any, other: any, sign: bigint): any {
    const o = toDurationRecord(other);
    if (
      d.years !== 0 || d.months !== 0 || d.weeks !== 0 ||
      o.years !== 0 || o.months !== 0 || o.weeks !== 0
    ) {
      throw new _RangeError("Cannot add or subtract durations with years, months, or weeks");
    }
    const l1 = defaultLargestUnit(d);
    const l2 = defaultLargestUnit(o);
    const largest = l1 < l2 ? l1 : l2;
    return balanceTimeDurationToObj(durationTimeNs(d) + durationTimeNs(o) * sign, largest);
  }

  defineMethod(DurationProto, "add", function (this: any, other: any): any {
    return addDuration(requireDuration(this), other, _bi1);
  }, 1);

  defineMethod(DurationProto, "subtract", function (this: any, other: any): any {
    return addDuration(requireDuration(this), other, -_bi1);
  }, 1);

  defineMethod(DurationProto, "round", function (this: any, roundTo: any): any {
    const d = requireDuration(this);
    if (roundTo === undefined) throw new _TypeError("roundTo is required");
    let opts: any;
    if (typeof roundTo === "string") {
      opts = _objectCreate(null);
      opts.smallestUnit = roundTo;
    } else {
      opts = getOptionsObject(roundTo);
    }
    const largestOpt = getTemporalUnit(opts, "largestUnit", "datetime", undefined, "auto");
    const rel = opts.relativeTo;
    const inc = getRoundingIncrement(opts);
    const mode = getRoundingMode(opts, "halfExpand");
    const smallestOpt = getTemporalUnit(opts, "smallestUnit", "datetime", undefined, null);
    if (largestOpt === undefined && smallestOpt === undefined) {
      throw new _RangeError("largestUnit or smallestUnit is required");
    }
    const sIdx = smallestOpt === undefined ? 9 : UNIT_INDEX[smallestOpt];
    const defL = defaultLargestUnit(d);
    let lIdx = largestOpt === undefined || largestOpt === "auto" ? (defL < sIdx ? defL : sIdx) : UNIT_INDEX[largestOpt];
    if (lIdx > sIdx) throw new _RangeError("largestUnit must be >= smallestUnit");
    if (rel !== undefined && _durRelativeHooks && _durRelativeHooks.round) {
      return _durRelativeHooks.round(d, lIdx, sIdx, inc, mode, rel);
    }
    if (d.years !== 0 || d.months !== 0 || d.weeks !== 0 || lIdx < 3 || sIdx < 3) {
      throw new _RangeError("relativeTo is required for rounding calendar units");
    }
    if (sIdx > 3) {
      validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    }
    const totalNs = durationTimeNs(d);
    const rounded = roundI128(totalNs, _BigInt(inc) * UNIT_NS[sIdx], mode);
    return balanceTimeDurationToObj(rounded, lIdx);
  }, 1);

  defineMethod(DurationProto, "total", function (this: any, totalOf: any): number {
    const d = requireDuration(this);
    if (totalOf === undefined) throw new _TypeError("totalOf is required");
    let opts: any;
    if (typeof totalOf === "string") {
      opts = _objectCreate(null);
      opts.unit = totalOf;
    } else {
      opts = getOptionsObject(totalOf);
    }
    const rel = opts.relativeTo;
    const unit = getTemporalUnit(opts, "unit", "datetime", "REQUIRED", null);
    const uIdx = UNIT_INDEX[unit];
    if (rel !== undefined && _durRelativeHooks && _durRelativeHooks.total) {
      return _durRelativeHooks.total(d, uIdx, rel);
    }
    if (d.years !== 0 || d.months !== 0 || d.weeks !== 0 || uIdx < 3) {
      throw new _RangeError("relativeTo is required for calendar unit totals");
    }
    return exactDivToNumber(durationTimeNs(d), UNIT_NS[uIdx]);
  }, 1);

  function formatDurationNorm(d: any, fd: number): string {
    const neg = durationSign(d) < 0;
    const absN = (n: number): bigint => _BigInt(n < 0 ? -n : n);
    // Sum sub-second units in BigInt so values > i64 max (e.g. us=4.5e21) never overflow i64.
    const subNs =
      absN(d.seconds) * _biSNs +
      absN(d.milliseconds) * _biMsNs +
      absN(d.microseconds) * _biUsNs +
      absN(d.nanoseconds);
    const totS = subNs / _biSNs;
    const fracNs = subNs % _biSNs;
    const req = new _Uint8Array(1 + 10 * 8 + 4);
    req[0] = neg ? 1 : 0;
    packI64(absN(d.years), req, 1);
    packI64(absN(d.months), req, 9);
    packI64(absN(d.weeks), req, 17);
    packI64(absN(d.days), req, 25);
    packI64(absN(d.hours), req, 33);
    packI64(absN(d.minutes), req, 41);
    packI64(totS, req, 49);
    packI64(0, req, 57);
    packI64(0, req, 65);
    packI64(fracNs, req, 73);
    packU32(fd, req, 81);
    let str = unpackStr(temporalCall(T_OP_FORMAT_DURATION, req), 0).s;
    if (fd >= 0 && _strIndexOf(str, "S") < 0) {
      const prefix = _strIndexOf(str, "T") < 0 ? "T" : "";
      str += prefix + (fd === 0 ? "0S" : "0." + _strSlice(_String(10 ** fd), 1) + "S");
    }
    return str;
  }

  defineMethod(DurationProto, "toString", function (this: any, options?: any): string {
    const d = requireDuration(this);
    const opts = getOptionsObject(options);
    const fsd = getFractionalSecondDigits(opts);
    const mode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "time", undefined, null);
    if (smallest !== undefined && UNIT_INDEX[smallest] < 6) {
      throw new _RangeError("Invalid smallestUnit for Duration.toString: " + smallest);
    }
    const prec = toSecondsStringPrecision(smallest, fsd);
    let out = d;
    if (prec.unit !== "nanosecond" || prec.increment !== 1) {
      const defL = defaultLargestUnit(d);
      const lIdx = defL < 3 ? 3 : defL > 6 ? 6 : defL;
      let totalNs = _bi0;
      if (lIdx <= 3) totalNs += _BigInt(d.days) * _biDayNs;
      if (lIdx <= 4) totalNs += _BigInt(d.hours) * _biHrNs;
      if (lIdx <= 5) totalNs += _BigInt(d.minutes) * _biMinNs;
      totalNs +=
        _BigInt(d.seconds) * _biSNs +
        _BigInt(d.milliseconds) * _biMsNs +
        _BigInt(d.microseconds) * _biUsNs +
        _BigInt(d.nanoseconds);
      const uNs = UNIT_NS[UNIT_INDEX[prec.unit]];
      let rNs = roundI128(totalNs, _BigInt(prec.increment) * uNs, mode);
      let days = d.days, hours = d.hours, minutes = d.minutes;
      if (lIdx <= 3) { days = _Number(rNs / _biDayNs); rNs %= _biDayNs; }
      if (lIdx <= 4) { hours = _Number(rNs / _biHrNs); rNs %= _biHrNs; }
      if (lIdx <= 5) { minutes = _Number(rNs / _biMinNs); rNs %= _biMinNs; }
      const s = _Number(rNs / _biSNs); rNs %= _biSNs;
      const ms = _Number(rNs / _biMsNs); rNs %= _biMsNs;
      const us = _Number(rNs / _biUsNs); rNs %= _biUsNs;
      const ns = _Number(rNs);
      out = validateDuration({
        years: d.years, months: d.months, weeks: d.weeks, days,
        hours, minutes, seconds: s,
        milliseconds: ms, microseconds: us, nanoseconds: ns,
      });
    }
    return formatDurationNorm(out, prec.precision < 0 ? -1 : prec.precision);
  }, 0);

  defineMethod(DurationProto, "toJSON", function (this: any): string {
    return formatDurationNorm(requireDuration(this), -1);
  }, 0);

  defineMethod(DurationProto, "toLocaleString", function (this: any): string {
    return formatDurationNorm(requireDuration(this), -1);
  }, 0);

  defineMethod(DurationProto, "valueOf", function (this: any): void {
    throw new _TypeError("Cannot convert Temporal.Duration to a primitive value");
  }, 0);

  // ---- Temporal.Now (uses coarsened wall clock ops.clockWallMs) ----

  function nowInstant(): any {
    return makeInstant(_BigInt(_opsClockWallMs()) * _biMsNs);
  }

  const Now: any = _objectCreate(_ObjectProto);
  defineTag(Now, "Temporal.Now");
  defineMethod(Now, "timeZoneId", function (): string {
    return "UTC";
  }, 0);
  defineMethod(Now, "instant", nowInstant, 0);
  defineMethod(Now, "zonedDateTimeISO", function (tzLike?: any): any {
    const tz = tzLike === undefined ? "UTC" : parseTimeZoneId(tzLike);
    if (!_nowHooks || !_nowHooks.zdtISO) throw new _TypeError("Temporal.ZonedDateTime is not installed");
    return _nowHooks.zdtISO(nowInstant(), tz);
  }, 0);
  defineMethod(Now, "plainDateTimeISO", function (tzLike?: any): any {
    const tz = tzLike === undefined ? "UTC" : parseTimeZoneId(tzLike);
    if (!_nowHooks || !_nowHooks.pdtISO) throw new _TypeError("Temporal.PlainDateTime is not installed");
    return _nowHooks.pdtISO(nowInstant(), tz);
  }, 0);
  defineMethod(Now, "plainDateISO", function (tzLike?: any): any {
    const tz = tzLike === undefined ? "UTC" : parseTimeZoneId(tzLike);
    if (!_nowHooks || !_nowHooks.pdISO) throw new _TypeError("Temporal.PlainDate is not installed");
    return _nowHooks.pdISO(nowInstant(), tz);
  }, 0);
  defineMethod(Now, "plainTimeISO", function (tzLike?: any): any {
    const tz = tzLike === undefined ? "UTC" : parseTimeZoneId(tzLike);
    if (!_nowHooks || !_nowHooks.ptISO) throw new _TypeError("Temporal.PlainTime is not installed");
    return _nowHooks.ptISO(nowInstant(), tz);
  }, 0);

  // ---- Temporal namespace ----

  const Temporal: any = _objectCreate(_ObjectProto);
  defineTag(Temporal, "Temporal");
  defineData(Temporal, "Now", Now);
  defineCtor(Temporal, Instant, "Instant", 1);
  defineCtor(Temporal, Duration, "Duration", 0);

  W.defineGlobal("Temporal", Temporal);

  // ---- Date.prototype.toTemporalInstant ----

  defineMethod(_Date.prototype, "toTemporalInstant", function (this: any): any {
    const ms = _dateGetTime(this);
    if (_isNaN(ms) || !_isFinite(ms)) {
      throw new _RangeError("Invalid time value");
    }
    return makeInstant(_BigInt(ms) * _biMsNs);
  }, 0);

  // ---- Non-serializable registration (structuredClone throws DataCloneError) ----

  _registerNonSerializable(function (v: any): boolean {
    if (_wmHas(_instantSlots, v) || _wmHas(_durationSlots, v)) return true;
    for (let i = 0; i < _extraBrands.length; i++) {
      if (_extraBrands[i](v)) return true;
    }
    return false;
  });

  // ---- Private hooks for Stage 4.1 (temporal_plain.ts) and 4.2 (intl_format.ts) ----

  function inspectFormattable(v: any): any {
    if (v === null || typeof v !== "object") return null;
    const ns = _wmGet(_instantSlots, v);
    if (ns !== undefined) {
      const buf = new _Uint8Array(16);
      packI128(ns, buf, 0);
      const out: any = _objectCreate(null);
      out.kind = "instant";
      out.epochNs = ns;
      out.epochNsBytes = buf;
      return out;
    }
    for (let i = 0; i < _extraInspectors.length; i++) {
      const res = _extraInspectors[i](v);
      if (res !== null) return res;
    }
    return null;
  }

  W.TemporalInternal = {
    Temporal,
    Now,
    Instant,
    Duration,
    brandInstant: (v: any): boolean => _wmHas(_instantSlots, v),
    brandDuration: (v: any): boolean => _wmHas(_durationSlots, v),
    getInstantEpochNs: requireInstant,
    getDurationSlots: requireDuration,
    makeInstant,
    makeDuration: makeDurationObj,
    toTemporalInstant,
    toDurationRecord,
    inspectFormattable,
    registerType: (brandFn: any, inspectFn: any): void => {
      if (brandFn) _arrPush(_extraBrands, brandFn);
      if (inspectFn) _arrPush(_extraInspectors, inspectFn);
    },
    registerNowHooks: (hooks: any): void => { _nowHooks = hooks; },
    registerInstantToZdt: (fn: any): void => { _instantToZdtHook = fn; },
    registerZdtAccessors: (toEpochNs: any, toTzId: any): void => {
      _zdtToEpochNsHook = toEpochNs;
      _zdtToTzIdHook = toTzId;
    },
    registerDurationRelativeHooks: (hooks: any): void => { _durRelativeHooks = hooks; },
    // Helpers
    defineData,
    defineTag,
    defineMethod,
    defineGetter,
    defineCtor,
    createFromCtor,
    encodeUtf8,
    packI128,
    unpackI128,
    packI64,
    unpackI64,
    unpackI64Big,
    packU32,
    unpackU32,
    packStrBytes,
    unpackStr,
    tzCall,
    temporalCall,
    normalizeOffsetZero,
    parseOffsetString,
    formatOffsetNs,
    canonicalizeTimeZoneId,
    offsetAtEpochSec,
    parseTimeZoneId,
    parseIsoStr,
    isoToEpochDays,
    epochDaysToIso,
    floorDivBig,
    roundI128,
    roundI128AsIfPositive,
    exactDivToNumber,
    checkEpochNs,
    toIntegerWithTruncation,
    toIntegerIfIntegral,
    toBigInt,
    toStringStrict,
    getOptionsObject,
    getOption,
    getTemporalUnit,
    getRoundingMode,
    negateRoundingMode,
    getRoundingIncrement,
    validateRoundingIncrement,
    getOverflow,
    getDisambiguation,
    getOffsetOption,
    getFractionalSecondDigits,
    toSecondsStringPrecision,
    durationSign,
    durationTimeNs,
    validateDuration,
    defaultLargestUnit,
    balanceTimeDurationToObj,
    UNIT_NAMES,
    UNIT_INDEX,
    UNIT_NS,
    UNIT_MAX_INC,
    ROUNDING_MODES,
    DISAMBIG_MODES,
    OVERFLOW_MODES,
    OFFSET_MODES,
    MAX_EPOCH_NS: _MAX_EPOCH_NS,
    MIN_EPOCH_NS: _MIN_EPOCH_NS,
  };
});
