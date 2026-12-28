  // ---- Captured JS intrinsics (tamper-resistant across userland prototype edits) ----
  // Runs eagerly at context creation BEFORE any user code executes.
  const _call = Function.prototype.call;
  const _bind = Function.prototype.bind;
  const _fnCall = _call.bind(_call);
  const _uncurry = (fn) => _fnCall(_bind, _call, fn);
  const _ObjectCreate = Object.create;
  const _ObjectDefineProperty = Object.defineProperty;
  const _ObjectGetOwnPropertyDescriptor = Object.getOwnPropertyDescriptor;
  const _ObjectGetProto = Object.getPrototypeOf;
  const _ObjectKeys = Object.keys;
  const _hasOwn = _uncurry(Object.prototype.hasOwnProperty);
  const _Error = Error;
  const _TypeError = TypeError;

  function dataDesc(value, writable, enumerable, configurable) {
    const d = _ObjectCreate(null);
    d.value = value;
    d.writable = writable;
    d.enumerable = enumerable;
    d.configurable = configurable;
    return d;
  }

  // Neutralize QuickJS-NG's CallSite.prototype.getFunction() so Error.prepareStackTrace
  // cannot leak strict-mode closures or internal C bridge functions (matches V8 strict-mode policy).
  let csProto = null;
  const prevPrep = _Error.prepareStackTrace;
  _Error.prepareStackTrace = (_, sites) => {
    if (sites && sites.length > 0) csProto = _ObjectGetProto(sites[0]);
    return '';
  };
  void new _Error().stack;
  if (prevPrep === undefined) delete _Error.prepareStackTrace;
  else _Error.prepareStackTrace = prevPrep;
  if (csProto) {
    _ObjectDefineProperty(csProto, 'getFunction', dataDesc(() => undefined, false, false, false));
  }

  const _Uint8Array = Uint8Array;
  const _ArrayBuffer = ArrayBuffer;
  const _SharedArrayBuffer = typeof SharedArrayBuffer !== 'undefined' ? SharedArrayBuffer : null;
  const _SymbolToStringTag = Symbol.toStringTag;
  const _u8Set = _uncurry(_Uint8Array.prototype.set);
  const _taProto = _ObjectGetProto(_Uint8Array.prototype);
  const _taLength = _uncurry(_ObjectGetOwnPropertyDescriptor(_taProto, 'length').get);
  const _taByteLength = _uncurry(_ObjectGetOwnPropertyDescriptor(_taProto, 'byteLength').get);
  const _taByteOffset = _uncurry(_ObjectGetOwnPropertyDescriptor(_taProto, 'byteOffset').get);
  const _taBuffer = _uncurry(_ObjectGetOwnPropertyDescriptor(_taProto, 'buffer').get);
  const _taTag = _uncurry(_ObjectGetOwnPropertyDescriptor(_taProto, _SymbolToStringTag).get);
  const _abByteLength = _uncurry(_ObjectGetOwnPropertyDescriptor(_ArrayBuffer.prototype, 'byteLength').get);
  const _abDetDesc = _ObjectGetOwnPropertyDescriptor(_ArrayBuffer.prototype, 'detached');
  const _abDetached = _abDetDesc && _abDetDesc.get ? _uncurry(_abDetDesc.get) : () => false;
  const _sabByteLength = _SharedArrayBuffer
    ? _uncurry(_ObjectGetOwnPropertyDescriptor(_SharedArrayBuffer.prototype, 'byteLength').get)
    : null;
  const _dvBuffer = _uncurry(_ObjectGetOwnPropertyDescriptor(DataView.prototype, 'buffer').get);
  const _dvByteOffset = _uncurry(_ObjectGetOwnPropertyDescriptor(DataView.prototype, 'byteOffset').get);
  const _dvByteLength = _uncurry(_ObjectGetOwnPropertyDescriptor(DataView.prototype, 'byteLength').get);

  function _isU8(x) {
    return x !== null && typeof x === 'object' && _taTag(x) === 'Uint8Array';
  }
  function _isAB(x) {
    if (x === null || typeof x !== 'object') return false;
    try { _abByteLength(x); return true; } catch (_) { return false; }
  }
  function _isSAB(x) {
    if (!_sabByteLength || x === null || typeof x !== 'object') return false;
    try { _sabByteLength(x); return true; } catch (_) { return false; }
  }
  function _u8View(b, start, end) {
    const len = _taLength(b);
    const s = start === undefined ? 0 : (start < 0 ? 0 : (start > len ? len : start));
    const e = end === undefined ? len : (end < s ? s : (end > len ? len : end));
    return new _Uint8Array(_taBuffer(b), _taByteOffset(b) + s, e - s);
  }
  function _u8Copy(b, start, end) {
    const v = _u8View(b, start, end);
    const out = new _Uint8Array(_taLength(v));
    _u8Set(out, v, 0);
    return out;
  }

  const I = _ObjectCreate(null);
  I._call = _call;
  I._bind = _bind;
  I._fnCall = _fnCall;
  I._uncurry = _uncurry;
  I._hasOwn = _hasOwn;
  I._dataDesc = dataDesc;
  I._Uint8Array = _Uint8Array;
  I._ArrayBuffer = _ArrayBuffer;
  I._SharedArrayBuffer = _SharedArrayBuffer;
  I._ArrayBufferIsView = ArrayBuffer.isView;
  I._u8Set = _u8Set;
  I._u8Fill = _uncurry(_Uint8Array.prototype.fill);
  I._taLength = _taLength;
  I._taByteLength = _taByteLength;
  I._taByteOffset = _taByteOffset;
  I._taBuffer = _taBuffer;
  I._taTag = _taTag;
  I._abByteLength = _abByteLength;
  I._abDetached = _abDetached;
  I._sabByteLength = _sabByteLength;
  I._dvBuffer = _dvBuffer;
  I._dvByteOffset = _dvByteOffset;
  I._dvByteLength = _dvByteLength;
  I._isU8 = _isU8;
  I._isAB = _isAB;
  I._isSAB = _isSAB;
  I._u8View = _u8View;
  I._u8Copy = _u8Copy;
  I._arrPush = _uncurry(Array.prototype.push);
  I._ArrayIsArray = Array.isArray;
  I._strStartsWith = _uncurry(String.prototype.startsWith);
  I._strSlice = _uncurry(String.prototype.slice);
  I._strToLower = _uncurry(String.prototype.toLowerCase);
  I._strCharCodeAt = _uncurry(String.prototype.charCodeAt);
  I._ObjectCreate = _ObjectCreate;
  I._ObjectAssign = Object.assign;
  I._ObjectKeys = _ObjectKeys;
  I._ObjectDefineProperty = _ObjectDefineProperty;
  I._ObjectGetOwnPropertyDescriptor = _ObjectGetOwnPropertyDescriptor;
  I._ObjectGetOwnPropertyNames = Object.getOwnPropertyNames;
  I._ObjectSetProto = Object.setPrototypeOf;
  I._Map = Map;
  I._mapHas = _uncurry(Map.prototype.has);
  I._mapGet = _uncurry(Map.prototype.get);
  I._mapSet = _uncurry(Map.prototype.set);
  I._WeakMap = WeakMap;
  I._wmGet = WeakMap.prototype.get;
  I._wmSet = WeakMap.prototype.set;
  I._MathMin = Math.min;
  I._MathMax = Math.max;
  I._MathTrunc = Math.trunc;
  I._NumberIsFinite = Number.isFinite;
  I._NumberIsNaN = Number.isNaN;
  I._Error = _Error;
  I._TypeError = _TypeError;
  I._RangeError = RangeError;
  I._SymbolIterator = Symbol.iterator;
  I._SymbolToStringTag = _SymbolToStringTag;
  I._String = String;
  I._Boolean = Boolean;
  I._Number = Number;

  const G = globalThis;
  const lazyMeta = _ObjectCreate(null);
  const modCache = _ObjectCreate(null);
  const materialized = _ObjectCreate(null);
  const loading = _ObjectCreate(null);
  let webidlRt = null;

  function materialize(modId, exports) {
    const names = _ObjectKeys(exports);
    for (let i = 0; i < names.length; i++) {
      const name = names[i];
      const meta = lazyMeta[name];
      if (!meta) continue;
      const cur = _ObjectGetOwnPropertyDescriptor(G, name);
      if (
        cur &&
        _hasOwn(cur, 'get') &&
        _hasOwn(cur, 'set') &&
        cur.get === meta.get &&
        cur.set === meta.set &&
        cur.configurable
      ) {
        _ObjectDefineProperty(G, name, dataDesc(exports[name], true, cur.enumerable, true));
      }
    }
    materialized[modId] = true;
  }

  function ensureWebidl() {
    if (webidlRt !== null) {
      if (!materialized[MOD_WEBIDL]) materialize(MOD_WEBIDL, modCache[MOD_WEBIDL]);
      return webidlRt;
    }
    if (loading[MOD_WEBIDL]) throw new _TypeError('Re-entrant web module load');
    loading[MOD_WEBIDL] = true;
    try {
      const factory = loadMod(MOD_WEBIDL);
      const bridge = loadMod(MOD_BOOT);
      const rt = factory(I, bridge);
      webidlRt = rt;
      modCache[MOD_WEBIDL] = rt._exports;
      materialize(MOD_WEBIDL, rt._exports);
      return rt;
    } finally {
      loading[MOD_WEBIDL] = false;
    }
  }

  function ensureMod(modId) {
    if (modId === MOD_WEBIDL) {
      ensureWebidl();
      return modCache[MOD_WEBIDL];
    }
    const cached = modCache[modId];
    if (cached !== undefined) {
      if (!materialized[modId]) materialize(modId, cached);
      return cached;
    }
    const rt = ensureWebidl();
    if (loading[modId]) throw new _TypeError('Re-entrant web module load');
    loading[modId] = true;
    try {
      const factory = loadMod(modId);
      const exports = factory(rt);
      modCache[modId] = exports;
      materialize(modId, exports);
      return exports;
    } finally {
      loading[modId] = false;
    }
  }

  for (let i = 0; i < LAZY_GLOBALS.length; i++) {
    const entry = LAZY_GLOBALS[i];
    const name = entry[0];
    const modId = entry[1];
    const enumerable = entry[2];
    const skipIfPresent = entry[3];
    if (skipIfPresent && _ObjectGetOwnPropertyDescriptor(G, name) !== undefined) continue;
    const getter = function() {
      return ensureMod(modId)[name];
    };
    const setter = function(v) {
      if (this === G) {
        const cur = _ObjectGetOwnPropertyDescriptor(G, name);
        if (cur && !cur.configurable) {
          throw new _TypeError('Cannot redefine property: ' + name);
        }
        const en = cur ? cur.enumerable : enumerable;
        _ObjectDefineProperty(G, name, dataDesc(v, true, en, true));
        return;
      }
      if (this === null || (typeof this !== 'object' && typeof this !== 'function')) {
        throw new _TypeError('Cannot set property ' + name + ' on non-object');
      }
      const own = _ObjectGetOwnPropertyDescriptor(this, name);
      if (own !== undefined) {
        if (_hasOwn(own, 'get') && _hasOwn(own, 'set') && own.get === getter && own.set === setter) {
          if (!own.configurable) throw new _TypeError('Cannot redefine property: ' + name);
          _ObjectDefineProperty(this, name, dataDesc(v, true, own.enumerable, true));
          return;
        }
        if (_hasOwn(own, 'get') || _hasOwn(own, 'set') || !own.writable) {
          throw new _TypeError('Cannot assign to read-only property: ' + name);
        }
        const upd = _ObjectCreate(null);
        upd.value = v;
        _ObjectDefineProperty(this, name, upd);
        return;
      }
      _ObjectDefineProperty(this, name, dataDesc(v, true, true, true));
    };
    const meta = _ObjectCreate(null);
    meta.get = getter;
    meta.set = setter;
    meta.enumerable = enumerable;
    lazyMeta[name] = meta;
    const acc = _ObjectCreate(null);
    acc.get = getter;
    acc.set = setter;
    acc.enumerable = enumerable;
    acc.configurable = true;
    _ObjectDefineProperty(G, name, acc);
  }
