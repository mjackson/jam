// Core WebIDL runtime, captured primordials, and complete DOMException.
// Loaded first from packages/web/builtins/manifest.json before user code runs.
// Exposes shared helpers on the private `ops._` null-prototype object only
// (never attached to globalThis).

(function (ops: any): void {
  "use strict";
  const g = globalThis;

  const _defineProperty = Object.defineProperty;
  const _defineProperties = Object.defineProperties;
  const _objectCreate = Object.create;
  const _getOwnPropDesc = Object.getOwnPropertyDescriptor;
  const _getOwnPropDescs = Object.getOwnPropertyDescriptors;
  const _reflectGetOwnPropDesc = Reflect.getOwnPropertyDescriptor;
  const _getProtoOf = Object.getPrototypeOf;
  const _setProtoOf = Object.setPrototypeOf;
  const _keys = Object.keys;
  const _getOwnPropNames = Object.getOwnPropertyNames;
  const _getOwnPropSymbols = Object.getOwnPropertySymbols;
  const _freeze = Object.freeze;
  const _objectIs = Object.is;
  const _reflectApply = Reflect.apply;
  const _reflectConstruct = Reflect.construct;
  const _fnBind = Function.prototype.bind;
  const _fnCall = Function.prototype.call;
  const _uncurry: any = _fnBind.bind(_fnCall);
  const _safeCall: any = _uncurry(_fnCall);

  const _Object = Object;
  const _ObjectProto = Object.prototype;
  const _FunctionProto = Function.prototype;
  const _hasOwn: any = _uncurry(Object.prototype.hasOwnProperty);
  const _Error = Error;
  const _ErrorProto = Error.prototype;
  const _TypeError = TypeError;
  const _RangeError = RangeError;
  const _SyntaxError = SyntaxError;
  const _URIError = URIError;
  const _EvalError = EvalError;
  const _ReferenceError = ReferenceError;
  const _AggregateError: any =
    typeof AggregateError === "function" ? AggregateError : undefined;
  const _isErrorNative: any =
    typeof (Error as any).isError === "function" ? (Error as any).isError : undefined;
  const _String = String;
  const _Number = Number;
  const _isNaN = _Number.isNaN;
  const _isFinite = _Number.isFinite;
  const _Boolean = Boolean;
  const _mathFloor = Math.floor;
  const _mathCeil = Math.ceil;
  const _mathTrunc = Math.trunc;
  const _mathMin = Math.min;
  const _mathMax = Math.max;
  const _BigInt = typeof BigInt === "function" ? BigInt : undefined;
  const _Symbol = Symbol;
  const _symToStringTag = Symbol.toStringTag;
  const _symIterator = Symbol.iterator;
  const _symAsyncIterator = Symbol.asyncIterator;
  const _Array = Array;
  const _isArray = Array.isArray;
  const _Promise = Promise;
  const _promiseResolve: any = _uncurry(Promise.resolve);
  const _promiseReject: any = _uncurry(Promise.reject);
  const _promiseThen: any = _uncurry(Promise.prototype.then);
  const _Map = Map;
  const _mapGet: any = _uncurry(Map.prototype.get);
  const _mapSet: any = _uncurry(Map.prototype.set);
  const _mapHas: any = _uncurry(Map.prototype.has);
  const _mapDelete: any = _uncurry(Map.prototype.delete);
  const _Set = Set;
  const _setAdd: any = _uncurry(Set.prototype.add);
  const _setHas: any = _uncurry(Set.prototype.has);
  const _setDelete: any = _uncurry(Set.prototype.delete);
  const _WeakMap = WeakMap;
  const _wmGet: any = _uncurry(WeakMap.prototype.get);
  const _wmSet: any = _uncurry(WeakMap.prototype.set);
  const _wmHas: any = _uncurry(WeakMap.prototype.has);
  const _wmDelete: any = _uncurry(WeakMap.prototype.delete);
  const _WeakSet = WeakSet;
  const _wsAdd: any = _uncurry(WeakSet.prototype.add);
  const _wsHas: any = _uncurry(WeakSet.prototype.has);
  const _wsDelete: any = _uncurry(WeakSet.prototype.delete);
  const _Uint8Array = Uint8Array;
  const _ArrayBuffer = ArrayBuffer;
  const _SharedArrayBuffer: any =
    typeof SharedArrayBuffer === "function" ? SharedArrayBuffer : undefined;
  const _DataView = DataView;
  const _isView = ArrayBuffer.isView;
  const _RegExp = RegExp;
  const _Date = Date;
  const _dateNow = _Date.now;
  const _parseJSON = JSON.parse;
  const _stringifyJSON = JSON.stringify;
  const _encodeURIComponent = encodeURIComponent;
  const _decodeURIComponent = decodeURIComponent;

  const _strCharCodeAt: any = _uncurry(String.prototype.charCodeAt);
  const _strToLowerCase: any = _uncurry(String.prototype.toLowerCase);
  const _strToUpperCase: any = _uncurry(String.prototype.toUpperCase);
  const _strSlice: any = _uncurry(String.prototype.slice);
  const _strIndexOf: any = _uncurry(String.prototype.indexOf);
  const _strStartsWith: any = _uncurry(String.prototype.startsWith);
  const _strEndsWith: any = _uncurry(String.prototype.endsWith);
  const _strTrim: any = _uncurry(String.prototype.trim);
  const _strCodePointAt: any = _uncurry(String.prototype.codePointAt);
  const _strFromCharCode = String.fromCharCode;

  const _arrJoin: any = _uncurry(Array.prototype.join);
  const _arrPush: any = _uncurry(Array.prototype.push);
  const _arrSlice: any = _uncurry(Array.prototype.slice);
  const _arrIndexOf: any = _uncurry(Array.prototype.indexOf);
  const _taSet: any = _uncurry(_Uint8Array.prototype.set);
  const _taSubarray: any = _uncurry(_Uint8Array.prototype.subarray);
  const _reExec: any = _uncurry(_RegExp.prototype.exec);

  // Brand-checking TypedArray / ArrayBuffer / SharedArrayBuffer / DataView getters.
  const _taProto = _getProtoOf(_Uint8Array.prototype);
  const _taLengthDesc = _getOwnPropDesc(_taProto, "length");
  const _taBufferDesc = _getOwnPropDesc(_taProto, "buffer");
  const _taByteOffsetDesc = _getOwnPropDesc(_taProto, "byteOffset");
  const _taByteLengthDesc = _getOwnPropDesc(_taProto, "byteLength");
  const _taTagDesc = _getOwnPropDesc(_taProto, _symToStringTag);
  const _taLength: any = _uncurry(_taLengthDesc && _taLengthDesc.get);
  const _taBuffer: any = _uncurry(_taBufferDesc && _taBufferDesc.get);
  const _taByteOffset: any = _uncurry(_taByteOffsetDesc && _taByteOffsetDesc.get);
  const _taByteLength: any = _uncurry(_taByteLengthDesc && _taByteLengthDesc.get);
  const _taToStringTag: any = _uncurry(_taTagDesc && _taTagDesc.get);

  const _objToString: any = _uncurry(Object.prototype.toString);
  const _boolValueOf: any = _uncurry(Boolean.prototype.valueOf);
  const _numValueOf: any = _uncurry(Number.prototype.valueOf);
  const _strValueOf: any = _uncurry(String.prototype.valueOf);
  const _bigIntValueOf: any =
    typeof BigInt === "function" ? _uncurry(BigInt.prototype.valueOf) : undefined;
  const _dateGetTime: any = _uncurry(Date.prototype.getTime);
  const _reSourceDesc = _getOwnPropDesc(RegExp.prototype, "source");
  const _reFlagsDesc = _getOwnPropDesc(RegExp.prototype, "flags");
  const _reSource: any = _uncurry(_reSourceDesc && _reSourceDesc.get);
  const _reFlags: any = _uncurry(_reFlagsDesc && _reFlagsDesc.get);
  const _mapSizeDesc = _getOwnPropDesc(Map.prototype, "size");
  const _mapSize: any = _uncurry(_mapSizeDesc && _mapSizeDesc.get);
  const _mapForEach: any = _uncurry(Map.prototype.forEach);
  const _mapClear: any = _uncurry(Map.prototype.clear);
  const _setSizeDesc = _getOwnPropDesc(Set.prototype, "size");
  const _setSize: any = _uncurry(_setSizeDesc && _setSizeDesc.get);
  const _setForEach: any = _uncurry(Set.prototype.forEach);
  const _setClear: any = _uncurry(Set.prototype.clear);
  const _wmSizeCheck: any = _uncurry(WeakMap.prototype.has);
  const _wsSizeCheck: any = _uncurry(WeakSet.prototype.has);

  const _TypedArrayCtors: any = _objectCreate(null);
  _TypedArrayCtors.Int8Array = Int8Array;
  _TypedArrayCtors.Uint8Array = Uint8Array;
  _TypedArrayCtors.Uint8ClampedArray = Uint8ClampedArray;
  _TypedArrayCtors.Int16Array = Int16Array;
  _TypedArrayCtors.Uint16Array = Uint16Array;
  _TypedArrayCtors.Int32Array = Int32Array;
  _TypedArrayCtors.Uint32Array = Uint32Array;
  if (typeof (g as any).Float16Array === "function") {
    _TypedArrayCtors.Float16Array = (g as any).Float16Array;
  }
  _TypedArrayCtors.Float32Array = Float32Array;
  _TypedArrayCtors.Float64Array = Float64Array;
  if (typeof BigInt64Array === "function") {
    _TypedArrayCtors.BigInt64Array = BigInt64Array;
  }
  if (typeof BigUint64Array === "function") {
    _TypedArrayCtors.BigUint64Array = BigUint64Array;
  }

  const _ErrorCtors: any = _objectCreate(null);
  _ErrorCtors.EvalError = _EvalError;
  _ErrorCtors.RangeError = _RangeError;
  _ErrorCtors.ReferenceError = _ReferenceError;
  _ErrorCtors.SyntaxError = _SyntaxError;
  _ErrorCtors.TypeError = _TypeError;
  _ErrorCtors.URIError = _URIError;
  if (_AggregateError) {
    _ErrorCtors.AggregateError = _AggregateError;
  }
  _ErrorCtors.Error = _Error;

  const _abByteLengthDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "byteLength");
  const _abByteLength: any = _uncurry(_abByteLengthDesc && _abByteLengthDesc.get);
  const _abDetachedDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "detached");
  const _abDetached: any =
    _abDetachedDesc && typeof _abDetachedDesc.get === "function"
      ? _uncurry(_abDetachedDesc.get)
      : undefined;
  const _abMaxByteLengthDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "maxByteLength");
  const _abMaxByteLength: any =
    _abMaxByteLengthDesc && typeof _abMaxByteLengthDesc.get === "function"
      ? _uncurry(_abMaxByteLengthDesc.get)
      : undefined;
  const _abResizableDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "resizable");
  const _abResizable: any =
    _abResizableDesc && typeof _abResizableDesc.get === "function"
      ? _uncurry(_abResizableDesc.get)
      : undefined;
  const _abTransferDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "transfer");
  const _abTransfer: any =
    _abTransferDesc && typeof _abTransferDesc.value === "function"
      ? _uncurry(_abTransferDesc.value)
      : undefined;

  const _sabByteLengthDesc = _SharedArrayBuffer
    ? _getOwnPropDesc(_SharedArrayBuffer.prototype, "byteLength")
    : undefined;
  const _sabByteLength: any =
    _sabByteLengthDesc && typeof _sabByteLengthDesc.get === "function"
      ? _uncurry(_sabByteLengthDesc.get)
      : undefined;
  const _sabMaxByteLengthDesc = _SharedArrayBuffer
    ? _getOwnPropDesc(_SharedArrayBuffer.prototype, "maxByteLength")
    : undefined;
  const _sabMaxByteLength: any =
    _sabMaxByteLengthDesc && typeof _sabMaxByteLengthDesc.get === "function"
      ? _uncurry(_sabMaxByteLengthDesc.get)
      : undefined;
  const _sabGrowableDesc = _SharedArrayBuffer
    ? _getOwnPropDesc(_SharedArrayBuffer.prototype, "growable")
    : undefined;
  const _sabGrowable: any =
    _sabGrowableDesc && typeof _sabGrowableDesc.get === "function"
      ? _uncurry(_sabGrowableDesc.get)
      : undefined;

  const _dvBufferDesc = _getOwnPropDesc(_DataView.prototype, "buffer");
  const _dvByteOffsetDesc = _getOwnPropDesc(_DataView.prototype, "byteOffset");
  const _dvByteLengthDesc = _getOwnPropDesc(_DataView.prototype, "byteLength");
  const _dvBuffer: any = _uncurry(_dvBufferDesc && _dvBufferDesc.get);
  const _dvByteOffset: any = _uncurry(_dvByteOffsetDesc && _dvByteOffsetDesc.get);
  const _dvByteLength: any = _uncurry(_dvByteLengthDesc && _dvByteLengthDesc.get);

  const _opsDomExceptionCode = ops.domExceptionCode;
  const _opsLoadGlobal = ops.loadGlobal;
  const _emptyU8 = new _Uint8Array(0);

  function safeDefineProperty(obj: any, prop: any, desc: any): any {
    if (desc !== null && typeof desc === "object" && _getProtoOf(desc) !== null) {
      const clean: any = _objectCreate(null);
      if (_hasOwn(desc, "enumerable")) clean.enumerable = desc.enumerable;
      if (_hasOwn(desc, "configurable")) clean.configurable = desc.configurable;
      if (_hasOwn(desc, "value")) clean.value = desc.value;
      if (_hasOwn(desc, "writable")) clean.writable = desc.writable;
      if (_hasOwn(desc, "get")) clean.get = desc.get;
      if (_hasOwn(desc, "set")) clean.set = desc.set;
      return _defineProperty(obj, prop, clean);
    }
    return _defineProperty(obj, prop, desc);
  }

  function arrNew(): any[] {
    return _objectCreate(null);
  }

  const _arrElemDesc: any = _objectCreate(null);
  _arrElemDesc.writable = true;
  _arrElemDesc.enumerable = true;
  _arrElemDesc.configurable = true;

  function arrSet(arr: any, idx: number, val: any): void {
    _arrElemDesc.value = val;
    _defineProperty(arr, idx, _arrElemDesc);
    _arrElemDesc.value = undefined;
  }

  const _loadedMods: any = _objectCreate(null);
  const _loadingMods: any = _objectCreate(null);
  const _failedMods: any = _objectCreate(null);
  const _hasFailedMod: any = _objectCreate(null);
  const _lazyGetters: any = _objectCreate(null);
  const _lazyGlobalNames: string[] = [];
  const _lazyGetterMeta = new _WeakMap();

  function ensureLoaded(modName: string): void {
    if (_loadedMods[modName] || _loadingMods[modName]) return;
    if (_hasFailedMod[modName]) throw _failedMods[modName];
    _loadingMods[modName] = true;
    try {
      _safeCall(_opsLoadGlobal, ops, modName);
      _loadedMods[modName] = true;
    } catch (err) {
      _hasFailedMod[modName] = true;
      _failedMods[modName] = err;
      throw err;
    } finally {
      _loadingMods[modName] = false;
    }
  }

  function defineGlobal(name: string, value: any): void {
    let enumerable = false;
    let configurable = true;
    if (_lazyGetters[name] !== undefined) {
      const cur = _getOwnPropDesc(g, name);
      if (!cur || !_hasOwn(cur, "get") || cur.get !== _lazyGetters[name]) return;
      enumerable = !!cur.enumerable;
      configurable = !!cur.configurable;
    }
    safeDefineProperty(g, name, {
      value,
      writable: true,
      enumerable,
      configurable,
    });
  }

  function setFnMeta(fn: any, name: string, length: number): void {
    safeDefineProperty(fn, "name", {
      value: name,
      writable: false,
      enumerable: false,
      configurable: true,
    });
    safeDefineProperty(fn, "length", {
      value: length,
      writable: false,
      enumerable: false,
      configurable: true,
    });
  }

  function defineLazyGlobal(propName: string, modName: string): void {
    const getter = {
      [propName](this: any): any {
        ensureLoaded(modName);
        const d = _getOwnPropDesc(g, propName);
        return d && _hasOwn(d, "value") ? d.value : undefined;
      },
    }[propName];
    const setter = {
      [propName](this: any, v: any): void {
        const target = this === undefined || this === null ? g : this;
        safeDefineProperty(target, propName, {
          value: v,
          writable: true,
          enumerable: target !== g,
          configurable: true,
        });
      },
    }[propName];
    setFnMeta(getter, "get " + propName, 0);
    setFnMeta(setter, "set " + propName, 1);
    _lazyGetters[propName] = getter;
    _arrPush(_lazyGlobalNames, propName);
    _wmSet(_lazyGetterMeta, getter, { modName, propName });
    safeDefineProperty(g, propName, {
      get: getter,
      set: setter,
      enumerable: false,
      configurable: true,
    });
  }

  function defineLazyCrypto(modName: string): void {
    const lazyCryptoGet = {
      get crypto(this: any): any {
        ensureLoaded(modName);
        const fn = W._getCrypto;
        return fn ? _safeCall(fn, this) : undefined;
      },
    };
    const getter = _getOwnPropDesc(lazyCryptoGet, "crypto").get;
    setFnMeta(getter, "get crypto", 0);
    _lazyGetters.crypto = getter;
    W._lazyCryptoGet = getter;
    safeDefineProperty(g, "crypto", {
      get: getter,
      set: undefined,
      enumerable: true,
      configurable: true,
    });
  }

  function defineWebInterface(ctor: any, name: string, parentProto: any): void {
    const proto = ctor.prototype;
    if (parentProto !== undefined && parentProto !== null) {
      _setProtoOf(proto, parentProto);
    }
    safeDefineProperty(ctor, "prototype", {
      value: proto,
      writable: false,
      enumerable: false,
      configurable: false,
    });
    safeDefineProperty(proto, "constructor", {
      value: ctor,
      writable: true,
      enumerable: false,
      configurable: true,
    });
    safeDefineProperty(proto, _symToStringTag, {
      value: name,
      writable: false,
      enumerable: false,
      configurable: true,
    });
    safeDefineProperty(ctor, "name", {
      value: name,
      writable: false,
      enumerable: false,
      configurable: true,
    });
    defineGlobal(name, ctor);
  }

  function defineWebGetter(proto: any, prop: string, getter: any): void {
    setFnMeta(getter, "get " + prop, 0);
    safeDefineProperty(proto, prop, {
      get: getter,
      set: undefined,
      enumerable: true,
      configurable: true,
    });
  }

  function defineWebAccessor(proto: any, prop: string, getter: any, setter: any): void {
    setFnMeta(getter, "get " + prop, 0);
    setFnMeta(setter, "set " + prop, 1);
    safeDefineProperty(proto, prop, {
      get: getter,
      set: setter,
      enumerable: true,
      configurable: true,
    });
  }

  function defineWebMethod(proto: any, prop: string, fn: any, length: number): void {
    setFnMeta(fn, prop, length);
    safeDefineProperty(proto, prop, {
      value: fn,
      writable: true,
      enumerable: true,
      configurable: true,
    });
  }

  function defineWebConstant(ctor: any, proto: any, name: string, value: any): void {
    const desc = {
      value,
      writable: false,
      enumerable: true,
      configurable: false,
    };
    safeDefineProperty(ctor, name, desc);
    safeDefineProperty(proto, name, desc);
  }

  function toWebIDLString(v: any): string {
    if (typeof v === "symbol") {
      throw new _TypeError("Cannot convert a Symbol value to a string");
    }
    return _String(v);
  }

  function toUSVString(v: any): string {
    const s = toWebIDLString(v);
    const n = s.length;
    let firstSurrogate = -1;
    for (let i = 0; i < n; i++) {
      const cu = _strCharCodeAt(s, i);
      if (cu >= 0xd800 && cu <= 0xdfff) {
        if (cu <= 0xdbff && i + 1 < n) {
          const next = _strCharCodeAt(s, i + 1);
          if (next >= 0xdc00 && next <= 0xdfff) {
            i++;
            continue;
          }
        }
        firstSurrogate = i;
        break;
      }
    }
    if (firstSurrogate < 0) return s;
    let out = _strSlice(s, 0, firstSurrogate);
    for (let i = firstSurrogate; i < n; i++) {
      const cu = _strCharCodeAt(s, i);
      if (cu >= 0xd800 && cu <= 0xdbff) {
        if (i + 1 < n) {
          const next = _strCharCodeAt(s, i + 1);
          if (next >= 0xdc00 && next <= 0xdfff) {
            out += _strFromCharCode(cu, next);
            i++;
            continue;
          }
        }
        out += "\uFFFD";
      } else if (cu >= 0xdc00 && cu <= 0xdfff) {
        out += "\uFFFD";
      } else {
        out += _strFromCharCode(cu);
      }
    }
    return out;
  }

  const _IteratorPrototype = _getProtoOf(_getProtoOf((new _Array(0))[_symIterator]()));
  const _reflectOwnKeys = Reflect.ownKeys;

  function createWebIteratorPrototype(tagName: string, nextFn: any): any {
    const iterProto = _objectCreate(_IteratorPrototype);
    defineWebMethod(iterProto, "next", nextFn, 0);
    safeDefineProperty(iterProto, _symToStringTag, {
      value: tagName,
      writable: false,
      enumerable: false,
      configurable: true,
    });
    return iterProto;
  }

  function toWebIDLDictionary(v: any, fnName: string): any {
    if (v === undefined || v === null) {
      return _objectCreate(null);
    }
    if (typeof v !== "object" && typeof v !== "function") {
      throw new _TypeError(
        "Failed to execute '" + fnName + "': The provided value is not of type 'object'."
      );
    }
    return v;
  }

  function isArrayBuffer(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    try {
      _abByteLength(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isSharedArrayBuffer(v: any): boolean {
    if (!_sabByteLength || typeof v !== "object" || v === null) return false;
    try {
      _sabByteLength(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function typedArrayTag(v: any): string | undefined {
    if (typeof v !== "object" || v === null) return undefined;
    try {
      return _taToStringTag(v);
    } catch (_e) {
      return undefined;
    }
  }

  function isTypedArray(v: any): boolean {
    return typedArrayTag(v) !== undefined;
  }

  function isUint8Array(v: any): boolean {
    return typedArrayTag(v) === "Uint8Array";
  }

  function isDataView(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    try {
      _dvByteLength(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isAllowSharedBufferSource(v: any): boolean {
    return isArrayBuffer(v) || isSharedArrayBuffer(v) || isTypedArray(v) || isDataView(v);
  }

  function isDetachedArrayBuffer(ab: any): boolean {
    if (!_abDetached) return false;
    try {
      return !!_abDetached(ab);
    } catch (_e) {
      return false;
    }
  }

  function snapshotAllowSharedBufferSource(v: any): Uint8Array {
    if (isTypedArray(v)) {
      try {
        const buf = _taBuffer(v);
        if (isArrayBuffer(buf) && isDetachedArrayBuffer(buf)) return _emptyU8;
        const off = _taByteOffset(v);
        const len = _taByteLength(v);
        if (len === 0) return _emptyU8;
        return new _Uint8Array(buf, off, len);
      } catch (_e) {
        return _emptyU8;
      }
    }
    if (isDataView(v)) {
      try {
        const buf = _dvBuffer(v);
        if (isArrayBuffer(buf) && isDetachedArrayBuffer(buf)) return _emptyU8;
        const off = _dvByteOffset(v);
        const len = _dvByteLength(v);
        if (len === 0) return _emptyU8;
        return new _Uint8Array(buf, off, len);
      } catch (_e) {
        return _emptyU8;
      }
    }
    if (isArrayBuffer(v)) {
      try {
        if (isDetachedArrayBuffer(v)) return _emptyU8;
        const len = _abByteLength(v);
        if (len === 0) return _emptyU8;
        return new _Uint8Array(v);
      } catch (_e) {
        return _emptyU8;
      }
    }
    if (isSharedArrayBuffer(v)) {
      try {
        const len = _sabByteLength(v);
        if (len === 0) return _emptyU8;
        return new _Uint8Array(v);
      } catch (_e) {
        return _emptyU8;
      }
    }
    return _emptyU8;
  }

  function encodeUtf16Le(str: string): Uint8Array {
    const n = str.length;
    const out = new _Uint8Array(n * 2);
    for (let i = 0; i < n; i++) {
      const cu = _strCharCodeAt(str, i);
      out[i * 2] = cu & 0xff;
      out[i * 2 + 1] = (cu >> 8) & 0xff;
    }
    return out;
  }

  function bytesToAsciiString(bytes: Uint8Array): string {
    const n = _taLength(bytes);
    let out = "";
    const chunk = 4096;
    for (let i = 0; i < n; i += chunk) {
      const end = i + chunk < n ? i + chunk : n;
      const len = end - i;
      const codes = arrNew();
      codes.length = len;
      for (let j = 0; j < len; j++) {
        arrSet(codes, j, bytes[i + j]);
      }
      out += _reflectApply(_strFromCharCode, null, codes);
    }
    return out;
  }

  function decodeUtf8Bytes(bytes: Uint8Array): string {
    const n = _taLength(bytes);
    let out = "";
    let i = 0;
    while (i < n) {
      const b0 = bytes[i++];
      if (b0 < 0x80) {
        out += _strFromCharCode(b0);
      } else if ((b0 & 0xe0) === 0xc0) {
        if (i < n && (bytes[i] & 0xc0) === 0x80) {
          const b1 = bytes[i++];
          const cp = ((b0 & 0x1f) << 6) | (b1 & 0x3f);
          if (cp >= 0x80) {
            out += _strFromCharCode(cp);
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else if ((b0 & 0xf0) === 0xe0) {
        if (i < n && (bytes[i] & 0xc0) === 0x80) {
          const b1 = bytes[i];
          const minB1 = b0 === 0xe0 ? 0xa0 : 0x80;
          const maxB1 = b0 === 0xed ? 0x9f : 0xbf;
          if (b1 >= minB1 && b1 <= maxB1) {
            if (i + 1 < n && (bytes[i + 1] & 0xc0) === 0x80) {
              const b2 = bytes[i + 1];
              i += 2;
              const cp = ((b0 & 0x0f) << 12) | ((b1 & 0x3f) << 6) | (b2 & 0x3f);
              out += _strFromCharCode(cp);
            } else {
              i += 1;
              out += "\uFFFD";
            }
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else if ((b0 & 0xf8) === 0xf0) {
        if (i < n && (bytes[i] & 0xc0) === 0x80) {
          const b1 = bytes[i];
          const minB1 = b0 === 0xf0 ? 0x90 : 0x80;
          const maxB1 = b0 === 0xf4 ? 0x8f : 0xbf;
          if (b1 >= minB1 && b1 <= maxB1) {
            if (i + 1 < n && (bytes[i + 1] & 0xc0) === 0x80) {
              if (i + 2 < n && (bytes[i + 2] & 0xc0) === 0x80) {
                const b2 = bytes[i + 1];
                const b3 = bytes[i + 2];
                i += 3;
                const cp =
                  ((b0 & 0x07) << 18) |
                  ((b1 & 0x3f) << 12) |
                  ((b2 & 0x3f) << 6) |
                  (b3 & 0x3f);
                const adj = cp - 0x10000;
                out += _strFromCharCode(0xd800 | (adj >> 10), 0xdc00 | (adj & 0x3ff));
              } else {
                i += 2;
                out += "\uFFFD";
              }
            } else {
              i += 1;
              out += "\uFFFD";
            }
          } else {
            out += "\uFFFD";
          }
        } else {
          out += "\uFFFD";
        }
      } else {
        out += "\uFFFD";
      }
    }
    return out;
  }

  function decodeUtf8Slice(bytes: Uint8Array, start: number, end: number): string {
    const buf = _taBuffer(bytes);
    const baseOff = _taByteOffset(bytes);
    return decodeUtf8Bytes(new _Uint8Array(buf, baseOff + start, end - start));
  }

  function readU32Le(bytes: Uint8Array, off: number): number {
    return (
      bytes[off] |
      (bytes[off + 1] << 8) |
      (bytes[off + 2] << 16) |
      (bytes[off + 3] << 24)
    ) >>> 0;
  }

  // ---- Fix Error.prototype.stack setter (SetterThatIgnoresPrototypeProperties) ----
  const stackDesc = _getOwnPropDesc(_ErrorProto, "stack");
  if (stackDesc && typeof stackDesc.set === "function" && stackDesc.configurable) {
    const origStackGet = stackDesc.get;
    const origStackSet = stackDesc.set;
    const wrappedStackSet = function (this: any, value: any): void {
      if (this === _ErrorProto) return;
      _uncurry(_fnCall)(origStackSet, this, value);
    };
    setFnMeta(wrappedStackSet, "set stack", 1);
    _defineProperty(_ErrorProto, "stack", {
      get: origStackGet,
      set: wrappedStackSet,
      enumerable: false,
      configurable: true,
    });
  }

  // ---- Complete WebIDL DOMException ----
  const _domExState = new _WeakMap();

  function DOMException(this: any): any {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'DOMException': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
    }
    const msgStr =
      arguments.length > 0 && arguments[0] !== undefined ? toWebIDLString(arguments[0]) : "";
    const nameStr =
      arguments.length > 1 && arguments[1] !== undefined ? toWebIDLString(arguments[1]) : "Error";
    const self = _reflectConstruct(_Error, [], new.target);
    _wmSet(_domExState, self, {
      name: nameStr,
      message: msgStr,
      code: _opsDomExceptionCode(nameStr),
    });
    return self;
  }
  _setProtoOf(DOMException, _FunctionProto);
  defineWebInterface(DOMException, "DOMException", _ErrorProto);
  _defineProperty(DOMException, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  defineWebGetter(DOMException.prototype, "name", function (this: any): string {
    const st = _wmGet(_domExState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.name;
  });
  defineWebGetter(DOMException.prototype, "message", function (this: any): string {
    const st = _wmGet(_domExState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.message;
  });
  defineWebGetter(DOMException.prototype, "code", function (this: any): number {
    const st = _wmGet(_domExState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.code;
  });

  const _domConstants: any[] = [
    ["INDEX_SIZE_ERR", 1],
    ["DOMSTRING_SIZE_ERR", 2],
    ["HIERARCHY_REQUEST_ERR", 3],
    ["WRONG_DOCUMENT_ERR", 4],
    ["INVALID_CHARACTER_ERR", 5],
    ["NO_DATA_ALLOWED_ERR", 6],
    ["NO_MODIFICATION_ALLOWED_ERR", 7],
    ["NOT_FOUND_ERR", 8],
    ["NOT_SUPPORTED_ERR", 9],
    ["INUSE_ATTRIBUTE_ERR", 10],
    ["INVALID_STATE_ERR", 11],
    ["SYNTAX_ERR", 12],
    ["INVALID_MODIFICATION_ERR", 13],
    ["NAMESPACE_ERR", 14],
    ["INVALID_ACCESS_ERR", 15],
    ["VALIDATION_ERR", 16],
    ["TYPE_MISMATCH_ERR", 17],
    ["SECURITY_ERR", 18],
    ["NETWORK_ERR", 19],
    ["ABORT_ERR", 20],
    ["URL_MISMATCH_ERR", 21],
    ["QUOTA_EXCEEDED_ERR", 22],
    ["TIMEOUT_ERR", 23],
    ["INVALID_NODE_TYPE_ERR", 24],
    ["DATA_CLONE_ERR", 25],
  ];
  for (let i = 0; i < _domConstants.length; i++) {
    defineWebConstant(DOMException, DOMException.prototype, _domConstants[i][0], _domConstants[i][1]);
  }

  // ---- Complete WebIDL QuotaExceededError ----
  const _quotaErrState = new _WeakMap();

  function toWebIDLDouble(v: any): number {
    if (typeof v === "bigint") {
      throw new _TypeError("Cannot convert a BigInt value to a number");
    }
    const n = _Number(v);
    if (!_isFinite(n)) {
      throw new _TypeError("Value is not a finite floating-point number");
    }
    return n;
  }

  function QuotaExceededError(this: any): any {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'QuotaExceededError': Please use the 'new' operator.");
    }
    const msgStr =
      arguments.length > 0 && arguments[0] !== undefined ? toWebIDLString(arguments[0]) : "";
    const opts =
      arguments.length > 1
        ? toWebIDLDictionary(arguments[1], "QuotaExceededError")
        : _objectCreate(null);
    const quota = opts.quota === undefined ? null : toWebIDLDouble(opts.quota);
    const requested = opts.requested === undefined ? null : toWebIDLDouble(opts.requested);
    if (quota !== null && quota < 0) {
      throw new _RangeError("QuotaExceededError quota must be non-negative");
    }
    if (requested !== null && requested < 0) {
      throw new _RangeError("QuotaExceededError requested must be non-negative");
    }
    if (quota !== null && requested !== null && requested < quota) {
      throw new _RangeError("QuotaExceededError requested must not be less than quota");
    }
    const self = _reflectConstruct(DOMException, [msgStr, "QuotaExceededError"], new.target);
    _wmSet(_quotaErrState, self, { quota, requested });
    return self;
  }
  _setProtoOf(QuotaExceededError, DOMException);
  defineWebInterface(QuotaExceededError, "QuotaExceededError", DOMException.prototype);
  _defineProperty(QuotaExceededError, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  defineWebGetter(QuotaExceededError.prototype, "quota", function (this: any): number | null {
    const st = _wmGet(_quotaErrState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.quota;
  });
  defineWebGetter(QuotaExceededError.prototype, "requested", function (this: any): number | null {
    const st = _wmGet(_quotaErrState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.requested;
  });

  // Publish shared primordials & WebIDL helpers on private `ops._` (never globalThis).
  function isError(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    if (_isErrorNative) return !!_isErrorNative(v);
    return _objToString(v) === "[object Error]" || v instanceof _Error;
  }

  function isDOMException(v: any): boolean {
    return _wmGet(_domExState, v) !== undefined;
  }

  function cloneDOMException(v: any): any {
    const st = _wmGet(_domExState, v);
    const out = new DOMException(st.message, st.name);
    const stackD = _getOwnPropDesc(v, "stack");
    if (stackD && _hasOwn(stackD, "value") && typeof stackD.value === "string") {
      safeDefineProperty(out, "stack", {
        value: stackD.value,
        writable: true,
        enumerable: false,
        configurable: true,
      });
    }
    return out;
  }

  function isQuotaExceededError(v: any): boolean {
    return _wmGet(_quotaErrState, v) !== undefined;
  }

  function cloneQuotaExceededError(v: any): any {
    const st = _wmGet(_domExState, v);
    const qst = _wmGet(_quotaErrState, v);
    const opts: any = _objectCreate(null);
    if (qst.quota !== null) opts.quota = qst.quota;
    if (qst.requested !== null) opts.requested = qst.requested;
    const out = new QuotaExceededError(st.message, opts);
    const stackD = _getOwnPropDesc(v, "stack");
    if (stackD && _hasOwn(stackD, "value") && typeof stackD.value === "string") {
      safeDefineProperty(out, "stack", {
        value: stackD.value,
        writable: true,
        enumerable: false,
        configurable: true,
      });
    }
    return out;
  }

  const _nonSerializableChecks: any[] = [];
  function registerNonSerializable(checkFn: any): void {
    _arrPush(_nonSerializableChecks, checkFn);
  }

  const _cloneHandlers: any[] = [];
  function registerCloneHandler(handler: any): void {
    _arrPush(_cloneHandlers, handler);
  }

  const W: any = _objectCreate(null);
  W.g = g;
  W.defineProperty = safeDefineProperty;
  W.defineProperties = _defineProperties;
  W.objectCreate = _objectCreate;
  W.getOwnPropDesc = _getOwnPropDesc;
  W.getOwnPropDescs = _getOwnPropDescs;
  W.reflectGetOwnPropDesc = _reflectGetOwnPropDesc;
  W.getProtoOf = _getProtoOf;
  W.setProtoOf = _setProtoOf;
  W.keys = _keys;
  W.getOwnPropNames = _getOwnPropNames;
  W.getOwnPropSymbols = _getOwnPropSymbols;
  W.freeze = _freeze;
  W.objectIs = _objectIs;
  W.reflectApply = _reflectApply;
  W.reflectConstruct = _reflectConstruct;
  W.reflectOwnKeys = _reflectOwnKeys;
  W.fnBind = _fnBind;
  W.fnCall = _fnCall;
  W.call = _safeCall;
  W.uncurry = _uncurry;
  W.hasOwn = _hasOwn;
  W.IteratorPrototype = _IteratorPrototype;

  W.Object = _Object;
  W.ObjectProto = _ObjectProto;
  W.FunctionProto = _FunctionProto;
  W.Error = _Error;
  W.ErrorProto = _ErrorProto;
  W.TypeError = _TypeError;
  W.RangeError = _RangeError;
  W.SyntaxError = _SyntaxError;
  W.URIError = _URIError;
  W.EvalError = _EvalError;
  W.ReferenceError = _ReferenceError;
  W.AggregateError = _AggregateError;
  W.ErrorCtors = _ErrorCtors;
  W.TypedArrayCtors = _TypedArrayCtors;
  W.DOMException = DOMException;
  W.QuotaExceededError = QuotaExceededError;
  W.isError = isError;
  W.isDOMException = isDOMException;
  W.cloneDOMException = cloneDOMException;
  W.isQuotaExceededError = isQuotaExceededError;
  W.cloneQuotaExceededError = cloneQuotaExceededError;
  W.nonSerializableChecks = _nonSerializableChecks;
  W.registerNonSerializable = registerNonSerializable;
  W.cloneHandlers = _cloneHandlers;
  W.registerCloneHandler = registerCloneHandler;
  W.objToString = _objToString;
  W.boolValueOf = _boolValueOf;
  W.numValueOf = _numValueOf;
  W.strValueOf = _strValueOf;
  W.bigIntValueOf = _bigIntValueOf;
  W.dateGetTime = _dateGetTime;
  W.reSource = _reSource;
  W.reFlags = _reFlags;
  W.mapSize = _mapSize;
  W.mapForEach = _mapForEach;
  W.mapClear = _mapClear;
  W.setSize = _setSize;
  W.setForEach = _setForEach;
  W.setClear = _setClear;
  W.wmSizeCheck = _wmSizeCheck;
  W.wsSizeCheck = _wsSizeCheck;
  W.String = _String;
  W.Number = _Number;
  W.isNaN = _isNaN;
  W.isFinite = _isFinite;
  W.Boolean = _Boolean;
  W.mathFloor = _mathFloor;
  W.mathCeil = _mathCeil;
  W.mathTrunc = _mathTrunc;
  W.mathMin = _mathMin;
  W.mathMax = _mathMax;
  W.BigInt = _BigInt;
  W.Symbol = _Symbol;
  W.symToStringTag = _symToStringTag;
  W.symIterator = _symIterator;
  W.symAsyncIterator = _symAsyncIterator;
  W.Array = _Array;
  W.isArray = _isArray;
  W.Promise = _Promise;
  W.promiseResolve = _promiseResolve;
  W.promiseReject = _promiseReject;
  W.promiseThen = _promiseThen;
  W.Map = _Map;
  W.mapGet = _mapGet;
  W.mapSet = _mapSet;
  W.mapHas = _mapHas;
  W.mapDelete = _mapDelete;
  W.Set = _Set;
  W.setAdd = _setAdd;
  W.setHas = _setHas;
  W.setDelete = _setDelete;
  W.WeakMap = _WeakMap;
  W.wmGet = _wmGet;
  W.wmSet = _wmSet;
  W.wmHas = _wmHas;
  W.wmDelete = _wmDelete;
  W.WeakSet = _WeakSet;
  W.wsAdd = _wsAdd;
  W.wsHas = _wsHas;
  W.wsDelete = _wsDelete;
  W.Uint8Array = _Uint8Array;
  W.ArrayBuffer = _ArrayBuffer;
  W.SharedArrayBuffer = _SharedArrayBuffer;
  W.DataView = _DataView;
  W.isView = _isView;
  W.RegExp = _RegExp;
  W.reExec = _reExec;
  W.Date = _Date;
  W.dateNow = _dateNow;
  W.parseJSON = _parseJSON;
  W.stringifyJSON = _stringifyJSON;
  W.encodeURIComponent = _encodeURIComponent;
  W.decodeURIComponent = _decodeURIComponent;

  W.strCharCodeAt = _strCharCodeAt;
  W.strToLowerCase = _strToLowerCase;
  W.strToUpperCase = _strToUpperCase;
  W.strSlice = _strSlice;
  W.strIndexOf = _strIndexOf;
  W.strStartsWith = _strStartsWith;
  W.strEndsWith = _strEndsWith;
  W.strTrim = _strTrim;
  W.strCodePointAt = _strCodePointAt;
  W.strFromCharCode = _strFromCharCode;
  W.arrJoin = _arrJoin;
  W.arrPush = _arrPush;
  W.arrSlice = _arrSlice;
  W.arrIndexOf = _arrIndexOf;
  W.taSet = _taSet;
  W.taSubarray = _taSubarray;

  W.taLength = _taLength;
  W.taBuffer = _taBuffer;
  W.taByteOffset = _taByteOffset;
  W.taByteLength = _taByteLength;
  W.taToStringTag = _taToStringTag;
  W.abByteLength = _abByteLength;
  W.abMaxByteLength = _abMaxByteLength;
  W.abResizable = _abResizable;
  W.abTransfer = _abTransfer;
  W.isDetachedArrayBuffer = isDetachedArrayBuffer;
  W.sabByteLength = _sabByteLength;
  W.sabMaxByteLength = _sabMaxByteLength;
  W.sabGrowable = _sabGrowable;
  W.dvBuffer = _dvBuffer;
  W.dvByteOffset = _dvByteOffset;
  W.dvByteLength = _dvByteLength;
  W.emptyU8 = _emptyU8;

  W.arrNew = arrNew;
  W.arrSet = arrSet;
  W.ensureLoaded = ensureLoaded;
  W.defineGlobal = defineGlobal;
  W.defineLazyGlobal = defineLazyGlobal;
  W.defineLazyCrypto = defineLazyCrypto;
  W.setFnMeta = setFnMeta;
  W.defineWebInterface = defineWebInterface;
  W.defineWebGetter = defineWebGetter;
  W.defineWebAccessor = defineWebAccessor;
  W.defineWebMethod = defineWebMethod;
  W.defineWebConstant = defineWebConstant;
  W.toWebIDLString = toWebIDLString;
  W.toUSVString = toUSVString;
  W.createWebIteratorPrototype = createWebIteratorPrototype;
  W.toWebIDLDictionary = toWebIDLDictionary;
  W.isArrayBuffer = isArrayBuffer;
  W.isSharedArrayBuffer = isSharedArrayBuffer;
  W.typedArrayTag = typedArrayTag;
  W.isTypedArray = isTypedArray;
  W.isUint8Array = isUint8Array;
  W.isDataView = isDataView;
  W.isAllowSharedBufferSource = isAllowSharedBufferSource;
  W.snapshotAllowSharedBufferSource = snapshotAllowSharedBufferSource;
  W.encodeUtf16Le = encodeUtf16Le;
  W.bytesToAsciiString = bytesToAsciiString;
  W.decodeUtf8Bytes = decodeUtf8Bytes;
  W.decodeUtf8Slice = decodeUtf8Slice;
  W.readU32Le = readU32Le;

  // Wrap descriptor inspection methods so lazy globals present WebIDL data descriptors.
  const _wrappedGetOwnPropDesc = {
    getOwnPropertyDescriptor(target: any, prop: any): any {
      const desc = _getOwnPropDesc(target, prop);
      if (target === g && desc !== undefined && _hasOwn(desc, "get") && desc.get !== undefined) {
        const meta = _wmGet(_lazyGetterMeta, desc.get);
        if (meta !== undefined) {
          ensureLoaded(meta.modName);
          return _getOwnPropDesc(g, meta.propName);
        }
      }
      return desc;
    },
  }.getOwnPropertyDescriptor;
  setFnMeta(_wrappedGetOwnPropDesc, "getOwnPropertyDescriptor", 2);
  safeDefineProperty(_Object, "getOwnPropertyDescriptor", {
    value: _wrappedGetOwnPropDesc,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  const _wrappedReflectGetOwnPropDesc = {
    getOwnPropertyDescriptor(target: any, prop: any): any {
      const desc = _reflectGetOwnPropDesc(target, prop);
      if (target === g && desc !== undefined && _hasOwn(desc, "get") && desc.get !== undefined) {
        const meta = _wmGet(_lazyGetterMeta, desc.get);
        if (meta !== undefined) {
          ensureLoaded(meta.modName);
          return _reflectGetOwnPropDesc(g, meta.propName);
        }
      }
      return desc;
    },
  }.getOwnPropertyDescriptor;
  setFnMeta(_wrappedReflectGetOwnPropDesc, "getOwnPropertyDescriptor", 2);
  safeDefineProperty(Reflect, "getOwnPropertyDescriptor", {
    value: _wrappedReflectGetOwnPropDesc,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  if (typeof _getOwnPropDescs === "function") {
    const _wrappedGetOwnPropDescs = {
      getOwnPropertyDescriptors(target: any): any {
        if (target === g) {
          for (let i = 0; i < _lazyGlobalNames.length; i++) {
            const name = _lazyGlobalNames[i];
            const d = _getOwnPropDesc(g, name);
            if (d !== undefined && _hasOwn(d, "get") && d.get !== undefined) {
              const meta = _wmGet(_lazyGetterMeta, d.get);
              if (meta !== undefined) {
                ensureLoaded(meta.modName);
              }
            }
          }
        }
        return _getOwnPropDescs(target);
      },
    }.getOwnPropertyDescriptors;
    setFnMeta(_wrappedGetOwnPropDescs, "getOwnPropertyDescriptors", 1);
    safeDefineProperty(_Object, "getOwnPropertyDescriptors", {
      value: _wrappedGetOwnPropDescs,
      writable: true,
      enumerable: false,
      configurable: true,
    });
  }

  _defineProperty(ops, "_", {
    value: W,
    writable: false,
    enumerable: false,
    configurable: false,
  });
});
