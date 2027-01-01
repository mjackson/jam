// ECMA-402 Intl core namespace and constructors: Locale, PluralRules, Collator,
// Segmenter, RelativeTimeFormat, ListFormat, DisplayNames.
// Delegates parsing, likely subtags, plural rules, segmentation, collation, and
// formatting to pure-Blood `ops.intlDispatch`. Exposes shared helpers on `W.IntlInternal`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _Object = W.Object;
  const _ObjectProto = W.ObjectProto;
  const _Array = W.Array;
  const _String = W.String;
  const _Number = W.Number;
  const _Boolean = W.Boolean;
  const _isNaN = W.isNaN;
  const _isFinite = W.isFinite;
  const _mathFloor = W.mathFloor;
  const _mathTrunc = W.mathTrunc;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _Set = W.Set;
  const _setAdd = W.setAdd;
  const _setHas = W.setHas;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _Uint8Array = W.Uint8Array;
  const _ArrayBuffer = W.ArrayBuffer;
  const _DataView = W.DataView;
  const _RegExp = W.RegExp;
  const _reExec = W.reExec;
  const _hasOwn = W.hasOwn;
  const _symToStringTag = W.symToStringTag;
  const _symIterator = W.symIterator;
  const _objectCreate = W.objectCreate;
  const _defineProperty = W.defineProperty;
  const _reflectApply = W.reflectApply;
  const _safeCall = W.call;
  const _setFnMeta = W.setFnMeta;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _arrPush = W.arrPush;
  const _strSlice = W.strSlice;
  const _strToLowerCase = W.strToLowerCase;
  const _strIndexOf = W.strIndexOf;
  const _arrJoin = W.arrJoin;
  const _arrSort: any = W.uncurry(_Array.prototype.sort);
  const _taSet = W.taSet;
  const _taSubarray = W.taSubarray;
  const _taLength = W.taLength;
  const _toWebIDLString = W.toWebIDLString;
  const _decodeUtf8Slice = W.decodeUtf8Slice;
  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsIntlDispatch = ops.intlDispatch;
  const _registerNonSerializable = W.registerNonSerializable;
  const _IteratorPrototype = W.IteratorPrototype;

  const _dvSetF64: any = W.uncurry(_DataView.prototype.setFloat64);
  const _f64Buf = new _ArrayBuffer(8);
  const _f64Dv = new _DataView(_f64Buf);
  const _f64U8 = new _Uint8Array(_f64Buf);

  const DEFAULT_LOCALE = "en-US";

  // ---- Descriptor helpers (non-enumerable, non-constructible methods/getters) ----
  function makeNC(fn: any, name: string, len: number): any {
    const m = {
      m(this: any): any {
        return _reflectApply(fn, this, arguments);
      },
    }.m;
    _setFnMeta(m, name, len);
    return m;
  }

  function defMethod(target: any, name: string, fn: any, len: number): void {
    _defineProperty(target, name, {
      value: makeNC(fn, name, len),
      writable: true,
      enumerable: false,
      configurable: true,
    });
  }

  function defGetter(target: any, name: string, fn: any): void {
    const g = {
      g(this: any): any {
        return _safeCall(fn, this);
      },
    }.g;
    _setFnMeta(g, "get " + name, 0);
    _defineProperty(target, name, {
      get: g,
      set: undefined,
      enumerable: false,
      configurable: true,
    });
  }

  function defTag(target: any, tag: string): void {
    _defineProperty(target, _symToStringTag, {
      value: tag,
      writable: false,
      enumerable: false,
      configurable: true,
    });
  }

  function defCtor(ctor: any, name: string, len: number, tag: string): any {
    const proto = ctor.prototype;
    _defineProperty(ctor, "prototype", {
      value: proto,
      writable: false,
      enumerable: false,
      configurable: false,
    });
    _defineProperty(proto, "constructor", {
      value: ctor,
      writable: true,
      enumerable: false,
      configurable: true,
    });
    defTag(proto, tag);
    _setFnMeta(ctor, name, len);
    _defineProperty(Intl, name, {
      value: ctor,
      writable: true,
      enumerable: false,
      configurable: true,
    });
    return proto;
  }

  function checkBrand(map: any, self: any, name: string): any {
    const st = typeof self === "object" && self !== null ? _wmGet(map, self) : undefined;
    if (!st) throw new _TypeError("Incompatible receiver for Intl." + name);
    return st;
  }

  function toArray(items: any): any[] {
    const out = new _Array();
    for (let i = 0; i < items.length; i++) _arrSet(out, i, items[i]);
    return out;
  }

  function idxOf(list: string[], v: string): number {
    for (let i = 0; i < list.length; i++) {
      if (list[i] === v) return i;
    }
    return -1;
  }

  // ---- Binary Pack / Unpack codec matching web_intl_fmt.blood ----
  function packNew(cap?: number): any {
    return { b: new _Uint8Array(cap && cap > 0 ? cap : 64), n: 0 };
  }

  function packGrow(p: any, need: number): void {
    const req = p.n + need;
    if (req <= _taLength(p.b)) return;
    let cap = _taLength(p.b) * 2;
    if (cap < req) cap = req;
    const nb = new _Uint8Array(cap);
    _taSet(nb, p.b);
    p.b = nb;
  }

  function wrU8(p: any, v: number): void {
    packGrow(p, 1);
    p.b[p.n++] = v & 0xff;
  }

  function wrI8(p: any, v: number): void {
    wrU8(p, v < 0 ? v + 256 : v);
  }

  function wrU16(p: any, v: number): void {
    packGrow(p, 2);
    p.b[p.n++] = v & 0xff;
    p.b[p.n++] = (v >>> 8) & 0xff;
  }

  function wrI16(p: any, v: number): void {
    wrU16(p, v < 0 ? v + 65536 : v);
  }

  function wrU32(p: any, v: number): void {
    packGrow(p, 4);
    const u = v >>> 0;
    p.b[p.n++] = u & 0xff;
    p.b[p.n++] = (u >>> 8) & 0xff;
    p.b[p.n++] = (u >>> 16) & 0xff;
    p.b[p.n++] = (u >>> 24) & 0xff;
  }

  function wrI32(p: any, v: number): void {
    wrU32(p, v | 0);
  }

  function wrU64(p: any, lo: number, hi: number): void {
    wrU32(p, lo);
    wrU32(p, hi);
  }

  function wrI64(p: any, v: number): void {
    const hi = _mathFloor(v / 4294967296);
    const lo = v - hi * 4294967296;
    wrU32(p, lo >>> 0);
    wrU32(p, hi >>> 0);
  }

  function wrF64(p: any, v: number): void {
    _dvSetF64(_f64Dv, 0, v, true);
    packGrow(p, 8);
    _taSet(_taSubarray(p.b, p.n, p.n + 8), _f64U8);
    p.n += 8;
  }

  function wrStr(p: any, s: string): void {
    if (s.length === 0) {
      wrU32(p, 0);
      return;
    }
    const u = _opsTextEncodeUtf16(s);
    const n = _taLength(u);
    wrU32(p, n);
    packGrow(p, n);
    _taSet(_taSubarray(p.b, p.n, p.n + n), u);
    p.n += n;
  }

  function wrStrVec(p: any, list: string[]): void {
    wrU32(p, list.length);
    for (let i = 0; i < list.length; i++) wrStr(p, list[i]);
  }

  function packBytes(p: any): Uint8Array {
    return _taSubarray(p.b, 0, p.n);
  }

  function reTest(re: any, s: string): boolean {
    return _reExec(re, s) !== null;
  }

  function defData(obj: any, key: string, value: any): void {
    _defineProperty(obj, key, {
      value,
      writable: true,
      enumerable: true,
      configurable: true,
    });
  }

  function rdNeed(r: any, n: number): void {
    if (n < 0 || n > _taLength(r.b) - r.p) {
      throw new _RangeError("Truncated Intl payload");
    }
  }

  function rdNew(buf: Uint8Array): any {
    return { b: buf, p: 0 };
  }

  function rdU8(r: any): number {
    rdNeed(r, 1);
    return r.b[r.p++];
  }

  function rdU32(r: any): number {
    rdNeed(r, 4);
    const b = r.b;
    const p = r.p;
    r.p = p + 4;
    return (b[p] | (b[p + 1] << 8) | (b[p + 2] << 16) | (b[p + 3] << 24)) >>> 0;
  }

  function rdI32(r: any): number {
    return rdU32(r) | 0;
  }

  function rdU64Num(r: any): number {
    rdNeed(r, 8);
    const lo = rdU32(r);
    const hi = rdU32(r);
    return lo + hi * 4294967296;
  }

  function rdStr(r: any): string {
    const n = rdU32(r);
    if (n === 0) return "";
    rdNeed(r, n);
    const s = _decodeUtf8Slice(r.b, r.p, r.p + n);
    r.p += n;
    return s;
  }

  function rdStrVec(r: any): string[] {
    const cnt = rdU32(r);
    if (cnt > _taLength(r.b) - r.p) {
      throw new _RangeError("Truncated Intl payload");
    }
    const out = new _Array();
    for (let i = 0; i < cnt; i++) _arrSet(out, i, rdStr(r));
    return out;
  }

  function rdFormatted(r: any): any {
    const text = rdStr(r);
    const cnt = rdU32(r);
    if (cnt > _taLength(r.b) - r.p) {
      throw new _RangeError("Truncated Intl payload");
    }
    const parts = new _Array();
    for (let i = 0; i < cnt; i++) {
      const type = rdStr(r);
      const value = rdStr(r);
      const source = rdStr(r);
      const unit = rdStr(r);
      const part: any = {};
      defData(part, "type", type);
      defData(part, "value", value);
      if (source.length > 0) defData(part, "source", source);
      if (unit.length > 0) defData(part, "unit", unit);
      _arrSet(parts, i, part);
    }
    return { text, parts };
  }

  function intlCall(op: number, req: Uint8Array): Uint8Array {
    const res = _opsIntlDispatch(op, req);
    if (typeof res === "number") {
      if (res === -4) throw new _RangeError("Invalid Intl argument");
      throw new _TypeError("Intl internal error");
    }
    return res;
  }

  const Pack = {
    new: packNew,
    u8: wrU8,
    i8: wrI8,
    u16: wrU16,
    i16: wrI16,
    u32: wrU32,
    i32: wrI32,
    u64: wrU64,
    i64: wrI64,
    f64: wrF64,
    s: wrStr,
    sv: wrStrVec,
    bytes: packBytes,
  };

  const Unpack = {
    new: rdNew,
    u8: rdU8,
    u32: rdU32,
    i32: rdI32,
    u64Num: rdU64Num,
    s: rdStr,
    sv: rdStrVec,
    formatted: rdFormatted,
  };

  // ---- Shared ECMA-402 abstract operations ----
  function toNum(v: any): number {
    if (typeof v === "symbol" || typeof v === "bigint") {
      throw new _TypeError("Cannot convert value to number");
    }
    return _Number(v);
  }

  function coerceOptionsToObject(options: any): any {
    if (options === undefined) return _objectCreate(null);
    if (options === null) throw new _TypeError("Cannot convert undefined or null to object");
    return _Object(options);
  }

  function getOptionsObject(options: any): any {
    if (options === undefined) return _objectCreate(null);
    if (options === null || (typeof options !== "object" && typeof options !== "function")) {
      throw new _TypeError("Options must be an object");
    }
    return options;
  }

  function getOption(
    options: any,
    prop: string,
    type: string,
    values: string[] | undefined,
    fallback: any
  ): any {
    let v = options[prop];
    if (v === undefined) return fallback;
    if (type === "boolean") {
      v = _Boolean(v);
    } else if (type === "string") {
      v = _toWebIDLString(v);
    }
    if (values !== undefined && idxOf(values, v) < 0) {
      throw new _RangeError("Invalid value for " + prop + ": " + v);
    }
    return v;
  }

  function defaultNumberOption(v: any, min: number, max: number, fallback: number): number {
    if (v === undefined) return fallback;
    const n = toNum(v);
    if (_isNaN(n) || n < min || n > max) {
      throw new _RangeError("Value out of range");
    }
    return _mathFloor(n);
  }

  function getNumberOption(
    options: any,
    prop: string,
    min: number,
    max: number,
    fallback: number
  ): number {
    return defaultNumberOption(options[prop], min, max, fallback);
  }

  const _locState = new _WeakMap();

  function canonOne(tag: string): string {
    const p = packNew(tag.length + 12);
    wrU32(p, 1);
    wrStr(p, tag);
    const r = rdNew(intlCall(1, packBytes(p)));
    const cnt = rdU32(r);
    if (cnt < 1) throw new _RangeError("Invalid language tag: " + tag);
    return rdStr(r);
  }

  function canonicalizeLocaleList(locales: any): string[] {
    if (locales === undefined) return new _Array();
    if (locales === null) throw new _TypeError("Cannot convert undefined or null to object");
    const seen = new _Set();
    const out = new _Array();
    let outLen = 0;
    let O: any;
    let len: number;
    if (typeof locales === "string" || (typeof locales === "object" && _wmGet(_locState, locales) !== undefined)) {
      O = _arrNew();
      O[0] = locales;
      len = 1;
    } else {
      O = _Object(locales);
      const rawLen = toNum(O.length);
      len =
        _isNaN(rawLen) || rawLen <= 0
          ? 0
          : rawLen > 9007199254740991
            ? 9007199254740991
            : _mathTrunc(rawLen);
    }
    for (let k = 0; k < len; k++) {
      const pk = _String(k);
      if (!(pk in O)) continue;
      const kv = O[pk];
      if (
        kv === null ||
        (typeof kv !== "string" && typeof kv !== "object" && typeof kv !== "function")
      ) {
        throw new _TypeError("Language ID should be string or object");
      }
      const st = typeof kv === "object" ? _wmGet(_locState, kv) : undefined;
      const tag = st ? st.tag : _toWebIDLString(kv);
      const canon = canonOne(tag);
      if (!_setHas(seen, canon)) {
        _setAdd(seen, canon);
        _arrSet(out, outLen++, canon);
      }
    }
    return out;
  }

  function parseTagOp(tag: string): any {
    const p = packNew(tag.length + 8);
    wrStr(p, tag);
    const r = rdNew(intlCall(2, packBytes(p)));
    const canon = rdStr(r);
    const language = rdStr(r);
    const script = rdStr(r);
    const region = rdStr(r);
    const variants = rdStrVec(r);
    const nExt = rdU32(r);
    const uExts: any = _objectCreate(null);
    for (let i = 0; i < nExt; i++) {
      const k = rdStr(r);
      const v = rdStr(r);
      uExts[k] = v;
    }
    const privateUse = rdStr(r);
    return { tag: canon, language, script, region, variants, uExts, privateUse };
  }

  function localeInfoOp(tag: string): any {
    const p = packNew(tag.length + 8);
    wrStr(p, tag);
    const r = rdNew(intlCall(5, packBytes(p)));
    const resolved = rdStr(r);
    const defaultNs = rdStr(r);
    const isRtl = rdU8(r) !== 0;
    const firstDay = rdU8(r);
    const minDays = rdU8(r);
    const weekendStart = rdU8(r);
    const weekendEnd = rdU8(r);
    const preferredHc = rdStr(r);
    const allowedHcMask = rdU8(r);
    return {
      resolved,
      defaultNs,
      isRtl,
      firstDay,
      minDays,
      weekendStart,
      weekendEnd,
      preferredHc,
      allowedHcMask,
    };
  }

  function primaryLang(tag: string): string {
    const dash = _strIndexOf(tag, "-");
    return _strToLowerCase(dash >= 0 ? _strSlice(tag, 0, dash) : tag);
  }

  function stripUExt(tag: string): string {
    const idx = _strIndexOf(tag, "-u-");
    if (idx < 0) return tag;
    return _strSlice(tag, 0, idx);
  }

  function isLocaleSupported(tag: string): boolean {
    const base = stripUExt(tag);
    const info = localeInfoOp(base);
    return primaryLang(info.resolved) === primaryLang(base);
  }

  function supportedLocalesOf(requested: any, options?: any): string[] {
    const list = canonicalizeLocaleList(requested);
    const opt = coerceOptionsToObject(options);
    getOption(opt, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const out = new _Array();
    let n = 0;
    for (let i = 0; i < list.length; i++) {
      if (isLocaleSupported(list[i])) _arrSet(out, n++, list[i]);
    }
    return out;
  }

  function resolveLocale(requested: string[], matcher: string, relevantKeys?: string[]): any {
    void matcher;
    for (let i = 0; i < requested.length; i++) {
      const full = requested[i];
      const base = stripUExt(full);
      const info = localeInfoOp(base);
      if (primaryLang(info.resolved) === primaryLang(base)) {
        const parsed = parseTagOp(full);
        const extensions: any = _objectCreate(null);
        if (relevantKeys) {
          for (let j = 0; j < relevantKeys.length; j++) {
            const k = relevantKeys[j];
            if (parsed.uExts[k] !== undefined) extensions[k] = parsed.uExts[k];
          }
        }
        return {
          locale: base,
          dataLocale: info.resolved,
          defaultNs: info.defaultNs,
          extensions,
        };
      }
    }
    const defInfo = localeInfoOp(DEFAULT_LOCALE);
    return {
      locale: DEFAULT_LOCALE,
      dataLocale: defInfo.resolved,
      defaultNs: defInfo.defaultNs,
      extensions: _objectCreate(null),
    };
  }

  // ---- Intl namespace object ----
  const Intl: any = {};
  defTag(Intl, "Intl");

  defMethod(
    Intl,
    "getCanonicalLocales",
    function getCanonicalLocales(locales: any): string[] {
      return canonicalizeLocaleList(locales);
    },
    1
  );

  const SUPPORTED_KEYS = [
    "calendar",
    "collation",
    "currency",
    "numberingSystem",
    "timeZone",
    "unit",
  ];
  defMethod(
    Intl,
    "supportedValuesOf",
    function supportedValuesOf(key: any): string[] {
      const k = _toWebIDLString(key);
      if (idxOf(SUPPORTED_KEYS, k) < 0) {
        throw new _RangeError("Invalid key: " + k);
      }
      const p = packNew(k.length + 8);
      wrStr(p, k);
      return rdStrVec(rdNew(intlCall(7, packBytes(p))));
    },
    1
  );

  _defineProperty(_g, "Intl", {
    value: Intl,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  // ---- Intl.Locale ----
  const _reLang = new _RegExp("^[a-zA-Z]{2,3}$|^[a-zA-Z]{5,8}$");
  const _reScript = new _RegExp("^[a-zA-Z]{4}$");
  const _reRegion = new _RegExp("^[a-zA-Z]{2}$|^[0-9]{3}$");
  const _reType = new _RegExp("^[a-zA-Z0-9]{3,8}(?:-[a-zA-Z0-9]{3,8})*$");
  const _reVariants = new _RegExp("^(?:[a-zA-Z0-9]{5,8}|[0-9][a-zA-Z0-9]{3})(?:-(?:[a-zA-Z0-9]{5,8}|[0-9][a-zA-Z0-9]{3}))*$");
  const _fwNums = ["", "mon", "tue", "wed", "thu", "fri", "sat", "sun"];
  const _fwMap: any = _objectCreate(null);
  for (let i = 1; i <= 7; i++) _fwMap[_fwNums[i]] = i;
  const _rtlScripts = ["Arab", "Adlm", "Hebr", "Mand", "Nkoo", "Phnx", "Rohg", "Samr", "Syrc", "Thaa", "Yezi"];
  const _unkScripts = ["Zyyy", "Zinh", "Zzzz"];
  const _locTok = _objectCreate(null);

  function regionInfoTag(st: any): string {
    const rg = st.uExts.rg;
    if (rg && rg.length === 6 && _strSlice(rg, 2, 6) === "zzzz") {
      return st.language + "-" + _strSlice(rg, 0, 2);
    }
    const sd = st.uExts.sd;
    if (sd && sd.length >= 3) {
      return st.language + "-" + _strSlice(sd, 0, 2);
    }
    return st.tag;
  }

  function Locale(this: any, tag: any, options?: any): any {
    if (!new.target) throw new _TypeError("Constructor Intl.Locale requires 'new'");
    if (tag === _locTok) {
      _wmSet(_locState, this, options);
      return this;
    }
    if (
      tag === null ||
      (typeof tag !== "string" && typeof tag !== "object" && typeof tag !== "function")
    ) {
      throw new _TypeError("First argument to Intl.Locale constructor can't be empty or missing");
    }
    const existing = typeof tag === "object" ? _wmGet(_locState, tag) : undefined;
    const rawTag = existing ? existing.tag : _toWebIDLString(tag);
    const opts = coerceOptionsToObject(options);

    // Parse/validate base tag first per ECMA-402 §14.1.1.
    const parsed = parseTagOp(rawTag);

    // ApplyOptionsToTag in strict spec order: language, script, region, variants.
    let lang = parsed.language;
    let script = parsed.script;
    let region = parsed.region;
    let variants = parsed.variants;
    const oLang = getOption(opts, "language", "string", undefined, undefined);
    if (oLang !== undefined) {
      if (!reTest(_reLang, oLang)) throw new _RangeError("Invalid language: " + oLang);
      lang = oLang;
    }
    const oScript = getOption(opts, "script", "string", undefined, undefined);
    if (oScript !== undefined) {
      if (!reTest(_reScript, oScript)) throw new _RangeError("Invalid script: " + oScript);
      script = oScript;
    }
    const oRegion = getOption(opts, "region", "string", undefined, undefined);
    if (oRegion !== undefined) {
      if (!reTest(_reRegion, oRegion)) throw new _RangeError("Invalid region: " + oRegion);
      region = oRegion;
    }
    const oVar = getOption(opts, "variants", "string", undefined, undefined);
    if (oVar !== undefined) {
      if (!reTest(_reVariants, oVar)) throw new _RangeError("Invalid variants: " + oVar);
      variants = [oVar];
    }

    // ApplyUnicodeExtensionToTag in strict spec order.
    const ext = _objectCreate(null);
    const oldExts = parsed.uExts;
    const oldKeys = W.keys(oldExts);
    for (let i = 0; i < oldKeys.length; i++) ext[oldKeys[i]] = oldExts[oldKeys[i]];

    const oCa = getOption(opts, "calendar", "string", undefined, undefined);
    if (oCa !== undefined) {
      if (!reTest(_reType, oCa)) throw new _RangeError("Invalid calendar: " + oCa);
      ext.ca = _strToLowerCase(oCa);
    }
    const oCo = getOption(opts, "collation", "string", undefined, undefined);
    if (oCo !== undefined) {
      if (!reTest(_reType, oCo)) throw new _RangeError("Invalid collation: " + oCo);
      ext.co = _strToLowerCase(oCo);
    }
    const oFw = getOption(opts, "firstDayOfWeek", "string", undefined, undefined);
    if (oFw !== undefined) {
      const fwl = _strToLowerCase(oFw);
      if (fwl === "0" || fwl === "7") ext.fw = "sun";
      else if (fwl >= "1" && fwl <= "6" && fwl.length === 1) ext.fw = _fwNums[+fwl];
      else if (_hasOwn(_fwMap, fwl)) ext.fw = fwl;
      else throw new _RangeError("Invalid firstDayOfWeek: " + oFw);
    }
    const oHc = getOption(opts, "hourCycle", "string", ["h11", "h12", "h23", "h24"], undefined);
    if (oHc !== undefined) ext.hc = oHc;
    const oKf = getOption(opts, "caseFirst", "string", ["upper", "lower", "false"], undefined);
    if (oKf !== undefined) ext.kf = oKf;
    const oKn = getOption(opts, "numeric", "boolean", undefined, undefined);
    if (oKn !== undefined) ext.kn = oKn ? "true" : "false";
    const oNu = getOption(opts, "numberingSystem", "string", undefined, undefined);
    if (oNu !== undefined) {
      if (!reTest(_reType, oNu)) throw new _RangeError("Invalid numberingSystem: " + oNu);
      ext.nu = _strToLowerCase(oNu);
    }

    // Rebuild canonical tag if options modified anything.
    let rebuilt = lang;
    if (script.length > 0) rebuilt += "-" + script;
    if (region.length > 0) rebuilt += "-" + region;
    for (let i = 0; i < variants.length; i++) rebuilt += "-" + variants[i];
    const eKeys = W.keys(ext);
    if (eKeys.length > 0) {
      _arrSort(eKeys);
      rebuilt += "-u";
      for (let i = 0; i < eKeys.length; i++) {
        const k = eKeys[i];
        const v = ext[k];
        rebuilt += "-" + k;
        if (v.length > 0 && v !== "true") rebuilt += "-" + v;
      }
    }
    if (parsed.privateUse.length > 0) rebuilt += "-" + parsed.privateUse;

    _wmSet(_locState, this, parseTagOp(rebuilt));
  }

  const _locProto = defCtor(Locale, "Locale", 1, "Intl.Locale");

  defMethod(
    _locProto,
    "maximize",
    function maximize(this: any): any {
      const st = checkBrand(_locState, this, "Locale");
      const p = packNew(st.tag.length + 8);
      wrStr(p, st.tag);
      const maxTag = rdStr(rdNew(intlCall(3, packBytes(p))));
      return new Locale(_locTok, parseTagOp(maxTag));
    },
    0
  );

  defMethod(
    _locProto,
    "minimize",
    function minimize(this: any): any {
      const st = checkBrand(_locState, this, "Locale");
      const p = packNew(st.tag.length + 8);
      wrStr(p, st.tag);
      const minTag = rdStr(rdNew(intlCall(4, packBytes(p))));
      return new Locale(_locTok, parseTagOp(minTag));
    },
    0
  );

  defMethod(
    _locProto,
    "toString",
    function toString(this: any): string {
      return checkBrand(_locState, this, "Locale").tag;
    },
    0
  );

  defGetter(_locProto, "baseName", function (this: any): string {
    const st = checkBrand(_locState, this, "Locale");
    let b = st.language;
    if (st.script.length > 0) b += "-" + st.script;
    if (st.region.length > 0) b += "-" + st.region;
    for (let i = 0; i < st.variants.length; i++) b += "-" + st.variants[i];
    return b;
  });
  defGetter(_locProto, "language", function (this: any): string {
    return checkBrand(_locState, this, "Locale").language;
  });
  defGetter(_locProto, "script", function (this: any): string | undefined {
    const v = checkBrand(_locState, this, "Locale").script;
    return v.length > 0 ? v : undefined;
  });
  defGetter(_locProto, "region", function (this: any): string | undefined {
    const v = checkBrand(_locState, this, "Locale").region;
    return v.length > 0 ? v : undefined;
  });
  defGetter(_locProto, "variants", function (this: any): string | undefined {
    const v = checkBrand(_locState, this, "Locale").variants;
    return v.length > 0 ? _arrJoin(v, "-") : undefined;
  });
  defGetter(_locProto, "calendar", function (this: any): string | undefined {
    return checkBrand(_locState, this, "Locale").uExts.ca;
  });
  defGetter(_locProto, "collation", function (this: any): string | undefined {
    return checkBrand(_locState, this, "Locale").uExts.co;
  });
  defGetter(_locProto, "firstDayOfWeek", function (this: any): string | undefined {
    return checkBrand(_locState, this, "Locale").uExts.fw;
  });
  defGetter(_locProto, "hourCycle", function (this: any): string | undefined {
    return checkBrand(_locState, this, "Locale").uExts.hc;
  });
  defGetter(_locProto, "caseFirst", function (this: any): string | undefined {
    return checkBrand(_locState, this, "Locale").uExts.kf;
  });
  defGetter(_locProto, "numberingSystem", function (this: any): string | undefined {
    return checkBrand(_locState, this, "Locale").uExts.nu;
  });
  defGetter(_locProto, "numeric", function (this: any): boolean {
    const v = checkBrand(_locState, this, "Locale").uExts.kn;
    return v === "" || v === "true";
  });

  // Locale Info methods
  defMethod(
    _locProto,
    "getCalendars",
    function getCalendars(this: any): string[] {
      const ca = checkBrand(_locState, this, "Locale").uExts.ca;
      return ca !== undefined ? [ca] : ["gregory"];
    },
    0
  );
  defMethod(
    _locProto,
    "getCollations",
    function getCollations(this: any): string[] {
      const co = checkBrand(_locState, this, "Locale").uExts.co;
      return co !== undefined ? [co] : ["emoji", "eor"];
    },
    0
  );
  defMethod(
    _locProto,
    "getHourCycles",
    function getHourCycles(this: any): string[] {
      const st = checkBrand(_locState, this, "Locale");
      if (st.uExts.hc !== undefined) return [st.uExts.hc];
      const info = localeInfoOp(regionInfoTag(st));
      const out = new _Array();
      const seen = new _Set();
      const push = (hc: string): void => {
        if (!_setHas(seen, hc)) {
          _setAdd(seen, hc);
          _arrPush(out, hc);
        }
      };
      push(info.preferredHc);
      const mask = info.allowedHcMask;
      if (mask & 1) push("h23");
      if (mask & 14) push("h12");
      if (mask & 16) push("h11");
      if (mask & 32) push("h24");
      return out;
    },
    0
  );
  defMethod(
    _locProto,
    "getNumberingSystems",
    function getNumberingSystems(this: any): string[] {
      const st = checkBrand(_locState, this, "Locale");
      if (st.uExts.nu !== undefined) return [st.uExts.nu];
      return [localeInfoOp(st.tag).defaultNs];
    },
    0
  );
  defMethod(
    _locProto,
    "getTimeZones",
    function getTimeZones(this: any): string[] | undefined {
      const st = checkBrand(_locState, this, "Locale");
      if (st.region.length === 0) return undefined;
      return [];
    },
    0
  );
  defMethod(
    _locProto,
    "getTextInfo",
    function getTextInfo(this: any): any {
      const st = checkBrand(_locState, this, "Locale");
      if (st.script.length > 0) {
        if (idxOf(_unkScripts, st.script) >= 0) return { direction: undefined };
        return { direction: idxOf(_rtlScripts, st.script) >= 0 ? "rtl" : "ltr" };
      }
      if (st.language.length > 3) return { direction: undefined };
      return { direction: localeInfoOp(st.tag).isRtl ? "rtl" : "ltr" };
    },
    0
  );
  defMethod(
    _locProto,
    "getWeekInfo",
    function getWeekInfo(this: any): any {
      const st = checkBrand(_locState, this, "Locale");
      const info = localeInfoOp(regionInfoTag(st));
      const fw = st.uExts.fw;
      const firstDay = fw && _hasOwn(_fwMap, fw) ? _fwMap[fw] : info.firstDay;
      const weekend = new _Array();
      let d = info.weekendStart;
      for (let i = 0; i < 7; i++) {
        _arrPush(weekend, d);
        if (d === info.weekendEnd) break;
        d = d === 7 ? 1 : d + 1;
      }
      return { firstDay, weekend };
    },
    0
  );

  // ---- Intl.PluralRules ----
  const _prState = new _WeakMap();
  const PLURAL_PROBES = [0, 1, 2, 3, 6, 11, 100, 1000000];
  const PLURAL_ORDER = ["zero", "one", "two", "few", "many", "other"];
  const ROUND_MODES = ["ceil", "floor", "expand", "trunc", "halfCeil", "halfFloor", "halfExpand", "halfTrunc", "halfEven"];
  const ROUND_INCS = [1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 2500, 5000];
  const _numToFixed: any = W.uncurry(_Number.prototype.toFixed);
  const _numToPrecision: any = W.uncurry(_Number.prototype.toPrecision);

  function pluralSelectOp(loc: string, isOrd: boolean, isF64: boolean, val: any): any {
    const p = packNew(loc.length + 20);
    wrStr(p, loc);
    wrU8(p, isOrd ? 1 : 0);
    wrU8(p, isF64 ? 1 : 0);
    if (isF64) wrF64(p, val);
    else wrStr(p, val);
    const r = rdNew(intlCall(8, packBytes(p)));
    return { id: rdU8(r), name: rdStr(r) };
  }

  function pluralSelectVal(st: any, mv: any): any {
    if (typeof mv === "string") {
      return pluralSelectOp(st.dataLocale, st.isOrd, false, mv);
    }
    const n = mv;
    if (_isFinite(n)) {
      if (st.minSig !== undefined) {
        return pluralSelectOp(st.dataLocale, st.isOrd, false, _numToPrecision(n, st.minSig));
      }
      if (st.minFrac > 0) {
        return pluralSelectOp(st.dataLocale, st.isOrd, false, _numToFixed(n, st.minFrac));
      }
    }
    return pluralSelectOp(st.dataLocale, st.isOrd, true, n);
  }

  function toMathVal(st: any, raw: any): any {
    if (typeof raw === "bigint") return _String(raw);
    if (typeof raw === "string") {
      const n = toNum(raw);
      if (!_isFinite(n)) return n;
      return st.minFrac === 0 && st.minSig === undefined ? raw : n;
    }
    return toNum(raw);
  }

  function PluralRules(this: any, locales?: any, options?: any): void {
    if (!new.target) throw new _TypeError("Constructor Intl.PluralRules requires 'new'");
    const req = canonicalizeLocaleList(locales);
    const opts = getOptionsObject(options);
    const matcher = getOption(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const type = getOption(opts, "type", "string", ["cardinal", "ordinal"], "cardinal");
    const notation = getOption(opts, "notation", "string", ["standard", "scientific", "engineering", "compact"], "standard");
    const compactDisplay = getOption(opts, "compactDisplay", "string", ["short", "long"], "short");
    const minInt = getNumberOption(opts, "minimumIntegerDigits", 1, 21, 1);
    const mnfd = opts.minimumFractionDigits;
    const mxfd = opts.maximumFractionDigits;
    const mnsd = opts.minimumSignificantDigits;
    const mxsd = opts.maximumSignificantDigits;
    const roundingIncrement = getNumberOption(opts, "roundingIncrement", 1, 5000, 1);
    let incOk = false;
    for (let i = 0; i < ROUND_INCS.length; i++) if (ROUND_INCS[i] === roundingIncrement) incOk = true;
    if (!incOk) throw new _RangeError("Invalid roundingIncrement");
    const roundingMode = getOption(opts, "roundingMode", "string", ROUND_MODES, "halfExpand");
    const roundingPriority = getOption(opts, "roundingPriority", "string", ["auto", "morePrecision", "lessPrecision"], "auto");
    const trailingZeroDisplay = getOption(opts, "trailingZeroDisplay", "string", ["auto", "stripIfInteger"], "auto");
    const hasFrac = mnfd !== undefined || mxfd !== undefined;
    const hasSig = mnsd !== undefined || mxsd !== undefined;
    const needBoth = roundingPriority !== "auto";
    let minFrac: number | undefined;
    let maxFrac: number | undefined;
    let minSig: number | undefined;
    let maxSig: number | undefined;
    if (hasSig || needBoth) {
      minSig = defaultNumberOption(mnsd, 1, 21, 1);
      maxSig = defaultNumberOption(mxsd, minSig, 21, 21);
    }
    if (!hasSig || needBoth || hasFrac) {
      if (hasFrac || !hasSig || needBoth) {
        minFrac = defaultNumberOption(mnfd, 0, 100, 0);
        const maxDef = minFrac > 3 ? minFrac : 3;
        maxFrac = defaultNumberOption(mxfd, minFrac, 100, maxDef);
      }
    }
    if (roundingIncrement !== 1 && (minFrac !== maxFrac || roundingPriority !== "auto" || hasSig)) {
      throw new _RangeError("Invalid roundingIncrement combination");
    }
    const res = resolveLocale(req, matcher);
    _wmSet(_prState, this, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      type,
      isOrd: type === "ordinal",
      notation,
      compactDisplay: notation === "compact" ? compactDisplay : undefined,
      minInt,
      minFrac,
      maxFrac,
      minSig,
      maxSig,
      roundingIncrement,
      roundingMode,
      roundingPriority,
      trailingZeroDisplay,
      cats: null,
    });
  }

  const _prProto = defCtor(PluralRules, "PluralRules", 0, "Intl.PluralRules");
  defMethod(
    PluralRules,
    "supportedLocalesOf",
    function supportedLocalesOfPr(locales: any, options?: any): string[] {
      return supportedLocalesOf(locales, options);
    },
    1
  );
  defMethod(
    _prProto,
    "select",
    function select(this: any, value: any): string {
      const st = checkBrand(_prState, this, "PluralRules");
      return pluralSelectVal(st, toMathVal(st, value)).name;
    },
    1
  );
  defMethod(
    _prProto,
    "selectRange",
    function selectRange(this: any, start: any, end: any): string {
      const st = checkBrand(_prState, this, "PluralRules");
      if (start === undefined || end === undefined) {
        throw new _TypeError("start and end are required");
      }
      const x = toMathVal(st, start);
      const y = toMathVal(st, end);
      if (typeof x === "number" && _isNaN(x)) throw new _RangeError("Invalid range value");
      if (typeof y === "number" && _isNaN(y)) throw new _RangeError("Invalid range value");
      const a = pluralSelectVal(st, x).id;
      const b = pluralSelectVal(st, y).id;
      const p = packNew(st.dataLocale.length + 10);
      wrStr(p, st.dataLocale);
      wrU8(p, a);
      wrU8(p, b);
      const r = rdNew(intlCall(9, packBytes(p)));
      rdU8(r);
      return rdStr(r);
    },
    2
  );
  defMethod(
    _prProto,
    "resolvedOptions",
    function resolvedOptions(this: any): any {
      const st = checkBrand(_prState, this, "PluralRules");
      if (!st.cats) {
        const seen = new _Set();
        for (let i = 0; i < PLURAL_PROBES.length; i++) {
          _setAdd(seen, pluralSelectOp(st.dataLocale, st.isOrd, true, PLURAL_PROBES[i]).name);
        }
        const cats = new _Array();
        for (let i = 0; i < PLURAL_ORDER.length; i++) {
          if (_setHas(seen, PLURAL_ORDER[i])) _arrPush(cats, PLURAL_ORDER[i]);
        }
        st.cats = cats;
      }
      const out: any = {
        locale: st.locale,
        type: st.type,
        notation: st.notation,
      };
      if (st.compactDisplay !== undefined) defData(out, "compactDisplay", st.compactDisplay);
      defData(out, "minimumIntegerDigits", st.minInt);
      if (st.minFrac !== undefined) {
        defData(out, "minimumFractionDigits", st.minFrac);
        defData(out, "maximumFractionDigits", st.maxFrac);
      }
      if (st.minSig !== undefined) {
        defData(out, "minimumSignificantDigits", st.minSig);
        defData(out, "maximumSignificantDigits", st.maxSig);
      }
      defData(out, "pluralCategories", toArray(st.cats));
      defData(out, "roundingIncrement", st.roundingIncrement);
      defData(out, "roundingMode", st.roundingMode);
      defData(out, "roundingPriority", st.roundingPriority);
      defData(out, "trailingZeroDisplay", st.trailingZeroDisplay);
      return out;
    },
    0
  );

  // ---- Intl.Collator (callable WITH or WITHOUT new!) ----
  const _colState = new _WeakMap();
  const _colCmpCache = new _WeakMap();
  const SENS_LIST = ["base", "accent", "case", "variant"];
  const CASE_LIST = ["false", "upper", "lower"];

  function Collator(this: any, locales?: any, options?: any): any {
    const self = new.target ? this : _objectCreate(_colProto);
    const req = canonicalizeLocaleList(locales);
    const opts = coerceOptionsToObject(options);
    const usage = getOption(opts, "usage", "string", ["sort", "search"], "sort");
    const matcher = getOption(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const oCo = getOption(opts, "collation", "string", undefined, undefined);
    const oNum = getOption(opts, "numeric", "boolean", undefined, undefined);
    const oCf = getOption(opts, "caseFirst", "string", CASE_LIST, undefined);
    const sens = getOption(opts, "sensitivity", "string", SENS_LIST, "variant");
    const ignPOpt = getOption(opts, "ignorePunctuation", "boolean", undefined, undefined);
    const res = resolveLocale(req, matcher, ["co", "kn", "kf"]);
    let loc = res.locale;
    let uExt = "";
    const coExt = res.extensions.co;
    const coExtOk = coExt && coExt !== "standard" && coExt !== "search";
    const collation = oCo !== undefined ? oCo : coExtOk ? coExt : "default";
    if (coExtOk && collation === coExt) uExt += "-co-" + coExt;
    const cfExt = res.extensions.kf;
    const cfValid = idxOf(CASE_LIST, cfExt || "") >= 0;
    const caseFirst = oCf !== undefined ? oCf : cfValid ? cfExt : "false";
    if (cfValid && caseFirst === cfExt) uExt += "-kf-" + cfExt;
    const knExt = res.extensions.kn;
    const knValid = knExt === "" || knExt === "true" || knExt === "false";
    const knVal = knExt === "" || knExt === "true";
    const numeric = oNum !== undefined ? oNum : knVal;
    if (knValid && numeric === knVal) uExt += knExt === "false" ? "-kn-false" : "-kn";
    if (uExt) loc += "-u" + uExt;
    const ignP = ignPOpt !== undefined ? ignPOpt : primaryLang(res.dataLocale) === "th";
    _wmSet(_colState, self, {
      locale: loc,
      dataLocale: res.dataLocale,
      usage,
      usageId: usage === "search" ? 1 : 0,
      sensitivity: sens,
      sensId: idxOf(SENS_LIST, sens),
      ignorePunctuation: ignP,
      collation,
      numeric,
      caseFirst,
      cfId: idxOf(CASE_LIST, caseFirst),
    });
    return self;
  }

  const _colProto = defCtor(Collator, "Collator", 0, "Intl.Collator");
  defMethod(
    Collator,
    "supportedLocalesOf",
    function supportedLocalesOfCol(locales: any, options?: any): string[] {
      return supportedLocalesOf(locales, options);
    },
    1
  );
  defGetter(_colProto, "compare", function (this: any): any {
    const st = checkBrand(_colState, this, "Collator");
    let fn = _wmGet(_colCmpCache, this);
    if (!fn) {
      fn = makeNC(
        function compare(a: any, b: any): number {
          const x = _toWebIDLString(a);
          const y = _toWebIDLString(b);
          if (x === y) return 0;
          const p = packNew(st.dataLocale.length + st.collation.length + x.length + y.length + 24);
          wrStr(p, st.dataLocale);
          wrU8(p, st.sensId);
          wrU8(p, st.usageId);
          wrU8(p, st.numeric ? 1 : 0);
          wrU8(p, st.ignorePunctuation ? 1 : 0);
          wrU8(p, st.cfId);
          wrStr(p, st.collation);
          wrStr(p, x);
          wrStr(p, y);
          return rdI32(rdNew(intlCall(13, packBytes(p))));
        },
        "",
        2
      );
      _wmSet(_colCmpCache, this, fn);
    }
    return fn;
  });
  defMethod(
    _colProto,
    "resolvedOptions",
    function resolvedOptions(this: any): any {
      const st = checkBrand(_colState, this, "Collator");
      return {
        locale: st.locale,
        usage: st.usage,
        sensitivity: st.sensitivity,
        ignorePunctuation: st.ignorePunctuation,
        collation: st.collation,
        numeric: st.numeric,
        caseFirst: st.caseFirst,
      };
    },
    0
  );

  // ---- Intl.Segmenter ----
  const _segState = new _WeakMap();
  const _segsState = new _WeakMap();
  const _segIterState = new _WeakMap();
  const GRAN_LIST = ["grapheme", "word", "sentence"];

  function getSegmentsList(entry: any): any[] {
    if (entry.list) return entry.list;
    const op = entry.granId === 0 ? 10 : entry.granId === 1 ? 11 : 12;
    const p = packNew(entry.dataLocale.length + entry.input.length + 16);
    wrStr(p, entry.dataLocale);
    wrStr(p, entry.input);
    const r = rdNew(intlCall(op, packBytes(p)));
    const cnt = rdU32(r);
    const list = new _Array();
    for (let i = 0; i < cnt; i++) {
      rdU64Num(r); // utf8_start
      rdU64Num(r); // utf8_end
      const u16s = rdU64Num(r);
      const u16e = rdU64Num(r);
      const isWord = rdU8(r) !== 0;
      _arrSet(list, i, { s: u16s, e: u16e, w: isWord });
    }
    entry.list = list;
    return list;
  }

  function makeSegData(entry: any, item: any): any {
    const out: any = {};
    defData(out, "segment", _strSlice(entry.input, item.s, item.e));
    defData(out, "index", item.s);
    defData(out, "input", entry.input);
    if (entry.granId === 1) defData(out, "isWordLike", item.w);
    return out;
  }

  const _segIterProto = _objectCreate(_IteratorPrototype);
  defTag(_segIterProto, "Segmenter String Iterator");
  defMethod(
    _segIterProto,
    "next",
    function next(this: any): any {
      const it = checkBrand(_segIterState, this, "Segmenter String Iterator");
      const list = getSegmentsList(it.entry);
      if (it.idx >= list.length) return { value: undefined, done: true };
      return { value: makeSegData(it.entry, list[it.idx++]), done: false };
    },
    0
  );

  const _segsProto = _objectCreate(_ObjectProto);
  defMethod(
    _segsProto,
    "containing",
    function containing(this: any, index?: any): any {
      const entry = checkBrand(_segsState, this, "Segments");
      let n = toNum(index);
      n = _isNaN(n) || n === 0 ? 0 : _isFinite(n) ? _mathTrunc(n) : n;
      if (n < 0 || n >= entry.input.length) return undefined;
      const list = getSegmentsList(entry);
      for (let i = 0; i < list.length; i++) {
        const item = list[i];
        if (item.s <= n && n < item.e) return makeSegData(entry, item);
      }
      return undefined;
    },
    1
  );
  _defineProperty(_segsProto, _symIterator, {
    value: makeNC(
      function iterator(this: any): any {
        const entry = checkBrand(_segsState, this, "Segments");
        const it = _objectCreate(_segIterProto);
        _wmSet(_segIterState, it, { entry, idx: 0 });
        return it;
      },
      "[Symbol.iterator]",
      0
    ),
    writable: true,
    enumerable: false,
    configurable: true,
  });

  function Segmenter(this: any, locales?: any, options?: any): void {
    if (!new.target) throw new _TypeError("Constructor Intl.Segmenter requires 'new'");
    const req = canonicalizeLocaleList(locales);
    const opts = getOptionsObject(options);
    const matcher = getOption(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const gran = getOption(opts, "granularity", "string", GRAN_LIST, "grapheme");
    const res = resolveLocale(req, matcher);
    _wmSet(_segState, this, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      granularity: gran,
      granId: idxOf(GRAN_LIST, gran),
    });
  }

  const _segProto = defCtor(Segmenter, "Segmenter", 0, "Intl.Segmenter");
  defMethod(
    Segmenter,
    "supportedLocalesOf",
    function supportedLocalesOfSeg(locales: any, options?: any): string[] {
      return supportedLocalesOf(locales, options);
    },
    1
  );
  defMethod(
    _segProto,
    "segment",
    function segment(this: any, input: any): any {
      const st = checkBrand(_segState, this, "Segmenter");
      const s = _toWebIDLString(input);
      const segs = _objectCreate(_segsProto);
      _wmSet(_segsState, segs, {
        dataLocale: st.dataLocale,
        granId: st.granId,
        input: s,
        list: null,
      });
      return segs;
    },
    1
  );
  defMethod(
    _segProto,
    "resolvedOptions",
    function resolvedOptions(this: any): any {
      const st = checkBrand(_segState, this, "Segmenter");
      return { locale: st.locale, granularity: st.granularity };
    },
    0
  );

  // ---- Intl.RelativeTimeFormat ----
  const _rtfState = new _WeakMap();
  const STYLE_LIST = ["short", "narrow", "long"];
  const RT_UNITS = ["year", "quarter", "month", "week", "day", "hour", "minute", "second"];

  function parseRtUnit(s: string): number {
    let idx = idxOf(RT_UNITS, s);
    if (idx >= 0) return idx;
    if (s.length > 1 && s[s.length - 1] === "s") {
      idx = idxOf(RT_UNITS, _strSlice(s, 0, s.length - 1));
      if (idx >= 0) return idx;
    }
    throw new _RangeError("Invalid unit argument for RelativeTimeFormat: " + s);
  }

  function rtfCall(st: any, value: any, unit: any): any {
    const v = toNum(value);
    const uStr = _toWebIDLString(unit);
    if (!_isFinite(v)) throw new _RangeError("Value need to be finite number");
    const uId = parseRtUnit(uStr);
    const p = packNew(st.dataLocale.length + 18);
    wrStr(p, st.dataLocale);
    wrF64(p, v);
    wrU8(p, uId);
    wrU8(p, st.styleId);
    wrU8(p, st.numericId);
    return rdFormatted(rdNew(intlCall(24, packBytes(p))));
  }

  let _supNsCache: string[] | null = null;
  function supportedNs(): string[] {
    if (!_supNsCache) {
      const p = packNew(24);
      wrStr(p, "numberingSystem");
      _supNsCache = rdStrVec(rdNew(intlCall(7, packBytes(p))));
    }
    return _supNsCache;
  }

  function RelativeTimeFormat(this: any, locales?: any, options?: any): void {
    if (!new.target) throw new _TypeError("Constructor Intl.RelativeTimeFormat requires 'new'");
    const req = canonicalizeLocaleList(locales);
    const opts = coerceOptionsToObject(options);
    const matcher = getOption(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const oNu = getOption(opts, "numberingSystem", "string", undefined, undefined);
    if (oNu !== undefined && !reTest(_reType, oNu)) {
      throw new _RangeError("Invalid numberingSystem: " + oNu);
    }
    const style = getOption(opts, "style", "string", ["long", "short", "narrow"], "long");
    const numeric = getOption(opts, "numeric", "string", ["always", "auto"], "always");
    const res = resolveLocale(req, matcher, ["nu"]);
    const nuExt = res.extensions.nu;
    const supNs = supportedNs();
    const oNuOk = oNu !== undefined && idxOf(supNs, oNu) >= 0;
    const nuExtOk = nuExt !== undefined && idxOf(supNs, nuExt) >= 0;
    const ns = oNuOk ? oNu : nuExtOk ? nuExt : res.defaultNs;
    const loc = nuExtOk && ns === nuExt ? res.locale + "-u-nu-" + nuExt : res.locale;
    _wmSet(_rtfState, this, {
      locale: loc,
      dataLocale: res.dataLocale,
      style,
      styleId: idxOf(STYLE_LIST, style),
      numeric,
      numericId: numeric === "auto" ? 1 : 0,
      numberingSystem: ns,
    });
  }

  const _rtfProto = defCtor(
    RelativeTimeFormat,
    "RelativeTimeFormat",
    0,
    "Intl.RelativeTimeFormat"
  );
  defMethod(
    RelativeTimeFormat,
    "supportedLocalesOf",
    function supportedLocalesOfRtf(locales: any, options?: any): string[] {
      return supportedLocalesOf(locales, options);
    },
    1
  );
  defMethod(
    _rtfProto,
    "format",
    function format(this: any, value: any, unit: any): string {
      return rtfCall(checkBrand(_rtfState, this, "RelativeTimeFormat"), value, unit).text;
    },
    2
  );
  defMethod(
    _rtfProto,
    "formatToParts",
    function formatToParts(this: any, value: any, unit: any): any[] {
      return rtfCall(checkBrand(_rtfState, this, "RelativeTimeFormat"), value, unit).parts;
    },
    2
  );
  defMethod(
    _rtfProto,
    "resolvedOptions",
    function resolvedOptions(this: any): any {
      const st = checkBrand(_rtfState, this, "RelativeTimeFormat");
      return {
        locale: st.locale,
        style: st.style,
        numeric: st.numeric,
        numberingSystem: st.numberingSystem,
      };
    },
    0
  );

  // ---- Intl.ListFormat ----
  const _lfState = new _WeakMap();
  const LF_TYPES = ["conjunction", "disjunction", "unit"];

  function listFromIterable(list: any): string[] {
    if (list === undefined) return new _Array();
    const iterFn = list[_symIterator];
    if (typeof iterFn !== "function") throw new _TypeError("List is not iterable");
    const it = _safeCall(iterFn, list);
    const out = new _Array();
    let i = 0;
    while (true) {
      const step = _safeCall(it.next, it);
      if (step.done) break;
      if (typeof step.value !== "string") {
        try {
          const ret = it.return;
          if (ret !== undefined && ret !== null) _safeCall(ret, it);
        } catch (_e) {}
        throw new _TypeError("Iterable yielded non-string value");
      }
      _arrSet(out, i++, step.value);
    }
    return out;
  }

  function lfCall(st: any, list: any): any {
    const items = listFromIterable(list);
    const p = packNew(st.dataLocale.length + 24);
    wrStr(p, st.dataLocale);
    wrU8(p, st.typeId);
    wrU8(p, st.styleId);
    wrStrVec(p, items);
    return rdFormatted(rdNew(intlCall(25, packBytes(p))));
  }

  function ListFormat(this: any, locales?: any, options?: any): void {
    if (!new.target) throw new _TypeError("Constructor Intl.ListFormat requires 'new'");
    const req = canonicalizeLocaleList(locales);
    const opts = getOptionsObject(options);
    const matcher = getOption(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const type = getOption(opts, "type", "string", LF_TYPES, "conjunction");
    const style = getOption(opts, "style", "string", ["long", "short", "narrow"], "long");
    const res = resolveLocale(req, matcher);
    _wmSet(_lfState, this, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      type,
      typeId: idxOf(LF_TYPES, type),
      style,
      styleId: idxOf(STYLE_LIST, style),
    });
  }

  const _lfProto = defCtor(ListFormat, "ListFormat", 0, "Intl.ListFormat");
  defMethod(
    ListFormat,
    "supportedLocalesOf",
    function supportedLocalesOfLf(locales: any, options?: any): string[] {
      return supportedLocalesOf(locales, options);
    },
    1
  );
  defMethod(
    _lfProto,
    "format",
    function format(this: any, list?: any): string {
      return lfCall(checkBrand(_lfState, this, "ListFormat"), list).text;
    },
    1
  );
  defMethod(
    _lfProto,
    "formatToParts",
    function formatToParts(this: any, list?: any): any[] {
      return lfCall(checkBrand(_lfState, this, "ListFormat"), list).parts;
    },
    1
  );
  defMethod(
    _lfProto,
    "resolvedOptions",
    function resolvedOptions(this: any): any {
      const st = checkBrand(_lfState, this, "ListFormat");
      return { locale: st.locale, type: st.type, style: st.style };
    },
    0
  );

  // ---- Intl.DisplayNames ----
  const _dnState = new _WeakMap();
  const DN_TYPES = ["language", "region", "script", "currency", "calendar", "dateTimeField"];
  const DN_DT_FIELDS = [
    "era", "year", "quarter", "month", "weekOfYear", "weekday",
    "day", "dayPeriod", "hour", "minute", "second", "timeZoneName",
  ];
  const _reCurrency = new _RegExp("^[a-zA-Z]{3}$");

  function DisplayNames(this: any, locales: any, options: any): void {
    if (!new.target) throw new _TypeError("Constructor Intl.DisplayNames requires 'new'");
    const req = canonicalizeLocaleList(locales);
    if (options === undefined) {
      throw new _TypeError("Intl.DisplayNames requires an options argument");
    }
    const opts = getOptionsObject(options);
    const matcher = getOption(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const style = getOption(opts, "style", "string", ["narrow", "short", "long"], "long");
    const type = getOption(opts, "type", "string", DN_TYPES, undefined);
    if (type === undefined) throw new _TypeError("DisplayNames type option is required");
    const fallback = getOption(opts, "fallback", "string", ["code", "none"], "code");
    const langDisp =
      type === "language"
        ? getOption(opts, "languageDisplay", "string", ["dialect", "standard"], "dialect")
        : undefined;
    const res = resolveLocale(req, matcher);
    _wmSet(_dnState, this, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      style,
      type,
      typeId: idxOf(DN_TYPES, type),
      fallback,
      fbId: fallback === "none" ? 1 : 0,
      languageDisplay: langDisp,
    });
  }

  const _dnProto = defCtor(DisplayNames, "DisplayNames", 2, "Intl.DisplayNames");
  defMethod(
    DisplayNames,
    "supportedLocalesOf",
    function supportedLocalesOfDn(locales: any, options?: any): string[] {
      return supportedLocalesOf(locales, options);
    },
    1
  );
  defMethod(
    _dnProto,
    "of",
    function of(this: any, code: any): string | undefined {
      const st = checkBrand(_dnState, this, "DisplayNames");
      const s = _toWebIDLString(code);
      if (st.typeId === 0) parseTagOp(s);
      else if (st.typeId === 1 && !reTest(_reRegion, s)) throw new _RangeError("Invalid region");
      else if (st.typeId === 2 && !reTest(_reScript, s)) throw new _RangeError("Invalid script");
      else if (st.typeId === 3 && !reTest(_reCurrency, s)) throw new _RangeError("Invalid currency");
      else if (st.typeId === 4 && !reTest(_reType, s)) throw new _RangeError("Invalid calendar");
      else if (st.typeId === 5 && idxOf(DN_DT_FIELDS, s) < 0) throw new _RangeError("Invalid dateTimeField");
      const p = packNew(st.dataLocale.length + s.length + 14);
      wrStr(p, st.dataLocale);
      wrU8(p, st.typeId);
      wrU8(p, st.fbId);
      wrStr(p, s);
      const r = rdNew(intlCall(26, packBytes(p)));
      const found = rdU8(r);
      const val = rdStr(r);
      return found !== 0 ? val : undefined;
    },
    1
  );
  defMethod(
    _dnProto,
    "resolvedOptions",
    function resolvedOptions(this: any): any {
      const st = checkBrand(_dnState, this, "DisplayNames");
      const out: any = {
        locale: st.locale,
        style: st.style,
        type: st.type,
        fallback: st.fallback,
      };
      if (st.languageDisplay !== undefined) defData(out, "languageDisplay", st.languageDisplay);
      return out;
    },
    0
  );

  // Register all Intl instances as non-serializable for structuredClone.
  _registerNonSerializable(function (v: any): boolean {
    return (
      _wmGet(_locState, v) !== undefined ||
      _wmGet(_prState, v) !== undefined ||
      _wmGet(_colState, v) !== undefined ||
      _wmGet(_segState, v) !== undefined ||
      _wmGet(_segsState, v) !== undefined ||
      _wmGet(_segIterState, v) !== undefined ||
      _wmGet(_rtfState, v) !== undefined ||
      _wmGet(_lfState, v) !== undefined ||
      _wmGet(_dnState, v) !== undefined
    );
  });

  // Expose shared internal helpers on private `ops._` for Stage 4 (`intl_format.ts`).
  W.IntlInternal = {
    Intl,
    defaultLocale: DEFAULT_LOCALE,
    canonicalizeLocaleList,
    resolveLocale,
    supportedLocalesOf,
    coerceOptionsToObject,
    getOptionsObject,
    getOption,
    defaultNumberOption,
    getNumberOption,
    Pack,
    Unpack,
    intlCall,
    defCtor,
    defMethod,
    defGetter,
    defTag,
    checkBrand,
    idxOf,
    registerNonSerializable: _registerNonSerializable,
  };
});
