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
  const _getProtoOf = W.getProtoOf;
  const _keys = W.keys;
  const _hasOwn = W.hasOwn;
  const _safeCall = W.call;
  const _uncurry = W.uncurry;
  const _symIterator = W.symIterator;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;

  const _abByteLength = W.abByteLength;
  const _abMaxByteLength = W.abMaxByteLength;
  const _abResizable = W.abResizable;
  const _abTransfer = W.abTransfer;
  const _abResizeDesc = _getOwnPropDesc(_ArrayBuffer.prototype, "resize");
  const _abResize: any =
    _abResizeDesc && typeof _abResizeDesc.value === "function"
      ? _uncurry(_abResizeDesc.value)
      : undefined;
  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _isImmutableArrayBuffer = W.isImmutableArrayBuffer;
  const _isPromiseOp = W.isPromise;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _typedArrayTag = W.typedArrayTag;
  const _taProto = _getProtoOf(_Uint8Array.prototype);
  const _taKeysDesc = _getOwnPropDesc(_taProto, "keys");
  const _taKeys: any =
    _taKeysDesc && typeof _taKeysDesc.value === "function"
      ? _uncurry(_taKeysDesc.value)
      : undefined;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;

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

  // Defensively interoperate with webidl.ts transfer handler registry (Task 1.2).
  const _transferHandlers: any[] = W.transferHandlers || (W.transferHandlers = []);
  if (typeof W.registerTransferHandler !== "function") {
    W.registerTransferHandler = function registerTransferHandler(handler: any): void {
      _arrSet(_transferHandlers, _transferHandlers.length, handler);
    };
  }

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
    if (typeof _isPromiseOp === "function") return _isPromiseOp(v);
    try {
      _promiseThen(v, undefined, undefined);
      return true;
    } catch (_e) {
      return false;
    }
  }

  function isDataViewBrand(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    try {
      _dvBuffer(v);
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

  function findTransferHandler(v: any): any {
    for (let i = 0; i < _transferHandlers.length; i++) {
      const h = _transferHandlers[i];
      if (h && typeof h.test === "function" && h.test(v)) {
        return h;
      }
    }
    return null;
  }

  function bytesPerElementForTag(tag: string): number {
    if (tag === "Int8Array" || tag === "Uint8Array" || tag === "Uint8ClampedArray") return 1;
    if (tag === "Int16Array" || tag === "Uint16Array" || tag === "Float16Array") return 2;
    if (tag === "Int32Array" || tag === "Uint32Array" || tag === "Float32Array") return 4;
    return 8;
  }

  function isLengthTrackingView(
    view: any,
    buf: any,
    byteOff: number,
    byteLen: number,
    bpe: number,
    isDV: boolean
  ): boolean {
    if (!_abResizable || !_abResize || !_abMaxByteLength || !_isArrayBuffer(buf)) {
      return false;
    }
    if (!_abResizable(buf)) return false;
    const oldLen = _abByteLength(buf);
    if (oldLen - (byteOff + byteLen) >= bpe) return false;
    const maxLen = _abMaxByteLength(buf);
    let tracking = false;
    if (oldLen + bpe <= maxLen) {
      try {
        _abResize(buf, oldLen + bpe);
        const nextLen = isDV ? _dvByteLength(view) : _taByteLength(view);
        tracking = nextLen > byteLen;
      } catch (_e) {
        tracking = false;
      } finally {
        try {
          if (_abByteLength(buf) !== oldLen) {
            _abResize(buf, oldLen);
          }
        } catch (_e2) {
          // Restore failed only if buffer was detached.
        }
      }
      return tracking;
    }
    if (byteLen < bpe) return false;
    const shrinkTo = byteOff + byteLen - bpe;
    const savedLen = oldLen - shrinkTo;
    const saved = new _Uint8Array(savedLen);
    _taSet(saved, new _Uint8Array(buf, shrinkTo, savedLen));
    try {
      _abResize(buf, shrinkTo);
      if (isDV) {
        // Fixed-length DataView throws TypeError when OOB; length-tracking shrinks cleanly.
        tracking = _dvByteLength(view) === byteLen - bpe;
      } else if (byteLen > bpe) {
        // Fixed-length TypedArray reports byteLength 0 when OOB; length-tracking reports byteLen - bpe > 0.
        tracking = _taByteLength(view) === byteLen - bpe;
      } else {
        // byteLen === bpe -> shrunk to byteOff: fixed-length TypedArray is OOB so keys() throws TypeError.
        if (_taKeys) {
          _taKeys(view);
          tracking = true;
        }
      }
    } catch (_e) {
      tracking = false;
    } finally {
      try {
        if (_abByteLength(buf) !== oldLen) {
          _abResize(buf, oldLen);
          _taSet(new _Uint8Array(buf, shrinkTo, savedLen), saved);
        }
      } catch (_e2) {
        // Restore failed only if buffer was detached.
      }
    }
    return tracking;
  }

  function copyArrayBuffer(src: any): any {
    const byteLen = _abByteLength(src);
    const resizable = _abResizable ? !!_abResizable(src) : false;
    let dst: any;
    if (resizable && _abMaxByteLength) {
      const opts: any = _objectCreate(null);
      opts.maxByteLength = _abMaxByteLength(src);
      dst = new _ArrayBuffer(byteLen, opts);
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

    const proto = _getProtoOf(v);
    let nameVal: string | undefined;
    const nameDesc = _getOwnPropDesc(v, "name");
    if (nameDesc && _hasOwn(nameDesc, "value") && typeof nameDesc.value === "string") {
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
    const hasMsg = !!(msgDesc && _hasOwn(msgDesc, "value") && msgDesc.value !== undefined);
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
    if (stackDesc && _hasOwn(stackDesc, "value") && typeof stackDesc.value === "string") {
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

    // Hits cyclic references AND pre-seeded transfer placeholders before
    // clone handlers or non-serializable checks (HTML §2.7.3 Step 2).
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
        if (byteLen === 0 && _abResizable && _abResizable(buf) && _taKeys) {
          try {
            _taKeys(v);
          } catch (_e) {
            throw dataCloneError("Cannot clone an out-of-bounds TypedArray.");
          }
        }
      }
      const ctor = _TypedArrayCtors[taTag];
      if (!ctor) {
        throw dataCloneError("Unsupported TypedArray type: " + taTag);
      }
      const bpe = bytesPerElementForTag(taTag);
      const elemLen = byteLen / bpe;
      const lengthTracking = isLengthTrackingView(v, buf, byteOff, byteLen, bpe, false);
      if (_setHas(ctx.transferSet, buf)) {
        const placeholder = _objectCreate(null);
        const patch: any = _objectCreate(null);
        patch.kind = "ta";
        patch.ctor = ctor;
        patch.buf = buf;
        patch.byteOff = byteOff;
        patch.byteLen = byteLen;
        patch.elemLen = elemLen;
        patch.lengthTracking = lengthTracking;
        patch.placeholder = placeholder;
        ctx.deferredViews[ctx.deferredViews.length++] = patch;
        _mapSet(memory, v, placeholder);
        return placeholder;
      }
      const clonedBuf = cloneInternal(buf, memory, ctx);
      const out = lengthTracking
        ? new ctor(clonedBuf, byteOff)
        : new ctor(clonedBuf, byteOff, elemLen);
      _mapSet(memory, v, out);
      return out;
    }

    if (isDataViewBrand(v)) {
      const buf = _dvBuffer(v);
      if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
        throw dataCloneError("Cannot clone a DataView backed by a detached ArrayBuffer.");
      }
      let byteOff: number;
      let byteLen: number;
      try {
        byteOff = _dvByteOffset(v);
        byteLen = _dvByteLength(v);
      } catch (_e) {
        throw dataCloneError("Cannot clone an out-of-bounds DataView.");
      }
      if (_isArrayBuffer(buf)) {
        const bufLen = _abByteLength(buf);
        if (byteOff > bufLen || byteOff + byteLen > bufLen) {
          throw dataCloneError("Cannot clone an out-of-bounds DataView.");
        }
      }
      const lengthTracking = isLengthTrackingView(v, buf, byteOff, byteLen, 1, true);
      if (_setHas(ctx.transferSet, buf)) {
        const placeholder = _objectCreate(null);
        const patch: any = _objectCreate(null);
        patch.kind = "dv";
        patch.buf = buf;
        patch.byteOff = byteOff;
        patch.byteLen = byteLen;
        patch.lengthTracking = lengthTracking;
        patch.placeholder = placeholder;
        ctx.deferredViews[ctx.deferredViews.length++] = patch;
        _mapSet(memory, v, placeholder);
        return placeholder;
      }
      const clonedBuf = cloneInternal(buf, memory, ctx);
      const out = lengthTracking
        ? new _DataView(clonedBuf, byteOff)
        : new _DataView(clonedBuf, byteOff, byteLen);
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

  function toTransferSequence(transfer: any, fnName: string): any {
    const list: any = _arrNew();
    list.length = 0;
    if (transfer === undefined) return list;
    if ((typeof transfer !== "object" && typeof transfer !== "function") || transfer === null) {
      throw new _TypeError(
        "Failed to execute '" +
          fnName +
          "': The provided value cannot be converted to a sequence."
      );
    }
    if (typeof W.toWebIDLSequence === "function") {
      const raw = W.toWebIDLSequence(transfer, fnName, function (item: any): any {
        if ((typeof item !== "object" && typeof item !== "function") || item === null) {
          throw new _TypeError(
            "Failed to execute '" + fnName + "': Transfer list entries must be objects."
          );
        }
        return item;
      });
      for (let i = 0; i < raw.length; i++) {
        list[list.length++] = raw[i];
      }
      return list;
    }
    const iterMethod = transfer[_symIterator];
    if (typeof iterMethod !== "function") {
      throw new _TypeError(
        "Failed to execute '" +
          fnName +
          "': The object must have a callable @@iterator property."
      );
    }
    const iter = _safeCall(iterMethod, transfer);
    if ((typeof iter !== "object" && typeof iter !== "function") || iter === null) {
      throw new _TypeError("Failed to execute '" + fnName + "': Iterator is not an object.");
    }
    const nextMethod = iter.next;
    if (typeof nextMethod !== "function") {
      throw new _TypeError(
        "Failed to execute '" + fnName + "': Iterator next is not callable."
      );
    }
    while (true) {
      const step = _safeCall(nextMethod, iter);
      if ((typeof step !== "object" && typeof step !== "function") || step === null) {
        throw new _TypeError(
          "Failed to execute '" + fnName + "': Iterator result is not an object."
        );
      }
      if (step.done) break;
      const item = step.value;
      if ((typeof item !== "object" && typeof item !== "function") || item === null) {
        throw new _TypeError(
          "Failed to execute '" + fnName + "': Transfer list entries must be objects."
        );
      }
      list[list.length++] = item;
    }
    return list;
  }

  function isErrorOrPlain(v: any): boolean {
    if (_isArrayBuffer(v) || _isSharedArrayBuffer(v)) return false;
    if (_typedArrayTag(v) !== undefined || isDataViewBrand(v)) return false;
    if (
      isDate(v) ||
      isRegExp(v) ||
      isBoxedBoolean(v) ||
      isBoxedNumber(v) ||
      isBoxedString(v) ||
      isBoxedBigInt(v)
    ) {
      return false;
    }
    return true;
  }

  function replacePlaceholders(root: any, replacements: any, seen: any): any {
    if (root === null || typeof root !== "object") return root;
    if (_mapHas(replacements, root)) return _mapGet(replacements, root);
    if (_setHas(seen, root)) return root;
    _setAdd(seen, root);

    if (isMap(root)) {
      const entries: any = _arrNew();
      entries.length = 0;
      _mapForEach(root, function (val: any, key: any): void {
        const pair: any = _arrNew();
        pair[0] = key;
        pair[1] = val;
        entries[entries.length++] = pair;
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
      const vals: any = _arrNew();
      vals.length = 0;
      _setForEach(root, function (val: any): void {
        vals[vals.length++] = val;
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
        if (desc && _hasOwn(desc, "value") && desc.writable) {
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
        const causeDesc = _getOwnPropDesc(root, "cause");
        if (causeDesc && _hasOwn(causeDesc, "value") && causeDesc.writable) {
          const nextCause = replacePlaceholders(causeDesc.value, replacements, seen);
          if (nextCause !== causeDesc.value) {
            _defineProperty(root, "cause", {
              value: nextCause,
              writable: true,
              enumerable: causeDesc.enumerable,
              configurable: causeDesc.configurable,
            });
          }
        }
        const errorsDesc = _getOwnPropDesc(root, "errors");
        if (errorsDesc && _hasOwn(errorsDesc, "value") && errorsDesc.writable) {
          const nextErrors = replacePlaceholders(errorsDesc.value, replacements, seen);
          if (nextErrors !== errorsDesc.value) {
            _defineProperty(root, "errors", {
              value: nextErrors,
              writable: true,
              enumerable: errorsDesc.enumerable,
              configurable: errorsDesc.configurable,
            });
          }
        }
      }
    }
    return root;
  }

  function serializeWithTransferInternal(
    value: any,
    transferInput: any,
    fnName: string
  ): any {
    // Phase 1: Validate transferList (sequence<object>, transferability,
    // duplicates, detached/locked state, and cross-item conflicts).
    const transferList = toTransferSequence(transferInput, fnName);
    const transferSet = new _Set();
    const transferPlaceholders = new _Map();
    const memory = new _Map();
    const transferEntries: any = _arrNew();
    transferEntries.length = 0;

    for (let i = 0; i < transferList.length; i++) {
      const item = transferList[i];
      const isAB = _isArrayBuffer(item);
      const handler = isAB ? null : findTransferHandler(item);
      if (!isAB && handler === null) {
        throw dataCloneError("Transfer list entry is not transferable.");
      }
      if (_setHas(transferSet, item)) {
        throw dataCloneError("Transfer list contains duplicate entry.");
      }
      if (isAB) {
        if (_isDetachedArrayBuffer(item)) {
          throw dataCloneError("Cannot transfer a detached ArrayBuffer.");
        }
        if (typeof _isImmutableArrayBuffer === "function" && _isImmutableArrayBuffer(item)) {
          throw dataCloneError("Cannot transfer an immutable ArrayBuffer.");
        }
      } else if (typeof handler.isDetached === "function" && handler.isDetached(item)) {
        throw dataCloneError("Cannot transfer a detached or locked object.");
      }
      _setAdd(transferSet, item);
      const placeholder = _objectCreate(null);
      _mapSet(transferPlaceholders, item, placeholder);
      _mapSet(memory, item, placeholder);
      const entry: any = _objectCreate(null);
      entry.item = item;
      entry.isAB = isAB;
      entry.handler = handler;
      entry.placeholder = placeholder;
      transferEntries[transferEntries.length++] = entry;
    }

    for (let i = 0; i < transferEntries.length; i++) {
      const entry = transferEntries[i];
      if (entry.handler && typeof entry.handler.checkConflict === "function") {
        if (entry.handler.checkConflict(entry.item, transferSet)) {
          throw dataCloneError("Transfer list contains conflicting transferable objects.");
        }
      }
    }

    // Phase 2: Serialize/clone the entire value graph BEFORE executing ANY transfer().
    const deferredViews: any = _arrNew();
    deferredViews.length = 0;
    const ctx: any = _objectCreate(null);
    ctx.transferSet = transferSet;
    ctx.transferPlaceholders = transferPlaceholders;
    ctx.deferredViews = deferredViews;

    const cloned = cloneInternal(value, memory, ctx);

    if (transferEntries.length === 0) {
      const rec: any = _objectCreate(null);
      rec.value = cloned;
      rec.transferList = new _Array(0);
      return rec;
    }

    // Phase 3a: Re-verify detached/locked state & deferred view bounds before ANY
    // side-effecting transfer() runs (guards against mutating getters in Phase 2).
    for (let i = 0; i < transferEntries.length; i++) {
      const entry = transferEntries[i];
      if (entry.isAB) {
        if (_isDetachedArrayBuffer(entry.item)) {
          throw dataCloneError("Cannot transfer a detached ArrayBuffer.");
        }
        if (
          typeof _isImmutableArrayBuffer === "function" &&
          _isImmutableArrayBuffer(entry.item)
        ) {
          throw dataCloneError("Cannot transfer an immutable ArrayBuffer.");
        }
      } else if (
        typeof entry.handler.isDetached === "function" &&
        entry.handler.isDetached(entry.item)
      ) {
        throw dataCloneError("Cannot transfer a detached or locked object.");
      }
    }
    for (let i = 0; i < deferredViews.length; i++) {
      const dv = deferredViews[i];
      const curBufLen = _abByteLength(dv.buf);
      if (dv.lengthTracking) {
        if (dv.byteOff > curBufLen) {
          throw dataCloneError("Cannot clone an out-of-bounds view.");
        }
      } else if (dv.byteOff > curBufLen || dv.byteOff + dv.byteLen > curBufLen) {
        throw dataCloneError("Cannot clone an out-of-bounds view.");
      }
    }

    // Phase 3b: Execute all transfers in exact transferList order & materialize.
    const replacements = new _Map();
    const transferredMap = new _Map();
    const transferredItems = new _Array(transferEntries.length);

    for (let i = 0; i < transferEntries.length; i++) {
      const entry = transferEntries[i];
      const src = entry.item;
      const dst = entry.isAB
        ? _abTransfer
          ? _abTransfer(src)
          : copyArrayBuffer(src)
        : entry.handler.transfer(src);
      _arrSet(transferredItems, i, dst);
      _mapSet(transferredMap, src, dst);
      _mapSet(replacements, entry.placeholder, dst);
    }

    for (let i = 0; i < deferredViews.length; i++) {
      const dv = deferredViews[i];
      const dstBuf = _mapGet(transferredMap, dv.buf);
      let realView: any;
      if (dv.kind === "ta") {
        realView = dv.lengthTracking
          ? new dv.ctor(dstBuf, dv.byteOff)
          : new dv.ctor(dstBuf, dv.byteOff, dv.elemLen);
      } else {
        realView = dv.lengthTracking
          ? new _DataView(dstBuf, dv.byteOff)
          : new _DataView(dstBuf, dv.byteOff, dv.byteLen);
      }
      _mapSet(replacements, dv.placeholder, realView);
    }

    const resolved = replacePlaceholders(cloned, replacements, new _Set());
    const rec: any = _objectCreate(null);
    rec.value = resolved;
    rec.transferList = transferredItems;
    return rec;
  }

  function structuredSerializeWithTransfer(value: any, transferList?: any): any {
    return serializeWithTransferInternal(
      value,
      transferList,
      "structuredSerializeWithTransfer"
    );
  }

  function structuredDeserializeWithTransfer(record: any): any {
    if (record === null || typeof record !== "object") {
      throw new _TypeError(
        "Failed to execute 'structuredDeserializeWithTransfer': Invalid serialize record."
      );
    }
    const srcList = record.transferList;
    const len = srcList ? srcList.length : 0;
    const transferredValues = new _Array(len);
    for (let i = 0; i < len; i++) {
      _arrSet(transferredValues, i, srcList[i]);
    }
    const out: any = _objectCreate(null);
    out.deserialized = record.value;
    out.transferredValues = transferredValues;
    return out;
  }

  function structuredClone(value: any, options?: any): any {
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to execute 'structuredClone': 1 argument required, but only 0 present."
      );
    }
    let transfer: any = undefined;
    if (options !== undefined && options !== null) {
      if (typeof options !== "object" && typeof options !== "function") {
        throw new _TypeError(
          "Failed to execute 'structuredClone': The provided value is not of type 'StructuredSerializeOptions'."
        );
      }
      transfer = options.transfer;
    }
    const rec = serializeWithTransferInternal(value, transfer, "structuredClone");
    return structuredDeserializeWithTransfer(rec).deserialized;
  }

  W.structuredSerializeWithTransfer = structuredSerializeWithTransfer;
  W.structuredDeserializeWithTransfer = structuredDeserializeWithTransfer;
  W.structuredClone = structuredClone;
  W.setFnMeta(structuredClone, "structuredClone", 1);
  W.defineGlobal("structuredClone", structuredClone);
});
