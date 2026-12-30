// HTML §2.7 StructuredSerialize / StructuredDeserialize (`structuredClone`).
// Pure precompiled TypeScript built on captured primordials (`ops._`).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _Object = W.Object;
  const _ObjectProto = W.ObjectProto;
  const _Boolean = W.Boolean;
  const _Number = W.Number;
  const _String = W.String;
  const _BigInt = W.BigInt;
  const _Array = W.Array;
  const _isArray = W.isArray;
  const _Date = W.Date;
  const _RegExp = W.RegExp;
  const _Map = W.Map;
  const _mapGet = W.mapGet;
  const _mapSet = W.mapSet;
  const _mapHas = W.mapHas;
  const _mapSize = W.mapSize;
  const _mapForEach = W.mapForEach;
  const _mapClear = W.mapClear;
  const _Set = W.Set;
  const _setAdd = W.setAdd;
  const _setHas = W.setHas;
  const _setSize = W.setSize;
  const _setForEach = W.setForEach;
  const _setClear = W.setClear;
  const _objectCreate = W.objectCreate;
  const _wmSizeCheck = W.wmSizeCheck;
  const _wsSizeCheck = W.wsSizeCheck;
  const _Promise = W.Promise;
  const _promiseThen = W.promiseThen;
  const _ArrayBuffer = W.ArrayBuffer;
  const _Uint8Array = W.Uint8Array;
  const _taSet: any = W.taSet;
  const _DataView = W.DataView;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _Error = W.Error;
  const _ErrorCtors = W.ErrorCtors;
  const _TypedArrayCtors = W.TypedArrayCtors;
  const _AggregateError = W.AggregateError;

  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _keys = W.keys;
  const _hasOwn = W.hasOwn;
  const _safeCall = W.call;
  const _symIterator = W.symIterator;
  const _arrPush = W.arrPush;

  const _abByteLength = W.abByteLength;
  const _abMaxByteLength = W.abMaxByteLength;
  const _abResizable = W.abResizable;
  const _abTransfer = W.abTransfer;
  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _typedArrayTag = W.typedArrayTag;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;
  const _isDataView = W.isDataView;

  const _boolValueOf = W.boolValueOf;
  const _numValueOf = W.numValueOf;
  const _strValueOf = W.strValueOf;
  const _bigIntValueOf = W.bigIntValueOf;
  const _dateGetTime = W.dateGetTime;
  const _reSource = W.reSource;
  const _reFlags = W.reFlags;
  const _isError = W.isError;
  const _isDOMException = W.isDOMException;
  const _cloneDOMException = W.cloneDOMException;
  const _isQuotaExceededError = W.isQuotaExceededError;
  const _cloneQuotaExceededError = W.cloneQuotaExceededError;
  const _nonSerializableChecks = W.nonSerializableChecks;
  const _cloneHandlers = W.cloneHandlers;

  function dataCloneError(msg: string): any {
    return new _DOMException(msg, "DataCloneError");
  }

  function isBoxedBoolean(v: any): boolean {
    try {
      _boolValueOf(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isBoxedNumber(v: any): boolean {
    try {
      _numValueOf(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isBoxedString(v: any): boolean {
    try {
      _strValueOf(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isBoxedBigInt(v: any): boolean {
    if (!_bigIntValueOf) return false;
    try {
      _bigIntValueOf(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isDate(v: any): boolean {
    try {
      _dateGetTime(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isRegExp(v: any): boolean {
    try {
      _reSource(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isMap(v: any): boolean {
    try {
      _mapSize(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isSet(v: any): boolean {
    try {
      _setSize(v);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isWeakMap(v: any): boolean {
    try {
      _wmSizeCheck(v, undefined);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isWeakSet(v: any): boolean {
    try {
      _wsSizeCheck(v, undefined);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isPromise(v: any): boolean {
    try {
      _promiseThen(v, undefined, undefined);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isNonSerializable(v: any): boolean {
    for (let i = 0; i < _nonSerializableChecks.length; i++) {
      if (_nonSerializableChecks[i](v)) return true;
    }
    return false;
  }

  function bytesPerElementForTag(tag: string): number {
    if (tag === "Int8Array" || tag === "Uint8Array" || tag === "Uint8ClampedArray") return 1;
    if (tag === "Int16Array" || tag === "Uint16Array" || tag === "Float16Array") return 2;
    if (tag === "Int32Array" || tag === "Uint32Array" || tag === "Float32Array") return 4;
    return 8;
  }

  function copyArrayBuffer(src: any): any {
    const byteLen = _abByteLength(src);
    const resizable = _abResizable ? !!_abResizable(src) : false;
    let dst: any;
    if (resizable && _abMaxByteLength) {
      dst = new _ArrayBuffer(byteLen, { maxByteLength: _abMaxByteLength(src) });
    } else {
      dst = new _ArrayBuffer(byteLen);
    }
    if (byteLen > 0) {
      _taSet(new _Uint8Array(dst), new _Uint8Array(src));
    }
    return dst;
  }

  function cloneErrorObject(v: any, memory: any, ctx: any): any {
    if (_isQuotaExceededError(v)) {
      const out = _cloneQuotaExceededError(v);
      _mapSet(memory, v, out);
      if (_hasOwn(v, "cause")) {
        _defineProperty(out, "cause", {
          value: cloneInternal(v.cause, memory, ctx),
          writable: true,
          enumerable: false,
          configurable: true,
        });
      }
      return out;
    }
    if (_isDOMException(v)) {
      const out = _cloneDOMException(v);
      _mapSet(memory, v, out);
      if (_hasOwn(v, "cause")) {
        _defineProperty(out, "cause", {
          value: cloneInternal(v.cause, memory, ctx),
          writable: true,
          enumerable: false,
          configurable: true,
        });
      }
      return out;
    }

    const proto = W.getProtoOf(v);
    let nameVal: string | undefined;
    const nameDesc = _getOwnPropDesc(v, "name");
    if (nameDesc && typeof nameDesc.value === "string") {
      nameVal = nameDesc.value;
    } else if (proto) {
      const pNames = _keys(_ErrorCtors);
      for (let i = 0; i < pNames.length; i++) {
        const pn = pNames[i];
        if (_ErrorCtors[pn] && _ErrorCtors[pn].prototype === proto) {
          nameVal = pn;
          break;
        }
      }
    }
    const ctor = nameVal && _hasOwn(_ErrorCtors, nameVal) ? _ErrorCtors[nameVal] : _Error;
    const msgDesc = _getOwnPropDesc(v, "message");
    const hasMsg = !!(msgDesc && msgDesc.value !== undefined);
    const msgStr = hasMsg ? _String(msgDesc.value) : undefined;

    let out: any;
    if (ctor === _AggregateError && _AggregateError) {
      out = hasMsg ? new _AggregateError([], msgStr) : new _AggregateError([]);
    } else {
      out = hasMsg ? new ctor(msgStr) : new ctor();
    }
    _mapSet(memory, v, out);

    if (nameVal !== undefined && out.name !== nameVal) {
      _defineProperty(out, "name", {
        value: nameVal,
        writable: true,
        enumerable: false,
        configurable: true,
      });
    }
    const stackDesc = _getOwnPropDesc(v, "stack");
    if (stackDesc && typeof stackDesc.value === "string") {
      _defineProperty(out, "stack", {
        value: stackDesc.value,
        writable: true,
        enumerable: false,
        configurable: true,
      });
    }
    if (_hasOwn(v, "cause")) {
      _defineProperty(out, "cause", {
        value: cloneInternal(v.cause, memory, ctx),
        writable: true,
        enumerable: false,
        configurable: true,
      });
    }
    if (ctor === _AggregateError && _hasOwn(v, "errors")) {
      _defineProperty(out, "errors", {
        value: cloneInternal(v.errors, memory, ctx),
        writable: true,
        enumerable: false,
        configurable: true,
      });
    }
    return out;
  }

  function cloneInternal(v: any, memory: any, ctx: any): any {
    const t = typeof v;
    if (
      v === null ||
      t === "undefined" ||
      t === "boolean" ||
      t === "number" ||
      t === "string" ||
      t === "bigint"
    ) {
      return v;
    }
    if (t === "symbol") {
      throw dataCloneError("Symbols cannot be cloned.");
    }
    if (t === "function") {
      throw dataCloneError("Functions cannot be cloned.");
    }

    if (_mapHas(memory, v)) {
      return _mapGet(memory, v);
    }

    for (let i = 0; i < _cloneHandlers.length; i++) {
      const res = _cloneHandlers[i](v, memory, ctx, cloneInternal);
      if (res !== undefined) return res;
    }

    if (isNonSerializable(v)) {
      throw dataCloneError("Object cannot be cloned.");
    }

    if (isBoxedBoolean(v)) {
      const out = new _Boolean(_boolValueOf(v));
      _mapSet(memory, v, out);
      return out;
    }
    if (isBoxedNumber(v)) {
      const out = new _Number(_numValueOf(v));
      _mapSet(memory, v, out);
      return out;
    }
    if (isBoxedString(v)) {
      const out = new _String(_strValueOf(v));
      _mapSet(memory, v, out);
      return out;
    }
    if (isBoxedBigInt(v)) {
      const out = _Object(_bigIntValueOf(v));
      _mapSet(memory, v, out);
      return out;
    }
    if (isDate(v)) {
      const out = new _Date(_dateGetTime(v));
      _mapSet(memory, v, out);
      return out;
    }
    if (isRegExp(v)) {
      const out = new _RegExp(_reSource(v), _reFlags(v));
      _mapSet(memory, v, out);
      return out;
    }

    if (_isArrayBuffer(v)) {
      if (_isDetachedArrayBuffer(v)) {
        throw dataCloneError("An ArrayBuffer is detached and could not be cloned.");
      }
      if (_setHas(ctx.transferSet, v)) {
        const placeholder: any = _mapGet(ctx.transferPlaceholders, v);
        _mapSet(memory, v, placeholder);
        return placeholder;
      }
      const out = copyArrayBuffer(v);
      _mapSet(memory, v, out);
      return out;
    }

    if (_isSharedArrayBuffer(v)) {
      _mapSet(memory, v, v);
      return v;
    }

    const taTag = _typedArrayTag(v);
    if (taTag !== undefined) {
      const buf = _taBuffer(v);
      if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
        throw dataCloneError("Cannot clone a TypedArray backed by a detached ArrayBuffer.");
      }
      const byteOff = _taByteOffset(v);
      const byteLen = _taByteLength(v);
      if (_isArrayBuffer(buf)) {
        const bufLen = _abByteLength(buf);
        if (byteOff > bufLen || byteOff + byteLen > bufLen) {
          throw dataCloneError("Cannot clone an out-of-bounds TypedArray.");
        }
      }
      const ctor = _TypedArrayCtors[taTag];
      if (!ctor) {
        throw dataCloneError("Unsupported TypedArray type: " + taTag);
      }
      const bpe = bytesPerElementForTag(taTag);
      const elemLen = byteLen / bpe;
      if (_setHas(ctx.transferSet, buf)) {
        const patch: any = {
          kind: "ta",
          ctor,
          buf,
          byteOff,
          elemLen,
          holder: { value: null },
        };
        _arrPush(ctx.deferredViews, patch);
        // If directly returned as a view over a transferred buffer, create a temp placeholder.
        const placeholder = new ctor(new _ArrayBuffer(0));
        patch.placeholder = placeholder;
        _mapSet(memory, v, placeholder);
        return placeholder;
      }
      const clonedBuf = cloneInternal(buf, memory, ctx);
      const out = new ctor(clonedBuf, byteOff, elemLen);
      _mapSet(memory, v, out);
      return out;
    }

    if (_isDataView(v)) {
      const buf = _dvBuffer(v);
      if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
        throw dataCloneError("Cannot clone a DataView backed by a detached ArrayBuffer.");
      }
      const byteOff = _dvByteOffset(v);
      const byteLen = _dvByteLength(v);
      if (_isArrayBuffer(buf)) {
        const bufLen = _abByteLength(buf);
        if (byteOff > bufLen || byteOff + byteLen > bufLen) {
          throw dataCloneError("Cannot clone an out-of-bounds DataView.");
        }
      }
      if (_setHas(ctx.transferSet, buf)) {
        const placeholder = new _DataView(new _ArrayBuffer(0));
        _arrPush(ctx.deferredViews, {
          kind: "dv",
          buf,
          byteOff,
          byteLen,
          placeholder,
        });
        _mapSet(memory, v, placeholder);
        return placeholder;
      }
      const clonedBuf = cloneInternal(buf, memory, ctx);
      const out = new _DataView(clonedBuf, byteOff, byteLen);
      _mapSet(memory, v, out);
      return out;
    }

    if (isMap(v)) {
      const out = new _Map();
      _mapSet(memory, v, out);
      _mapForEach(v, function (val: any, key: any): void {
        const ck = cloneInternal(key, memory, ctx);
        const cv = cloneInternal(val, memory, ctx);
        _mapSet(out, ck, cv);
      });
      return out;
    }

    if (isSet(v)) {
      const out = new _Set();
      _mapSet(memory, v, out);
      _setForEach(v, function (val: any): void {
        _setAdd(out, cloneInternal(val, memory, ctx));
      });
      return out;
    }

    if (isWeakMap(v) || isWeakSet(v) || isPromise(v)) {
      throw dataCloneError("Object cannot be cloned.");
    }

    if (_isError(v) || _isDOMException(v) || _isQuotaExceededError(v)) {
      return cloneErrorObject(v, memory, ctx);
    }

    if (_isArray(v)) {
      const out = new _Array(v.length);
      _mapSet(memory, v, out);
      const ks = _keys(v);
      for (let i = 0; i < ks.length; i++) {
        const k = ks[i];
        _defineProperty(out, k, {
          value: cloneInternal(v[k], memory, ctx),
          writable: true,
          enumerable: true,
          configurable: true,
        });
      }
      return out;
    }

    // Plain object (also handles Object.prototype -> fresh mutable {}).
    const out: any = {};
    _mapSet(memory, v, out);
    if (v === _ObjectProto) {
      return out;
    }
    const ks = _keys(v);
    for (let i = 0; i < ks.length; i++) {
      const k = ks[i];
      _defineProperty(out, k, {
        value: cloneInternal(v[k], memory, ctx),
        writable: true,
        enumerable: true,
        configurable: true,
      });
    }
    return out;
  }

  function parseTransferList(options: any): any[] {
    const list: any[] = [];
    if (options === undefined || options === null) return list;
    if (typeof options !== "object" && typeof options !== "function") {
      throw new _TypeError(
        "Failed to execute 'structuredClone': The provided value is not of type 'StructuredSerializeOptions'."
      );
    }
    const transfer = options.transfer;
    if (transfer === undefined) return list;
    if ((typeof transfer !== "object" && typeof transfer !== "function") || transfer === null) {
      throw new _TypeError(
        "Failed to execute 'structuredClone': Failed to read the 'transfer' property: The provided value cannot be converted to a sequence."
      );
    }
    const iterMethod = transfer[_symIterator];
    if (typeof iterMethod !== "function") {
      throw new _TypeError(
        "Failed to execute 'structuredClone': The object must have a callable @@iterator property."
      );
    }
    const iter = _safeCall(iterMethod, transfer);
    if ((typeof iter !== "object" && typeof iter !== "function") || iter === null) {
      throw new _TypeError("Failed to execute 'structuredClone': Iterator is not an object.");
    }
    const nextMethod = iter.next;
    if (typeof nextMethod !== "function") {
      throw new _TypeError(
        "Failed to execute 'structuredClone': Iterator next is not callable."
      );
    }
    while (true) {
      const step = _safeCall(nextMethod, iter);
      if ((typeof step !== "object" && typeof step !== "function") || step === null) {
        throw new _TypeError(
          "Failed to execute 'structuredClone': Iterator result is not an object."
        );
      }
      if (step.done) break;
      const item = step.value;
      if ((typeof item !== "object" && typeof item !== "function") || item === null) {
        throw new _TypeError(
          "Failed to execute 'structuredClone': Transfer list entries must be objects."
        );
      }
      _arrPush(list, item);
    }
    return list;
  }

  function replacePlaceholders(root: any, replacements: any, seen: any): any {
    if (root === null || typeof root !== "object") return root;
    if (_mapHas(replacements, root)) return _mapGet(replacements, root);
    if (_setHas(seen, root)) return root;
    _setAdd(seen, root);

    if (isMap(root)) {
      const entries: any[] = [];
      _mapForEach(root, function (val: any, key: any): void {
        _arrPush(entries, [key, val]);
      });
      _mapClear(root);
      for (let i = 0; i < entries.length; i++) {
        const nk = replacePlaceholders(entries[i][0], replacements, seen);
        const nv = replacePlaceholders(entries[i][1], replacements, seen);
        _mapSet(root, nk, nv);
      }
      return root;
    }
    if (isSet(root)) {
      const vals: any[] = [];
      _setForEach(root, function (val: any): void {
        _arrPush(vals, val);
      });
      _setClear(root);
      for (let i = 0; i < vals.length; i++) {
        _setAdd(root, replacePlaceholders(vals[i], replacements, seen));
      }
      return root;
    }
    if (_isArray(root) || isErrorOrPlain(root)) {
      const ks = _keys(root);
      for (let i = 0; i < ks.length; i++) {
        const k = ks[i];
        const desc = _getOwnPropDesc(root, k);
        if (desc && "value" in desc && desc.writable) {
          const next = replacePlaceholders(desc.value, replacements, seen);
          if (next !== desc.value) {
            _defineProperty(root, k, {
              value: next,
              writable: true,
              enumerable: desc.enumerable,
              configurable: desc.configurable,
            });
          }
        }
      }
      if (_isError(root) || _isDOMException(root) || _isQuotaExceededError(root)) {
        const hiddenKeys = ["cause", "errors"];
        for (let i = 0; i < hiddenKeys.length; i++) {
          const hk = hiddenKeys[i];
          const desc = _getOwnPropDesc(root, hk);
          if (desc && "value" in desc && desc.writable) {
            const next = replacePlaceholders(desc.value, replacements, seen);
            if (next !== desc.value) {
              _defineProperty(root, hk, {
                value: next,
                writable: true,
                enumerable: desc.enumerable,
                configurable: desc.configurable,
              });
            }
          }
        }
      }
    }
    return root;
  }

  function isErrorOrPlain(v: any): boolean {
    if (_isArrayBuffer(v) || _isSharedArrayBuffer(v)) return false;
    if (_typedArrayTag(v) !== undefined || _isDataView(v)) return false;
    if (isDate(v) || isRegExp(v) || isBoxedBoolean(v) || isBoxedNumber(v) || isBoxedString(v) || isBoxedBigInt(v)) {
      return false;
    }
    return true;
  }

  function structuredClone(value: any, options?: any): any {
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to execute 'structuredClone': 1 argument required, but only 0 present."
      );
    }
    const transferList = parseTransferList(options);
    const transferSet = new _Set();
    const transferPlaceholders = new _Map();

    for (let i = 0; i < transferList.length; i++) {
      const item = transferList[i];
      if (!_isArrayBuffer(item)) {
        throw dataCloneError("Transfer list entry is not transferable.");
      }
      if (_setHas(transferSet, item)) {
        throw dataCloneError("Transfer list contains duplicate ArrayBuffer.");
      }
      if (_isDetachedArrayBuffer(item)) {
        throw dataCloneError("Cannot transfer a detached ArrayBuffer.");
      }
      _setAdd(transferSet, item);
      _mapSet(transferPlaceholders, item, _objectCreate(null));
    }

    const memory = new _Map();
    const ctx: any = {
      transferSet,
      transferPlaceholders,
      deferredViews: [],
    };

    // Clone FIRST so serialization errors never detach transferables.
    let result = cloneInternal(value, memory, ctx);

    if (transferList.length === 0) {
      return result;
    }

    // Now perform the actual transfers (zero-copy detach via ArrayBuffer.prototype.transfer).
    const replacements = new _Map();
    const transferredMap = new _Map();
    for (let i = 0; i < transferList.length; i++) {
      const src = transferList[i];
      let dst: any;
      if (_abTransfer) {
        dst = _abTransfer(src);
      } else {
        dst = copyArrayBuffer(src);
      }
      _mapSet(transferredMap, src, dst);
      _mapSet(replacements, _mapGet(transferPlaceholders, src), dst);
    }

    for (let i = 0; i < ctx.deferredViews.length; i++) {
      const dv = ctx.deferredViews[i];
      const dstBuf = _mapGet(transferredMap, dv.buf);
      const realView =
        dv.kind === "ta"
          ? new dv.ctor(dstBuf, dv.byteOff, dv.elemLen)
          : new _DataView(dstBuf, dv.byteOff, dv.byteLen);
      _mapSet(replacements, dv.placeholder, realView);
    }

    result = replacePlaceholders(result, replacements, new _Set());
    return result;
  }

  W.structuredClone = structuredClone;
  W.setFnMeta(structuredClone, "structuredClone", 1);
  W.defineGlobal("structuredClone", structuredClone);
});
