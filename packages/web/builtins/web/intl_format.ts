// ECMA-402 Intl formatters: NumberFormat, DateTimeFormat, DurationFormat, and
// prototype bridges (Date, Number, BigInt, String, and present Temporal ctors).
// Delegates all formatting, rounding, timezone lookup, and locale casing to
// pure-Blood `ops.intlDispatch` (ops 20, 21, 22, 23, 27, 28).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const II = W.IntlInternal;
  const TI = W.TemporalInternal;
  const Intl = II.Intl;
  const Pack = II.Pack;
  const Unpack = II.Unpack;
  const _intlCall = II.intlCall;
  const _canonLocales = II.canonicalizeLocaleList;
  const _resolveLocale = II.resolveLocale;
  const _supLocalesOf = II.supportedLocalesOf;
  const _coerceOpts = II.coerceOptionsToObject;
  const _getOpts = II.getOptionsObject;
  const _getOpt = II.getOption;
  const _defNumOpt = II.defaultNumberOption;
  const _getNumOpt = II.getNumberOption;
  const _defCtor = II.defCtor;
  const _defMethod = II.defMethod;
  const _defGetter = II.defGetter;
  const _checkBrand = II.checkBrand;
  const _idxOf = II.idxOf;
  const _regNonSer = II.registerNonSerializable;

  const _Object = W.Object;
  const _Array = W.Array;
  const _Number = W.Number;
  const _Boolean = W.Boolean;
  const _String = W.String;
  const _BigInt = W.BigInt;
  const _Date = W.Date;
  const _isNaN = W.isNaN;
  const _isFinite = W.isFinite;
  const _mathMin = W.mathMin;
  const _mathTrunc = W.mathTrunc;
  const _Uint8Array = W.Uint8Array;
  const _decodeUtf8Bytes = W.decodeUtf8Bytes;
  const _opsTzDispatch = ops.tzDispatch;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _RegExp = W.RegExp;
  const _reExec = W.reExec;
  const _objectCreate = W.objectCreate;
  const _hasOwn = W.hasOwn;
  const _defineProperty = W.defineProperty;
  const _reflectApply = W.reflectApply;
  const _call = W.call;
  const _setFnMeta = W.setFnMeta;
  const _arrSet = W.arrSet;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _strToLower = W.strToLowerCase;
  const _strToUpper = W.strToUpperCase;
  const _strTrim = W.strTrim;
  const _strCharCodeAt = W.strCharCodeAt;
  const _toWebIDLStr = W.toWebIDLString;
  const _dateGetTime = W.dateGetTime;
  const _dateNow = W.dateNow;
  const _numValueOf = W.numValueOf;
  const _biValueOf = W.bigIntValueOf;
  const _symToPrimitive = W.Symbol.toPrimitive;
  const _biToString: any = _BigInt ? W.uncurry(_BigInt.prototype.toString) : undefined;
  const _strProto = _String.prototype;
  const _origLocLower: any = W.uncurry(_strProto.toLocaleLowerCase);
  const _origLocUpper: any = W.uncurry(_strProto.toLocaleUpperCase);
  const _Collator = Intl.Collator;
  const _colCompareGet: any = W.getOwnPropDesc(_Collator.prototype, "compare").get;
  const _bi1e6 = _BigInt ? _BigInt(1000000) : undefined;

  const _reType = new _RegExp("^[a-zA-Z0-9]{3,8}(?:-[a-zA-Z0-9]{3,8})*$");
  const _reCur = new _RegExp("^[a-zA-Z]{3}$");
  const _reDec = new _RegExp("^[+-]?(?:[0-9]+(?:\\.[0-9]*)?|\\.[0-9]+)(?:[eE][+-]?[0-9]+)?$");
  const _reHexBinOct = new _RegExp("^0[xXbBoO][0-9a-fA-F]+$");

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

  function makeBound(fn: any, len: number): any {
    const f = {
      m(this: any): any {
        return _reflectApply(fn, undefined, arguments);
      },
    }.m;
    _setFnMeta(f, "", len);
    return f;
  }

  function mkMap(csv: string): any {
    const m: any = _objectCreate(null);
    let s = 0;
    const n = csv.length;
    for (let i = 0; i <= n; i++) {
      if (i === n || _strCharCodeAt(csv, i) === 44) {
        if (i > s) m[_strSlice(csv, s, i)] = 1;
        s = i + 1;
      }
    }
    return m;
  }

  function toNum(v: any): number {
    if (typeof v === "symbol" || typeof v === "bigint") {
      throw new _TypeError("Cannot convert value to number");
    }
    return _Number(v);
  }

  function toPrimNum(v: any): any {
    if (v === null || (typeof v !== "object" && typeof v !== "function")) return v;
    const prim = v[_symToPrimitive];
    if (prim !== undefined && prim !== null) {
      const r = _call(prim, v, "number");
      if (r !== null && (typeof r === "object" || typeof r === "function")) {
        throw new _TypeError("Cannot convert object to primitive value");
      }
      return r;
    }
    const vo = v.valueOf;
    if (typeof vo === "function") {
      const r = _call(vo, v);
      if (r === null || (typeof r !== "object" && typeof r !== "function")) return r;
    }
    const ts = v.toString;
    if (typeof ts === "function") {
      const r = _call(ts, v);
      if (r === null || (typeof r !== "object" && typeof r !== "function")) return r;
    }
    throw new _TypeError("Cannot convert object to primitive value");
  }

  function reqObjCoercible(v: any): void {
    if (v === undefined || v === null) {
      throw new _TypeError("Cannot convert undefined or null to object");
    }
  }

  function supportedList(key: string): any {
    const p = Pack.new(key.length + 8);
    Pack.s(p, key);
    const vec = Unpack.sv(Unpack.new(_intlCall(7, Pack.bytes(p))));
    const m: any = _objectCreate(null);
    for (let i = 0; i < vec.length; i++) m[vec[i]] = 1;
    return m;
  }

  let _supNs: any = null;
  let _supCal: any = null;
  function resolveNs(oNu: any, extNu: any, defNs: string): string {
    if (!_supNs) _supNs = supportedList("numberingSystem");
    const cand = oNu !== undefined ? oNu : extNu;
    if (cand !== undefined) {
      const l = _strToLower(cand);
      if (_supNs[l]) return l;
    }
    return defNs;
  }
  function resolveCal(oCa: any, extCa: any): string {
    if (!_supCal) _supCal = supportedList("calendar");
    let cand = oCa;
    if (cand !== undefined) {
      let l = _strToLower(cand);
      if (l === "islamic-rgsa") cand = undefined;
      else {
        if (l === "islamicc") l = "islamic-civil";
        if (l === "islamic") l = "islamic-tbla";
        if (_supCal[l]) return l;
      }
    }
    if (extCa !== undefined) {
      let l = _strToLower(extCa);
      if (l === "islamicc") l = "islamic-civil";
      if (l === "islamic") l = "islamic-tbla";
      if (l !== "islamic-rgsa" && _supCal[l]) return l;
    }
    return "gregory";
  }

  function getBoolOrStr(opts: any, prop: string, values: string[], trueVal: string, fallback: any): any {
    const v = opts[prop];
    if (v === undefined) return fallback;
    if (v === true) return trueVal;
    if (!_Boolean(v)) return false;
    const s = _toWebIDLStr(v);
    if (s === "true" || s === "false") return fallback;
    if (_idxOf(values, s) < 0) throw new _RangeError("Invalid " + prop + ": " + s);
    return s;
  }

  function copyOpts(opts: any): any {
    const src = _getOpts(opts);
    const o: any = _objectCreate(src);
    if (o.timeZone !== undefined) {
      throw new _TypeError("Cannot override timeZone on ZonedDateTime.toLocaleString");
    }
    return o;
  }

  // ---- Intl.NumberFormat (ECMA-402 §15) ----
  const _nfState = new _WeakMap();
  const _nfFmtCache = new _WeakMap();

  const NF_STYLES = ["decimal", "percent", "currency", "unit"];
  const NF_CUR_DISP = ["symbol", "narrowSymbol", "code", "name"];
  const NF_CUR_SIGN = ["standard", "accounting"];
  const NF_UNIT_DISP = ["short", "narrow", "long"];
  const NF_NOTATION = ["standard", "scientific", "engineering", "compact"];
  const NF_GROUP = ["auto", "always", "min2"];
  const NF_SIGN = ["auto", "never", "always", "exceptZero", "negative"];
  const NF_RPRIO = ["auto", "morePrecision", "lessPrecision"];
  const NF_TZD = ["auto", "stripIfInteger"];
  const ROUND_MODES = ["ceil", "floor", "expand", "trunc", "halfCeil", "halfFloor", "halfExpand", "halfTrunc", "halfEven"];
  const ROUND_INCS = [1, 2, 5, 10, 20, 25, 50, 100, 200, 250, 500, 1000, 2000, 2500, 5000];

  const _cur0 = mkMap("BIF,CLP,DJF,GNF,ISK,JPY,KMF,KRW,PYG,RWF,UGX,UYI,VND,VUV,XAF,XOF,XPF");
  const _cur3 = mkMap("BHD,IQD,JOD,KWD,LYD,OMR,TND");
  const _cur4 = mkMap("CLF,UYW");
  const _units = mkMap(
    "acre,bit,byte,celsius,centimeter,day,degree,fahrenheit,fluid-ounce,foot,gallon," +
    "gigabit,gigabyte,gram,hectare,hour,inch,kilobit,kilobyte,kilogram,kilometer,liter," +
    "megabit,megabyte,meter,microsecond,mile,mile-scandinavian,milliliter,millimeter," +
    "millisecond,minute,month,nanosecond,ounce,percent,petabyte,pound,second,stone," +
    "terabit,terabyte,week,yard,year"
  );

  function curDigits(code: string): number {
    if (_cur0[code]) return 0;
    if (_cur3[code]) return 3;
    if (_cur4[code]) return 4;
    return 2;
  }

  function isValidUnit(u: string): boolean {
    if (_units[u]) return true;
    const p = _strIndexOf(u, "-per-");
    if (p <= 0) return false;
    const a = _strSlice(u, 0, p);
    const b = _strSlice(u, p + 5, u.length);
    return !!(_units[a] && _units[b]);
  }

  // Returns { isF64: boolean, v: number | string, isNaN: boolean }
  function toIntlMathVal(raw: any): any {
    const x = toPrimNum(raw);
    if (typeof x === "bigint") {
      return { isF64: false, v: _biToString(x), isNaN: false };
    }
    if (typeof x === "symbol") {
      throw new _TypeError("Cannot convert Symbol to number");
    }
    if (typeof x === "string") {
      const t = _strTrim(x);
      if (t.length === 0) return { isF64: true, v: 0, isNaN: false };
      if (t === "NaN") return { isF64: true, v: NaN, isNaN: true };
      if (t === "Infinity" || t === "+Infinity") return { isF64: true, v: Infinity, isNaN: false };
      if (t === "-Infinity") return { isF64: true, v: -Infinity, isNaN: false };
      if (reTest(_reDec, t)) return { isF64: false, v: t, isNaN: false };
      if (reTest(_reHexBinOct, t)) {
        const n = _Number(t);
        return { isF64: true, v: n, isNaN: _isNaN(n) };
      }
      return { isF64: true, v: NaN, isNaN: true };
    }
    const n = _Number(x);
    return { isF64: true, v: n, isNaN: _isNaN(n) };
  }

  function packNumOpts(p: any, st: any): void {
    Pack.s(p, st.dataLocale);
    Pack.u8(p, st.styleId);
    Pack.s(p, st.currency || "");
    Pack.u8(p, st.curDispId);
    Pack.u8(p, st.curSignId);
    Pack.s(p, st.unit || "");
    Pack.u8(p, st.unitDispId);
    Pack.u8(p, st.notationId);
    Pack.u8(p, st.compactDispId);
    Pack.u8(p, st.groupId);
    Pack.u8(p, st.signId);
    Pack.s(p, st.numberingSystem);
    Pack.u8(p, st.minInt);
    Pack.i16(p, st.minFrac !== undefined ? st.minFrac : -1);
    Pack.i16(p, st.maxFrac !== undefined ? st.maxFrac : -1);
    Pack.i16(p, st.minSig !== undefined ? st.minSig : -1);
    Pack.i16(p, st.maxSig !== undefined ? st.maxSig : -1);
    Pack.u8(p, st.rPrioId);
    Pack.u32(p, st.roundingIncrement);
    Pack.u8(p, st.rModeId);
    Pack.u8(p, st.tzdId);
  }

  function packMathVal(p: any, mv: any): void {
    Pack.u8(p, mv.isF64 ? 1 : 0);
    if (mv.isF64) Pack.f64(p, mv.v);
    else Pack.s(p, mv.v);
  }

  function nfCall(st: any, val: any): any {
    const p = Pack.new(96);
    packNumOpts(p, st);
    packMathVal(p, toIntlMathVal(val));
    return Unpack.formatted(Unpack.new(_intlCall(20, Pack.bytes(p))));
  }

  function nfRangeCall(st: any, start: any, end: any): any {
    if (start === undefined || end === undefined) {
      throw new _TypeError("start and end are required");
    }
    const a = toIntlMathVal(start);
    const b = toIntlMathVal(end);
    if (a.isNaN || b.isNaN) throw new _RangeError("Invalid range value");
    const p = Pack.new(128);
    packNumOpts(p, st);
    packMathVal(p, a);
    packMathVal(p, b);
    return Unpack.formatted(Unpack.new(_intlCall(21, Pack.bytes(p))));
  }

  function NumberFormat(this: any, locales?: any, options?: any): any {
    const self = new.target ? this : _objectCreate(_nfProto);
    const req = _canonLocales(locales);
    const opts = _coerceOpts(options);
    const matcher = _getOpt(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const oNu = _getOpt(opts, "numberingSystem", "string", undefined, undefined);
    if (oNu !== undefined && !reTest(_reType, oNu)) {
      throw new _RangeError("Invalid numberingSystem: " + oNu);
    }
    const res = _resolveLocale(req, matcher, ["nu"]);
    const ns = resolveNs(oNu, res.extensions.nu, res.defaultNs);
    const style = _getOpt(opts, "style", "string", NF_STYLES, "decimal");
    let cur = _getOpt(opts, "currency", "string", undefined, undefined);
    if (cur !== undefined) {
      if (!reTest(_reCur, cur)) throw new _RangeError("Invalid currency: " + cur);
      cur = _strToUpper(cur);
    }
    const curDisp = _getOpt(opts, "currencyDisplay", "string", NF_CUR_DISP, "symbol");
    const curSign = _getOpt(opts, "currencySign", "string", NF_CUR_SIGN, "standard");
    if (style === "currency" && cur === undefined) {
      throw new _TypeError("Currency code is required with currency style");
    }
    const unit = _getOpt(opts, "unit", "string", undefined, undefined);
    if (unit !== undefined && !isValidUnit(unit)) {
      throw new _RangeError("Invalid unit: " + unit);
    }
    const unitDisp = _getOpt(opts, "unitDisplay", "string", NF_UNIT_DISP, "short");
    if (style === "unit" && unit === undefined) {
      throw new _TypeError("Unit is required with unit style");
    }
    const notation = _getOpt(opts, "notation", "string", NF_NOTATION, "standard");
    const mnid = _getNumOpt(opts, "minimumIntegerDigits", 1, 21, 1);
    const mnfd = opts.minimumFractionDigits;
    const mxfd = opts.maximumFractionDigits;
    const mnsd = opts.minimumSignificantDigits;
    const mxsd = opts.maximumSignificantDigits;
    const rInc = _getNumOpt(opts, "roundingIncrement", 1, 5000, 1);
    if (_idxOf(ROUND_INCS as any, rInc) < 0) {
      throw new _RangeError("Invalid roundingIncrement: " + rInc);
    }
    const rMode = _getOpt(opts, "roundingMode", "string", ROUND_MODES, "halfExpand");
    const rPrio = _getOpt(opts, "roundingPriority", "string", NF_RPRIO, "auto");
    const tzd = _getOpt(opts, "trailingZeroDisplay", "string", NF_TZD, "auto");

    const hasFrac = mnfd !== undefined || mxfd !== undefined;
    const hasSig = mnsd !== undefined || mxsd !== undefined;
    const needBoth = rPrio !== "auto";
    const isStdCur = style === "currency" && notation === "standard";
    const defMinF = isStdCur ? curDigits(cur) : 0;
    const defMaxF = isStdCur ? curDigits(cur) : style === "percent" ? 0 : 3;

    let minFrac: number | undefined;
    let maxFrac: number | undefined;
    let minSig: number | undefined;
    let maxSig: number | undefined;
    if (hasSig || needBoth) {
      minSig = _defNumOpt(mnsd, 1, 21, 1);
      maxSig = _defNumOpt(mxsd, minSig, 21, 21);
    }
    if (hasFrac || !hasSig || needBoth) {
      if (notation === "compact" && !hasFrac && !hasSig && !needBoth) {
        // Leave compact default rounding to Blood kernel (morePrecision 0 / 2 sig).
        minFrac = undefined;
        maxFrac = undefined;
      } else if (mnfd === undefined && mxfd !== undefined) {
        maxFrac = _defNumOpt(mxfd, 0, 100, defMaxF);
        minFrac = _mathMin(defMinF, maxFrac);
      } else {
        minFrac = _defNumOpt(mnfd, 0, 100, defMinF);
        const mxDef = minFrac > defMaxF ? minFrac : defMaxF;
        maxFrac = _defNumOpt(mxfd, minFrac, 100, mxDef);
      }
    }
    if (rInc !== 1) {
      if (rPrio !== "auto" || hasSig) {
        throw new _TypeError("Invalid roundingIncrement combination");
      }
      if (minFrac !== maxFrac) {
        throw new _RangeError("roundingIncrement requires minimumFractionDigits === maximumFractionDigits");
      }
    }

    const compactDispRaw = _getOpt(opts, "compactDisplay", "string", ["short", "long"], "short");
    const compactDisp = notation === "compact" ? compactDispRaw : undefined;
    const defGrp = notation === "compact" ? "min2" : "auto";
    const useGrp = getBoolOrStr(opts, "useGrouping", NF_GROUP, "always", defGrp);
    const signDisp = _getOpt(opts, "signDisplay", "string", NF_SIGN, "auto");

    const groupId = useGrp === false ? 3 : _idxOf(NF_GROUP, useGrp);
    _wmSet(_nfState, self, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      numberingSystem: ns,
      style,
      styleId: _idxOf(NF_STYLES, style),
      currency: style === "currency" ? cur : undefined,
      curDisp: style === "currency" ? curDisp : undefined,
      curDispId: _idxOf(NF_CUR_DISP, curDisp),
      curSign: style === "currency" ? curSign : undefined,
      curSignId: _idxOf(NF_CUR_SIGN, curSign),
      unit: style === "unit" ? unit : undefined,
      unitDisp: style === "unit" ? unitDisp : undefined,
      unitDispId: _idxOf(NF_UNIT_DISP, unitDisp),
      notation,
      notationId: _idxOf(NF_NOTATION, notation),
      compactDisplay: compactDisp,
      compactDispId: compactDisp === "long" ? 2 : 0,
      useGrouping: useGrp,
      groupId,
      signDisplay: signDisp,
      signId: _idxOf(NF_SIGN, signDisp),
      minInt: mnid,
      minFrac,
      maxFrac,
      minSig,
      maxSig,
      roundingIncrement: rInc,
      roundingMode: rMode,
      rModeId: _idxOf(ROUND_MODES, rMode),
      roundingPriority: rPrio,
      rPrioId: _idxOf(NF_RPRIO, rPrio),
      trailingZeroDisplay: tzd,
      tzdId: _idxOf(NF_TZD, tzd),
    });
    return self;
  }

  const _nfProto = _defCtor(NumberFormat, "NumberFormat", 0, "Intl.NumberFormat");
  _defMethod(NumberFormat, "supportedLocalesOf", function supportedLocalesOf(locales: any, options?: any): string[] {
    return _supLocalesOf(locales, options);
  }, 1);
  _defGetter(_nfProto, "format", function (this: any): any {
    const st = _checkBrand(_nfState, this, "NumberFormat");
    let fn = _wmGet(_nfFmtCache, this);
    if (!fn) {
      fn = makeBound(function (value: any): string {
        return nfCall(st, value).text;
      }, 1);
      _wmSet(_nfFmtCache, this, fn);
    }
    return fn;
  });
  _defMethod(_nfProto, "formatToParts", function formatToParts(this: any, value: any): any[] {
    return nfCall(_checkBrand(_nfState, this, "NumberFormat"), value).parts;
  }, 1);
  _defMethod(_nfProto, "formatRange", function formatRange(this: any, start: any, end: any): string {
    return nfRangeCall(_checkBrand(_nfState, this, "NumberFormat"), start, end).text;
  }, 2);
  _defMethod(_nfProto, "formatRangeToParts", function formatRangeToParts(this: any, start: any, end: any): any[] {
    return nfRangeCall(_checkBrand(_nfState, this, "NumberFormat"), start, end).parts;
  }, 2);
  _defMethod(_nfProto, "resolvedOptions", function resolvedOptions(this: any): any {
    const st = _checkBrand(_nfState, this, "NumberFormat");
    const out: any = {};
    defData(out, "locale", st.locale);
    defData(out, "numberingSystem", st.numberingSystem);
    defData(out, "style", st.style);
    if (st.style === "currency") {
      defData(out, "currency", st.currency);
      defData(out, "currencyDisplay", st.curDisp);
      defData(out, "currencySign", st.curSign);
    }
    if (st.style === "unit") {
      defData(out, "unit", st.unit);
      defData(out, "unitDisplay", st.unitDisp);
    }
    defData(out, "minimumIntegerDigits", st.minInt);
    if (st.minFrac !== undefined) {
      defData(out, "minimumFractionDigits", st.minFrac);
      defData(out, "maximumFractionDigits", st.maxFrac);
    }
    if (st.minSig !== undefined) {
      defData(out, "minimumSignificantDigits", st.minSig);
      defData(out, "maximumSignificantDigits", st.maxSig);
    }
    defData(out, "useGrouping", st.useGrouping);
    defData(out, "notation", st.notation);
    if (st.compactDisplay !== undefined) defData(out, "compactDisplay", st.compactDisplay);
    defData(out, "signDisplay", st.signDisplay);
    defData(out, "roundingIncrement", st.roundingIncrement);
    defData(out, "roundingMode", st.roundingMode);
    defData(out, "roundingPriority", st.roundingPriority);
    defData(out, "trailingZeroDisplay", st.trailingZeroDisplay);
    return out;
  }, 0);

  // ---- Intl.DateTimeFormat (ECMA-402 §11) ----
  const _dtfState = new _WeakMap();
  const _dtfFmtCache = new _WeakMap();

  const DT_STYLES = ["", "full", "long", "medium", "short"];
  const DT_W_NSL = ["narrow", "short", "long"];
  const DT_W_N2 = ["numeric", "2-digit"];
  const DT_W_MO = ["numeric", "2-digit", "short", "long", "narrow"];
  const DT_TZN = ["short", "long", "shortOffset", "longOffset", "shortGeneric", "longGeneric"];
  const DT_TZN_WIRE = ["", "short", "long", "shortOffset", "longOffset", "shortGeneric", "longGeneric"];
  const DT_HC = ["", "h11", "h12", "h23", "h24"];
  const DT_COMP_KEYS = [
    "weekday", "era", "year", "month", "day", "dayPeriod",
    "hour", "minute", "second", "fractionalSecondDigits", "timeZoneName",
  ];
  const DT_DATE_KEYS = ["weekday", "era", "year", "month", "day"];
  const DT_TIME_KEYS = ["dayPeriod", "hour", "minute", "second", "fractionalSecondDigits"];

  function dtCompCode(v: any): number {
    if (v === undefined) return 0;
    if (v === "numeric") return 1;
    if (v === "2-digit") return 2;
    if (v === "short") return 3;
    if (v === "long") return 4;
    if (v === "narrow") return 5;
    return 0;
  }

  function canonTzForIntl(raw: any): string {
    const s = _toWebIDLStr(raw);
    const c0 = s.length > 0 ? _strCharCodeAt(s, 0) : 0;
    if (c0 === 43 || c0 === 45) return TI.canonicalizeTimeZoneId(s);
    const lk = _opsTzDispatch(1, TI.encodeUtf8(s));
    if (typeof lk === "number") throw new _RangeError("Invalid time zone: " + s);
    const idx = new _Uint8Array(4);
    for (let i = 0; i < 4; i++) idx[i] = lk[i];
    const nm = _opsTzDispatch(2, idx);
    if (typeof nm === "number") throw new _RangeError("Invalid time zone: " + s);
    return _decodeUtf8Bytes(nm);
  }

  function hasAnyKey(st: any, keys: string[]): boolean {
    for (let i = 0; i < keys.length; i++) {
      if (st[keys[i]] !== undefined) return true;
    }
    return false;
  }

  function timeClip(n: number): number {
    if (!_isFinite(n) || n < -8.64e15 || n > 8.64e15) {
      throw new _RangeError("Invalid time value");
    }
    const t = _mathTrunc(n);
    return t === 0 ? 0 : t;
  }

  function numField(info: any, a: string, b: string): number {
    if (_hasOwn(info, a) && info[a] !== undefined) return info[a];
    if (_hasOwn(info, b) && info[b] !== undefined) return info[b];
    return 0;
  }

  // Returns { kind: "date"|"instant"|temporalKind, ms: number, tz?: string, cal?: string }
  function inspectDtVal(v: any, allowUndef: boolean): any {
    if (v === undefined) {
      if (!allowUndef) throw new _TypeError("Date value is required");
      return { kind: "date", ms: _dateNow() };
    }
    const info = TI.inspectFormattable(v);
    if (info !== null) {
      const k = info.kind;
      if (k === "zonedDateTime") {
        throw new _TypeError("Use ZonedDateTime.prototype.toLocaleString to format a ZonedDateTime");
      }
      if (k === "instant") {
        const msBig = _bi1e6 ? TI.floorDivBig(info.epochNs, _bi1e6) : 0;
        return { kind: "instant", ms: timeClip(_Number(msBig)) };
      }
      let y = 1970, mo = 1, d = 1, h = 0, mi = 0, s = 0, ms = 0;
      if (k === "plainDate" || k === "plainDateTime" || k === "plainYearMonth" || k === "plainMonthDay") {
        y = k === "plainMonthDay" ? (info.year !== undefined ? info.year : 1972) : info.year;
        mo = info.month;
        d = k === "plainYearMonth" ? (info.day !== undefined ? info.day : 1) : info.day;
      }
      if (k === "plainTime" || k === "plainDateTime") {
        h = info.hour || 0;
        mi = info.minute || 0;
        s = info.second || 0;
        ms = numField(info, "ms", "millisecond");
      }
      const days = _Number(TI.isoToEpochDays(y, mo, d));
      const todMs = ((h * 60 + mi) * 60 + s) * 1000 + ms;
      const cal = _hasOwn(info, "calendarId") && info.calendarId !== undefined
        ? info.calendarId
        : _hasOwn(info, "calendar") ? info.calendar : undefined;
      return {
        kind: k,
        ms: timeClip(days * 86400000 + todMs),
        tz: "UTC",
        cal,
      };
    }
    return { kind: "date", ms: timeClip(toNum(v)) };
  }

  function adjustDtOpts(st: any, tv: any): any {
    const k = tv.kind;
    if (k === "date" || k === "instant") return st;
    if (tv.cal !== undefined && tv.cal !== "iso8601" && tv.cal !== st.calendar) {
      throw new _RangeError("Incompatible calendar: " + tv.cal);
    }
    const o: any = _objectCreate(null);
    const ks = W.keys(st);
    for (let i = 0; i < ks.length; i++) o[ks[i]] = st[ks[i]];
    o.timeZone = "UTC";
    const hasD = hasAnyKey(st, DT_DATE_KEYS) || st.dateStyle !== undefined;
    const hasT = hasAnyKey(st, DT_TIME_KEYS) || st.timeStyle !== undefined;
    if (k === "plainDate") {
      if (hasT && !hasD) throw new _TypeError("Cannot format PlainDate with time-only options");
      o.timeStyle = undefined;
      for (let i = 0; i < DT_TIME_KEYS.length; i++) o[DT_TIME_KEYS[i]] = undefined;
      o.timeZoneName = undefined;
      if (!hasD) { o.year = "numeric"; o.month = "numeric"; o.day = "numeric"; }
    } else if (k === "plainTime") {
      if (hasD && !hasT) throw new _TypeError("Cannot format PlainTime with date-only options");
      o.dateStyle = undefined;
      for (let i = 0; i < DT_DATE_KEYS.length; i++) o[DT_DATE_KEYS[i]] = undefined;
      o.timeZoneName = undefined;
      if (!hasT) { o.hour = "numeric"; o.minute = "numeric"; o.second = "numeric"; }
    } else if (k === "plainYearMonth") {
      if (st.timeStyle !== undefined || (hasT && st.year === undefined && st.month === undefined && st.era === undefined)) {
        throw new _TypeError("Cannot format PlainYearMonth with time options");
      }
      o.timeStyle = undefined; o.day = undefined; o.weekday = undefined; o.timeZoneName = undefined;
      for (let i = 0; i < DT_TIME_KEYS.length; i++) o[DT_TIME_KEYS[i]] = undefined;
      if (o.dateStyle === undefined && o.year === undefined && o.month === undefined && o.era === undefined) {
        o.year = "numeric"; o.month = "numeric";
      }
    } else if (k === "plainMonthDay") {
      if (st.timeStyle !== undefined || (hasT && st.month === undefined && st.day === undefined)) {
        throw new _TypeError("Cannot format PlainMonthDay with time options");
      }
      o.timeStyle = undefined; o.year = undefined; o.era = undefined; o.weekday = undefined; o.timeZoneName = undefined;
      for (let i = 0; i < DT_TIME_KEYS.length; i++) o[DT_TIME_KEYS[i]] = undefined;
      if (o.dateStyle === undefined && o.month === undefined && o.day === undefined) {
        o.month = "numeric"; o.day = "numeric";
      }
    } else if (k === "plainDateTime") {
      o.timeZoneName = undefined;
      if (!hasD && !hasT) {
        o.year = "numeric"; o.month = "numeric"; o.day = "numeric";
        o.hour = "numeric"; o.minute = "numeric"; o.second = "numeric";
      }
    }
    return o;
  }

  function packDtOpts(p: any, o: any): void {
    Pack.s(p, o.dataLocale);
    Pack.s(p, o.timeZone);
    Pack.s(p, o.calendar);
    Pack.s(p, o.numberingSystem);
    Pack.u8(p, o.dateStyle !== undefined ? _idxOf(DT_STYLES, o.dateStyle) : 0);
    Pack.u8(p, o.timeStyle !== undefined ? _idxOf(DT_STYLES, o.timeStyle) : 0);
    Pack.u8(p, dtCompCode(o.weekday));
    Pack.u8(p, dtCompCode(o.era));
    Pack.u8(p, dtCompCode(o.year));
    Pack.u8(p, dtCompCode(o.month));
    Pack.u8(p, dtCompCode(o.day));
    Pack.u8(p, dtCompCode(o.dayPeriod));
    Pack.u8(p, dtCompCode(o.hour));
    Pack.u8(p, dtCompCode(o.minute));
    Pack.u8(p, dtCompCode(o.second));
    Pack.u8(p, o.fractionalSecondDigits !== undefined ? o.fractionalSecondDigits : 0);
    Pack.u8(p, o.timeZoneName !== undefined ? _idxOf(DT_TZN_WIRE, o.timeZoneName) : 0);
    Pack.u8(p, o.optHc !== undefined ? _idxOf(DT_HC, o.optHc) : 0);
    Pack.i8(p, o.hour12 === undefined ? -1 : o.hour12 ? 1 : 0);
  }

  function dtfCall(st: any, date: any): any {
    const tv = inspectDtVal(date, true);
    const o = adjustDtOpts(st, tv);
    const p = Pack.new(96);
    packDtOpts(p, o);
    Pack.i64(p, tv.ms);
    return Unpack.formatted(Unpack.new(_intlCall(22, Pack.bytes(p))));
  }

  function dtfRangeCall(st: any, start: any, end: any): any {
    if (start === undefined || end === undefined) {
      throw new _TypeError("startDate and endDate are required");
    }
    const a = inspectDtVal(start, false);
    const b = inspectDtVal(end, false);
    if (a.kind !== b.kind) {
      throw new _TypeError("Mismatched date/time types for formatRange");
    }
    const o = adjustDtOpts(st, a);
    const p = Pack.new(112);
    packDtOpts(p, o);
    Pack.i64(p, a.ms);
    Pack.i64(p, b.ms);
    return Unpack.formatted(Unpack.new(_intlCall(23, Pack.bytes(p))));
  }

  function toDtOpts(options: any, req: string, def: string): any {
    if (options === null) throw new _TypeError("Cannot convert undefined or null to object");
    const o = _objectCreate(options === undefined ? null : _Object(options));
    let needDefaults = true;
    if (req === "date" || req === "any") {
      if (o.weekday !== undefined || o.year !== undefined || o.month !== undefined || o.day !== undefined) needDefaults = false;
    }
    if (req === "time" || req === "any") {
      if (o.dayPeriod !== undefined || o.hour !== undefined || o.minute !== undefined || o.second !== undefined || o.fractionalSecondDigits !== undefined) needDefaults = false;
    }
    const ds = o.dateStyle;
    const ts = o.timeStyle;
    if (req === "date" && ts !== undefined) {
      throw new _TypeError("timeStyle cannot be used with toLocaleDateString");
    }
    if (req === "time" && ds !== undefined) {
      throw new _TypeError("dateStyle cannot be used with toLocaleTimeString");
    }
    if ((req === "date" && ds !== undefined) || (req === "time" && ts !== undefined) || (req === "any" && (ds !== undefined || ts !== undefined))) {
      needDefaults = false;
    }
    if (needDefaults && (def === "date" || def === "all")) {
      defData(o, "year", "numeric");
      defData(o, "month", "numeric");
      defData(o, "day", "numeric");
    }
    if (needDefaults && (def === "time" || def === "all")) {
      defData(o, "hour", "numeric");
      defData(o, "minute", "numeric");
      defData(o, "second", "numeric");
    }
    return o;
  }

  function DateTimeFormat(this: any, locales?: any, options?: any): any {
    const self = new.target ? this : _objectCreate(_dtfProto);
    const req = _canonLocales(locales);
    const opts = _coerceOpts(options);
    const matcher = _getOpt(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const oCa = _getOpt(opts, "calendar", "string", undefined, undefined);
    if (oCa !== undefined && !reTest(_reType, oCa)) throw new _RangeError("Invalid calendar: " + oCa);
    const oNu = _getOpt(opts, "numberingSystem", "string", undefined, undefined);
    if (oNu !== undefined && !reTest(_reType, oNu)) throw new _RangeError("Invalid numberingSystem: " + oNu);
    const hour12 = _getOpt(opts, "hour12", "boolean", undefined, undefined);
    const optHc = _getOpt(opts, "hourCycle", "string", ["h11", "h12", "h23", "h24"], undefined);
    const tzOpt = opts.timeZone;
    const tz = tzOpt === undefined ? "UTC" : canonTzForIntl(tzOpt);

    const weekday = _getOpt(opts, "weekday", "string", DT_W_NSL, undefined);
    const era = _getOpt(opts, "era", "string", DT_W_NSL, undefined);
    const year = _getOpt(opts, "year", "string", DT_W_N2, undefined);
    const month = _getOpt(opts, "month", "string", DT_W_MO, undefined);
    const day = _getOpt(opts, "day", "string", DT_W_N2, undefined);
    const dayPeriod = _getOpt(opts, "dayPeriod", "string", DT_W_NSL, undefined);
    const hour = _getOpt(opts, "hour", "string", DT_W_N2, undefined);
    const minute = _getOpt(opts, "minute", "string", DT_W_N2, undefined);
    const second = _getOpt(opts, "second", "string", DT_W_N2, undefined);
    const fsd = _getNumOpt(opts, "fractionalSecondDigits", 1, 3, undefined as any);
    const timeZoneName = _getOpt(opts, "timeZoneName", "string", DT_TZN, undefined);
    _getOpt(opts, "formatMatcher", "string", ["basic", "best fit"], "best fit");
    const dateStyle = _getOpt(opts, "dateStyle", "string", ["full", "long", "medium", "short"], undefined);
    const timeStyle = _getOpt(opts, "timeStyle", "string", ["full", "long", "medium", "short"], undefined);

    const hasExplicit =
      weekday !== undefined || era !== undefined || year !== undefined ||
      month !== undefined || day !== undefined || dayPeriod !== undefined ||
      hour !== undefined || minute !== undefined || second !== undefined ||
      fsd !== undefined || timeZoneName !== undefined;
    if ((dateStyle !== undefined || timeStyle !== undefined) && hasExplicit) {
      throw new _TypeError("dateStyle/timeStyle cannot be combined with component options");
    }

    const res = _resolveLocale(req, matcher, ["ca", "nu", "hc"]);
    const calendar = resolveCal(oCa, res.extensions.ca);
    const ns = resolveNs(oNu, res.extensions.nu, res.defaultNs);
    const hasHour = hour !== undefined || timeStyle !== undefined;

    let effYear = year;
    let effMonth = month;
    let effDay = day;
    if (dateStyle === undefined && timeStyle === undefined && !hasExplicit) {
      effYear = "numeric";
      effMonth = "numeric";
      effDay = "numeric";
    }

    let hc: string | undefined;
    let effH12: boolean | undefined;
    if (hasHour) {
      if (hour12 === true) { hc = "h12"; effH12 = true; }
      else if (hour12 === false) { hc = "h23"; effH12 = false; }
      else {
        hc = optHc !== undefined ? optHc : (res.extensions.hc || "h12");
        effH12 = hc === "h11" || hc === "h12";
      }
    }

    _wmSet(_dtfState, self, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      calendar,
      numberingSystem: ns,
      timeZone: tz,
      hourCycle: hc,
      hour12: effH12,
      optHc: hour12 !== undefined ? undefined : (optHc !== undefined ? optHc : res.extensions.hc),
      rawH12: hour12,
      weekday, era, year: effYear, month: effMonth, day: effDay,
      dayPeriod, hour, minute, second,
      fractionalSecondDigits: fsd,
      timeZoneName, dateStyle, timeStyle,
    });
    return self;
  }

  const _dtfProto = _defCtor(DateTimeFormat, "DateTimeFormat", 0, "Intl.DateTimeFormat");
  _defMethod(DateTimeFormat, "supportedLocalesOf", function supportedLocalesOf(locales: any, options?: any): string[] {
    return _supLocalesOf(locales, options);
  }, 1);
  _defGetter(_dtfProto, "format", function (this: any): any {
    const st = _checkBrand(_dtfState, this, "DateTimeFormat");
    let fn = _wmGet(_dtfFmtCache, this);
    if (!fn) {
      fn = makeBound(function (date?: any): string {
        return dtfCall(st, date).text;
      }, 1);
      _wmSet(_dtfFmtCache, this, fn);
    }
    return fn;
  });
  _defMethod(_dtfProto, "formatToParts", function formatToParts(this: any, date?: any): any[] {
    return dtfCall(_checkBrand(_dtfState, this, "DateTimeFormat"), date).parts;
  }, 1);
  _defMethod(_dtfProto, "formatRange", function formatRange(this: any, startDate: any, endDate: any): string {
    return dtfRangeCall(_checkBrand(_dtfState, this, "DateTimeFormat"), startDate, endDate).text;
  }, 2);
  _defMethod(_dtfProto, "formatRangeToParts", function formatRangeToParts(this: any, startDate: any, endDate: any): any[] {
    return dtfRangeCall(_checkBrand(_dtfState, this, "DateTimeFormat"), startDate, endDate).parts;
  }, 2);
  _defMethod(_dtfProto, "resolvedOptions", function resolvedOptions(this: any): any {
    const st = _checkBrand(_dtfState, this, "DateTimeFormat");
    const out: any = {};
    defData(out, "locale", st.locale);
    defData(out, "calendar", st.calendar);
    defData(out, "numberingSystem", st.numberingSystem);
    defData(out, "timeZone", st.timeZone);
    if (st.hourCycle !== undefined) {
      defData(out, "hourCycle", st.hourCycle);
      defData(out, "hour12", st.hour12);
    }
    for (let i = 0; i < DT_COMP_KEYS.length; i++) {
      const k = DT_COMP_KEYS[i];
      if (st[k] !== undefined) defData(out, k, st[k]);
    }
    if (st.dateStyle !== undefined) defData(out, "dateStyle", st.dateStyle);
    if (st.timeStyle !== undefined) defData(out, "timeStyle", st.timeStyle);
    return out;
  }, 0);

  // ---- Intl.DurationFormat ----
  const _dfState = new _WeakMap();
  const DF_STYLES = ["short", "narrow", "long", "digital"];
  const DF_STYLE_CODE: any = _objectCreate(null);
  DF_STYLE_CODE.short = 0;
  DF_STYLE_CODE.narrow = 1;
  DF_STYLE_CODE.long = 2;
  DF_STYLE_CODE.digital = 3;
  DF_STYLE_CODE.numeric = 4;
  DF_STYLE_CODE["2-digit"] = 5;

  const DF_UNITS = [
    "years", "months", "weeks", "days", "hours",
    "minutes", "seconds", "milliseconds", "microseconds", "nanoseconds",
  ];
  const DF_DATE_ST = ["long", "short", "narrow"];
  const DF_HMS_ST = ["long", "short", "narrow", "numeric", "2-digit"];
  const DF_SUB_ST = ["long", "short", "narrow", "numeric"];
  const DF_DISP = ["auto", "always"];

  function readDurForFmt(dur: any): any {
    if (dur === null || (typeof dur !== "object" && typeof dur !== "string")) {
      throw new _TypeError("Invalid duration");
    }
    return TI.toDurationRecord(dur);
  }

  function dfCall(st: any, duration: any): any {
    const d = readDurForFmt(duration);
    let neg = false;
    const vals: number[] = new _Array();
    for (let i = 0; i < 10; i++) {
      const v = d[DF_UNITS[i]] || 0;
      if (v < 0) neg = true;
      _arrSet(vals, i, v < 0 ? -v : v);
    }
    const p = Pack.new(160);
    Pack.s(p, st.dataLocale);
    Pack.u8(p, DF_STYLE_CODE[st.style]);
    Pack.s(p, st.numberingSystem);
    Pack.i8(p, st.fractionalDigits !== undefined ? st.fractionalDigits : -1);
    for (let i = 0; i < 10; i++) Pack.u8(p, DF_STYLE_CODE[st.unitStyles[i]]);
    for (let i = 0; i < 10; i++) Pack.u8(p, st.unitDisp[i] === "always" ? 1 : 0);
    Pack.u8(p, neg ? 1 : 0);
    for (let i = 0; i < 10; i++) Pack.i64(p, vals[i]);
    return Unpack.formatted(Unpack.new(_intlCall(27, Pack.bytes(p))));
  }

  function DurationFormat(this: any, locales?: any, options?: any): void {
    if (!new.target) throw new _TypeError("Constructor Intl.DurationFormat requires 'new'");
    const req = _canonLocales(locales);
    const opts = _getOpts(options);
    const matcher = _getOpt(opts, "localeMatcher", "string", ["lookup", "best fit"], "best fit");
    const oNu = _getOpt(opts, "numberingSystem", "string", undefined, undefined);
    if (oNu !== undefined && !reTest(_reType, oNu)) {
      throw new _RangeError("Invalid numberingSystem: " + oNu);
    }
    const res = _resolveLocale(req, matcher, ["nu"]);
    const ns = resolveNs(oNu, res.extensions.nu, res.defaultNs);
    const style = _getOpt(opts, "style", "string", DF_STYLES, "short");

    const unitStyles: string[] = new _Array();
    const unitDisp: string[] = new _Array();
    let prevStyle = "";
    for (let i = 0; i < 10; i++) {
      const u = DF_UNITS[i];
      const allowed = i < 4 ? DF_DATE_ST : i < 7 ? DF_HMS_ST : DF_SUB_ST;
      const baseDef =
        style === "digital"
          ? i < 4
            ? "short"
            : i < 7
              ? i === 4
                ? "numeric"
                : "2-digit"
              : "numeric"
          : style;
      const prevDig = prevStyle === "numeric" || prevStyle === "2-digit";
      const sOpt = _getOpt(opts, u, "string", allowed, undefined);
      let effStyle = sOpt !== undefined ? sOpt : prevDig && i >= 5 ? (i < 7 ? "2-digit" : "numeric") : baseDef;
      if (prevDig && i >= 5 && effStyle !== "numeric" && effStyle !== "2-digit") {
        throw new _RangeError("Invalid " + u + " style after numeric/2-digit");
      }
      if (sOpt === undefined && (effStyle === "numeric" || effStyle === "2-digit")) {
        // default display for numeric h:m:s in digital/numeric chain is always for m/s when hours shown
      }
      const dDef =
        style === "digital" && (i === 4 || i === 5 || i === 6)
          ? "always"
          : prevDig && (i === 5 || i === 6)
            ? "always"
            : "auto";
      const dOpt = _getOpt(opts, u + "Display", "string", DF_DISP, dDef);
      _arrSet(unitStyles, i, effStyle);
      _arrSet(unitDisp, i, dOpt);
      prevStyle = effStyle;
    }
    const fd = opts.fractionalDigits !== undefined
      ? _getNumOpt(opts, "fractionalDigits", 0, 9, 0)
      : undefined;

    _wmSet(_dfState, this, {
      locale: res.locale,
      dataLocale: res.dataLocale,
      numberingSystem: ns,
      style,
      unitStyles,
      unitDisp,
      fractionalDigits: fd,
    });
  }

  const _dfProto = _defCtor(DurationFormat, "DurationFormat", 0, "Intl.DurationFormat");
  _defMethod(DurationFormat, "supportedLocalesOf", function supportedLocalesOf(locales: any, options?: any): string[] {
    return _supLocalesOf(locales, options);
  }, 1);
  _defMethod(_dfProto, "format", function format(this: any, duration: any): string {
    return dfCall(_checkBrand(_dfState, this, "DurationFormat"), duration).text;
  }, 1);
  _defMethod(_dfProto, "formatToParts", function formatToParts(this: any, duration: any): any[] {
    return dfCall(_checkBrand(_dfState, this, "DurationFormat"), duration).parts;
  }, 1);
  _defMethod(_dfProto, "resolvedOptions", function resolvedOptions(this: any): any {
    const st = _checkBrand(_dfState, this, "DurationFormat");
    const out: any = {};
    defData(out, "locale", st.locale);
    defData(out, "numberingSystem", st.numberingSystem);
    defData(out, "style", st.style);
    for (let i = 0; i < 10; i++) {
      const u = DF_UNITS[i];
      defData(out, u, st.unitStyles[i]);
      defData(out, u + "Display", st.unitDisp[i]);
    }
    if (st.fractionalDigits !== undefined) defData(out, "fractionalDigits", st.fractionalDigits);
    return out;
  }, 0);

  // ---- ECMA-402 Prototype Bridges ----
  const _dateProto = _Date.prototype;
  _defMethod(_dateProto, "toLocaleString", function toLocaleString(this: any, locales?: any, options?: any): string {
    const x = _dateGetTime(this);
    if (_isNaN(x)) return "Invalid Date";
    return dtfCall(_wmGet(_dtfState, new DateTimeFormat(locales, toDtOpts(options, "any", "all"))), x).text;
  }, 0);
  _defMethod(_dateProto, "toLocaleDateString", function toLocaleDateString(this: any, locales?: any, options?: any): string {
    const x = _dateGetTime(this);
    if (_isNaN(x)) return "Invalid Date";
    return dtfCall(_wmGet(_dtfState, new DateTimeFormat(locales, toDtOpts(options, "date", "date"))), x).text;
  }, 0);
  _defMethod(_dateProto, "toLocaleTimeString", function toLocaleTimeString(this: any, locales?: any, options?: any): string {
    const x = _dateGetTime(this);
    if (_isNaN(x)) return "Invalid Date";
    return dtfCall(_wmGet(_dtfState, new DateTimeFormat(locales, toDtOpts(options, "time", "time"))), x).text;
  }, 0);

  _defMethod(_Number.prototype, "toLocaleString", function toLocaleString(this: any, locales?: any, options?: any): string {
    const x = _numValueOf(this);
    return nfCall(_wmGet(_nfState, new NumberFormat(locales, options)), x).text;
  }, 0);

  if (_BigInt && _biValueOf) {
    _defMethod(_BigInt.prototype, "toLocaleString", function toLocaleString(this: any, locales?: any, options?: any): string {
      const x = _biValueOf(this);
      return nfCall(_wmGet(_nfState, new NumberFormat(locales, options)), x).text;
    }, 0);
  }

  function locCase(self: any, locales: any, upper: boolean): string {
    reqObjCoercible(self);
    const s = _toWebIDLStr(self);
    const req = _canonLocales(locales);
    if (req.length > 0) {
      const p = Pack.new(req[0].length + s.length + 16);
      Pack.s(p, req[0]);
      Pack.u8(p, upper ? 1 : 0);
      Pack.s(p, s);
      return Unpack.s(Unpack.new(_intlCall(28, Pack.bytes(p))));
    }
    return upper ? _origLocUpper(s) : _origLocLower(s);
  }

  _defMethod(_strProto, "localeCompare", function localeCompare(this: any, that: any, locales?: any, options?: any): number {
    reqObjCoercible(this);
    const s = _toWebIDLStr(this);
    const t = _toWebIDLStr(that);
    return _call(_call(_colCompareGet, new _Collator(locales, options)), undefined, s, t);
  }, 1);
  _defMethod(_strProto, "toLocaleLowerCase", function toLocaleLowerCase(this: any, locales?: any): string {
    return locCase(this, locales, false);
  }, 0);
  _defMethod(_strProto, "toLocaleUpperCase", function toLocaleUpperCase(this: any, locales?: any): string {
    return locCase(this, locales, true);
  }, 0);

  // Dynamically wire Temporal.*.prototype.toLocaleString for every present constructor.
  const T = TI && TI.Temporal;
  if (T) {
    const tNames = [
      "Instant", "ZonedDateTime", "PlainDate", "PlainTime",
      "PlainDateTime", "PlainYearMonth", "PlainMonthDay", "Duration",
    ];
    for (let i = 0; i < tNames.length; i++) {
      const name = tNames[i];
      const ctor = T[name];
      if (typeof ctor !== "function" || !ctor.prototype) continue;
      if (name === "Duration") {
        _defMethod(ctor.prototype, "toLocaleString", function toLocaleString(this: any, locales?: any, options?: any): string {
          const info = TI.getDurationSlots(this);
          return dfCall(_wmGet(_dfState, new DurationFormat(locales, options)), info).text;
        }, 0);
      } else if (name === "ZonedDateTime") {
        _defMethod(ctor.prototype, "toLocaleString", function toLocaleString(this: any, locales?: any, options?: any): string {
          const info = TI.inspectFormattable(this);
          if (!info || info.kind !== "zonedDateTime") throw new _TypeError("Illegal invocation");
          const opts = copyOpts(options);
          if (typeof info.timeZoneId !== "string") throw new _TypeError("Missing timeZoneId slot");
          defData(opts, "timeZone", info.timeZoneId);
          const dtf = new DateTimeFormat(locales, opts);
          const st = _wmGet(_dtfState, dtf);
          const cal = _hasOwn(info, "calendarId") && info.calendarId !== undefined
            ? info.calendarId
            : _hasOwn(info, "calendar") ? info.calendar : undefined;
          if (cal !== undefined && cal !== "iso8601" && cal !== st.calendar) {
            throw new _RangeError("Incompatible calendar: " + cal);
          }
          const msBig = _bi1e6 ? TI.floorDivBig(info.epochNs, _bi1e6) : 0;
          return dtfCall(st, timeClip(_Number(msBig))).text;
        }, 0);
      } else {
        const expected =
          name === "Instant" ? "instant"
            : name === "PlainDate" ? "plainDate"
              : name === "PlainTime" ? "plainTime"
                : name === "PlainDateTime" ? "plainDateTime"
                  : name === "PlainYearMonth" ? "plainYearMonth"
                    : "plainMonthDay";
        _defMethod(ctor.prototype, "toLocaleString", function toLocaleString(this: any, locales?: any, options?: any): string {
          const info = TI.inspectFormattable(this);
          if (!info || info.kind !== expected) throw new _TypeError("Illegal invocation");
          const dtOpts = expected === "plainTime" ? toDtOpts(options, "time", "time") : options;
          return dtfCall(_wmGet(_dtfState, new DateTimeFormat(locales, dtOpts)), this).text;
        }, 0);
      }
    }
  }

  _regNonSer(function (v: any): boolean {
    return (
      _wmGet(_nfState, v) !== undefined ||
      _wmGet(_dtfState, v) !== undefined ||
      _wmGet(_dfState, v) !== undefined
    );
  });
});
