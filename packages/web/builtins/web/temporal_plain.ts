// TC39 Temporal plain & zoned types: PlainDate, PlainTime, PlainDateTime,
// PlainYearMonth, PlainMonthDay, ZonedDateTime.
// Reuses W.TemporalInternal helpers and delegates calendar/TZ/RFC 9557 math to Blood ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const TI = W.TemporalInternal;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _Number = W.Number;
  const _String = W.String;
  const _BigInt = W.BigInt;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _symToPrimitive = W.Symbol.toPrimitive;
  const _isFinite = W.isFinite;
  const _mathTrunc = W.mathTrunc;
  const _objectCreate = W.objectCreate;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _wmHas = W.wmHas;
  const _call = W.call;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _taByteLength = W.taByteLength;

  // Helpers from temporal_core.ts
  const Temporal = TI.Temporal;
  const defineData = TI.defineData;
  const defineMethod = TI.defineMethod;
  const defineGetter = TI.defineGetter;
  const defineCtor = TI.defineCtor;
  const createFromCtor = TI.createFromCtor;
  const encodeUtf8 = TI.encodeUtf8;
  const packI128 = TI.packI128;
  const packI64 = TI.packI64;
  const unpackI64 = TI.unpackI64;
  const unpackI64Big = TI.unpackI64Big;
  const packU32 = TI.packU32;
  const packStrBytes = TI.packStrBytes;
  const unpackStr = TI.unpackStr;
  const tzCall = TI.tzCall;
  const temporalCall = TI.temporalCall;
  const parseOffsetString = TI.parseOffsetString;
  const formatOffsetNs = TI.formatOffsetNs;
  const canonicalizeTimeZoneId = TI.canonicalizeTimeZoneId;
  const offsetAtEpochSec = TI.offsetAtEpochSec;
  const parseTimeZoneId = TI.parseTimeZoneId;
  const parseIsoStr = TI.parseIsoStr;
  const isoToEpochDays = TI.isoToEpochDays;
  const epochDaysToIso = TI.epochDaysToIso;
  const floorDivBig = TI.floorDivBig;
  const roundI128 = TI.roundI128;
  const exactDivToNumber = TI.exactDivToNumber;
  const checkEpochNs = TI.checkEpochNs;
  const toIntegerWithTruncation = TI.toIntegerWithTruncation;
  const toIntegerIfIntegral = TI.toIntegerIfIntegral;
  const toBigInt = TI.toBigInt;
  const toStringStrict = TI.toStringStrict;
  const getOptionsObject = TI.getOptionsObject;
  const getOption = TI.getOption;
  const getTemporalUnit = TI.getTemporalUnit;
  const getRoundingMode = TI.getRoundingMode;
  const negateRoundingMode = TI.negateRoundingMode;
  const getRoundingIncrement = TI.getRoundingIncrement;
  const validateRoundingIncrement = TI.validateRoundingIncrement;
  const getOverflow = TI.getOverflow;
  const getDisambiguation = TI.getDisambiguation;
  const getOffsetOption = TI.getOffsetOption;
  const getFractionalSecondDigits = TI.getFractionalSecondDigits;
  const toSecondsStringPrecision = TI.toSecondsStringPrecision;
  const durationSign = TI.durationSign;
  const durationTimeNs = TI.durationTimeNs;
  const defaultLargestUnit = TI.defaultLargestUnit;
  const balanceTimeDurationToObj = TI.balanceTimeDurationToObj;
  const makeInstant = TI.makeInstant;
  const makeDuration = TI.makeDuration;
  const toDurationRecord = TI.toDurationRecord;
  const UNIT_NAMES = TI.UNIT_NAMES;
  const UNIT_INDEX = TI.UNIT_INDEX;
  const UNIT_NS = TI.UNIT_NS;
  const UNIT_MAX_INC = TI.UNIT_MAX_INC;
  const MAX_EPOCH_NS = TI.MAX_EPOCH_NS;
  const MIN_EPOCH_NS = TI.MIN_EPOCH_NS;

  // BigInt constants
  const _bi0 = _BigInt(0);
  const _bi1 = _BigInt(1);
  const _biUsNs = _BigInt(1000);
  const _biMsNs = _BigInt(1000000);
  const _biSNs = _BigInt(1000000000);
  const _biMinNs = _BigInt("60000000000");
  const _biHrNs = _BigInt("3600000000000");
  const _biDayNs = _BigInt("86400000000000");

  // Blood op codes
  const TZ_OP_LOOKUP = 1;
  const TZ_OP_DISAMBIGUATE = 8;
  const TZ_OP_NEXT_TRANSITION = 9;
  const TZ_OP_PREV_TRANSITION = 10;

  const T_OP_ISO_FIELDS = 12;
  const T_OP_FORMAT_ISO = 21;
  const T_OP_CAL_CANONICALIZE = 30;
  const T_OP_CAL_FROM_ISO = 31;
  const T_OP_CAL_TO_ISO = 32;
  const T_OP_CAL_DATE_ADD = 33;
  const T_OP_CAL_DATE_UNTIL = 34;

  const KIND_ZDT = 2;
  const KIND_PD = 3;
  const KIND_PT = 4;
  const KIND_PDT = 5;
  const KIND_PYM = 6;
  const KIND_PMD = 7;

  const MAX_ISO_DAYS = _BigInt(100000000);
  const MIN_ISO_DAYS = _BigInt(-100000001);
  const MIN_YM_IDX = -271821 * 12 + 3; // -271821-04
  const MAX_YM_IDX = 275760 * 12 + 8;  // +275760-09

  const CAL_NAME_MODES: any = _objectCreate(null);
  CAL_NAME_MODES.auto = 0;
  CAL_NAME_MODES.always = 1;
  CAL_NAME_MODES.never = 2;
  CAL_NAME_MODES.critical = 3;

  const TZ_NAME_MODES: any = _objectCreate(null);
  TZ_NAME_MODES.auto = 0;
  TZ_NAME_MODES.never = 1;
  TZ_NAME_MODES.critical = 2;

  const SHOW_OFF_MODES: any = _objectCreate(null);
  SHOW_OFF_MODES.auto = 0;
  SHOW_OFF_MODES.never = 1;

  const TRANSITION_DIRS: any = _objectCreate(null);
  TRANSITION_DIRS.next = 0;
  TRANSITION_DIRS.previous = 1;

  // Internal slots
  const _pdSlots = new _WeakMap();
  const _ptSlots = new _WeakMap();
  const _pdtSlots = new _WeakMap();
  const _pymSlots = new _WeakMap();
  const _pmdSlots = new _WeakMap();
  const _zdtSlots = new _WeakMap();

  // ---- Generic helpers ----

  function norm0(n: number): number {
    return n === 0 ? 0 : n;
  }

  function reqSlot(wm: any, self: any): any {
    const s = _wmGet(wm, self);
    if (s === undefined) throw new _TypeError("Illegal invocation");
    return s;
  }

  function toPrimStr(obj: any): any {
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

  function rejectU2212(s: string): void {
    if (_strIndexOf(s, "\u2212") >= 0) throw new _RangeError("Invalid minus sign");
  }

  function canonCalId(raw: string): string {
    const bytes = encodeUtf8(raw);
    const req = new _Uint8Array(4 + _taByteLength(bytes));
    packStrBytes(bytes, req, 0);
    return unpackStr(temporalCall(T_OP_CAL_CANONICALIZE, req), 0).s;
  }

  function isTemporalObj(item: any): boolean {
    return item !== null && typeof item === "object" && (
      _wmHas(_pdSlots, item) || _wmHas(_ptSlots, item) || _wmHas(_pdtSlots, item) ||
      _wmHas(_pymSlots, item) || _wmHas(_pmdSlots, item) || _wmHas(_zdtSlots, item) ||
      TI.brandInstant(item) || TI.brandDuration(item)
    );
  }

  function toCalId(item: any): string {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const s = _wmGet(_pdSlots, item) || _wmGet(_pdtSlots, item) ||
        _wmGet(_pymSlots, item) || _wmGet(_pmdSlots, item) || _wmGet(_zdtSlots, item);
      if (s !== undefined) return s.cal;
      throw new _TypeError("Invalid calendar identifier");
    }
    if (typeof item !== "string") throw new _TypeError("Invalid calendar identifier");
    if (_strIndexOf(item, "[") >= 0 || (item.length > 0 && _strCharCodeAt(item, 0) >= 48 && _strCharCodeAt(item, 0) <= 57) ||
        (item.length > 6 && (_strCharCodeAt(item, 0) === 43 || _strCharCodeAt(item, 0) === 45))) {
      rejectU2212(item);
      let pt: any;
      try {
        pt = parseIsoStr(0, item);
      } catch (_e) {
        pt = parseIsoStr(KIND_PMD, item);
      }
      return pt.calendar.length > 0 ? canonCalId(pt.calendar) : "iso8601";
    }
    return canonCalId(item);
  }

  function optCalId(raw: any): string {
    if (raw === undefined) return "iso8601";
    if (typeof raw !== "string") throw new _TypeError("Calendar must be a string");
    return canonCalId(raw);
  }

  function calFromIso(cal: string, y: number, m: number, d: number): any {
    const cb = encodeUtf8(cal);
    const req = new _Uint8Array(4 + _taByteLength(cb) + 24);
    const p = packStrBytes(cb, req, 0);
    packI64(y, req, p);
    packI64(m, req, p + 8);
    packI64(d, req, p + 16);
    const res = temporalCall(T_OP_CAL_FROM_ISO, req);
    let q = 0;
    const year = unpackI64(res, q); q += 8;
    const month = unpackI64(res, q); q += 8;
    const day = unpackI64(res, q); q += 8;
    const mc = unpackStr(res, q); q = mc.next;
    const er = unpackStr(res, q); q = er.next;
    const eraYear = unpackI64(res, q); q += 8;
    const hasEra = res[q++] !== 0;
    const daysInMonth = unpackI64(res, q); q += 8;
    const daysInYear = unpackI64(res, q); q += 8;
    const monthsInYear = unpackI64(res, q); q += 8;
    const inLeapYear = res[q++] !== 0;
    const dayOfYear = unpackI64(res, q);
    return {
      year, month, day,
      monthCode: mc.s,
      era: hasEra ? er.s : undefined,
      eraYear: hasEra ? eraYear : undefined,
      daysInMonth, daysInYear, monthsInYear, inLeapYear, dayOfYear,
    };
  }

  function isoFields(y: number, m: number, d: number): any {
    const req = new _Uint8Array(24);
    packI64(y, req, 0);
    packI64(m, req, 8);
    packI64(d, req, 16);
    const res = temporalCall(T_OP_ISO_FIELDS, req);
    return {
      dow: unpackI64(res, 0),
      doy: unpackI64(res, 8),
      woy: unpackI64(res, 16),
      yow: unpackI64(res, 24),
      dim: unpackI64(res, 32),
      diy: unpackI64(res, 40),
      leap: res[48] !== 0,
    };
  }

  function calToIso(cal: string, y: number, m: number, d: number, ov: number): any {
    const cb = encodeUtf8(cal);
    const req = new _Uint8Array(4 + _taByteLength(cb) + 28);
    const p = packStrBytes(cb, req, 0);
    packI64(y, req, p);
    packI64(m, req, p + 8);
    packI64(d, req, p + 16);
    packU32(ov, req, p + 24);
    const res = temporalCall(T_OP_CAL_TO_ISO, req);
    return { y: unpackI64(res, 0), m: unpackI64(res, 8), d: unpackI64(res, 16) };
  }

  function calDateAdd(cal: string, y: number, m: number, d: number, dy: number, dm: number, dw: number, dd: number, ov: number): any {
    const cb = encodeUtf8(cal);
    const req = new _Uint8Array(4 + _taByteLength(cb) + 60);
    let p = packStrBytes(cb, req, 0);
    packI64(y, req, p); p += 8;
    packI64(m, req, p); p += 8;
    packI64(d, req, p); p += 8;
    packI64(dy, req, p); p += 8;
    packI64(dm, req, p); p += 8;
    packI64(dw, req, p); p += 8;
    packI64(dd, req, p); p += 8;
    packU32(ov, req, p);
    const res = temporalCall(T_OP_CAL_DATE_ADD, req);
    return { y: unpackI64(res, 0), m: unpackI64(res, 8), d: unpackI64(res, 16) };
  }

  function calDateUntil(cal: string, y1: number, m1: number, d1: number, y2: number, m2: number, d2: number, lu: number): any {
    const cb = encodeUtf8(cal);
    const req = new _Uint8Array(4 + _taByteLength(cb) + 52);
    let p = packStrBytes(cb, req, 0);
    packI64(y1, req, p); p += 8;
    packI64(m1, req, p); p += 8;
    packI64(d1, req, p); p += 8;
    packI64(y2, req, p); p += 8;
    packI64(m2, req, p); p += 8;
    packI64(d2, req, p); p += 8;
    packU32(lu, req, p);
    const res = temporalCall(T_OP_CAL_DATE_UNTIL, req);
    return {
      years: norm0(unpackI64(res, 0)),
      months: norm0(unpackI64(res, 8)),
      weeks: norm0(unpackI64(res, 16)),
      days: norm0(unpackI64(res, 24)),
    };
  }

  function isoDaysInMonth(y: number, m: number): number {
    if (m === 2) return ((y % 4 === 0 && y % 100 !== 0) || y % 400 === 0) ? 29 : 28;
    return (m === 4 || m === 6 || m === 9 || m === 11) ? 30 : 31;
  }

  function clamp(v: number, lo: number, hi: number, ov: number): number {
    if (v < lo) throw new _RangeError("Value out of range");
    if (v > hi) {
      if (ov === 1) throw new _RangeError("Value out of range");
      return hi;
    }
    return v;
  }

  function checkIsoDate(y: number, m: number, d: number): void {
    if (y < -271821 || y > 275760 || m < 1 || m > 12 || d < 1 || d > 31) {
      throw new _RangeError("Date out of range");
    }
    const ed = isoToEpochDays(y, m, d);
    if (ed < MIN_ISO_DAYS || ed > MAX_ISO_DAYS) throw new _RangeError("Date out of range");
  }

  function checkPdtBounds(y: number, m: number, d: number, h: number, min: number, s: number, ms: number, us: number, ns: number): void {
    if (y < -271821 || y > 275760 || m < 1 || m > 12 || d < 1 || d > 31) {
      throw new _RangeError("PlainDateTime out of range");
    }
    const cns = civilNsFromParts(y, m, d, h, min, s, ms, us, ns);
    if (cns <= MIN_EPOCH_NS - _biDayNs || cns >= MAX_EPOCH_NS + _biDayNs) {
      throw new _RangeError("PlainDateTime out of range");
    }
  }

  function checkYmBounds(y: number, m: number): void {
    const idx = y * 12 + (m - 1);
    if (idx < MIN_YM_IDX || idx > MAX_YM_IDX) throw new _RangeError("PlainYearMonth out of range");
  }

  function regulateIsoDate(y: number, m: number, d: number, ov: number): any {
    const mo = clamp(m, 1, 12, ov);
    const dy = clamp(d, 1, isoDaysInMonth(y, mo), ov);
    checkIsoDate(y, mo, dy);
    return { y: norm0(y), m: mo, d: dy };
  }

  function regulateTime(h: number, min: number, s: number, ms: number, us: number, ns: number, ov: number): any {
    return {
      h: clamp(h, 0, 23, ov),
      min: clamp(min, 0, 59, ov),
      s: clamp(s, 0, 59, ov),
      ms: clamp(ms, 0, 999, ov),
      us: clamp(us, 0, 999, ov),
      ns: clamp(ns, 0, 999, ov),
    };
  }

  function parseMonthCode(mc: string): { m: number; leap: boolean } {
    const n = mc.length;
    if (n !== 3 && n !== 4) throw new _RangeError("Invalid monthCode: " + mc);
    if (_strCharCodeAt(mc, 0) !== 77) throw new _RangeError("Invalid monthCode: " + mc);
    const d1 = _strCharCodeAt(mc, 1);
    const d2 = _strCharCodeAt(mc, 2);
    if (d1 < 48 || d1 > 57 || d2 < 48 || d2 > 57) throw new _RangeError("Invalid monthCode: " + mc);
    const num = (d1 - 48) * 10 + (d2 - 48);
    if (num < 1 || num > 13) throw new _RangeError("Invalid monthCode: " + mc);
    if (n === 4 && _strCharCodeAt(mc, 3) !== 76) throw new _RangeError("Invalid monthCode: " + mc);
    return { m: num, leap: n === 4 };
  }

  function hebrewIsLeap(y: number): boolean {
    const r = (7 * y + 1) % 19;
    return (r < 0 ? r + 19 : r) < 7;
  }

  function resolveCalDate(cal: string, y: number | undefined, m: number | undefined, mc: string | undefined, d: number, ov: number): any {
    if (y === undefined) throw new _TypeError("Missing year");
    if (m === undefined && mc === undefined) throw new _TypeError("Missing month or monthCode");
    let mo = m;
    if (mc !== undefined) {
      const parsed = parseMonthCode(mc);
      if (parsed.leap) {
        if (cal !== "hebrew" || parsed.m !== 5) throw new _RangeError("Invalid monthCode: " + mc);
        if (!hebrewIsLeap(y) && ov === 1) throw new _RangeError("Invalid monthCode for common Hebrew year: " + mc);
        const cm = 6;
        if (mo !== undefined && mo !== cm) throw new _RangeError("month and monthCode disagree");
        mo = cm;
      } else if (cal === "hebrew") {
        if (parsed.m > 12) throw new _RangeError("Invalid monthCode: " + mc);
        const cm = hebrewIsLeap(y) && parsed.m >= 6 ? parsed.m + 1 : parsed.m;
        if (mo !== undefined && mo !== cm) throw new _RangeError("month and monthCode disagree");
        mo = cm;
      } else if (cal === "coptic" || cal === "ethiopic" || cal === "ethioaa") {
        if (parsed.m > 13) throw new _RangeError("Invalid monthCode: " + mc);
        if (mo !== undefined && mo !== parsed.m) throw new _RangeError("month and monthCode disagree");
        mo = parsed.m;
      } else {
        if (parsed.m > 12) throw new _RangeError("Invalid monthCode: " + mc);
        if (mo !== undefined && mo !== parsed.m) throw new _RangeError("month and monthCode disagree");
        mo = parsed.m;
      }
    }
    if (cal === "iso8601") return regulateIsoDate(y, mo!, d, ov);
    return calToIso(cal, y, mo!, d, ov);
  }

  function todNsFromParts(h: number, min: number, s: number, ms: number, us: number, ns: number): bigint {
    return _BigInt(h) * _biHrNs + _BigInt(min) * _biMinNs + _BigInt(s) * _biSNs +
      _BigInt(ms) * _biMsNs + _BigInt(us) * _biUsNs + _BigInt(ns);
  }

  function civilNsFromParts(y: number, m: number, d: number, h: number, min: number, s: number, ms: number, us: number, ns: number): bigint {
    return isoToEpochDays(y, m, d) * _biDayNs + todNsFromParts(h, min, s, ms, us, ns);
  }

  function splitEpochNs(ns: bigint): any {
    const ed = floorDivBig(ns, _biDayNs);
    let rem = ns - ed * _biDayNs;
    const h = _Number(rem / _biHrNs); rem %= _biHrNs;
    const min = _Number(rem / _biMinNs); rem %= _biMinNs;
    const s = _Number(rem / _biSNs); rem %= _biSNs;
    const ms = _Number(rem / _biMsNs); rem %= _biMsNs;
    const us = _Number(rem / _biUsNs); rem %= _biUsNs;
    const dt = epochDaysToIso(ed);
    return { y: dt.year, m: dt.month, d: dt.day, h, min, s, ms, us, ns: _Number(rem) };
  }

  function balanceTimeNs(totalNs: bigint): any {
    const days = _Number(floorDivBig(totalNs, _biDayNs));
    let rem = totalNs - _BigInt(days) * _biDayNs;
    const h = _Number(rem / _biHrNs); rem %= _biHrNs;
    const min = _Number(rem / _biMinNs); rem %= _biMinNs;
    const s = _Number(rem / _biSNs); rem %= _biSNs;
    const ms = _Number(rem / _biMsNs); rem %= _biMsNs;
    const us = _Number(rem / _biUsNs); rem %= _biUsNs;
    return { days, h, min, s, ms, us, ns: _Number(rem) };
  }

  function cmpDate(y1: number, m1: number, d1: number, y2: number, m2: number, d2: number): number {
    if (y1 !== y2) return y1 < y2 ? -1 : 1;
    if (m1 !== m2) return m1 < m2 ? -1 : 1;
    return d1 < d2 ? -1 : d1 > d2 ? 1 : 0;
  }

  function cmpTime(a: any, b: any): number {
    const ta = todNsFromParts(a.h, a.min, a.s, a.ms, a.us, a.ns);
    const tb = todNsFromParts(b.h, b.min, b.s, b.ms, b.us, b.ns);
    return ta < tb ? -1 : ta > tb ? 1 : 0;
  }

  // ---- Time zone helpers ----

  function isOffsetTz(tzId: string): boolean {
    const c = tzId.length > 0 ? _strCharCodeAt(tzId, 0) : 0;
    return c === 43 || c === 45;
  }

  function tzZoneIdx(tzId: string): number {
    const lk = tzCall(TZ_OP_LOOKUP, encodeUtf8(tzId));
    return (lk[0] | (lk[1] << 8) | (lk[2] << 16) | (lk[3] << 24)) >>> 0;
  }

  function tzDisambigCall(tzId: string, civilSec: bigint, mode: number): bigint {
    const zi = tzZoneIdx(tzId);
    const req = new _Uint8Array(13);
    packU32(zi, req, 0);
    packI64(civilSec, req, 4);
    req[12] = mode;
    return unpackI64Big(tzCall(TZ_OP_DISAMBIGUATE, req), 0);
  }

  function tzTransition(tzId: string, op: number, sec: bigint): bigint | null {
    if (isOffsetTz(tzId) || tzId === "UTC") return null;
    const zi = tzZoneIdx(tzId);
    const req = new _Uint8Array(12);
    packU32(zi, req, 0);
    packI64(sec, req, 4);
    const res = tzCall(op, req);
    return res[0] !== 0 ? unpackI64Big(res, 1) : null;
  }

  function disambiguateDt(
    tzId: string, y: number, m: number, d: number,
    h: number, min: number, s: number, ms: number, us: number, ns: number,
    disambig: number,
  ): bigint {
    const cns = civilNsFromParts(y, m, d, h, min, s, ms, us, ns);
    if (isOffsetTz(tzId)) {
      return checkEpochNs(cns - _BigInt(parseOffsetString(tzId)));
    }
    const csec = floorDivBig(cns, _biSNs);
    const sub = cns - csec * _biSNs;
    const instSec = tzDisambigCall(tzId, csec, disambig);
    return checkEpochNs(instSec * _biSNs + sub);
  }

  function resolveZdtEpochNs(
    tzId: string, y: number, m: number, d: number,
    h: number, min: number, s: number, ms: number, us: number, ns: number,
    hasOffset: boolean, offNs: bigint, disambig: number, offsetOpt: string,
    hasZ: boolean,
  ): bigint {
    const cns = civilNsFromParts(y, m, d, h, min, s, ms, us, ns);
    if (hasZ) return checkEpochNs(cns);
    if (hasOffset && (offsetOpt === "prefer" || offsetOpt === "reject") && cns < MIN_EPOCH_NS) {
      throw new _RangeError("ZonedDateTime out of range");
    }
    if (hasOffset && offsetOpt !== "ignore") {
      const cand = cns - offNs;
      if (offsetOpt === "use") return checkEpochNs(cand);
      const actual = _BigInt(offsetAtEpochSec(tzId, floorDivBig(cand, _biSNs)));
      if (actual === offNs) return checkEpochNs(cand);
      if (offsetOpt === "reject") throw new _RangeError("Offset does not match time zone");
    }
    return disambiguateDt(tzId, y, m, d, h, min, s, ms, us, ns, disambig);
  }

  function startOfDayNs(tzId: string, y: number, m: number, d: number): bigint {
    const cns = isoToEpochDays(y, m, d) * _biDayNs;
    if (isOffsetTz(tzId)) return checkEpochNs(cns - _BigInt(parseOffsetString(tzId)));
    const csec = floorDivBig(cns, _biSNs);
    try {
      const instSec = tzDisambigCall(tzId, csec, 3 /* reject */);
      return checkEpochNs(instSec * _biSNs);
    } catch (_e) {
      // Gap at 00:00 -> return exact transition instant; fold -> return earlier instant.
      const tr = tzTransition(tzId, TZ_OP_NEXT_TRANSITION, csec - _BigInt(86400));
      if (tr !== null) {
        const offAfter = _BigInt(offsetAtEpochSec(tzId, tr));
        const localAtTr = tr + offAfter / _biSNs;
        if (localAtTr >= csec && localAtTr < csec + _BigInt(86400)) {
          return checkEpochNs(tr * _biSNs);
        }
      }
      return disambiguateDt(tzId, y, m, d, 0, 0, 0, 0, 0, 0, 1 /* earlier */);
    }
  }

  // ---- Shared formatting helper ----

  function formatIsoExt(
    kind: number, y: number, mo: number, d: number,
    h: number, min: number, s: number, ms: number, us: number, ns: number,
    hasOff: boolean, offNs: number, tzName: string, cal: string,
    calOpt: string, tzOpt: string, fracDigits: number,
  ): string {
    const fmtKind = (kind === KIND_PYM || kind === KIND_PMD) &&
      (cal !== "iso8601" || calOpt === "always" || calOpt === "critical")
      ? KIND_PD : kind;
    const sendTz = kind === KIND_ZDT && tzOpt === "auto" ? tzName : "";
    const sendCal = calOpt === "auto" && cal !== "iso8601" ? cal : "";
    const tzB = encodeUtf8(sendTz);
    const calB = encodeUtf8(sendCal);
    const req = new _Uint8Array(4 + 9 * 8 + 2 + 8 + 8 + 4 + _taByteLength(tzB) + _taByteLength(calB));
    let p = 0;
    packU32(fmtKind, req, p); p += 4;
    packI64(y, req, p); p += 8;
    packI64(mo, req, p); p += 8;
    packI64(d, req, p); p += 8;
    packI64(h, req, p); p += 8;
    packI64(min, req, p); p += 8;
    packI64(s, req, p); p += 8;
    packI64(ms, req, p); p += 8;
    packI64(us, req, p); p += 8;
    packI64(ns, req, p); p += 8;
    req[p++] = 0; // hasZ
    req[p++] = hasOff ? 1 : 0;
    packI64(hasOff ? offNs : 0, req, p); p += 8;
    p = packStrBytes(tzB, req, p);
    p = packStrBytes(calB, req, p);
    packU32(fracDigits === -2 ? 0 : fracDigits, req, p);
    let out = unpackStr(temporalCall(T_OP_FORMAT_ISO, req), 0).s;
    if (fracDigits === -2) {
      if (kind === KIND_PT && out.length >= 8) {
        out = _strSlice(out, 0, 5);
      } else {
        const tp = _strIndexOf(out, "T");
        if (tp >= 0 && out.length >= tp + 9) {
          out = _strSlice(out, 0, tp + 6) + _strSlice(out, tp + 9);
        }
      }
    }
    if (kind === KIND_ZDT && tzOpt === "critical") out += "[!" + tzName + "]";
    if (calOpt === "always") out += "[u-ca=" + cal + "]";
    else if (calOpt === "critical") out += "[!u-ca=" + cal + "]";
    return out;
  }

  function formatTimePrecision(opts: any, isZdtOrPdt: boolean): any {
    const calOpt = isZdtOrPdt ? getOption(opts, "calendarName", "string", CAL_NAME_MODES, "auto") : "never";
    const fsd = getFractionalSecondDigits(opts);
    const mode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "time", undefined, null);
    if (smallest === "hour") throw new _RangeError("Invalid smallestUnit: hour");
    const prec = toSecondsStringPrecision(smallest, fsd);
    return { calOpt, mode, prec };
  }

  // ---- Shared field readers (TC39 alphabetical order) ----

  function readDateFields(obj: any): any {
    const calRaw = obj.calendar;
    const cal = calRaw === undefined ? "iso8601" : toCalId(calRaw);
    const dayRaw = obj.day;
    const monthRaw = obj.month;
    const mcRaw = obj.monthCode;
    const yearRaw = obj.year;
    if (dayRaw === undefined && monthRaw === undefined && mcRaw === undefined && yearRaw === undefined) {
      throw new _TypeError("Missing date fields");
    }
    const day = dayRaw === undefined ? undefined : toIntegerWithTruncation(dayRaw);
    const month = monthRaw === undefined ? undefined : toIntegerWithTruncation(monthRaw);
    if (mcRaw !== undefined && typeof mcRaw !== "string" && (mcRaw === null || typeof mcRaw !== "object")) {
      throw new _TypeError("monthCode must be a string");
    }
    const mc = mcRaw === undefined ? undefined : toStringStrict(mcRaw);
    const year = yearRaw === undefined ? undefined : toIntegerWithTruncation(yearRaw);
    return { cal, hasCal: calRaw !== undefined, year, month, mc, day };
  }

  function readTimeFields(obj: any): any {
    const h = obj.hour;
    const us = obj.microsecond;
    const ms = obj.millisecond;
    const min = obj.minute;
    const ns = obj.nanosecond;
    const s = obj.second;
    const any = h !== undefined || us !== undefined || ms !== undefined || min !== undefined || ns !== undefined || s !== undefined;
    return {
      any,
      h: h === undefined ? undefined : toIntegerWithTruncation(h),
      min: min === undefined ? undefined : toIntegerWithTruncation(min),
      s: s === undefined ? undefined : toIntegerWithTruncation(s),
      ms: ms === undefined ? undefined : toIntegerWithTruncation(ms),
      us: us === undefined ? undefined : toIntegerWithTruncation(us),
      ns: ns === undefined ? undefined : toIntegerWithTruncation(ns),
    };
  }

  // ---- Shared getter installers ----

  function installCalGetters(proto: any, getDate: any, withIsoExtras: boolean, withDay: boolean, withYearMonth: boolean): void {
    defineGetter(proto, "calendarId", function (this: any): string {
      return getDate(this).cal;
    });
    if (withYearMonth) {
      defineGetter(proto, "era", function (this: any): any {
        const s = getDate(this);
        return s.cal === "iso8601" ? undefined : calFromIso(s.cal, s.y, s.m, s.d).era;
      });
      defineGetter(proto, "eraYear", function (this: any): any {
        const s = getDate(this);
        return s.cal === "iso8601" ? undefined : calFromIso(s.cal, s.y, s.m, s.d).eraYear;
      });
      defineGetter(proto, "year", function (this: any): number {
        const s = getDate(this);
        return s.cal === "iso8601" ? s.y : calFromIso(s.cal, s.y, s.m, s.d).year;
      });
      defineGetter(proto, "month", function (this: any): number {
        const s = getDate(this);
        return s.cal === "iso8601" ? s.m : calFromIso(s.cal, s.y, s.m, s.d).month;
      });
    }
    defineGetter(proto, "monthCode", function (this: any): string {
      const s = getDate(this);
      return calFromIso(s.cal, s.y, s.m, s.d).monthCode;
    });
    if (withDay) {
      defineGetter(proto, "day", function (this: any): number {
        const s = getDate(this);
        return s.cal === "iso8601" ? s.d : calFromIso(s.cal, s.y, s.m, s.d).day;
      });
    }
    if (withIsoExtras) {
      defineGetter(proto, "dayOfWeek", function (this: any): number {
        const s = getDate(this);
        return isoFields(s.y, s.m, s.d).dow;
      });
      defineGetter(proto, "dayOfYear", function (this: any): number {
        const s = getDate(this);
        return calFromIso(s.cal, s.y, s.m, s.d).dayOfYear;
      });
      defineGetter(proto, "weekOfYear", function (this: any): any {
        const s = getDate(this);
        return s.cal === "iso8601" ? isoFields(s.y, s.m, s.d).woy : undefined;
      });
      defineGetter(proto, "yearOfWeek", function (this: any): any {
        const s = getDate(this);
        return s.cal === "iso8601" ? isoFields(s.y, s.m, s.d).yow : undefined;
      });
      defineGetter(proto, "daysInWeek", function (this: any): number {
        getDate(this);
        return 7;
      });
    }
    if (withYearMonth) {
      defineGetter(proto, "daysInMonth", function (this: any): number {
        const s = getDate(this);
        return calFromIso(s.cal, s.y, s.m, s.d).daysInMonth;
      });
      defineGetter(proto, "daysInYear", function (this: any): number {
        const s = getDate(this);
        return calFromIso(s.cal, s.y, s.m, s.d).daysInYear;
      });
      defineGetter(proto, "monthsInYear", function (this: any): number {
        const s = getDate(this);
        return calFromIso(s.cal, s.y, s.m, s.d).monthsInYear;
      });
      defineGetter(proto, "inLeapYear", function (this: any): boolean {
        const s = getDate(this);
        return calFromIso(s.cal, s.y, s.m, s.d).inLeapYear;
      });
    }
  }

  function installTimeGetters(proto: any, getTime: any): void {
    const names = ["hour", "minute", "second", "millisecond", "microsecond", "nanosecond"];
    const keys = ["h", "min", "s", "ms", "us", "ns"];
    for (let i = 0; i < 6; i++) {
      const k = keys[i];
      defineGetter(proto, names[i], function (this: any): number {
        return getTime(this)[k];
      });
    }
  }

  function valueOfThrow(typeName: string): any {
    return function (): void {
      throw new _TypeError("Cannot convert Temporal." + typeName + " to a primitive value");
    };
  }

  // ---- PlainDate ----

  function makePD(y: number, m: number, d: number, cal: string, proto?: any): any {
    checkIsoDate(y, m, d);
    const obj = _objectCreate(proto || PlainDateProto);
    _wmSet(_pdSlots, obj, { y: norm0(y), m, d, cal });
    return obj;
  }

  function toPD(item: any, options?: any): any {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const pd = _wmGet(_pdSlots, item);
      if (pd !== undefined) {
        getOverflow(getOptionsObject(options));
        return pd;
      }
      const pdt = _wmGet(_pdtSlots, item);
      if (pdt !== undefined) {
        getOverflow(getOptionsObject(options));
        return { y: pdt.y, m: pdt.m, d: pdt.d, cal: pdt.cal };
      }
      const zdt = _wmGet(_zdtSlots, item);
      if (zdt !== undefined) {
        getOverflow(getOptionsObject(options));
        const off = offsetAtEpochSec(zdt.tz, floorDivBig(zdt.ns, _biSNs));
        const p = splitEpochNs(zdt.ns + _BigInt(off));
        return { y: p.y, m: p.m, d: p.d, cal: zdt.cal };
      }
      const f = readDateFields(item);
      if (f.year === undefined || (f.month === undefined && f.mc === undefined) || f.day === undefined) {
        throw new _TypeError("Missing required date fields");
      }
      const ov = getOverflow(getOptionsObject(options));
      const dt = resolveCalDate(f.cal, f.year, f.month, f.mc, f.day, ov);
      return { y: dt.y, m: dt.m, d: dt.d, cal: f.cal };
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or date-like object");
    rejectU2212(item);
    getOverflow(getOptionsObject(options));
    const pt = parseIsoStr(KIND_PD, item);
    if (pt.hasOff && !pt.hasTime) throw new _RangeError("UTC offset without time is not valid");
    const cal = pt.calendar.length > 0 ? canonCalId(pt.calendar) : "iso8601";
    return { y: pt.year, m: pt.month, d: pt.day, cal };
  }

  function PlainDate(this: any, isoYear: any, isoMonth: any, isoDay: any, calendar?: any): any {
    if (!new.target) throw new _TypeError("Temporal.PlainDate requires 'new'");
    const y = toIntegerWithTruncation(isoYear);
    const m = toIntegerWithTruncation(isoMonth);
    const d = toIntegerWithTruncation(isoDay);
    const cal = optCalId(calendar);
    checkIsoDate(y, m, d);
    const self = createFromCtor(new.target, PlainDateProto);
    _wmSet(_pdSlots, self, { y: norm0(y), m, d, cal });
    return self;
  }
  const PlainDateProto = PlainDate.prototype;

  defineMethod(PlainDate, "from", function (item: any, options?: any): any {
    const s = toPD(item, options);
    return makePD(s.y, s.m, s.d, s.cal);
  }, 1);

  defineMethod(PlainDate, "compare", function (one: any, two: any): number {
    const a = toPD(one);
    const b = toPD(two);
    return cmpDate(a.y, a.m, a.d, b.y, b.m, b.d);
  }, 2);

  installCalGetters(PlainDateProto, (s: any) => reqSlot(_pdSlots, s), true, true, true);

  defineMethod(PlainDateProto, "toPlainYearMonth", function (this: any): any {
    const s = reqSlot(_pdSlots, this);
    const iso = s.cal === "iso8601" ? { y: s.y, m: s.m, d: 1 } : calToIso(s.cal, calFromIso(s.cal, s.y, s.m, s.d).year, calFromIso(s.cal, s.y, s.m, s.d).month, 1, 0);
    return makePYM(iso.y, iso.m, iso.d, s.cal);
  }, 0);

  defineMethod(PlainDateProto, "toPlainMonthDay", function (this: any): any {
    const s = reqSlot(_pdSlots, this);
    if (s.cal === "iso8601") return makePMD(1972, s.m, s.d, "iso8601");
    return makePMD(s.y, s.m, s.d, s.cal);
  }, 0);

  function mergeDateWith(s: any, like: any, opts: any): any {
    if (like === null || typeof like !== "object" || isTemporalObj(like)) throw new _TypeError("Expected a date-like object");
    if (like.calendar !== undefined || like.timeZone !== undefined) throw new _TypeError("calendar and timeZone are not allowed in with()");
    const cf = s.cal === "iso8601" ? null : calFromIso(s.cal, s.y, s.m, s.d);
    const curY = cf ? cf.year : s.y;
    const curM = cf ? cf.month : s.m;
    const curD = cf ? cf.day : s.d;
    const dR = like.day;
    const mR = like.month;
    const mcR = like.monthCode;
    const yR = like.year;
    if (dR === undefined && mR === undefined && mcR === undefined && yR === undefined) {
      throw new _TypeError("with() requires at least one date property");
    }
    const d = dR === undefined ? curD : toIntegerWithTruncation(dR);
    const m = mR === undefined ? (mcR === undefined ? curM : undefined) : toIntegerWithTruncation(mR);
    const mc = mcR === undefined ? undefined : toStringStrict(mcR);
    const y = yR === undefined ? curY : toIntegerWithTruncation(yR);
    const ov = getOverflow(opts);
    return resolveCalDate(s.cal, y, m, mc, d, ov);
  }

  defineMethod(PlainDateProto, "with", function (this: any, like: any, options?: any): any {
    const s = reqSlot(_pdSlots, this);
    const dt = mergeDateWith(s, like, getOptionsObject(options));
    return makePD(dt.y, dt.m, dt.d, s.cal);
  }, 1);

  defineMethod(PlainDateProto, "withCalendar", function (this: any, calLike: any): any {
    const s = reqSlot(_pdSlots, this);
    return makePD(s.y, s.m, s.d, toCalId(calLike));
  }, 1);

  function addDateDur(s: any, durLike: any, sign: number, opts: any): any {
    const d = toDurationRecord(durLike);
    const ov = getOverflow(opts);
    const daysCarry = _Number(durationTimeNs(d) / _biDayNs);
    return calDateAdd(s.cal, s.y, s.m, s.d, d.years * sign, d.months * sign, d.weeks * sign, daysCarry * sign, ov);
  }

  defineMethod(PlainDateProto, "add", function (this: any, durLike: any, options?: any): any {
    const s = reqSlot(_pdSlots, this);
    const dt = addDateDur(s, durLike, 1, getOptionsObject(options));
    return makePD(dt.y, dt.m, dt.d, s.cal);
  }, 1);

  defineMethod(PlainDateProto, "subtract", function (this: any, durLike: any, options?: any): any {
    const s = reqSlot(_pdSlots, this);
    const dt = addDateDur(s, durLike, -1, getOptionsObject(options));
    return makePD(dt.y, dt.m, dt.d, s.cal);
  }, 1);

  function pickRoundedBound(sg: number, lo: number, inc: number, num: bigint, span: bigint, mode: number): boolean {
    if (num === _bi0) return false;
    const cmpHalf = num * _BigInt(2) - span;
    if (mode === 0) return sg > 0;
    if (mode === 1) return sg < 0;
    if (mode === 2) return true;
    if (mode === 3) return false;
    if (mode === 4) return cmpHalf > _bi0 || (cmpHalf === _bi0 && sg > 0);
    if (mode === 5) return cmpHalf > _bi0 || (cmpHalf === _bi0 && sg < 0);
    if (mode === 6) return cmpHalf >= _bi0;
    if (mode === 7) return cmpHalf > _bi0;
    return cmpHalf > _bi0 || (cmpHalf === _bi0 && (_mathTrunc(lo / inc) & 1) !== 0);
  }

  function diffDates(isSince: boolean, a: any, b: any, opts: any): any {
    if (a.cal !== b.cal) throw new _RangeError("Cannot compute difference with different calendars");
    const largestOpt = getTemporalUnit(opts, "largestUnit", "date", "auto", "auto");
    const inc = getRoundingIncrement(opts);
    const rawMode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "date", "day", null);
    const sIdx = UNIT_INDEX[smallest];
    const lIdx = largestOpt === "auto" ? (sIdx < 3 ? sIdx : 3) : UNIT_INDEX[largestOpt];
    if (lIdx > sIdx) throw new _RangeError("largestUnit must be >= smallestUnit");
    const mode = isSince ? negateRoundingMode(rawMode) : rawMode;
    const sg = isSince ? -1 : 1;
    const edA = isoToEpochDays(a.y, a.m, a.d);
    const edB = isoToEpochDays(b.y, b.m, b.d);
    if (edA === edB) return makeDuration(0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    const dir = edB > edA ? 1 : -1;
    const raw = calDateUntil(a.cal, a.y, a.m, a.d, b.y, b.m, b.d, lIdx);
    let y = raw.years, mo = raw.months, w = raw.weeks, dy = raw.days;
    if (sIdx === 3) {
      if (inc > 1) {
        const lo = _mathTrunc(dy / inc) * inc;
        const hi = lo + dir * inc;
        const num = _BigInt(dir > 0 ? dy - lo : lo - dy);
        if (pickRoundedBound(dir, lo, inc, num, _BigInt(inc), mode)) dy = hi; else dy = lo;
      }
      return makeDuration(y * sg, mo * sg, w * sg, dy * sg, 0, 0, 0, 0, 0, 0);
    }
    if (sIdx === 2) {
      if (lIdx === 2) {
        const totD = _Number(edB - edA);
        const totW = _mathTrunc(totD / 7);
        const lo = _mathTrunc(totW / inc) * inc;
        const hi = lo + dir * inc;
        const num = _BigInt(dir > 0 ? totD - lo * 7 : lo * 7 - totD);
        w = pickRoundedBound(dir, lo, inc, num, _BigInt(inc * 7), mode) ? hi : lo;
        return makeDuration(0, 0, w * sg, 0, 0, 0, 0, 0, 0, 0);
      }
      if (dy !== 0 || inc !== 1) {
        const base = calDateAdd(a.cal, a.y, a.m, a.d, y, mo, 0, 0, 0);
        const totD = _Number(edB - isoToEpochDays(base.y, base.m, base.d));
        const totW = _mathTrunc(totD / 7);
        const lo = _mathTrunc(totW / inc) * inc;
        const hi = lo + dir * inc;
        const num = _BigInt(dir > 0 ? totD - lo * 7 : lo * 7 - totD);
        w = pickRoundedBound(dir, lo, inc, num, _BigInt(inc * 7), mode) ? hi : lo;
      }
      return makeDuration(y * sg, mo * sg, w * sg, 0, 0, 0, 0, 0, 0, 0);
    }
    if (sIdx === 1) {
      if (lIdx === 1) {
        const lo = _mathTrunc(mo / inc) * inc;
        const hi = lo + dir * inc;
        const dLo = calDateAdd(a.cal, a.y, a.m, a.d, 0, lo, 0, 0, 0);
        const dHi = calDateAdd(a.cal, a.y, a.m, a.d, 0, hi, 0, 0, 0);
        const eLo = isoToEpochDays(dLo.y, dLo.m, dLo.d);
        const eHi = isoToEpochDays(dHi.y, dHi.m, dHi.d);
        const span = dir > 0 ? eHi - eLo : eLo - eHi;
        const num = dir > 0 ? edB - eLo : eLo - edB;
        mo = pickRoundedBound(dir, lo, inc, num, span, mode) ? hi : lo;
        return makeDuration(0, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
      }
      if (dy !== 0 || inc !== 1) {
        const lo = _mathTrunc(mo / inc) * inc;
        const hi = lo + dir * inc;
        const dLo = calDateAdd(a.cal, a.y, a.m, a.d, y, lo, 0, 0, 0);
        const dHi = calDateAdd(a.cal, a.y, a.m, a.d, y, hi, 0, 0, 0);
        const eLo = isoToEpochDays(dLo.y, dLo.m, dLo.d);
        const eHi = isoToEpochDays(dHi.y, dHi.m, dHi.d);
        const span = dir > 0 ? eHi - eLo : eLo - eHi;
        const num = dir > 0 ? edB - eLo : eLo - edB;
        mo = pickRoundedBound(dir, lo, inc, num, span, mode) ? hi : lo;
      }
      return makeDuration(y * sg, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
    }
    // sIdx === 0 (years)
    const lo = _mathTrunc(y / inc) * inc;
    const hi = lo + dir * inc;
    const dLo = calDateAdd(a.cal, a.y, a.m, a.d, lo, 0, 0, 0, 0);
    const dHi = calDateAdd(a.cal, a.y, a.m, a.d, hi, 0, 0, 0, 0);
    const eLo = isoToEpochDays(dLo.y, dLo.m, dLo.d);
    const eHi = isoToEpochDays(dHi.y, dHi.m, dHi.d);
    const span = dir > 0 ? eHi - eLo : eLo - eHi;
    const num = dir > 0 ? edB - eLo : eLo - edB;
    y = pickRoundedBound(dir, lo, inc, num, span, mode) ? hi : lo;
    return makeDuration(y * sg, 0, 0, 0, 0, 0, 0, 0, 0, 0);
  }

  defineMethod(PlainDateProto, "until", function (this: any, other: any, options?: any): any {
    return diffDates(false, reqSlot(_pdSlots, this), toPD(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainDateProto, "since", function (this: any, other: any, options?: any): any {
    return diffDates(true, reqSlot(_pdSlots, this), toPD(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainDateProto, "equals", function (this: any, other: any): boolean {
    const a = reqSlot(_pdSlots, this);
    const b = toPD(other);
    return a.y === b.y && a.m === b.m && a.d === b.d && a.cal === b.cal;
  }, 1);

  defineMethod(PlainDateProto, "toPlainDateTime", function (this: any, ptLike?: any): any {
    const s = reqSlot(_pdSlots, this);
    const t = ptLike === undefined ? { h: 0, min: 0, s: 0, ms: 0, us: 0, ns: 0 } : toPT(ptLike);
    return makePDT(s.y, s.m, s.d, t.h, t.min, t.s, t.ms, t.us, t.ns, s.cal);
  }, 0);

  defineMethod(PlainDateProto, "toZonedDateTime", function (this: any, item: any): any {
    const s = reqSlot(_pdSlots, this);
    let tzId: string;
    let pt: any = null;
    if (item !== null && typeof item === "object" && !(_wmGet(_zdtSlots, item))) {
      const tzRaw = item.timeZone;
      if (tzRaw === undefined) throw new _TypeError("timeZone is required");
      tzId = parseTimeZoneId(tzRaw);
      if (item.plainTime !== undefined) pt = toPT(item.plainTime);
    } else {
      tzId = parseTimeZoneId(item);
    }
    const ns = pt === null ? startOfDayNs(tzId, s.y, s.m, s.d) : disambiguateDt(tzId, s.y, s.m, s.d, pt.h, pt.min, pt.s, pt.ms, pt.us, pt.ns, 0);
    return makeZDT(ns, tzId, s.cal);
  }, 1);

  defineMethod(PlainDateProto, "toString", function (this: any, options?: any): string {
    const s = reqSlot(_pdSlots, this);
    const calOpt = getOption(getOptionsObject(options), "calendarName", "string", CAL_NAME_MODES, "auto");
    return formatIsoExt(KIND_PD, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, calOpt, "never", -1);
  }, 0);

  defineMethod(PlainDateProto, "toJSON", function (this: any): string {
    const s = reqSlot(_pdSlots, this);
    return formatIsoExt(KIND_PD, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainDateProto, "toLocaleString", function (this: any): string {
    const s = reqSlot(_pdSlots, this);
    return formatIsoExt(KIND_PD, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainDateProto, "valueOf", valueOfThrow("PlainDate"), 0);

  // ---- PlainTime ----

  function makePT(h: number, min: number, s: number, ms: number, us: number, ns: number, proto?: any): any {
    const obj = _objectCreate(proto || PlainTimeProto);
    _wmSet(_ptSlots, obj, { h, min, s, ms, us, ns });
    return obj;
  }

  function toPT(item: any, options?: any): any {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const pt = _wmGet(_ptSlots, item);
      if (pt !== undefined) {
        getOverflow(getOptionsObject(options));
        return pt;
      }
      const pdt = _wmGet(_pdtSlots, item);
      if (pdt !== undefined) {
        getOverflow(getOptionsObject(options));
        return { h: pdt.h, min: pdt.min, s: pdt.s, ms: pdt.ms, us: pdt.us, ns: pdt.ns };
      }
      const zdt = _wmGet(_zdtSlots, item);
      if (zdt !== undefined) {
        getOverflow(getOptionsObject(options));
        const off = offsetAtEpochSec(zdt.tz, floorDivBig(zdt.ns, _biSNs));
        const p = splitEpochNs(zdt.ns + _BigInt(off));
        return { h: p.h, min: p.min, s: p.s, ms: p.ms, us: p.us, ns: p.ns };
      }
      const tf = readTimeFields(item);
      if (!tf.any) throw new _TypeError("Missing time fields");
      const ov = getOverflow(getOptionsObject(options));
      return regulateTime(tf.h || 0, tf.min || 0, tf.s || 0, tf.ms || 0, tf.us || 0, tf.ns || 0, ov);
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or time-like object");
    rejectU2212(item);
    getOverflow(getOptionsObject(options));
    // Reject ambiguous YYYY-MM / MM-DD forms without T prefix (e.g. "2021-12", "12-15").
    const c0 = item.length > 0 ? _strCharCodeAt(item, 0) : 0;
    if (c0 !== 84 && c0 !== 116 && _strIndexOf(item, "T") < 0 && _strIndexOf(item, "t") < 0 &&
        _strIndexOf(item, " ") < 0 && _strIndexOf(item, ":") < 0 && item.length >= 5) {
      const hPos = _strIndexOf(item, "-");
      const tail = hPos >= 0 ? hPos + 3 : 0;
      if ((hPos === 2 || hPos === 4) && (item.length === tail || _strCharCodeAt(item, tail) === 91)) {
        let allDig = true;
        for (let i = 0; i < hPos; i++) {
          const c = _strCharCodeAt(item, i);
          if (c < 48 || c > 57) { allDig = false; break; }
        }
        if (allDig) throw new _RangeError("Ambiguous time string requires T prefix: " + item);
      }
    }
    const p = parseIsoStr(KIND_PT, item);
    return { h: p.hour, min: p.minute, s: p.second, ms: p.ms, us: p.us, ns: p.ns };
  }

  function PlainTime(this: any, hour?: any, minute?: any, second?: any, ms?: any, us?: any, ns?: any): any {
    if (!new.target) throw new _TypeError("Temporal.PlainTime requires 'new'");
    const t = regulateTime(
      hour === undefined ? 0 : toIntegerWithTruncation(hour),
      minute === undefined ? 0 : toIntegerWithTruncation(minute),
      second === undefined ? 0 : toIntegerWithTruncation(second),
      ms === undefined ? 0 : toIntegerWithTruncation(ms),
      us === undefined ? 0 : toIntegerWithTruncation(us),
      ns === undefined ? 0 : toIntegerWithTruncation(ns),
      1,
    );
    const self = createFromCtor(new.target, PlainTimeProto);
    _wmSet(_ptSlots, self, t);
    return self;
  }
  const PlainTimeProto = PlainTime.prototype;

  defineMethod(PlainTime, "from", function (item: any, options?: any): any {
    const t = toPT(item, options);
    return makePT(t.h, t.min, t.s, t.ms, t.us, t.ns);
  }, 1);

  defineMethod(PlainTime, "compare", function (one: any, two: any): number {
    return cmpTime(toPT(one), toPT(two));
  }, 2);

  installTimeGetters(PlainTimeProto, (s: any) => reqSlot(_ptSlots, s));

  defineMethod(PlainTimeProto, "with", function (this: any, like: any, options?: any): any {
    const cur = reqSlot(_ptSlots, this);
    if (like === null || typeof like !== "object" || isTemporalObj(like)) throw new _TypeError("Expected a time-like object");
    if (like.calendar !== undefined || like.timeZone !== undefined) throw new _TypeError("calendar and timeZone are not allowed in with()");
    const tf = readTimeFields(like);
    if (!tf.any) throw new _TypeError("with() requires at least one time property");
    const ov = getOverflow(getOptionsObject(options));
    const t = regulateTime(
      tf.h === undefined ? cur.h : tf.h,
      tf.min === undefined ? cur.min : tf.min,
      tf.s === undefined ? cur.s : tf.s,
      tf.ms === undefined ? cur.ms : tf.ms,
      tf.us === undefined ? cur.us : tf.us,
      tf.ns === undefined ? cur.ns : tf.ns,
      ov,
    );
    return makePT(t.h, t.min, t.s, t.ms, t.us, t.ns);
  }, 1);

  function addTimeDur(t: any, durLike: any, sign: bigint): any {
    const d = toDurationRecord(durLike);
    const total = todNsFromParts(t.h, t.min, t.s, t.ms, t.us, t.ns) + durationTimeNs(d) * sign;
    return balanceTimeNs(total);
  }

  defineMethod(PlainTimeProto, "add", function (this: any, durLike: any): any {
    const t = addTimeDur(reqSlot(_ptSlots, this), durLike, _bi1);
    return makePT(t.h, t.min, t.s, t.ms, t.us, t.ns);
  }, 1);

  defineMethod(PlainTimeProto, "subtract", function (this: any, durLike: any): any {
    const t = addTimeDur(reqSlot(_ptSlots, this), durLike, -_bi1);
    return makePT(t.h, t.min, t.s, t.ms, t.us, t.ns);
  }, 1);

  function diffTimes(isSince: boolean, a: any, b: any, opts: any): any {
    const largestOpt = getTemporalUnit(opts, "largestUnit", "time", "auto", "auto");
    const inc = getRoundingIncrement(opts);
    const rawMode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "time", "nanosecond", null);
    const sIdx = UNIT_INDEX[smallest];
    const lIdx = largestOpt === "auto" ? (sIdx < 4 ? sIdx : 4) : UNIT_INDEX[largestOpt];
    if (lIdx > sIdx) throw new _RangeError("largestUnit must be >= smallestUnit");
    validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const mode = isSince ? negateRoundingMode(rawMode) : rawMode;
    const rawDiff = todNsFromParts(b.h, b.min, b.s, b.ms, b.us, b.ns) - todNsFromParts(a.h, a.min, a.s, a.ms, a.us, a.ns);
    const rounded = roundI128(rawDiff, _BigInt(inc) * UNIT_NS[sIdx], mode);
    return balanceTimeDurationToObj(isSince ? -rounded : rounded, lIdx);
  }

  defineMethod(PlainTimeProto, "until", function (this: any, other: any, options?: any): any {
    return diffTimes(false, reqSlot(_ptSlots, this), toPT(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainTimeProto, "since", function (this: any, other: any, options?: any): any {
    return diffTimes(true, reqSlot(_ptSlots, this), toPT(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainTimeProto, "round", function (this: any, roundTo: any): any {
    const t = reqSlot(_ptSlots, this);
    if (roundTo === undefined) throw new _TypeError("roundTo is required");
    let opts: any;
    if (typeof roundTo === "string") { opts = _objectCreate(null); opts.smallestUnit = roundTo; }
    else opts = getOptionsObject(roundTo);
    const inc = getRoundingIncrement(opts);
    const mode = getRoundingMode(opts, "halfExpand");
    const smallest = getTemporalUnit(opts, "smallestUnit", "time", "REQUIRED", null);
    const sIdx = UNIT_INDEX[smallest];
    validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const r = balanceTimeNs(roundI128(todNsFromParts(t.h, t.min, t.s, t.ms, t.us, t.ns), _BigInt(inc) * UNIT_NS[sIdx], mode));
    return makePT(r.h, r.min, r.s, r.ms, r.us, r.ns);
  }, 1);

  defineMethod(PlainTimeProto, "equals", function (this: any, other: any): boolean {
    const a = reqSlot(_ptSlots, this);
    const b = toPT(other);
    return cmpTime(a, b) === 0;
  }, 1);

  defineMethod(PlainTimeProto, "toString", function (this: any, options?: any): string {
    const t = reqSlot(_ptSlots, this);
    const fp = formatTimePrecision(getOptionsObject(options), false);
    const r = balanceTimeNs(roundI128(todNsFromParts(t.h, t.min, t.s, t.ms, t.us, t.ns), _BigInt(fp.prec.increment) * UNIT_NS[UNIT_INDEX[fp.prec.unit]], fp.mode));
    return formatIsoExt(KIND_PT, 1972, 1, 1, r.h, r.min, r.s, r.ms, r.us, r.ns, false, 0, "", "iso8601", "never", "never", fp.prec.precision);
  }, 0);

  defineMethod(PlainTimeProto, "toJSON", function (this: any): string {
    const t = reqSlot(_ptSlots, this);
    return formatIsoExt(KIND_PT, 1972, 1, 1, t.h, t.min, t.s, t.ms, t.us, t.ns, false, 0, "", "iso8601", "never", "never", -1);
  }, 0);

  defineMethod(PlainTimeProto, "toLocaleString", function (this: any): string {
    const t = reqSlot(_ptSlots, this);
    return formatIsoExt(KIND_PT, 1972, 1, 1, t.h, t.min, t.s, t.ms, t.us, t.ns, false, 0, "", "iso8601", "never", "never", -1);
  }, 0);

  defineMethod(PlainTimeProto, "valueOf", valueOfThrow("PlainTime"), 0);

  // ---- PlainDateTime ----

  function makePDT(y: number, m: number, d: number, h: number, min: number, s: number, ms: number, us: number, ns: number, cal: string, proto?: any): any {
    checkPdtBounds(y, m, d, h, min, s, ms, us, ns);
    const obj = _objectCreate(proto || PlainDateTimeProto);
    _wmSet(_pdtSlots, obj, { y: norm0(y), m, d, h, min, s, ms, us, ns, cal });
    return obj;
  }

  function toPDT(item: any, options?: any): any {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const pdt = _wmGet(_pdtSlots, item);
      if (pdt !== undefined) { getOverflow(getOptionsObject(options)); return pdt; }
      const pd = _wmGet(_pdSlots, item);
      if (pd !== undefined) {
        getOverflow(getOptionsObject(options));
        return { y: pd.y, m: pd.m, d: pd.d, h: 0, min: 0, s: 0, ms: 0, us: 0, ns: 0, cal: pd.cal };
      }
      const zdt = _wmGet(_zdtSlots, item);
      if (zdt !== undefined) {
        getOverflow(getOptionsObject(options));
        const off = offsetAtEpochSec(zdt.tz, floorDivBig(zdt.ns, _biSNs));
        const p = splitEpochNs(zdt.ns + _BigInt(off));
        return { y: p.y, m: p.m, d: p.d, h: p.h, min: p.min, s: p.s, ms: p.ms, us: p.us, ns: p.ns, cal: zdt.cal };
      }
      const df = readDateFields(item);
      if (df.year === undefined || (df.month === undefined && df.mc === undefined) || df.day === undefined) {
        throw new _TypeError("Missing required date fields");
      }
      const tf = readTimeFields(item);
      const ov = getOverflow(getOptionsObject(options));
      const dt = resolveCalDate(df.cal, df.year, df.month, df.mc, df.day, ov);
      const t = regulateTime(tf.h || 0, tf.min || 0, tf.s || 0, tf.ms || 0, tf.us || 0, tf.ns || 0, ov);
      checkPdtBounds(dt.y, dt.m, dt.d, t.h, t.min, t.s, t.ms, t.us, t.ns);
      return { y: dt.y, m: dt.m, d: dt.d, h: t.h, min: t.min, s: t.s, ms: t.ms, us: t.us, ns: t.ns, cal: df.cal };
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or datetime-like object");
    rejectU2212(item);
    getOverflow(getOptionsObject(options));
    const p = parseIsoStr(KIND_PDT, item);
    if (p.hasOff && !p.hasTime) throw new _RangeError("UTC offset without time is not valid");
    checkPdtBounds(p.year, p.month, p.day, p.hour, p.minute, p.second, p.ms, p.us, p.ns);
    const cal = p.calendar.length > 0 ? canonCalId(p.calendar) : "iso8601";
    return { y: p.year, m: p.month, d: p.day, h: p.hour, min: p.minute, s: p.second, ms: p.ms, us: p.us, ns: p.ns, cal };
  }

  function PlainDateTime(this: any, y: any, m: any, d: any, h?: any, min?: any, s?: any, ms?: any, us?: any, ns?: any, calendar?: any): any {
    if (!new.target) throw new _TypeError("Temporal.PlainDateTime requires 'new'");
    const yr = toIntegerWithTruncation(y);
    const mo = toIntegerWithTruncation(m);
    const dy = toIntegerWithTruncation(d);
    const t = regulateTime(
      h === undefined ? 0 : toIntegerWithTruncation(h),
      min === undefined ? 0 : toIntegerWithTruncation(min),
      s === undefined ? 0 : toIntegerWithTruncation(s),
      ms === undefined ? 0 : toIntegerWithTruncation(ms),
      us === undefined ? 0 : toIntegerWithTruncation(us),
      ns === undefined ? 0 : toIntegerWithTruncation(ns),
      1,
    );
    const cal = optCalId(calendar);
    checkIsoDate(yr, mo, dy);
    checkPdtBounds(yr, mo, dy, t.h, t.min, t.s, t.ms, t.us, t.ns);
    const self = createFromCtor(new.target, PlainDateTimeProto);
    _wmSet(_pdtSlots, self, { y: norm0(yr), m: mo, d: dy, h: t.h, min: t.min, s: t.s, ms: t.ms, us: t.us, ns: t.ns, cal });
    return self;
  }
  const PlainDateTimeProto = PlainDateTime.prototype;

  defineMethod(PlainDateTime, "from", function (item: any, options?: any): any {
    const s = toPDT(item, options);
    return makePDT(s.y, s.m, s.d, s.h, s.min, s.s, s.ms, s.us, s.ns, s.cal);
  }, 1);

  defineMethod(PlainDateTime, "compare", function (one: any, two: any): number {
    const a = toPDT(one);
    const b = toPDT(two);
    const dc = cmpDate(a.y, a.m, a.d, b.y, b.m, b.d);
    return dc !== 0 ? dc : cmpTime(a, b);
  }, 2);

  installCalGetters(PlainDateTimeProto, (s: any) => reqSlot(_pdtSlots, s), true, true, true);
  installTimeGetters(PlainDateTimeProto, (s: any) => reqSlot(_pdtSlots, s));

  defineMethod(PlainDateTimeProto, "with", function (this: any, like: any, options?: any): any {
    const s = reqSlot(_pdtSlots, this);
    if (like === null || typeof like !== "object" || isTemporalObj(like)) throw new _TypeError("Expected a datetime-like object");
    if (like.calendar !== undefined || like.timeZone !== undefined) throw new _TypeError("calendar and timeZone are not allowed in with()");
    const opts = getOptionsObject(options);
    const hasD = like.day !== undefined || like.month !== undefined || like.monthCode !== undefined || like.year !== undefined;
    const tf = readTimeFields(like);
    if (!hasD && !tf.any) throw new _TypeError("with() requires at least one datetime property");
    const dt = hasD ? mergeDateWith(s, like, opts) : { y: s.y, m: s.m, d: s.d };
    const ov = getOverflow(opts);
    const t = regulateTime(
      tf.h === undefined ? s.h : tf.h,
      tf.min === undefined ? s.min : tf.min,
      tf.s === undefined ? s.s : tf.s,
      tf.ms === undefined ? s.ms : tf.ms,
      tf.us === undefined ? s.us : tf.us,
      tf.ns === undefined ? s.ns : tf.ns,
      ov,
    );
    return makePDT(dt.y, dt.m, dt.d, t.h, t.min, t.s, t.ms, t.us, t.ns, s.cal);
  }, 1);

  defineMethod(PlainDateTimeProto, "withPlainTime", function (this: any, ptLike?: any): any {
    const s = reqSlot(_pdtSlots, this);
    const t = ptLike === undefined ? { h: 0, min: 0, s: 0, ms: 0, us: 0, ns: 0 } : toPT(ptLike);
    return makePDT(s.y, s.m, s.d, t.h, t.min, t.s, t.ms, t.us, t.ns, s.cal);
  }, 0);

  defineMethod(PlainDateTimeProto, "withCalendar", function (this: any, calLike: any): any {
    const s = reqSlot(_pdtSlots, this);
    return makePDT(s.y, s.m, s.d, s.h, s.min, s.s, s.ms, s.us, s.ns, toCalId(calLike));
  }, 1);

  function addPdtDur(s: any, durLike: any, sign: number, opts: any): any {
    const d = toDurationRecord(durLike);
    const ov = getOverflow(opts);
    const tb = balanceTimeNs(todNsFromParts(s.h, s.min, s.s, s.ms, s.us, s.ns) + durationTimeNs(d) * _BigInt(sign));
    const dt = calDateAdd(s.cal, s.y, s.m, s.d, d.years * sign, d.months * sign, d.weeks * sign, tb.days, ov);
    return { y: dt.y, m: dt.m, d: dt.d, h: tb.h, min: tb.min, s: tb.s, ms: tb.ms, us: tb.us, ns: tb.ns, cal: s.cal };
  }

  defineMethod(PlainDateTimeProto, "add", function (this: any, durLike: any, options?: any): any {
    const p = addPdtDur(reqSlot(_pdtSlots, this), durLike, 1, getOptionsObject(options));
    return makePDT(p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, p.cal);
  }, 1);

  defineMethod(PlainDateTimeProto, "subtract", function (this: any, durLike: any, options?: any): any {
    const p = addPdtDur(reqSlot(_pdtSlots, this), durLike, -1, getOptionsObject(options));
    return makePDT(p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, p.cal);
  }, 1);

  function diffPdt(isSince: boolean, a: any, b: any, opts: any): any {
    if (a.cal !== b.cal) throw new _RangeError("Cannot compute difference with different calendars");
    const largestOpt = getTemporalUnit(opts, "largestUnit", "datetime", "auto", "auto");
    const inc = getRoundingIncrement(opts);
    const rawMode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "datetime", "nanosecond", null);
    const sIdx = UNIT_INDEX[smallest];
    const lIdx = largestOpt === "auto" ? (sIdx < 3 ? sIdx : 3) : UNIT_INDEX[largestOpt];
    if (lIdx > sIdx) throw new _RangeError("largestUnit must be >= smallestUnit");
    if (sIdx > 3) validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const mode = isSince ? negateRoundingMode(rawMode) : rawMode;
    const rawNs = civilNsFromParts(b.y, b.m, b.d, b.h, b.min, b.s, b.ms, b.us, b.ns) -
      civilNsFromParts(a.y, a.m, a.d, a.h, a.min, a.s, a.ms, a.us, a.ns);
    if (rawNs === _bi0) return makeDuration(0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    if (lIdx >= 3) {
      const unitNs = UNIT_NS[sIdx];
      const rounded = roundI128(rawNs, _BigInt(inc) * unitNs, mode);
      return balanceTimeDurationToObj(isSince ? -rounded : rounded, lIdx);
    }
    const sg = isSince ? -1 : 1;
    const dir = rawNs > _bi0 ? 1 : -1;
    const endNs = civilNsFromParts(b.y, b.m, b.d, b.h, b.min, b.s, b.ms, b.us, b.ns);
    let dayShift = _Number(rawNs / _biDayNs);
    let mid = calDateAdd(a.cal, a.y, a.m, a.d, 0, 0, 0, dayShift, 0);
    let midNs = civilNsFromParts(mid.y, mid.m, mid.d, a.h, a.min, a.s, a.ms, a.us, a.ns);
    while ((dir > 0 && midNs > endNs) || (dir < 0 && midNs < endNs)) {
      dayShift -= dir;
      mid = calDateAdd(a.cal, a.y, a.m, a.d, 0, 0, 0, dayShift, 0);
      midNs = civilNsFromParts(mid.y, mid.m, mid.d, a.h, a.min, a.s, a.ms, a.us, a.ns);
    }
    const dd = calDateUntil(a.cal, a.y, a.m, a.d, mid.y, mid.m, mid.d, lIdx);
    let y = dd.years, mo = dd.months, w = dd.weeks, dy = dd.days;
    const remNs = endNs - midNs;
    if (sIdx >= 3) {
      const roundedSub = roundI128(remNs, _BigInt(inc) * UNIT_NS[sIdx], mode);
      const sRem = roundedSub * _BigInt(sg);
      const h = _Number(sRem / _biHrNs); let r = sRem % _biHrNs;
      const min = _Number(r / _biMinNs); r %= _biMinNs;
      const s = _Number(r / _biSNs); r %= _biSNs;
      const ms = _Number(r / _biMsNs); r %= _biMsNs;
      const us = _Number(r / _biUsNs); r %= _biUsNs;
      return makeDuration(y * sg, mo * sg, w * sg, dy * sg, h, min, s, ms, us, _Number(r));
    }
    if (sIdx === 2 && lIdx === 1 && dy === 0 && remNs === _bi0 && inc === 1) {
      return makeDuration(0, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
    }
    if (sIdx === 1 && lIdx === 0 && dy === 0 && remNs === _bi0 && inc === 1) {
      return makeDuration(y * sg, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
    }
    const curVal = sIdx === 0 ? y : sIdx === 1 ? mo : w;
    const lo = _mathTrunc(curVal / inc) * inc;
    const hi = lo + dir * inc;
    const dLo = sIdx === 0
      ? calDateAdd(a.cal, a.y, a.m, a.d, lo, 0, 0, 0, 0)
      : sIdx === 1
      ? calDateAdd(a.cal, a.y, a.m, a.d, y, lo, 0, 0, 0)
      : calDateAdd(a.cal, a.y, a.m, a.d, y, mo, lo, 0, 0);
    const dHi = sIdx === 0
      ? calDateAdd(a.cal, a.y, a.m, a.d, hi, 0, 0, 0, 0)
      : sIdx === 1
      ? calDateAdd(a.cal, a.y, a.m, a.d, y, hi, 0, 0, 0)
      : calDateAdd(a.cal, a.y, a.m, a.d, y, mo, hi, 0, 0);
    const tLo = civilNsFromParts(dLo.y, dLo.m, dLo.d, a.h, a.min, a.s, a.ms, a.us, a.ns);
    const tHi = civilNsFromParts(dHi.y, dHi.m, dHi.d, a.h, a.min, a.s, a.ms, a.us, a.ns);
    const span = dir > 0 ? tHi - tLo : tLo - tHi;
    const num = dir > 0 ? endNs - tLo : tLo - endNs;
    const picked = pickRoundedBound(dir, lo, inc, num, span, mode) ? hi : lo;
    if (sIdx === 0) return makeDuration(picked * sg, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    if (sIdx === 1) return makeDuration(y * sg, picked * sg, 0, 0, 0, 0, 0, 0, 0, 0);
    return makeDuration(y * sg, mo * sg, picked * sg, 0, 0, 0, 0, 0, 0, 0);
  }

  defineMethod(PlainDateTimeProto, "until", function (this: any, other: any, options?: any): any {
    return diffPdt(false, reqSlot(_pdtSlots, this), toPDT(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainDateTimeProto, "since", function (this: any, other: any, options?: any): any {
    return diffPdt(true, reqSlot(_pdtSlots, this), toPDT(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainDateTimeProto, "round", function (this: any, roundTo: any): any {
    const s = reqSlot(_pdtSlots, this);
    if (roundTo === undefined) throw new _TypeError("roundTo is required");
    let opts: any;
    if (typeof roundTo === "string") { opts = _objectCreate(null); opts.smallestUnit = roundTo; }
    else opts = getOptionsObject(roundTo);
    const inc = getRoundingIncrement(opts);
    const mode = getRoundingMode(opts, "halfExpand");
    const smallest = getTemporalUnit(opts, "smallestUnit", "datetime", "REQUIRED", null);
    const sIdx = UNIT_INDEX[smallest];
    if (sIdx < 3) throw new _RangeError("Invalid smallestUnit for PlainDateTime.round: " + smallest);
    if (sIdx === 3) validateRoundingIncrement(inc, 1, true);
    else validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const r = roundI128(todNsFromParts(s.h, s.min, s.s, s.ms, s.us, s.ns), _BigInt(inc) * UNIT_NS[sIdx], mode);
    const tb = balanceTimeNs(r);
    const dt = tb.days === 0 ? { year: s.y, month: s.m, day: s.d } : epochDaysToIso(isoToEpochDays(s.y, s.m, s.d) + _BigInt(tb.days));
    return makePDT(dt.year, dt.month, dt.day, tb.h, tb.min, tb.s, tb.ms, tb.us, tb.ns, s.cal);
  }, 1);

  defineMethod(PlainDateTimeProto, "equals", function (this: any, other: any): boolean {
    const a = reqSlot(_pdtSlots, this);
    const b = toPDT(other);
    return a.cal === b.cal && cmpDate(a.y, a.m, a.d, b.y, b.m, b.d) === 0 && cmpTime(a, b) === 0;
  }, 1);

  defineMethod(PlainDateTimeProto, "toZonedDateTime", function (this: any, tzLike: any, options?: any): any {
    const s = reqSlot(_pdtSlots, this);
    const tzId = parseTimeZoneId(tzLike);
    const dis = getDisambiguation(getOptionsObject(options));
    return makeZDT(disambiguateDt(tzId, s.y, s.m, s.d, s.h, s.min, s.s, s.ms, s.us, s.ns, dis), tzId, s.cal);
  }, 1);

  defineMethod(PlainDateTimeProto, "toPlainDate", function (this: any): any {
    const s = reqSlot(_pdtSlots, this);
    return makePD(s.y, s.m, s.d, s.cal);
  }, 0);

  defineMethod(PlainDateTimeProto, "toPlainTime", function (this: any): any {
    const s = reqSlot(_pdtSlots, this);
    return makePT(s.h, s.min, s.s, s.ms, s.us, s.ns);
  }, 0);

  defineMethod(PlainDateTimeProto, "toString", function (this: any, options?: any): string {
    const s = reqSlot(_pdtSlots, this);
    const fp = formatTimePrecision(getOptionsObject(options), true);
    const tb = balanceTimeNs(roundI128(todNsFromParts(s.h, s.min, s.s, s.ms, s.us, s.ns), _BigInt(fp.prec.increment) * UNIT_NS[UNIT_INDEX[fp.prec.unit]], fp.mode));
    const dt = tb.days === 0 ? { year: s.y, month: s.m, day: s.d } : epochDaysToIso(isoToEpochDays(s.y, s.m, s.d) + _BigInt(tb.days));
    return formatIsoExt(KIND_PDT, dt.year, dt.month, dt.day, tb.h, tb.min, tb.s, tb.ms, tb.us, tb.ns, false, 0, "", s.cal, fp.calOpt, "never", fp.prec.precision);
  }, 0);

  defineMethod(PlainDateTimeProto, "toJSON", function (this: any): string {
    const s = reqSlot(_pdtSlots, this);
    return formatIsoExt(KIND_PDT, s.y, s.m, s.d, s.h, s.min, s.s, s.ms, s.us, s.ns, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainDateTimeProto, "toLocaleString", function (this: any): string {
    const s = reqSlot(_pdtSlots, this);
    return formatIsoExt(KIND_PDT, s.y, s.m, s.d, s.h, s.min, s.s, s.ms, s.us, s.ns, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainDateTimeProto, "valueOf", valueOfThrow("PlainDateTime"), 0);

  // ---- PlainYearMonth ----

  function makePYM(y: number, m: number, d: number, cal: string, proto?: any): any {
    checkYmBounds(y, m);
    const obj = _objectCreate(proto || PlainYearMonthProto);
    _wmSet(_pymSlots, obj, { y: norm0(y), m, d, cal });
    return obj;
  }

  function toPYM(item: any, options?: any): any {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const ym = _wmGet(_pymSlots, item);
      if (ym !== undefined) { getOverflow(getOptionsObject(options)); return ym; }
      const cal = item.calendar === undefined ? "iso8601" : toCalId(item.calendar);
      const mR = item.month;
      const mcR = item.monthCode;
      const yR = item.year;
      if (yR === undefined || (mR === undefined && mcR === undefined)) throw new _TypeError("Missing year or month/monthCode");
      const m = mR === undefined ? undefined : toIntegerWithTruncation(mR);
      const mc = mcR === undefined ? undefined : toStringStrict(mcR);
      const y = toIntegerWithTruncation(yR);
      const ov = getOverflow(getOptionsObject(options));
      const dt = resolveCalDate(cal, y, m, mc, 1, ov);
      return { y: dt.y, m: dt.m, d: dt.d, cal };
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or year-month object");
    rejectU2212(item);
    getOverflow(getOptionsObject(options));
    const p = parseIsoStr(KIND_PYM, item);
    if (p.hasOff && !p.hasTime) throw new _RangeError("UTC offset without time is not valid");
    const cal = p.calendar.length > 0 ? canonCalId(p.calendar) : "iso8601";
    return { y: p.year, m: p.month, d: cal === "iso8601" ? 1 : p.day, cal };
  }

  function PlainYearMonth(this: any, isoYear: any, isoMonth: any, calendar?: any, refISODay?: any): any {
    if (!new.target) throw new _TypeError("Temporal.PlainYearMonth requires 'new'");
    const y = toIntegerWithTruncation(isoYear);
    const m = toIntegerWithTruncation(isoMonth);
    const cal = optCalId(calendar);
    const d = refISODay === undefined ? 1 : toIntegerWithTruncation(refISODay);
    checkIsoDate(y, m, d);
    checkYmBounds(y, m);
    const self = createFromCtor(new.target, PlainYearMonthProto);
    _wmSet(_pymSlots, self, { y: norm0(y), m, d, cal });
    return self;
  }
  const PlainYearMonthProto = PlainYearMonth.prototype;

  defineMethod(PlainYearMonth, "from", function (item: any, options?: any): any {
    const s = toPYM(item, options);
    return makePYM(s.y, s.m, s.d, s.cal);
  }, 1);

  defineMethod(PlainYearMonth, "compare", function (one: any, two: any): number {
    const a = toPYM(one);
    const b = toPYM(two);
    return cmpDate(a.y, a.m, a.d, b.y, b.m, b.d);
  }, 2);

  installCalGetters(PlainYearMonthProto, (s: any) => reqSlot(_pymSlots, s), false, false, true);

  defineMethod(PlainYearMonthProto, "with", function (this: any, like: any, options?: any): any {
    const s = reqSlot(_pymSlots, this);
    if (like === null || typeof like !== "object" || isTemporalObj(like)) throw new _TypeError("Expected a year-month object");
    if (like.calendar !== undefined || like.timeZone !== undefined) throw new _TypeError("calendar and timeZone are not allowed in with()");
    const cf = s.cal === "iso8601" ? null : calFromIso(s.cal, s.y, s.m, s.d);
    const mR = like.month;
    const mcR = like.monthCode;
    const yR = like.year;
    if (mR === undefined && mcR === undefined && yR === undefined) throw new _TypeError("with() requires year, month, or monthCode");
    const m = mR === undefined ? (mcR === undefined ? (cf ? cf.month : s.m) : undefined) : toIntegerWithTruncation(mR);
    const mc = mcR === undefined ? undefined : toStringStrict(mcR);
    const y = yR === undefined ? (cf ? cf.year : s.y) : toIntegerWithTruncation(yR);
    const ov = getOverflow(getOptionsObject(options));
    const dt = resolveCalDate(s.cal, y, m, mc, 1, ov);
    return makePYM(dt.y, dt.m, dt.d, s.cal);
  }, 1);

  function addPymDur(s: any, durLike: any, sign: number, opts: any): any {
    const d = toDurationRecord(durLike);
    if (d.weeks !== 0 || d.days !== 0 || durationTimeNs(d) !== _bi0) {
      throw new _RangeError("Cannot add weeks, days, or time units to PlainYearMonth");
    }
    const ov = getOverflow(opts);
    const dt = calDateAdd(s.cal, s.y, s.m, s.d, d.years * sign, d.months * sign, 0, 0, ov);
    return makePYM(dt.y, dt.m, s.cal === "iso8601" ? 1 : dt.d, s.cal);
  }

  defineMethod(PlainYearMonthProto, "add", function (this: any, durLike: any, options?: any): any {
    return addPymDur(reqSlot(_pymSlots, this), durLike, 1, getOptionsObject(options));
  }, 1);

  defineMethod(PlainYearMonthProto, "subtract", function (this: any, durLike: any, options?: any): any {
    return addPymDur(reqSlot(_pymSlots, this), durLike, -1, getOptionsObject(options));
  }, 1);

  function diffPym(isSince: boolean, a: any, b: any, opts: any): any {
    if (a.cal !== b.cal) throw new _RangeError("Cannot compute difference with different calendars");
    const largestOpt = getTemporalUnit(opts, "largestUnit", "date", "auto", "auto");
    const inc = getRoundingIncrement(opts);
    const rawMode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "date", "month", null);
    const sIdx = UNIT_INDEX[smallest];
    if (sIdx > 1) throw new _RangeError("Invalid unit for PlainYearMonth: " + smallest);
    const lIdx = largestOpt === "auto" ? 0 : UNIT_INDEX[largestOpt];
    if (lIdx > 1 || lIdx > sIdx) throw new _RangeError("Invalid largestUnit for PlainYearMonth");
    const mode = isSince ? negateRoundingMode(rawMode) : rawMode;
    const raw = calDateUntil(a.cal, a.y, a.m, a.d, b.y, b.m, b.d, lIdx);
    let y = raw.years, mo = raw.months;
    if (sIdx === 1) {
      const tm = y * 12 + mo;
      mo = _Number(roundI128(_BigInt(tm), _BigInt(inc), mode));
      if (lIdx === 0) { y = _mathTrunc(mo / 12); mo %= 12; } else { y = 0; }
    } else {
      y = _Number(roundI128(_BigInt(y), _BigInt(inc), mode)); mo = 0;
    }
    const sg = isSince ? -1 : 1;
    return makeDuration(y * sg, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
  }

  defineMethod(PlainYearMonthProto, "until", function (this: any, other: any, options?: any): any {
    return diffPym(false, reqSlot(_pymSlots, this), toPYM(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainYearMonthProto, "since", function (this: any, other: any, options?: any): any {
    return diffPym(true, reqSlot(_pymSlots, this), toPYM(other), getOptionsObject(options));
  }, 1);

  defineMethod(PlainYearMonthProto, "equals", function (this: any, other: any): boolean {
    const a = reqSlot(_pymSlots, this);
    const b = toPYM(other);
    return a.y === b.y && a.m === b.m && a.d === b.d && a.cal === b.cal;
  }, 1);

  defineMethod(PlainYearMonthProto, "toPlainDate", function (this: any, item: any): any {
    const s = reqSlot(_pymSlots, this);
    if (item === null || typeof item !== "object") throw new _TypeError("Expected an object with day");
    if (item.day === undefined) throw new _TypeError("Missing day");
    const day = toIntegerWithTruncation(item.day);
    const cf = s.cal === "iso8601" ? null : calFromIso(s.cal, s.y, s.m, s.d);
    const dt = resolveCalDate(s.cal, cf ? cf.year : s.y, cf ? cf.month : s.m, undefined, day, 0);
    return makePD(dt.y, dt.m, dt.d, s.cal);
  }, 1);

  defineMethod(PlainYearMonthProto, "toString", function (this: any, options?: any): string {
    const s = reqSlot(_pymSlots, this);
    const calOpt = getOption(getOptionsObject(options), "calendarName", "string", CAL_NAME_MODES, "auto");
    return formatIsoExt(KIND_PYM, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, calOpt, "never", -1);
  }, 0);

  defineMethod(PlainYearMonthProto, "toJSON", function (this: any): string {
    const s = reqSlot(_pymSlots, this);
    return formatIsoExt(KIND_PYM, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainYearMonthProto, "toLocaleString", function (this: any): string {
    const s = reqSlot(_pymSlots, this);
    return formatIsoExt(KIND_PYM, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainYearMonthProto, "valueOf", valueOfThrow("PlainYearMonth"), 0);

  // ---- PlainMonthDay ----

  function makePMD(y: number, m: number, d: number, cal: string, proto?: any): any {
    checkIsoDate(y, m, d);
    const obj = _objectCreate(proto || PlainMonthDayProto);
    _wmSet(_pmdSlots, obj, { y: norm0(y), m, d, cal });
    return obj;
  }

  function toPMD(item: any, options?: any): any {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const md = _wmGet(_pmdSlots, item);
      if (md !== undefined) { getOverflow(getOptionsObject(options)); return md; }
      const f = readDateFields(item);
      if (f.day === undefined || (f.month === undefined && f.mc === undefined)) {
        throw new _TypeError("Missing required month/monthCode or day");
      }
      if (f.cal !== "iso8601" && f.month !== undefined && f.year === undefined) {
        throw new _TypeError("year is required for non-ISO calendar month");
      }
      const ov = getOverflow(getOptionsObject(options));
      const refY = f.year !== undefined ? f.year : (f.cal === "hebrew" ? 5730 : 1972);
      const dt = resolveCalDate(f.cal, refY, f.month, f.mc, f.day, ov);
      return { y: f.cal === "iso8601" ? 1972 : dt.y, m: dt.m, d: dt.d, cal: f.cal };
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or month-day object");
    rejectU2212(item);
    getOverflow(getOptionsObject(options));
    const p = parseIsoStr(KIND_PMD, item);
    if (p.hasOff && !p.hasTime) throw new _RangeError("UTC offset without time is not valid");
    const cal = p.calendar.length > 0 ? canonCalId(p.calendar) : "iso8601";
    return { y: cal === "iso8601" ? 1972 : p.year, m: p.month, d: p.day, cal };
  }

  function PlainMonthDay(this: any, isoMonth: any, isoDay: any, calendar?: any, refISOYear?: any): any {
    if (!new.target) throw new _TypeError("Temporal.PlainMonthDay requires 'new'");
    const m = toIntegerWithTruncation(isoMonth);
    const d = toIntegerWithTruncation(isoDay);
    const cal = optCalId(calendar);
    const y = refISOYear === undefined ? 1972 : toIntegerWithTruncation(refISOYear);
    checkIsoDate(y, m, d);
    const self = createFromCtor(new.target, PlainMonthDayProto);
    _wmSet(_pmdSlots, self, { y: norm0(y), m, d, cal });
    return self;
  }
  const PlainMonthDayProto = PlainMonthDay.prototype;

  defineMethod(PlainMonthDay, "from", function (item: any, options?: any): any {
    const s = toPMD(item, options);
    return makePMD(s.y, s.m, s.d, s.cal);
  }, 1);

  installCalGetters(PlainMonthDayProto, (s: any) => reqSlot(_pmdSlots, s), false, true, false);

  defineMethod(PlainMonthDayProto, "with", function (this: any, like: any, options?: any): any {
    const s = reqSlot(_pmdSlots, this);
    if (like === null || typeof like !== "object" || isTemporalObj(like)) throw new _TypeError("Expected a month-day object");
    if (like.calendar !== undefined || like.timeZone !== undefined) throw new _TypeError("calendar and timeZone are not allowed in with()");
    const dR = like.day;
    const mR = like.month;
    const mcR = like.monthCode;
    const yR = like.year;
    if (dR === undefined && mR === undefined && mcR === undefined && yR === undefined) {
      throw new _TypeError("with() requires at least one property");
    }
    const cf = s.cal === "iso8601" ? null : calFromIso(s.cal, s.y, s.m, s.d);
    const d = dR === undefined ? (cf ? cf.day : s.d) : toIntegerWithTruncation(dR);
    const m = mR === undefined ? (mcR === undefined ? (cf ? cf.month : s.m) : undefined) : toIntegerWithTruncation(mR);
    const mc = mcR === undefined ? undefined : toStringStrict(mcR);
    const y = yR === undefined ? (cf ? cf.year : 1972) : toIntegerWithTruncation(yR);
    const ov = getOverflow(getOptionsObject(options));
    const dt = resolveCalDate(s.cal, y, m, mc, d, ov);
    return makePMD(s.cal === "iso8601" ? 1972 : dt.y, dt.m, dt.d, s.cal);
  }, 1);

  defineMethod(PlainMonthDayProto, "equals", function (this: any, other: any): boolean {
    const a = reqSlot(_pmdSlots, this);
    const b = toPMD(other);
    return a.y === b.y && a.m === b.m && a.d === b.d && a.cal === b.cal;
  }, 1);

  defineMethod(PlainMonthDayProto, "toPlainDate", function (this: any, item: any): any {
    const s = reqSlot(_pmdSlots, this);
    if (item === null || typeof item !== "object") throw new _TypeError("Expected an object with year");
    if (item.year === undefined) throw new _TypeError("Missing year");
    const y = toIntegerWithTruncation(item.year);
    const cf = s.cal === "iso8601" ? null : calFromIso(s.cal, s.y, s.m, s.d);
    const dt = resolveCalDate(s.cal, y, cf ? cf.month : s.m, cf ? cf.monthCode : undefined, cf ? cf.day : s.d, 0);
    return makePD(dt.y, dt.m, dt.d, s.cal);
  }, 1);

  defineMethod(PlainMonthDayProto, "toString", function (this: any, options?: any): string {
    const s = reqSlot(_pmdSlots, this);
    const calOpt = getOption(getOptionsObject(options), "calendarName", "string", CAL_NAME_MODES, "auto");
    return formatIsoExt(KIND_PMD, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, calOpt, "never", -1);
  }, 0);

  defineMethod(PlainMonthDayProto, "toJSON", function (this: any): string {
    const s = reqSlot(_pmdSlots, this);
    return formatIsoExt(KIND_PMD, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainMonthDayProto, "toLocaleString", function (this: any): string {
    const s = reqSlot(_pmdSlots, this);
    return formatIsoExt(KIND_PMD, s.y, s.m, s.d, 0, 0, 0, 0, 0, 0, false, 0, "", s.cal, "auto", "never", -1);
  }, 0);

  defineMethod(PlainMonthDayProto, "valueOf", valueOfThrow("PlainMonthDay"), 0);

  // ---- ZonedDateTime ----

  function makeZDT(ns: bigint, tz: string, cal: string, proto?: any): any {
    checkEpochNs(ns);
    const obj = _objectCreate(proto || ZonedDateTimeProto);
    _wmSet(_zdtSlots, obj, { ns, tz, cal });
    return obj;
  }

  function zdtLocalParts(s: any): any {
    const off = offsetAtEpochSec(s.tz, floorDivBig(s.ns, _biSNs));
    const p = splitEpochNs(s.ns + _BigInt(off));
    return { y: p.y, m: p.m, d: p.d, h: p.h, min: p.min, s: p.s, ms: p.ms, us: p.us, ns: p.ns, cal: s.cal, off };
  }

  function startOfDayNsUnchecked(tzId: string, ed: bigint): bigint {
    const cns = ed * _biDayNs;
    if (isOffsetTz(tzId)) return cns - _BigInt(parseOffsetString(tzId));
    const csec = floorDivBig(cns, _biSNs);
    try {
      return tzDisambigCall(tzId, csec, 3 /* reject */) * _biSNs;
    } catch (_e) {
      const tr = tzTransition(tzId, TZ_OP_NEXT_TRANSITION, csec - _BigInt(86400));
      if (tr !== null) {
        const offAfter = _BigInt(offsetAtEpochSec(tzId, tr));
        const localAtTr = tr + offAfter / _biSNs;
        if (localAtTr >= csec && localAtTr < csec + _BigInt(86400)) {
          return tr * _biSNs;
        }
      }
      return tzDisambigCall(tzId, csec, 1 /* earlier */) * _biSNs;
    }
  }

  function toZDT(item: any, options?: any): any {
    if (item !== null && (typeof item === "object" || typeof item === "function")) {
      const z = _wmGet(_zdtSlots, item);
      if (z !== undefined) {
        const opts = getOptionsObject(options);
        getDisambiguation(opts);
        getOffsetOption(opts, "reject");
        getOverflow(opts);
        return z;
      }
      const df = readDateFields(item);
      if (df.year === undefined || (df.month === undefined && df.mc === undefined) || df.day === undefined) {
        throw new _TypeError("Missing required date fields");
      }
      const tf = readTimeFields(item);
      const offRaw = item.offset;
      const hasOff = offRaw !== undefined;
      if (hasOff && typeof offRaw !== "string") throw new _TypeError("offset must be a string");
      const offNs = hasOff ? _BigInt(parseOffsetString(offRaw)) : _bi0;
      const tzRaw = item.timeZone;
      if (tzRaw === undefined) throw new _TypeError("timeZone is required");
      const tzId = parseTimeZoneId(tzRaw);
      const opts = getOptionsObject(options);
      const dis = getDisambiguation(opts);
      const offOpt = getOffsetOption(opts, "reject");
      const ov = getOverflow(opts);
      const dt = resolveCalDate(df.cal, df.year, df.month, df.mc, df.day, ov);
      const t = regulateTime(tf.h || 0, tf.min || 0, tf.s || 0, tf.ms || 0, tf.us || 0, tf.ns || 0, ov);
      const ns = resolveZdtEpochNs(tzId, dt.y, dt.m, dt.d, t.h, t.min, t.s, t.ms, t.us, t.ns, hasOff, offNs, dis, offOpt, false);
      return { ns, tz: tzId, cal: df.cal };
    }
    if (typeof item !== "string") throw new _TypeError("Expected a string or ZonedDateTime-like object");
    rejectU2212(item);
    const p = parseIsoStr(KIND_ZDT, item);
    if ((p.hasOff || p.hasZ) && !p.hasTime) throw new _RangeError("UTC offset or Z without time is not valid");
    const tzId = canonicalizeTimeZoneId(p.tzName);
    const cal = p.calendar.length > 0 ? canonCalId(p.calendar) : "iso8601";
    const opts = getOptionsObject(options);
    const dis = getDisambiguation(opts);
    const offOpt = getOffsetOption(opts, "reject");
    getOverflow(opts);
    const ns = resolveZdtEpochNs(
      tzId, p.year, p.month, p.day,
      p.hasTime ? p.hour : 0, p.hasTime ? p.minute : 0, p.hasTime ? p.second : 0,
      p.hasTime ? p.ms : 0, p.hasTime ? p.us : 0, p.hasTime ? p.ns : 0,
      p.hasOff, p.offNs, dis, offOpt, p.hasZ,
    );
    return { ns, tz: tzId, cal };
  }

  function ZonedDateTime(this: any, epochNanoseconds: any, timeZone: any, calendar?: any): any {
    if (!new.target) throw new _TypeError("Temporal.ZonedDateTime requires 'new'");
    const ns = checkEpochNs(toBigInt(epochNanoseconds));
    const tz = parseTimeZoneId(timeZone);
    const cal = optCalId(calendar);
    const self = createFromCtor(new.target, ZonedDateTimeProto);
    _wmSet(_zdtSlots, self, { ns, tz, cal });
    return self;
  }
  const ZonedDateTimeProto = ZonedDateTime.prototype;

  defineMethod(ZonedDateTime, "from", function (item: any, options?: any): any {
    const s = toZDT(item, options);
    return makeZDT(s.ns, s.tz, s.cal);
  }, 1);

  defineMethod(ZonedDateTime, "compare", function (one: any, two: any): number {
    const a = toZDT(one).ns;
    const b = toZDT(two).ns;
    return a < b ? -1 : a > b ? 1 : 0;
  }, 2);

  defineGetter(ZonedDateTimeProto, "epochNanoseconds", function (this: any): bigint {
    return reqSlot(_zdtSlots, this).ns;
  });
  defineGetter(ZonedDateTimeProto, "epochMilliseconds", function (this: any): number {
    const n = _Number(floorDivBig(reqSlot(_zdtSlots, this).ns, _biMsNs));
    return norm0(n);
  });
  defineGetter(ZonedDateTimeProto, "timeZoneId", function (this: any): string {
    return reqSlot(_zdtSlots, this).tz;
  });
  defineGetter(ZonedDateTimeProto, "offsetNanoseconds", function (this: any): number {
    const s = reqSlot(_zdtSlots, this);
    return norm0(offsetAtEpochSec(s.tz, floorDivBig(s.ns, _biSNs)));
  });
  defineGetter(ZonedDateTimeProto, "offset", function (this: any): string {
    const s = reqSlot(_zdtSlots, this);
    return formatOffsetNs(offsetAtEpochSec(s.tz, floorDivBig(s.ns, _biSNs)));
  });
  defineGetter(ZonedDateTimeProto, "hoursInDay", function (this: any): number {
    const s = reqSlot(_zdtSlots, this);
    const p = zdtLocalParts(s);
    const ed = isoToEpochDays(p.y, p.m, p.d);
    const t0 = startOfDayNsUnchecked(s.tz, ed);
    const t1 = startOfDayNsUnchecked(s.tz, ed + _bi1);
    return exactDivToNumber(t1 - t0, _biHrNs);
  });

  installCalGetters(ZonedDateTimeProto, (self: any) => zdtLocalParts(reqSlot(_zdtSlots, self)), true, true, true);
  installTimeGetters(ZonedDateTimeProto, (self: any) => zdtLocalParts(reqSlot(_zdtSlots, self)));

  defineMethod(ZonedDateTimeProto, "startOfDay", function (this: any): any {
    const s = reqSlot(_zdtSlots, this);
    const p = zdtLocalParts(s);
    return makeZDT(startOfDayNs(s.tz, p.y, p.m, p.d), s.tz, s.cal);
  }, 0);

  defineMethod(ZonedDateTimeProto, "getTimeZoneTransition", function (this: any, dirParam: any): any {
    const s = reqSlot(_zdtSlots, this);
    if (dirParam === undefined) throw new _TypeError("direction is required");
    const dir = typeof dirParam === "string"
      ? (TRANSITION_DIRS[dirParam] !== undefined ? dirParam : (() => { throw new _RangeError("Invalid direction: " + dirParam); })())
      : getOption(getOptionsObject(dirParam), "direction", "string", TRANSITION_DIRS, "REQUIRED");
    if (dir === "REQUIRED") throw new _RangeError("direction is required");
    const isNext = dir === "next";
    const sec = floorDivBig(s.ns, _biSNs);
    const sub = s.ns - sec * _biSNs;
    const qSec = isNext ? sec : (sub > _bi0 ? sec + _bi1 : sec);
    const tr = tzTransition(s.tz, isNext ? TZ_OP_NEXT_TRANSITION : TZ_OP_PREV_TRANSITION, qSec);
    if (tr === null) return null;
    const tns = tr * _biSNs;
    if (tns < MIN_EPOCH_NS || tns > MAX_EPOCH_NS) return null;
    return makeZDT(tns, s.tz, s.cal);
  }, 1);

  defineMethod(ZonedDateTimeProto, "with", function (this: any, like: any, options?: any): any {
    const s = reqSlot(_zdtSlots, this);
    if (like === null || typeof like !== "object" || isTemporalObj(like)) throw new _TypeError("Expected a ZonedDateTime-like object");
    if (like.calendar !== undefined || like.timeZone !== undefined) throw new _TypeError("calendar and timeZone are not allowed in with()");
    const p = zdtLocalParts(s);
    const opts = getOptionsObject(options);
    const hasD = like.day !== undefined || like.month !== undefined || like.monthCode !== undefined || like.year !== undefined;
    const tf = readTimeFields(like);
    const hasOff = like.offset !== undefined;
    if (!hasD && !tf.any && !hasOff) throw new _TypeError("with() requires at least one property");
    const dis = getDisambiguation(opts);
    const offOpt = getOffsetOption(opts, "prefer");
    const dt = hasD ? mergeDateWith(p, like, opts) : { y: p.y, m: p.m, d: p.d };
    const ov = getOverflow(opts);
    const t = regulateTime(
      tf.h === undefined ? p.h : tf.h,
      tf.min === undefined ? p.min : tf.min,
      tf.s === undefined ? p.s : tf.s,
      tf.ms === undefined ? p.ms : tf.ms,
      tf.us === undefined ? p.us : tf.us,
      tf.ns === undefined ? p.ns : tf.ns,
      ov,
    );
    if (hasOff && typeof like.offset !== "string") throw new _TypeError("offset must be a string");
    const offNs = hasOff ? _BigInt(parseOffsetString(like.offset)) : _BigInt(p.off);
    const ns = resolveZdtEpochNs(s.tz, dt.y, dt.m, dt.d, t.h, t.min, t.s, t.ms, t.us, t.ns, true, offNs, dis, offOpt, false);
    return makeZDT(ns, s.tz, s.cal);
  }, 1);

  defineMethod(ZonedDateTimeProto, "withPlainTime", function (this: any, ptLike?: any): any {
    const s = reqSlot(_zdtSlots, this);
    const p = zdtLocalParts(s);
    const ns = ptLike === undefined
      ? startOfDayNs(s.tz, p.y, p.m, p.d)
      : (() => {
          const t = toPT(ptLike);
          return disambiguateDt(s.tz, p.y, p.m, p.d, t.h, t.min, t.s, t.ms, t.us, t.ns, 0);
        })();
    return makeZDT(ns, s.tz, s.cal);
  }, 0);

  defineMethod(ZonedDateTimeProto, "withTimeZone", function (this: any, tzLike: any): any {
    const s = reqSlot(_zdtSlots, this);
    return makeZDT(s.ns, parseTimeZoneId(tzLike), s.cal);
  }, 1);

  defineMethod(ZonedDateTimeProto, "withCalendar", function (this: any, calLike: any): any {
    const s = reqSlot(_zdtSlots, this);
    return makeZDT(s.ns, s.tz, toCalId(calLike));
  }, 1);

  function addZdtDur(s: any, durLike: any, sign: number, opts: any): bigint {
    const d = toDurationRecord(durLike);
    const ov = getOverflow(opts);
    let ns = s.ns;
    if (d.years !== 0 || d.months !== 0 || d.weeks !== 0 || d.days !== 0) {
      const p = zdtLocalParts(s);
      const dt = calDateAdd(s.cal, p.y, p.m, p.d, d.years * sign, d.months * sign, d.weeks * sign, d.days * sign, ov);
      ns = disambiguateDt(s.tz, dt.y, dt.m, dt.d, p.h, p.min, p.s, p.ms, p.us, p.ns, 0);
    }
    const timeOnlyNs = durationTimeNs({ days: 0, hours: d.hours, minutes: d.minutes, seconds: d.seconds, milliseconds: d.milliseconds, microseconds: d.microseconds, nanoseconds: d.nanoseconds });
    return checkEpochNs(ns + timeOnlyNs * _BigInt(sign));
  }

  defineMethod(ZonedDateTimeProto, "add", function (this: any, durLike: any, options?: any): any {
    const s = reqSlot(_zdtSlots, this);
    return makeZDT(addZdtDur(s, durLike, 1, getOptionsObject(options)), s.tz, s.cal);
  }, 1);

  defineMethod(ZonedDateTimeProto, "subtract", function (this: any, durLike: any, options?: any): any {
    const s = reqSlot(_zdtSlots, this);
    return makeZDT(addZdtDur(s, durLike, -1, getOptionsObject(options)), s.tz, s.cal);
  }, 1);

  function diffZdt(isSince: boolean, a: any, b: any, opts: any): any {
    if (a.cal !== b.cal) throw new _RangeError("Cannot compute difference with different calendars");
    const largestOpt = getTemporalUnit(opts, "largestUnit", "datetime", "auto", "auto");
    const inc = getRoundingIncrement(opts);
    const rawMode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "datetime", "nanosecond", null);
    const sIdx = UNIT_INDEX[smallest];
    const lIdx = largestOpt === "auto" ? (sIdx < 4 ? sIdx : 4) : UNIT_INDEX[largestOpt];
    if (lIdx > sIdx) throw new _RangeError("largestUnit must be >= smallestUnit");
    if (sIdx > 3) validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const mode = isSince ? negateRoundingMode(rawMode) : rawMode;
    if (lIdx >= 4) {
      const rounded = roundI128(b.ns - a.ns, _BigInt(inc) * UNIT_NS[sIdx], mode);
      return balanceTimeDurationToObj(isSince ? -rounded : rounded, lIdx);
    }
    if (a.tz !== b.tz) throw new _RangeError("Cannot compute date difference across different time zones");
    const pa = zdtLocalParts(a);
    const pb = zdtLocalParts(b);
    const dir = b.ns > a.ns ? 1 : b.ns < a.ns ? -1 : 0;
    if (dir === 0) return makeDuration(0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
    // Estimate day count, then step calendar days with wall-time preservation.
    let days = _Number((b.ns - a.ns) / _biDayNs);
    let midNs = disambiguateDt(a.tz, epochDaysToIso(isoToEpochDays(pa.y, pa.m, pa.d) + _BigInt(days)).year, epochDaysToIso(isoToEpochDays(pa.y, pa.m, pa.d) + _BigInt(days)).month, epochDaysToIso(isoToEpochDays(pa.y, pa.m, pa.d) + _BigInt(days)).day, pa.h, pa.min, pa.s, pa.ms, pa.us, pa.ns, 0);
    while ((dir > 0 && midNs > b.ns) || (dir < 0 && midNs < b.ns)) {
      days -= dir;
      const nd = epochDaysToIso(isoToEpochDays(pa.y, pa.m, pa.d) + _BigInt(days));
      midNs = disambiguateDt(a.tz, nd.year, nd.month, nd.day, pa.h, pa.min, pa.s, pa.ms, pa.us, pa.ns, 0);
    }
    const midIso = epochDaysToIso(isoToEpochDays(pa.y, pa.m, pa.d) + _BigInt(days));
    const dd = calDateUntil(a.cal, pa.y, pa.m, pa.d, midIso.year, midIso.month, midIso.day, lIdx);
    const sg = isSince ? -1 : 1;
    if (sIdx < 3) {
      const y = dd.years, mo = dd.months, w = dd.weeks;
      const curVal = sIdx === 0 ? y : sIdx === 1 ? mo : w;
      if (sIdx === 2 && lIdx === 1 && dd.days === 0 && b.ns === midNs && inc === 1) {
        return makeDuration(0, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
      }
      if (sIdx === 1 && lIdx === 0 && dd.days === 0 && b.ns === midNs && inc === 1) {
        return makeDuration(y * sg, mo * sg, 0, 0, 0, 0, 0, 0, 0, 0);
      }
      const lo = _mathTrunc(curVal / inc) * inc;
      const hi = lo + dir * inc;
      const dLo = sIdx === 0
        ? calDateAdd(a.cal, pa.y, pa.m, pa.d, lo, 0, 0, 0, 0)
        : sIdx === 1
        ? calDateAdd(a.cal, pa.y, pa.m, pa.d, y, lo, 0, 0, 0)
        : calDateAdd(a.cal, pa.y, pa.m, pa.d, y, mo, lo, 0, 0);
      const dHi = sIdx === 0
        ? calDateAdd(a.cal, pa.y, pa.m, pa.d, hi, 0, 0, 0, 0)
        : sIdx === 1
        ? calDateAdd(a.cal, pa.y, pa.m, pa.d, y, hi, 0, 0, 0)
        : calDateAdd(a.cal, pa.y, pa.m, pa.d, y, mo, hi, 0, 0);
      const tLo = disambiguateDt(a.tz, dLo.y, dLo.m, dLo.d, pa.h, pa.min, pa.s, pa.ms, pa.us, pa.ns, 0);
      const tHi = disambiguateDt(a.tz, dHi.y, dHi.m, dHi.d, pa.h, pa.min, pa.s, pa.ms, pa.us, pa.ns, 0);
      const span = dir > 0 ? tHi - tLo : tLo - tHi;
      const num = dir > 0 ? b.ns - tLo : tLo - b.ns;
      const picked = pickRoundedBound(dir, lo, inc, num, span, mode) ? hi : lo;
      if (sIdx === 0) return makeDuration(picked * sg, 0, 0, 0, 0, 0, 0, 0, 0, 0);
      if (sIdx === 1) return makeDuration(y * sg, picked * sg, 0, 0, 0, 0, 0, 0, 0, 0);
      return makeDuration(y * sg, mo * sg, picked * sg, 0, 0, 0, 0, 0, 0, 0);
    }
    const remNs = roundI128(b.ns - midNs, sIdx >= 4 ? _BigInt(inc) * UNIT_NS[sIdx] : _bi1, mode);
    const sRem = remNs * _BigInt(sg);
    const h = _Number(sRem / _biHrNs); let r = sRem % _biHrNs;
    const min = _Number(r / _biMinNs); r %= _biMinNs;
    const s = _Number(r / _biSNs); r %= _biSNs;
    const ms = _Number(r / _biMsNs); r %= _biMsNs;
    const us = _Number(r / _biUsNs); r %= _biUsNs;
    return makeDuration(dd.years * sg, dd.months * sg, dd.weeks * sg, dd.days * sg, h, min, s, ms, us, _Number(r));
  }

  defineMethod(ZonedDateTimeProto, "until", function (this: any, other: any, options?: any): any {
    return diffZdt(false, reqSlot(_zdtSlots, this), toZDT(other), getOptionsObject(options));
  }, 1);

  defineMethod(ZonedDateTimeProto, "since", function (this: any, other: any, options?: any): any {
    return diffZdt(true, reqSlot(_zdtSlots, this), toZDT(other), getOptionsObject(options));
  }, 1);

  defineMethod(ZonedDateTimeProto, "round", function (this: any, roundTo: any): any {
    const s = reqSlot(_zdtSlots, this);
    if (roundTo === undefined) throw new _TypeError("roundTo is required");
    let opts: any;
    if (typeof roundTo === "string") { opts = _objectCreate(null); opts.smallestUnit = roundTo; }
    else opts = getOptionsObject(roundTo);
    const inc = getRoundingIncrement(opts);
    const mode = getRoundingMode(opts, "halfExpand");
    const smallest = getTemporalUnit(opts, "smallestUnit", "datetime", "REQUIRED", null);
    const sIdx = UNIT_INDEX[smallest];
    if (sIdx < 3) throw new _RangeError("Invalid smallestUnit for ZonedDateTime.round: " + smallest);
    if (sIdx === 3) {
      validateRoundingIncrement(inc, 1, true);
      const p = zdtLocalParts(s);
      const ed = isoToEpochDays(p.y, p.m, p.d);
      const t0 = startOfDayNsUnchecked(s.tz, ed);
      const t1 = startOfDayNsUnchecked(s.tz, ed + _bi1);
      const dayLen = t1 - t0;
      const elapsed = s.ns - t0;
      // Rounding direction for ZonedDateTime is relative to epoch (Big Bang = floor = -inf).
      const up = pickRoundedBound(1, 0, 1, elapsed, dayLen, mode);
      return makeZDT(up ? t1 : t0, s.tz, s.cal);
    }
    validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
    const off = _BigInt(offsetAtEpochSec(s.tz, floorDivBig(s.ns, _biSNs)));
    const localNs = s.ns + off;
    const rounded = TI.roundI128AsIfPositive(localNs, _BigInt(inc) * UNIT_NS[sIdx], mode);
    return makeZDT(rounded - off, s.tz, s.cal);
  }, 1);

  defineMethod(ZonedDateTimeProto, "equals", function (this: any, other: any): boolean {
    const a = reqSlot(_zdtSlots, this);
    const b = toZDT(other);
    return a.ns === b.ns && a.tz === b.tz && a.cal === b.cal;
  }, 1);

  defineMethod(ZonedDateTimeProto, "toInstant", function (this: any): any {
    return makeInstant(reqSlot(_zdtSlots, this).ns);
  }, 0);

  defineMethod(ZonedDateTimeProto, "toPlainDate", function (this: any): any {
    const p = zdtLocalParts(reqSlot(_zdtSlots, this));
    return makePD(p.y, p.m, p.d, p.cal);
  }, 0);

  defineMethod(ZonedDateTimeProto, "toPlainTime", function (this: any): any {
    const p = zdtLocalParts(reqSlot(_zdtSlots, this));
    return makePT(p.h, p.min, p.s, p.ms, p.us, p.ns);
  }, 0);

  defineMethod(ZonedDateTimeProto, "toPlainDateTime", function (this: any): any {
    const p = zdtLocalParts(reqSlot(_zdtSlots, this));
    return makePDT(p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, p.cal);
  }, 0);

  defineMethod(ZonedDateTimeProto, "toString", function (this: any, options?: any): string {
    const s = reqSlot(_zdtSlots, this);
    const opts = getOptionsObject(options);
    const calOpt = getOption(opts, "calendarName", "string", CAL_NAME_MODES, "auto");
    const fsd = getFractionalSecondDigits(opts);
    const offOpt = getOption(opts, "offset", "string", SHOW_OFF_MODES, "auto");
    const mode = getRoundingMode(opts, "trunc");
    const smallest = getTemporalUnit(opts, "smallestUnit", "time", undefined, null);
    const tzOpt = getOption(opts, "timeZoneName", "string", TZ_NAME_MODES, "auto");
    if (smallest === "hour") throw new _RangeError("Invalid smallestUnit: hour");
    const prec = toSecondsStringPrecision(smallest, fsd);
    const rounded = TI.roundI128AsIfPositive(s.ns, _BigInt(prec.increment) * UNIT_NS[UNIT_INDEX[prec.unit]], mode);
    const off = offsetAtEpochSec(s.tz, floorDivBig(rounded, _biSNs));
    const p = splitEpochNs(rounded + _BigInt(off));
    return formatIsoExt(KIND_ZDT, p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, offOpt === "auto", off, s.tz, s.cal, calOpt, tzOpt, prec.precision);
  }, 0);

  defineMethod(ZonedDateTimeProto, "toJSON", function (this: any): string {
    const s = reqSlot(_zdtSlots, this);
    const p = zdtLocalParts(s);
    return formatIsoExt(KIND_ZDT, p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, true, p.off, s.tz, s.cal, "auto", "auto", -1);
  }, 0);

  defineMethod(ZonedDateTimeProto, "toLocaleString", function (this: any): string {
    const s = reqSlot(_zdtSlots, this);
    const p = zdtLocalParts(s);
    return formatIsoExt(KIND_ZDT, p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, true, p.off, s.tz, s.cal, "auto", "auto", -1);
  }, 0);

  defineMethod(ZonedDateTimeProto, "valueOf", valueOfThrow("ZonedDateTime"), 0);

  // ---- Register all 6 constructors on Temporal ----

  defineCtor(Temporal, PlainDate, "PlainDate", 3);
  defineCtor(Temporal, PlainTime, "PlainTime", 0);
  defineCtor(Temporal, PlainDateTime, "PlainDateTime", 3);
  defineCtor(Temporal, PlainYearMonth, "PlainYearMonth", 2);
  defineCtor(Temporal, PlainMonthDay, "PlainMonthDay", 2);
  defineCtor(Temporal, ZonedDateTime, "ZonedDateTime", 2);

  // ---- Wire W.TemporalInternal hooks ----

  TI.registerType(
    function (v: any): boolean {
      return _wmHas(_pdSlots, v) || _wmHas(_ptSlots, v) || _wmHas(_pdtSlots, v) ||
        _wmHas(_pymSlots, v) || _wmHas(_pmdSlots, v) || _wmHas(_zdtSlots, v);
    },
    function (v: any): any {
      let s: any = _wmGet(_pdSlots, v);
      if (s !== undefined) {
        const o: any = _objectCreate(null);
        o.kind = "plainDate"; o.year = s.y; o.month = s.m; o.day = s.d; o.calendarId = s.cal;
        return o;
      }
      s = _wmGet(_ptSlots, v);
      if (s !== undefined) {
        const o: any = _objectCreate(null);
        o.kind = "plainTime"; o.hour = s.h; o.minute = s.min; o.second = s.s; o.millisecond = s.ms; o.microsecond = s.us; o.nanosecond = s.ns;
        return o;
      }
      s = _wmGet(_pdtSlots, v);
      if (s !== undefined) {
        const o: any = _objectCreate(null);
        o.kind = "plainDateTime"; o.year = s.y; o.month = s.m; o.day = s.d; o.hour = s.h; o.minute = s.min; o.second = s.s; o.millisecond = s.ms; o.microsecond = s.us; o.nanosecond = s.ns; o.calendarId = s.cal;
        return o;
      }
      s = _wmGet(_pymSlots, v);
      if (s !== undefined) {
        const o: any = _objectCreate(null);
        o.kind = "plainYearMonth"; o.year = s.y; o.month = s.m; o.day = s.d; o.calendarId = s.cal;
        return o;
      }
      s = _wmGet(_pmdSlots, v);
      if (s !== undefined) {
        const o: any = _objectCreate(null);
        o.kind = "plainMonthDay"; o.year = s.y; o.month = s.m; o.day = s.d; o.calendarId = s.cal;
        return o;
      }
      s = _wmGet(_zdtSlots, v);
      if (s !== undefined) {
        const buf = new _Uint8Array(16);
        packI128(s.ns, buf, 0);
        const off = norm0(offsetAtEpochSec(s.tz, floorDivBig(s.ns, _biSNs)));
        const o: any = _objectCreate(null);
        o.kind = "zonedDateTime"; o.epochNs = s.ns; o.epochNsBytes = buf; o.timeZoneId = s.tz; o.calendarId = s.cal; o.offsetNanoseconds = off;
        return o;
      }
      return null;
    },
  );

  TI.registerNowHooks({
    zdtISO: (inst: any, tz: string): any => makeZDT(TI.getInstantEpochNs(inst), tz, "iso8601"),
    pdtISO: (inst: any, tz: string): any => {
      const ns = TI.getInstantEpochNs(inst);
      const p = splitEpochNs(ns + _BigInt(offsetAtEpochSec(tz, floorDivBig(ns, _biSNs))));
      return makePDT(p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns, "iso8601");
    },
    pdISO: (inst: any, tz: string): any => {
      const ns = TI.getInstantEpochNs(inst);
      const p = splitEpochNs(ns + _BigInt(offsetAtEpochSec(tz, floorDivBig(ns, _biSNs))));
      return makePD(p.y, p.m, p.d, "iso8601");
    },
    ptISO: (inst: any, tz: string): any => {
      const ns = TI.getInstantEpochNs(inst);
      const p = splitEpochNs(ns + _BigInt(offsetAtEpochSec(tz, floorDivBig(ns, _biSNs))));
      return makePT(p.h, p.min, p.s, p.ms, p.us, p.ns);
    },
  });

  TI.registerInstantToZdt((ns: bigint, tz: string): any => makeZDT(ns, tz, "iso8601"));

  TI.registerZdtAccessors(
    (item: any): bigint | null => {
      const z = _wmGet(_zdtSlots, item);
      return z !== undefined ? z.ns : null;
    },
    (item: any): string | null => {
      const z = _wmGet(_zdtSlots, item);
      return z !== undefined ? z.tz : null;
    },
  );

  // ---- Duration relativeTo hooks ----

  function toRel(item: any): any {
    if (item !== null && typeof item === "object") {
      const z = _wmGet(_zdtSlots, item);
      if (z !== undefined) return { zdt: z, pdt: null };
      const p = _wmGet(_pdtSlots, item);
      if (p !== undefined) return { zdt: null, pdt: p };
      const d = _wmGet(_pdSlots, item);
      if (d !== undefined) return { zdt: null, pdt: { y: d.y, m: d.m, d: d.d, h: 0, min: 0, s: 0, ms: 0, us: 0, ns: 0, cal: d.cal } };
      if (item.timeZone !== undefined) return { zdt: toZDT(item), pdt: null };
      return { zdt: null, pdt: toPDT(item) };
    }
    if (typeof item === "string") {
      rejectU2212(item);
      const pt = parseIsoStr(0, item);
      if (!pt.hasDate) throw new _RangeError("Invalid relativeTo string: " + item);
      if (pt.tzName.length > 0) return { zdt: toZDT(item), pdt: null };
      if (pt.hasZ) throw new _RangeError("Z without time zone annotation is invalid for relativeTo");
      if (pt.hasOff && !pt.hasTime) throw new _RangeError("Offset without time is invalid for relativeTo");
      const h = pt.hasTime ? pt.hour : 0;
      const min = pt.hasTime ? pt.minute : 0;
      const s = pt.hasTime ? pt.second : 0;
      const ms = pt.hasTime ? pt.ms : 0;
      const us = pt.hasTime ? pt.us : 0;
      const ns = pt.hasTime ? pt.ns : 0;
      checkPdtBounds(pt.year, pt.month, pt.day, h, min, s, ms, us, ns);
      const cal = pt.calendar.length > 0 ? canonCalId(pt.calendar) : "iso8601";
      return { zdt: null, pdt: { y: pt.year, m: pt.month, d: pt.day, h, min, s, ms, us, ns, cal } };
    }
    throw new _TypeError("Invalid relativeTo value");
  }

  function relToEpochOrCivil(rel: any, d: any): bigint {
    if (rel.zdt) return addZdtDur(rel.zdt, d, 1, _objectCreate(null));
    const p = addPdtDur(rel.pdt, d, 1, _objectCreate(null));
    return civilNsFromParts(p.y, p.m, p.d, p.h, p.min, p.s, p.ms, p.us, p.ns);
  }

  function unitDur(idx: number, n: number): any {
    const a = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0];
    a[idx] = n;
    return {
      years: a[0], months: a[1], weeks: a[2], days: a[3], hours: a[4],
      minutes: a[5], seconds: a[6], milliseconds: a[7], microseconds: a[8], nanoseconds: a[9],
    };
  }

  function relDiffFromStart(rel: any, endNs: bigint, lIdx: number): any {
    if (rel.zdt) {
      return diffZdt(false, rel.zdt, { ns: endNs, tz: rel.zdt.tz, cal: rel.zdt.cal }, { largestUnit: UNIT_NAMES[lIdx] });
    }
    const ed = splitEpochNs(endNs);
    return diffPdt(false, rel.pdt, { y: ed.y, m: ed.m, d: ed.d, h: ed.h, min: ed.min, s: ed.s, ms: ed.ms, us: ed.us, ns: ed.ns, cal: rel.pdt.cal }, { largestUnit: UNIT_NAMES[lIdx] });
  }

  function relRoundUnit(rel: any, d: any, uIdx: number, inc: number, mode: number): any {
    const startNs = rel.zdt ? rel.zdt.ns : civilNsFromParts(rel.pdt.y, rel.pdt.m, rel.pdt.d, rel.pdt.h, rel.pdt.min, rel.pdt.s, rel.pdt.ms, rel.pdt.us, rel.pdt.ns);
    const targetNs = relToEpochOrCivil(rel, d);
    if (uIdx >= 4) {
      const unitNs = UNIT_NS[uIdx];
      const rounded = roundI128(targetNs - startNs, _BigInt(inc) * unitNs, mode);
      return startNs + rounded;
    }
    const diff = relDiffFromStart(rel, targetNs, uIdx);
    const val = uIdx === 0 ? diff.years : uIdx === 1 ? diff.months : uIdx === 2 ? diff.weeks : diff.days;
    const sg = targetNs < startNs ? -1 : 1;
    const lo = _mathTrunc(val / inc) * inc;
    const hi = lo + sg * inc;
    const tLo = relToEpochOrCivil(rel, unitDur(uIdx, lo));
    const tHi = relToEpochOrCivil(rel, unitDur(uIdx, hi));
    const span = sg > 0 ? tHi - tLo : tLo - tHi;
    const num = sg > 0 ? targetNs - tLo : tLo - targetNs;
    const cmpHalf = num * _BigInt(2) - span;
    let pickHi = false;
    if (num === _bi0) pickHi = false;
    else if (mode === 0) pickHi = sg > 0;
    else if (mode === 1) pickHi = sg < 0;
    else if (mode === 2) pickHi = true;
    else if (mode === 3) pickHi = false;
    else if (mode === 4) pickHi = cmpHalf > _bi0 || (cmpHalf === _bi0 && sg > 0);
    else if (mode === 5) pickHi = cmpHalf > _bi0 || (cmpHalf === _bi0 && sg < 0);
    else if (mode === 6) pickHi = cmpHalf >= _bi0;
    else if (mode === 7) pickHi = cmpHalf > _bi0;
    else pickHi = cmpHalf > _bi0 || (cmpHalf === _bi0 && (_mathTrunc(lo / inc) & 1) !== 0);
    return pickHi ? tHi : tLo;
  }

  TI.registerDurationRelativeHooks({
    compare: (d1: any, d2: any, relRaw: any): number => {
      const rel = toRel(relRaw);
      if (d1.years === 0 && d1.months === 0 && d1.weeks === 0 && d1.days === 0 &&
          d2.years === 0 && d2.months === 0 && d2.weeks === 0 && d2.days === 0) {
        const t1 = durationTimeNs(d1);
        const t2 = durationTimeNs(d2);
        return t1 < t2 ? -1 : t1 > t2 ? 1 : 0;
      }
      const a = relToEpochOrCivil(rel, d1);
      const b = relToEpochOrCivil(rel, d2);
      return a < b ? -1 : a > b ? 1 : 0;
    },
    round: (d: any, lIdx: number, sIdx: number, inc: number, mode: number, relRaw: any): any => {
      const rel = toRel(relRaw);
      if (sIdx > 3) validateRoundingIncrement(inc, UNIT_MAX_INC[sIdx], false);
      const endNs = relRoundUnit(rel, d, sIdx, inc, mode);
      return relDiffFromStart(rel, endNs, lIdx);
    },
    total: (d: any, uIdx: number, relRaw: any): number => {
      const rel = toRel(relRaw);
      const startNs = rel.zdt ? rel.zdt.ns : civilNsFromParts(rel.pdt.y, rel.pdt.m, rel.pdt.d, rel.pdt.h, rel.pdt.min, rel.pdt.s, rel.pdt.ms, rel.pdt.us, rel.pdt.ns);
      const targetNs = relToEpochOrCivil(rel, d);
      if (uIdx >= 4) return exactDivToNumber(targetNs - startNs, UNIT_NS[uIdx]);
      if (targetNs === startNs) return 0;
      const diff = relDiffFromStart(rel, targetNs, uIdx);
      const base = uIdx === 0 ? diff.years : uIdx === 1 ? diff.months : uIdx === 2 ? diff.weeks : diff.days;
      const sg = targetNs < startNs ? -1 : 1;
      const tLo = relToEpochOrCivil(rel, unitDur(uIdx, base));
      const tHi = relToEpochOrCivil(rel, unitDur(uIdx, base + sg));
      if (tHi === tLo) return base;
      const frac = exactDivToNumber(targetNs - tLo, tHi - tLo);
      return base + sg * frac;
    },
  });
});
