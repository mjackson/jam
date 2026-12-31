// WHATWG Streams Standard:
//   ReadableStream, ReadableStreamDefaultReader, ReadableStreamBYOBReader,
//   ReadableStreamDefaultController, ReadableByteStreamController, ReadableStreamBYOBRequest,
//   WritableStream, WritableStreamDefaultWriter, WritableStreamDefaultController,
//   TransformStream, TransformStreamDefaultController,
//   ByteLengthQueuingStrategy, CountQueuingStrategy.
// Pure precompiled TypeScript built solely on captured primordials (`ops._`).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _Number = W.Number;
  const _String = W.String;
  const _isNaN = W.isNaN;
  const _isFinite = W.isFinite;
  const _Promise = W.Promise;
  const _promiseResolveStatic = W.promiseResolve;
  const _promiseRejectStatic = W.promiseReject;
  const _promiseThen = W.promiseThen;
  const _ArrayBuffer = W.ArrayBuffer;
  const _Uint8Array = W.Uint8Array;
  const _DataView = W.DataView;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _hasOwn = W.hasOwn;
  const _objectCreate = W.objectCreate;
  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _getProtoOf = W.getProtoOf;
  const _setProtoOf = W.setProtoOf;
  const _safeCall = W.call;
  const _reflectApply = W.reflectApply;
  const _symToStringTag = W.symToStringTag;
  const _symIterator = W.symIterator;
  const _symAsyncIterator = W.symAsyncIterator;
  const _mathMin = W.mathMin;
  const _mathMax = W.mathMax;
  const _mathFloor = W.mathFloor;

  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _abByteLength = W.abByteLength;
  const _abTransfer = W.abTransfer;
  const _isTypedArray = W.isTypedArray;
  const _isDataView = W.isDataView;
  const _typedArrayTag = W.typedArrayTag;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _taLength = W.taLength;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;
  const _TypedArrayCtors = W.TypedArrayCtors;
  const _taSet: any = W.taSet;
  const _taSubarray: any = W.taSubarray;

  const _AbortController = W.AbortController;
  const _acSignalGet = _getOwnPropDesc(_AbortController.prototype, "signal").get;
  const _isAbortSignal = W.isAbortSignal;
  const _addAbortStep = W.addAbortStep;
  const _removeAbortStep = W.removeAbortStep;
  const _signalAbort = W.signalAbort;

  const _DOMException = W.DOMException;
  const _setHas = W.setHas;
  const _registerTransferHandler = W.registerTransferHandler;
  const _MessageChannel = W.MessageChannel;
  const _MessagePort = W.MessagePort;
  const _mcPort1 = _getOwnPropDesc(_MessageChannel.prototype, "port1").get;
  const _mcPort2 = _getOwnPropDesc(_MessageChannel.prototype, "port2").get;
  const _mpPostMessage = _MessagePort.prototype.postMessage;
  const _mpStart = _MessagePort.prototype.start;
  const _mpClose = _MessagePort.prototype.close;
  const _mpSetOnMessage = _getOwnPropDesc(_MessagePort.prototype, "onmessage").set;
  const _mpSetOnMessageError = _getOwnPropDesc(_MessagePort.prototype, "onmessageerror").set;
  const _meDataGet = _getOwnPropDesc(W.MessageEvent.prototype, "data").get;

  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _setFnMeta = W.setFnMeta;
  const _toWebIDLString = W.toWebIDLString;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;

  // ---- Captured Promise helpers (immune to Promise.prototype.then / Object.prototype.then tampering) ----
  function newPromise(): { promise: any; resolve: (v?: any) => void; reject: (r?: any) => void } {
    let resolve!: (v?: any) => void;
    let reject!: (r?: any) => void;
    const promise = new _Promise((res: any, rej: any) => {
      resolve = res;
      reject = rej;
    });
    return { promise, resolve, reject };
  }

  function promiseResolvedWith(v?: any): any {
    const d = newPromise();
    d.resolve(v);
    return d.promise;
  }

  function promiseRejectedWith(r: any): any {
    const d = newPromise();
    d.reject(r);
    return d.promise;
  }

  function noop(): void {}

  function setPromiseIsHandledToTrue(p: any): void {
    _promiseThen(p, undefined, noop);
  }

  function uponPromise(p: any, onFulfilled: any, onRejected: any): any {
    const out = _promiseThen(p, onFulfilled, onRejected);
    setPromiseIsHandledToTrue(out);
    return out;
  }

  function uponFulfillment(p: any, onFulfilled: any): any {
    const out = _promiseThen(p, onFulfilled, noop);
    setPromiseIsHandledToTrue(out);
    return out;
  }

  function uponRejection(p: any, onRejected: any): any {
    const out = _promiseThen(p, undefined, onRejected);
    setPromiseIsHandledToTrue(out);
    return out;
  }

  function transformPromiseWith(p: any, fulfillmentHandler?: any, rejectionHandler?: any): any {
    const d = newPromise();
    _promiseThen(
      p,
      (v: any) => {
        if (fulfillmentHandler) {
          try {
            d.resolve(fulfillmentHandler(v));
          } catch (e) {
            d.reject(e);
          }
        } else {
          d.resolve(v);
        }
      },
      (r: any) => {
        if (rejectionHandler) {
          try {
            d.resolve(rejectionHandler(r));
          } catch (e) {
            d.reject(e);
          }
        } else {
          d.reject(r);
        }
      }
    );
    return d.promise;
  }

  function promiseCall(fn: any, receiver: any, args: any[]): any {
    try {
      const result = _reflectApply(fn, receiver, args);
      return promiseResolvedWith(result);
    } catch (e) {
      return promiseRejectedWith(e);
    }
  }

  // ---- Simple tamper-proof FIFO list (zero Array.prototype usage) ----
  function listNew(): any {
    return { items: _arrNew(), head: 0, tail: 0 };
  }
  function listLen(l: any): number {
    return l.tail - l.head;
  }
  function listPush(l: any, v: any): void {
    l.items[l.tail++] = v;
  }
  function listShift(l: any): any {
    if (l.head >= l.tail) return undefined;
    const v = l.items[l.head];
    l.items[l.head] = undefined;
    l.head++;
    if (l.head === l.tail) {
      l.head = 0;
      l.tail = 0;
    }
    return v;
  }
  function listPeek(l: any): any {
    if (l.head >= l.tail) return undefined;
    return l.items[l.head];
  }
  function listClear(l: any): void {
    l.items = _arrNew();
    l.head = 0;
    l.tail = 0;
  }

  // ---- WebIDL / buffer helpers ----
  function toUnrestrictedDouble(v: any): number {
    if (typeof v === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    return _Number(v);
  }

  function toEnforceRangeU64(v: any, label: string): number {
    if (typeof v === "bigint") throw new _TypeError("Cannot convert a BigInt value to a number");
    let n = _Number(v);
    if (!_isFinite(n)) throw new _TypeError(label + " must be a finite number.");
    n = n < 0 ? -_mathFloor(-n) : _mathFloor(n);
    if (n < 0 || n > 9007199254740991) {
      throw new _TypeError(label + " is outside unsigned long long range.");
    }
    return n;
  }

  function checkDict(v: any, label: string): any {
    if (v === undefined || v === null) return _objectCreate(null);
    if (typeof v !== "object" && typeof v !== "function") {
      throw new _TypeError(label + " must be an object.");
    }
    return v;
  }

  function isNonNegativeNumber(v: any): boolean {
    return typeof v === "number" && !_isNaN(v) && v >= 0;
  }

  function validateAndNormalizeHighWaterMark(hwm: any): number {
    const n = toUnrestrictedDouble(hwm);
    if (_isNaN(n) || n < 0) {
      throw new _RangeError("Invalid highWaterMark.");
    }
    return n;
  }

  function makeSizeAlgorithmFromSizeFunction(size: any): (chunk: any) => number {
    if (size === undefined) return () => 1;
    if (typeof size !== "function") throw new _TypeError("size must be a function.");
    return (chunk: any) => toUnrestrictedDouble(_safeCall(size, undefined, chunk));
  }

  function extractQueuingStrategy(strategy: any, defaultHwm: number): { highWaterMark: number; size: (chunk: any) => number } {
    if (strategy === undefined || strategy === null) {
      return { highWaterMark: defaultHwm, size: () => 1 };
    }
    if (typeof strategy !== "object" && typeof strategy !== "function") {
      throw new _TypeError("Queuing strategy must be an object.");
    }
    const hwmRaw = strategy.highWaterMark;
    const sizeFn = strategy.size;
    if (sizeFn !== undefined && typeof sizeFn !== "function") {
      throw new _TypeError("Queuing strategy size must be a function.");
    }
    const hwm = hwmRaw === undefined ? defaultHwm : validateAndNormalizeHighWaterMark(hwmRaw);
    return { highWaterMark: hwm, size: makeSizeAlgorithmFromSizeFunction(sizeFn) };
  }

  function createAlgorithmFromUnderlyingMethod(obj: any, methodName: string, extraArgCount: number, extraArgs: any[]): any {
    const method = obj[methodName];
    if (method === undefined) {
      return () => promiseResolvedWith(undefined);
    }
    if (typeof method !== "function") {
      throw new _TypeError(methodName + " must be a function.");
    }
    if (extraArgCount === 0) {
      return (...args: any[]) => promiseCall(method, obj, args);
    }
    return (...args: any[]) => {
      const full = _arrNew();
      let idx = 0;
      for (let i = 0; i < args.length; i++) full[idx++] = args[i];
      for (let i = 0; i < extraArgs.length; i++) full[idx++] = extraArgs[i];
      full.length = idx;
      return promiseCall(method, obj, full);
    };
  }

  function invokeOrNoop(obj: any, methodName: string, args: any[]): any {
    const method = obj[methodName];
    if (method === undefined) return undefined;
    if (typeof method !== "function") throw new _TypeError(methodName + " must be a function.");
    return _reflectApply(method, obj, args);
  }

  function bytesPerElementForTag(tag: string): number {
    if (tag === "Int8Array" || tag === "Uint8Array" || tag === "Uint8ClampedArray") return 1;
    if (tag === "Int16Array" || tag === "Uint16Array" || tag === "Float16Array") return 2;
    if (tag === "Int32Array" || tag === "Uint32Array" || tag === "Float32Array") return 4;
    return 8;
  }

  function isViewDetached(view: any): boolean {
    if (_isTypedArray(view)) {
      const buf = _taBuffer(view);
      return _isArrayBuffer(buf) && _isDetachedArrayBuffer(buf);
    }
    if (_isDataView(view)) {
      const buf = _dvBuffer(view);
      return _isArrayBuffer(buf) && _isDetachedArrayBuffer(buf);
    }
    return true;
  }

  function viewBuffer(view: any): any {
    return _isDataView(view) ? _dvBuffer(view) : _taBuffer(view);
  }
  function viewByteOffset(view: any): number {
    return _isDataView(view) ? _dvByteOffset(view) : _taByteOffset(view);
  }
  function viewByteLength(view: any): number {
    return _isDataView(view) ? _dvByteLength(view) : _taByteLength(view);
  }

  function isTransferableArrayBuffer(ab: any): boolean {
    return _isArrayBuffer(ab) && !_isDetachedArrayBuffer(ab);
  }

  function transferArrayBuffer(ab: any): any {
    if (_isSharedArrayBuffer(ab)) {
      throw new _TypeError("Cannot transfer a SharedArrayBuffer.");
    }
    if (_isDetachedArrayBuffer(ab)) {
      throw new _TypeError("Cannot transfer a detached ArrayBuffer.");
    }
    if (_abTransfer) return _abTransfer(ab);
    const len = _abByteLength(ab);
    const dst = new _ArrayBuffer(len);
    if (len > 0) _taSet(new _Uint8Array(dst), new _Uint8Array(ab));
    return dst;
  }

  function cloneAsUint8Array(o: any): Uint8Array {
    const buf = viewBuffer(o);
    const off = viewByteOffset(o);
    const len = viewByteLength(o);
    const copy = new _Uint8Array(len);
    if (len > 0) _taSet(copy, new _Uint8Array(buf, off, len));
    return copy;
  }

  function queueWithSizesNew(): any {
    return { queue: listNew(), totalSize: 0 };
  }
  function resetQueue(container: any): void {
    listClear(container.queue);
    container.totalSize = 0;
  }
  function enqueueValueWithSize(container: any, value: any, size: any): void {
    if (!isNonNegativeNumber(size) || size === Infinity) {
      throw new _RangeError("Chunk size must be a finite non-negative number.");
    }
    listPush(container.queue, { value, size });
    container.totalSize += size;
  }
  function dequeueValue(container: any): any {
    const pair = listShift(container.queue);
    container.totalSize -= pair.size;
    if (container.totalSize < 0) container.totalSize = 0;
    return pair.value;
  }
  function peekQueueValue(container: any): any {
    return listPeek(container.queue).value;
  }

  function setObjectReadOnly(obj: any, prop: string, value: any): void {
    _defineProperty(obj, prop, {
      value,
      writable: false,
      enumerable: true,
      configurable: true,
    });
  }

  // ---- WeakMap internal-slot tables ----
  const _rsState = new _WeakMap();
  const _rsDefReaderState = new _WeakMap();
  const _rsByobReaderState = new _WeakMap();
  const _rsDefCtrlState = new _WeakMap();
  const _rsByteCtrlState = new _WeakMap();
  const _byobReqState = new _WeakMap();
  const _wsState = new _WeakMap();
  const _wsWriterState = new _WeakMap();
  const _wsCtrlState = new _WeakMap();
  const _tsState = new _WeakMap();
  const _tsCtrlState = new _WeakMap();
  const _blqsState = new _WeakMap();
  const _cqsState = new _WeakMap();
  const _iterState = new _WeakMap();

  const _tok = _objectCreate(null);

  // ---- ByteLengthQueuingStrategy & CountQueuingStrategy ----
  // Method shorthand functions have no `.prototype` and are not constructors (per WebIDL).
  const _blqsSizeFn = { size(chunk: any): any { return chunk.byteLength; } }.size;
  const _cqsSizeFn = { size(): number { return 1; } }.size;
  _setFnMeta(_blqsSizeFn, "size", 1);
  _setFnMeta(_cqsSizeFn, "size", 0);

  function ByteLengthQueuingStrategy(this: any, init: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const d = checkDict(init, "QueuingStrategyInit");
    if (d.highWaterMark === undefined) {
      throw new _TypeError("highWaterMark is required.");
    }
    const hwm = toUnrestrictedDouble(d.highWaterMark);
    _wmSet(_blqsState, this, { highWaterMark: hwm });
  }
  _defineWebInterface(ByteLengthQueuingStrategy, "ByteLengthQueuingStrategy", _ObjectProto);
  _defineProperty(ByteLengthQueuingStrategy, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ByteLengthQueuingStrategy.prototype, "highWaterMark", function (this: any): number {
    const st = _wmGet(_blqsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.highWaterMark;
  });
  _defineWebGetter(ByteLengthQueuingStrategy.prototype, "size", function (this: any): any {
    if (!_wmGet(_blqsState, this)) throw new _TypeError("Illegal invocation");
    return _blqsSizeFn;
  });

  function CountQueuingStrategy(this: any, init: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const d = checkDict(init, "QueuingStrategyInit");
    if (d.highWaterMark === undefined) {
      throw new _TypeError("highWaterMark is required.");
    }
    const hwm = toUnrestrictedDouble(d.highWaterMark);
    _wmSet(_cqsState, this, { highWaterMark: hwm });
  }
  _defineWebInterface(CountQueuingStrategy, "CountQueuingStrategy", _ObjectProto);
  _defineProperty(CountQueuingStrategy, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(CountQueuingStrategy.prototype, "highWaterMark", function (this: any): number {
    const st = _wmGet(_cqsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.highWaterMark;
  });
  _defineWebGetter(CountQueuingStrategy.prototype, "size", function (this: any): any {
    if (!_wmGet(_cqsState, this)) throw new _TypeError("Illegal invocation");
    return _cqsSizeFn;
  });

  // ---- Shared ReadableStream helpers ----
  function isReadableStreamLocked(rsSt: any): boolean {
    return rsSt.reader !== undefined;
  }

  function rsGetNumReadRequests(rsSt: any): number {
    const r = rsSt.reader;
    if (!r) return 0;
    const dr = _wmGet(_rsDefReaderState, r);
    return dr ? listLen(dr.readRequests) : 0;
  }

  function rsGetNumReadIntoRequests(rsSt: any): number {
    const r = rsSt.reader;
    if (!r) return 0;
    const br = _wmGet(_rsByobReaderState, r);
    return br ? listLen(br.readIntoRequests) : 0;
  }

  function rsHasDefaultReader(rsSt: any): boolean {
    return rsSt.reader !== undefined && _wmGet(_rsDefReaderState, rsSt.reader) !== undefined;
  }

  function rsHasByobReader(rsSt: any): boolean {
    return rsSt.reader !== undefined && _wmGet(_rsByobReaderState, rsSt.reader) !== undefined;
  }

  function rsFulfillReadRequest(rsSt: any, chunk: any, done: boolean): void {
    const dr = _wmGet(_rsDefReaderState, rsSt.reader);
    const req = listShift(dr.readRequests);
    req.chunkSteps({ value: chunk, done });
  }

  function rsFulfillReadIntoRequest(rsSt: any, chunk: any, done: boolean): void {
    const br = _wmGet(_rsByobReaderState, rsSt.reader);
    const req = listShift(br.readIntoRequests);
    if (done) {
      req.closeSteps(chunk);
    } else {
      req.chunkSteps({ value: chunk, done: false });
    }
  }

  function rsClose(rsSt: any): void {
    rsSt.state = "closed";
    const reader = rsSt.reader;
    if (!reader) return;
    const dr = _wmGet(_rsDefReaderState, reader);
    if (dr) {
      // Spec: resolve closedPromise BEFORE running readRequests' closeSteps.
      dr.closedResolve(undefined);
      while (listLen(dr.readRequests) > 0) {
        const req = listShift(dr.readRequests);
        req.closeSteps();
      }
    } else {
      const br = _wmGet(_rsByobReaderState, reader);
      if (br) {
        br.closedResolve(undefined);
      }
    }
  }

  function rsError(rsSt: any, e: any): void {
    rsSt.state = "errored";
    rsSt.storedError = e;
    const reader = rsSt.reader;
    if (!reader) return;
    const dr = _wmGet(_rsDefReaderState, reader);
    if (dr) {
      // Spec: reject closedPromise BEFORE rejecting readRequests.
      dr.closedReject(e);
      setPromiseIsHandledToTrue(dr.closedPromise);
      while (listLen(dr.readRequests) > 0) {
        listShift(dr.readRequests).errorSteps(e);
      }
    } else {
      const br = _wmGet(_rsByobReaderState, reader);
      if (br) {
        br.closedReject(e);
        setPromiseIsHandledToTrue(br.closedPromise);
        while (listLen(br.readIntoRequests) > 0) {
          listShift(br.readIntoRequests).errorSteps(e);
        }
      }
    }
  }

  function rsCancel(rsSt: any, reason: any): any {
    rsSt.disturbed = true;
    if (rsSt.state === "closed") return promiseResolvedWith(undefined);
    if (rsSt.state === "errored") return promiseRejectedWith(rsSt.storedError);
    rsClose(rsSt);
    if (rsHasByobReader(rsSt)) {
      const br = _wmGet(_rsByobReaderState, rsSt.reader);
      while (listLen(br.readIntoRequests) > 0) {
        listShift(br.readIntoRequests).closeSteps(undefined);
      }
    }
    const ctrl = rsSt.controller;
    const sourceCancelPromise = ctrl.cancelSteps(reason);
    return transformPromiseWith(sourceCancelPromise, () => undefined);
  }

  function readerGenericRelease(rSt: any): void {
    const rsSt = rSt.streamState;
    if (rsSt.state === "readable") {
      rSt.closedReject(new _TypeError("Reader was released."));
    } else {
      const d = newPromise();
      rSt.closedPromise = d.promise;
      rSt.closedResolve = d.resolve;
      rSt.closedReject = d.reject;
      d.reject(new _TypeError("Reader was released."));
    }
    setPromiseIsHandledToTrue(rSt.closedPromise);
    rsSt.controller.releaseSteps();
    rsSt.reader = undefined;
    rSt.stream = undefined;
    rSt.streamState = undefined;
  }

  function readerGenericCancel(rSt: any, reason: any): any {
    return rsCancel(rSt.streamState, reason);
  }

  function defaultReaderErrorReadRequests(dr: any, e: any): void {
    const reqs = dr.readRequests;
    dr.readRequests = listNew();
    while (listLen(reqs) > 0) listShift(reqs).errorSteps(e);
  }

  function byobReaderErrorReadIntoRequests(br: any, e: any): void {
    const reqs = br.readIntoRequests;
    br.readIntoRequests = listNew();
    while (listLen(reqs) > 0) listShift(reqs).errorSteps(e);
  }

  function defaultReaderRead(dr: any, readRequest: any): void {
    const rsSt = dr.streamState;
    rsSt.disturbed = true;
    if (rsSt.state === "closed") {
      readRequest.closeSteps();
    } else if (rsSt.state === "errored") {
      readRequest.errorSteps(rsSt.storedError);
    } else {
      rsSt.controller.pullSteps(readRequest);
    }
  }

  function byobReaderRead(br: any, view: any, min: number, readIntoRequest: any): void {
    const rsSt = br.streamState;
    rsSt.disturbed = true;
    if (rsSt.state === "errored") {
      readIntoRequest.errorSteps(rsSt.storedError);
    } else {
      rsSt.controller.pullInto(view, min, readIntoRequest);
    }
  }

  // ---- ReadableStreamDefaultController ----
  function defCtrlGetDesiredSize(c: any): number | null {
    const rsSt = c.streamState;
    if (rsSt.state === "errored") return null;
    if (rsSt.state === "closed") return 0;
    return c.strategyHWM - c.queueContainer.totalSize;
  }

  function defCtrlShouldCallPull(c: any): boolean {
    const rsSt = c.streamState;
    if (c.closeRequested || rsSt.state !== "readable") return false;
    if (!c.started) return false;
    if (isReadableStreamLocked(rsSt) && rsGetNumReadRequests(rsSt) > 0) return true;
    const ds = defCtrlGetDesiredSize(c);
    return ds !== null && ds > 0;
  }

  function defCtrlCallPullIfNeeded(c: any): void {
    if (!defCtrlShouldCallPull(c)) return;
    if (c.pulling) {
      c.pullAgain = true;
      return;
    }
    c.pulling = true;
    const p = c.pullAlgorithm();
    uponPromise(
      p,
      () => {
        c.pulling = false;
        if (c.pullAgain) {
          c.pullAgain = false;
          defCtrlCallPullIfNeeded(c);
        }
      },
      (e: any) => {
        defCtrlError(c, e);
      }
    );
  }

  function defCtrlClearAlgorithms(c: any): void {
    c.pullAlgorithm = undefined;
    c.cancelAlgorithm = undefined;
    c.strategySizeAlgorithm = undefined;
  }

  function defCtrlClose(c: any): void {
    const rsSt = c.streamState;
    if (c.closeRequested || rsSt.state !== "readable") return;
    c.closeRequested = true;
    if (listLen(c.queueContainer.queue) === 0) {
      defCtrlClearAlgorithms(c);
      rsClose(rsSt);
    }
  }

  function defCtrlError(c: any, e: any): void {
    const rsSt = c.streamState;
    if (rsSt.state !== "readable") return;
    resetQueue(c.queueContainer);
    defCtrlClearAlgorithms(c);
    rsError(rsSt, e);
  }

  function defCtrlEnqueue(c: any, chunk: any): void {
    const rsSt = c.streamState;
    if (c.closeRequested || rsSt.state !== "readable") return;
    if (isReadableStreamLocked(rsSt) && rsGetNumReadRequests(rsSt) > 0) {
      rsFulfillReadRequest(rsSt, chunk, false);
    } else {
      let chunkSize: number;
      try {
        chunkSize = c.strategySizeAlgorithm(chunk);
      } catch (err) {
        defCtrlError(c, err);
        throw err;
      }
      try {
        enqueueValueWithSize(c.queueContainer, chunk, chunkSize);
      } catch (err) {
        defCtrlError(c, err);
        throw err;
      }
    }
    defCtrlCallPullIfNeeded(c);
  }

  function defCtrlCanCloseOrEnqueue(c: any): boolean {
    return !c.closeRequested && c.streamState.state === "readable";
  }

  function setupDefCtrl(streamObj: any, rsSt: any, startAlg: any, pullAlg: any, cancelAlg: any, hwm: number, sizeAlg: any): void {
    const ctrlObj = new ReadableStreamDefaultController(_tok);
    const c: any = {
      obj: ctrlObj,
      streamObj,
      streamState: rsSt,
      queueContainer: queueWithSizesNew(),
      started: false,
      closeRequested: false,
      pullAgain: false,
      pulling: false,
      strategySizeAlgorithm: sizeAlg,
      strategyHWM: hwm,
      pullAlgorithm: pullAlg,
      cancelAlgorithm: cancelAlg,
      cancelSteps(reason: any): any {
        resetQueue(c.queueContainer);
        const res = c.cancelAlgorithm(reason);
        defCtrlClearAlgorithms(c);
        return res;
      },
      pullSteps(readRequest: any): void {
        if (listLen(c.queueContainer.queue) > 0) {
          const chunk = dequeueValue(c.queueContainer);
          if (c.closeRequested && listLen(c.queueContainer.queue) === 0) {
            defCtrlClearAlgorithms(c);
            rsClose(rsSt);
          } else {
            defCtrlCallPullIfNeeded(c);
          }
          readRequest.chunkSteps({ value: chunk, done: false });
        } else {
          const dr = _wmGet(_rsDefReaderState, rsSt.reader);
          listPush(dr.readRequests, readRequest);
          defCtrlCallPullIfNeeded(c);
        }
      },
      releaseSteps(): void {},
    };
    _wmSet(_rsDefCtrlState, ctrlObj, c);
    rsSt.controller = c;
    const startResult = startAlg();
    const startPromise = promiseResolvedWith(startResult);
    uponPromise(
      startPromise,
      () => {
        c.started = true;
        defCtrlCallPullIfNeeded(c);
      },
      (r: any) => {
        defCtrlError(c, r);
      }
    );
  }

  function ReadableStreamDefaultController(this: any): void {
    if (arguments.length === 1 && arguments[0] === _tok) return;
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(ReadableStreamDefaultController, "ReadableStreamDefaultController", _ObjectProto);
  _defineProperty(ReadableStreamDefaultController, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ReadableStreamDefaultController.prototype, "desiredSize", function (this: any): number | null {
    const c = _wmGet(_rsDefCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    return defCtrlGetDesiredSize(c);
  });
  _defineWebMethod(ReadableStreamDefaultController.prototype, "close", function (this: any): void {
    const c = _wmGet(_rsDefCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    if (!defCtrlCanCloseOrEnqueue(c)) {
      throw new _TypeError("Cannot close a stream in its current state.");
    }
    defCtrlClose(c);
  }, 0);
  _defineWebMethod(ReadableStreamDefaultController.prototype, "enqueue", function (this: any, chunk?: any): void {
    const c = _wmGet(_rsDefCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    if (!defCtrlCanCloseOrEnqueue(c)) {
      throw new _TypeError("Cannot enqueue to a stream in its current state.");
    }
    defCtrlEnqueue(c, chunk);
  }, 0);
  _defineWebMethod(ReadableStreamDefaultController.prototype, "error", function (this: any, e?: any): void {
    const c = _wmGet(_rsDefCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    defCtrlError(c, e);
  }, 0);

  // ---- ReadableByteStreamController & ReadableStreamBYOBRequest ----
  function makeViewFromDesc(buf: any, offset: number, length: number, ctor: any, isDv: boolean): any {
    if (isDv) return new _DataView(buf, offset, length);
    const bpe = ctor.BYTES_PER_ELEMENT || 1;
    return new ctor(buf, offset, length / bpe);
  }

  function byteCtrlClearAlgorithms(c: any): void {
    c.pullAlgorithm = undefined;
    c.cancelAlgorithm = undefined;
  }

  function byteCtrlInvalidateByobRequest(c: any): void {
    if (!c.byobRequest) return;
    const reqSt = _wmGet(_byobReqState, c.byobRequest);
    if (reqSt) {
      reqSt.controller = undefined;
      reqSt.view = null;
    }
    c.byobRequest = null;
  }

  function byteCtrlResetQueue(c: any): void {
    listClear(c.queue);
    c.queueTotalSize = 0;
  }

  function byteCtrlEnqueueChunkToQueue(c: any, buffer: any, byteOffset: number, byteLength: number): void {
    listPush(c.queue, { buffer, byteOffset, byteLength });
    c.queueTotalSize += byteLength;
  }

  function byteCtrlEnqueueClonedChunkToQueue(c: any, buffer: any, byteOffset: number, byteLength: number): void {
    let cloneBuf: any;
    try {
      cloneBuf = new _ArrayBuffer(byteLength);
      if (byteLength > 0) {
        _taSet(new _Uint8Array(cloneBuf), new _Uint8Array(buffer, byteOffset, byteLength));
      }
    } catch (e) {
      byteCtrlError(c, e);
      throw e;
    }
    byteCtrlEnqueueChunkToQueue(c, cloneBuf, 0, byteLength);
  }

  function byteCtrlGetDesiredSize(c: any): number | null {
    const rsSt = c.streamState;
    if (rsSt.state === "errored") return null;
    if (rsSt.state === "closed") return 0;
    return c.strategyHWM - c.queueTotalSize;
  }

  function byteCtrlShiftPendingPullInto(c: any): any {
    const desc = listShift(c.pendingPullIntos);
    byteCtrlInvalidateByobRequest(c);
    return desc;
  }

  function byteCtrlCommitPullIntoDescriptor(c: any, desc: any): void {
    const rsSt = c.streamState;
    let done = false;
    if (rsSt.state === "closed") done = true;
    const filledView = makeViewFromDesc(desc.buffer, desc.byteOffset, desc.bytesFilled, desc.viewConstructor, desc.isDataView);
    if (desc.readerType === "default") {
      rsFulfillReadRequest(rsSt, filledView, done);
    } else {
      rsFulfillReadIntoRequest(rsSt, filledView, done);
    }
  }

  function byteCtrlFillPullIntoDescriptorFromQueue(c: any, desc: any): boolean {
    const maxBytesToCopy = _mathMin(c.queueTotalSize, desc.byteLength - desc.bytesFilled);
    const maxBytesFilled = desc.bytesFilled + maxBytesToCopy;
    let totalBytesToCopyRemaining = maxBytesToCopy;
    let ready = false;
    let filled = maxBytesFilled;
    if (maxBytesFilled >= desc.minimumFill) {
      ready = true;
      const remainder = maxBytesFilled % desc.elementSize;
      filled = maxBytesFilled - remainder;
      totalBytesToCopyRemaining = filled - desc.bytesFilled;
    }
    const queue = c.queue;
    while (totalBytesToCopyRemaining > 0) {
      const head = listPeek(queue);
      const bytesToCopy = _mathMin(totalBytesToCopyRemaining, head.byteLength);
      const destStart = desc.byteOffset + desc.bytesFilled;
      _taSet(
        new _Uint8Array(desc.buffer, destStart, bytesToCopy),
        new _Uint8Array(head.buffer, head.byteOffset, bytesToCopy)
      );
      if (head.byteLength === bytesToCopy) {
        listShift(queue);
      } else {
        head.byteOffset += bytesToCopy;
        head.byteLength -= bytesToCopy;
      }
      c.queueTotalSize -= bytesToCopy;
      desc.bytesFilled += bytesToCopy;
      totalBytesToCopyRemaining -= bytesToCopy;
    }
    return ready;
  }

  function byteCtrlFillHeadPullIntoDescriptor(c: any, size: number, desc: any): void {
    desc.bytesFilled += size;
  }

  function byteCtrlProcessPullIntoDescriptorsUsingQueue(c: any): void {
    const readyDescs = listNew();
    while (listLen(c.pendingPullIntos) > 0) {
      if (c.queueTotalSize === 0) break;
      const desc = listPeek(c.pendingPullIntos);
      if (byteCtrlFillPullIntoDescriptorFromQueue(c, desc)) {
        byteCtrlShiftPendingPullInto(c);
        listPush(readyDescs, desc);
      } else {
        break;
      }
    }
    while (listLen(readyDescs) > 0) {
      byteCtrlCommitPullIntoDescriptor(c, listShift(readyDescs));
    }
  }

  function byteCtrlProcessReadRequestsUsingQueue(c: any): void {
    const dr = _wmGet(_rsDefReaderState, c.streamState.reader);
    while (listLen(dr.readRequests) > 0) {
      if (c.queueTotalSize === 0) return;
      const req = listShift(dr.readRequests);
      byteCtrlFillReadRequestFromQueue(c, req);
    }
  }

  function byteCtrlFillReadRequestFromQueue(c: any, req: any): void {
    const entry = listShift(c.queue);
    c.queueTotalSize -= entry.byteLength;
    byteCtrlHandleQueueDrain(c);
    const view = new _Uint8Array(entry.buffer, entry.byteOffset, entry.byteLength);
    req.chunkSteps({ value: view, done: false });
  }

  function byteCtrlHandleQueueDrain(c: any): void {
    if (c.queueTotalSize === 0 && c.closeRequested) {
      byteCtrlClearAlgorithms(c);
      rsClose(c.streamState);
    } else {
      byteCtrlCallPullIfNeeded(c);
    }
  }

  function byteCtrlClearPendingPullIntos(c: any): void {
    byteCtrlInvalidateByobRequest(c);
    listClear(c.pendingPullIntos);
  }

  function byteCtrlRespondInClosedState(c: any, firstDesc: any): void {
    if (firstDesc.readerType === "none") {
      byteCtrlShiftPendingPullInto(c);
    }
    const rsSt = c.streamState;
    if (rsHasByobReader(rsSt)) {
      while (rsGetNumReadIntoRequests(rsSt) > 0) {
        const desc = byteCtrlShiftPendingPullInto(c);
        byteCtrlCommitPullIntoDescriptor(c, desc);
      }
    }
  }

  function byteCtrlRespondInReadableState(c: any, bytesWritten: number, desc: any): void {
    if (desc.bytesFilled + bytesWritten > desc.byteLength) {
      throw new _RangeError("bytesWritten exceeds remaining view capacity.");
    }
    byteCtrlFillHeadPullIntoDescriptor(c, bytesWritten, desc);
    if (desc.readerType === "none") {
      if (desc.bytesFilled > 0) {
        byteCtrlEnqueueClonedChunkToQueue(c, desc.buffer, desc.byteOffset, desc.bytesFilled);
      }
      byteCtrlShiftPendingPullInto(c);
      byteCtrlProcessPullIntoDescriptorsUsingQueue(c);
      return;
    }
    if (desc.bytesFilled < desc.minimumFill) return;
    byteCtrlShiftPendingPullInto(c);
    const remSize = desc.bytesFilled % desc.elementSize;
    if (remSize > 0) {
      const end = desc.byteOffset + desc.bytesFilled;
      byteCtrlEnqueueClonedChunkToQueue(c, desc.buffer, end - remSize, remSize);
    }
    desc.bytesFilled -= remSize;
    byteCtrlCommitPullIntoDescriptor(c, desc);
    byteCtrlProcessPullIntoDescriptorsUsingQueue(c);
  }

  function byteCtrlRespondInternal(c: any, bytesWritten: number): void {
    const firstDesc = listPeek(c.pendingPullIntos);
    if (!firstDesc) throw new _TypeError("No pending pull-into descriptor.");
    if (!isTransferableArrayBuffer(firstDesc.buffer)) {
      throw new _TypeError("The buffer is detached.");
    }
    byteCtrlInvalidateByobRequest(c);
    const rsSt = c.streamState;
    if (rsSt.state === "closed") {
      if (bytesWritten !== 0) {
        throw new _TypeError("Cannot respond with non-zero bytes on closed stream.");
      }
      byteCtrlRespondInClosedState(c, firstDesc);
    } else {
      if (bytesWritten === 0) {
        throw new _TypeError("Cannot respond with 0 bytes on readable stream.");
      }
      firstDesc.buffer = transferArrayBuffer(firstDesc.buffer);
      byteCtrlRespondInReadableState(c, bytesWritten, firstDesc);
    }
    byteCtrlCallPullIfNeeded(c);
  }

  function byteCtrlRespondWithNewView(c: any, view: any): void {
    const firstDesc = listPeek(c.pendingPullIntos);
    if (!firstDesc) throw new _TypeError("No pending pull-into descriptor.");
    const rsSt = c.streamState;
    const vBuf = viewBuffer(view);
    const vOff = viewByteOffset(view);
    const vLen = viewByteLength(view);
    if (rsSt.state === "closed") {
      if (vLen !== 0) throw new _TypeError("Cannot respond with non-empty view on closed stream.");
    } else if (vLen === 0) {
      throw new _TypeError("Cannot respond with empty view on readable stream.");
    }
    if (firstDesc.byteOffset + firstDesc.bytesFilled !== vOff) {
      throw new _RangeError("New view byteOffset does not match expected offset.");
    }
    if (firstDesc.bufferByteLength !== _abByteLength(vBuf)) {
      throw new _RangeError("New view buffer byteLength does not match.");
    }
    if (firstDesc.bytesFilled + vLen > firstDesc.byteLength) {
      throw new _RangeError("New view byteLength exceeds capacity.");
    }
    const viewIsTransferable = isTransferableArrayBuffer(vBuf);
    firstDesc.buffer = transferArrayBuffer(vBuf);
    if (!viewIsTransferable) {
      throw new _TypeError("Buffer is not transferable.");
    }
    if (rsSt.state === "closed") {
      byteCtrlInvalidateByobRequest(c);
      byteCtrlRespondInClosedState(c, firstDesc);
    } else {
      byteCtrlInvalidateByobRequest(c);
      byteCtrlRespondInReadableState(c, vLen, firstDesc);
    }
    byteCtrlCallPullIfNeeded(c);
  }

  function byteCtrlShouldCallPull(c: any): boolean {
    const rsSt = c.streamState;
    if (rsSt.state !== "readable" || c.closeRequested || !c.started) return false;
    if (rsHasDefaultReader(rsSt) && rsGetNumReadRequests(rsSt) > 0) return true;
    if (rsHasByobReader(rsSt) && rsGetNumReadIntoRequests(rsSt) > 0) return true;
    const ds = byteCtrlGetDesiredSize(c);
    return ds !== null && ds > 0;
  }

  function byteCtrlCallPullIfNeeded(c: any): void {
    if (!byteCtrlShouldCallPull(c)) return;
    if (c.pulling) {
      c.pullAgain = true;
      return;
    }
    c.pulling = true;
    const p = c.pullAlgorithm();
    uponPromise(
      p,
      () => {
        c.pulling = false;
        if (c.pullAgain) {
          c.pullAgain = false;
          byteCtrlCallPullIfNeeded(c);
        }
      },
      (e: any) => {
        byteCtrlError(c, e);
      }
    );
  }

  function byteCtrlError(c: any, e: any): void {
    const rsSt = c.streamState;
    if (rsSt.state !== "readable") return;
    byteCtrlClearPendingPullIntos(c);
    byteCtrlResetQueue(c);
    byteCtrlClearAlgorithms(c);
    rsError(rsSt, e);
  }

  function byteCtrlClose(c: any): void {
    const rsSt = c.streamState;
    if (c.closeRequested || rsSt.state !== "readable") return;
    if (c.queueTotalSize > 0) {
      c.closeRequested = true;
      return;
    }
    if (listLen(c.pendingPullIntos) > 0) {
      const firstDesc = listPeek(c.pendingPullIntos);
      if (firstDesc.bytesFilled % firstDesc.elementSize !== 0) {
        const e = new _TypeError("Stream closed with partial element in pending BYOB request.");
        byteCtrlError(c, e);
        throw e;
      }
    }
    byteCtrlClearAlgorithms(c);
    rsClose(rsSt);
  }

  function byteCtrlEnqueue(c: any, chunk: any): void {
    const rsSt = c.streamState;
    if (c.closeRequested || rsSt.state !== "readable") return;
    const rawBuf = viewBuffer(chunk);
    const byteOffset = viewByteOffset(chunk);
    const byteLength = viewByteLength(chunk);
    if (_isSharedArrayBuffer(rawBuf)) {
      throw new _TypeError("Cannot enqueue a view over a SharedArrayBuffer.");
    }
    if (_isDetachedArrayBuffer(rawBuf)) {
      throw new _TypeError("Cannot enqueue a view over a detached ArrayBuffer.");
    }
    const transferredBuffer = transferArrayBuffer(rawBuf);
    if (listLen(c.pendingPullIntos) > 0) {
      const firstDesc = listPeek(c.pendingPullIntos);
      if (!isTransferableArrayBuffer(firstDesc.buffer)) {
        throw new _TypeError("Pending pull-into buffer is detached.");
      }
      byteCtrlInvalidateByobRequest(c);
      firstDesc.buffer = transferArrayBuffer(firstDesc.buffer);
      if (firstDesc.readerType === "none") {
        if (firstDesc.bytesFilled > 0) {
          byteCtrlEnqueueClonedChunkToQueue(c, firstDesc.buffer, firstDesc.byteOffset, firstDesc.bytesFilled);
        }
        byteCtrlShiftPendingPullInto(c);
      }
    }
    if (rsHasDefaultReader(rsSt)) {
      byteCtrlProcessReadRequestsUsingQueue(c);
      if (rsGetNumReadRequests(rsSt) === 0) {
        byteCtrlEnqueueChunkToQueue(c, transferredBuffer, byteOffset, byteLength);
      } else {
        if (listLen(c.pendingPullIntos) > 0 && listPeek(c.pendingPullIntos).readerType === "default") {
          byteCtrlShiftPendingPullInto(c);
        }
        const transferredView = new _Uint8Array(transferredBuffer, byteOffset, byteLength);
        rsFulfillReadRequest(rsSt, transferredView, false);
      }
    } else if (rsHasByobReader(rsSt)) {
      byteCtrlEnqueueChunkToQueue(c, transferredBuffer, byteOffset, byteLength);
      byteCtrlProcessPullIntoDescriptorsUsingQueue(c);
    } else {
      byteCtrlEnqueueChunkToQueue(c, transferredBuffer, byteOffset, byteLength);
    }
    byteCtrlCallPullIfNeeded(c);
  }

  function byteCtrlPullInto(c: any, view: any, min: number, readIntoRequest: any): void {
    const rsSt = c.streamState;
    const isDv = _isDataView(view);
    const ctor = isDv ? _DataView : _TypedArrayCtors[_typedArrayTag(view)];
    const elementSize = isDv ? 1 : bytesPerElementForTag(_typedArrayTag(view));
    const minimumFill = min * elementSize;
    const byteOffset = viewByteOffset(view);
    const byteLength = viewByteLength(view);
    const rawBuf = viewBuffer(view);
    if (_isSharedArrayBuffer(rawBuf)) {
      readIntoRequest.errorSteps(new _TypeError("Cannot read into a SharedArrayBuffer view."));
      return;
    }
    if (_isDetachedArrayBuffer(rawBuf)) {
      readIntoRequest.errorSteps(new _TypeError("Cannot read into a detached ArrayBuffer view."));
      return;
    }
    let buffer: any;
    try {
      buffer = transferArrayBuffer(rawBuf);
    } catch (e) {
      readIntoRequest.errorSteps(e);
      return;
    }
    const desc: any = {
      buffer,
      bufferByteLength: _abByteLength(buffer),
      byteOffset,
      byteLength,
      bytesFilled: 0,
      minimumFill,
      elementSize,
      viewConstructor: ctor,
      isDataView: isDv,
      readerType: "byob",
      type: "byob",
    };
    if (listLen(c.pendingPullIntos) > 0) {
      listPush(c.pendingPullIntos, desc);
      const br = _wmGet(_rsByobReaderState, rsSt.reader);
      listPush(br.readIntoRequests, readIntoRequest);
      return;
    }
    if (rsSt.state === "closed") {
      const emptyView = makeViewFromDesc(desc.buffer, desc.byteOffset, 0, desc.viewConstructor, desc.isDataView);
      readIntoRequest.closeSteps(emptyView);
      return;
    }
    if (c.queueTotalSize > 0) {
      if (byteCtrlFillPullIntoDescriptorFromQueue(c, desc)) {
        const filledView = makeViewFromDesc(desc.buffer, desc.byteOffset, desc.bytesFilled, desc.viewConstructor, desc.isDataView);
        byteCtrlHandleQueueDrain(c);
        readIntoRequest.chunkSteps({ value: filledView, done: false });
        return;
      }
      if (c.closeRequested) {
        const e = new _TypeError("Stream closed with insufficient bytes.");
        byteCtrlError(c, e);
        readIntoRequest.errorSteps(e);
        return;
      }
    }
    listPush(c.pendingPullIntos, desc);
    const br = _wmGet(_rsByobReaderState, rsSt.reader);
    listPush(br.readIntoRequests, readIntoRequest);
    byteCtrlCallPullIfNeeded(c);
  }

  function byteCtrlGetByobRequest(c: any): any {
    if (c.byobRequest === null && listLen(c.pendingPullIntos) > 0) {
      const firstDesc = listPeek(c.pendingPullIntos);
      const view = new _Uint8Array(
        firstDesc.buffer,
        firstDesc.byteOffset + firstDesc.bytesFilled,
        firstDesc.byteLength - firstDesc.bytesFilled
      );
      const reqObj = new ReadableStreamBYOBRequest(_tok);
      _wmSet(_byobReqState, reqObj, { controller: c, view });
      c.byobRequest = reqObj;
    }
    return c.byobRequest;
  }

  function setupByteCtrl(streamObj: any, rsSt: any, startAlg: any, pullAlg: any, cancelAlg: any, hwm: number, autoAllocSize: number | undefined): void {
    const ctrlObj = new ReadableByteStreamController(_tok);
    const c: any = {
      obj: ctrlObj,
      streamObj,
      streamState: rsSt,
      byobRequest: null,
      queue: listNew(),
      queueTotalSize: 0,
      started: false,
      closeRequested: false,
      pullAgain: false,
      pulling: false,
      strategyHWM: hwm,
      pullAlgorithm: pullAlg,
      cancelAlgorithm: cancelAlg,
      autoAllocateChunkSize: autoAllocSize,
      pendingPullIntos: listNew(),
      cancelSteps(reason: any): any {
        byteCtrlClearPendingPullIntos(c);
        byteCtrlResetQueue(c);
        const res = c.cancelAlgorithm(reason);
        byteCtrlClearAlgorithms(c);
        return res;
      },
      pullSteps(readRequest: any): void {
        if (c.queueTotalSize > 0) {
          byteCtrlFillReadRequestFromQueue(c, readRequest);
          return;
        }
        if (c.autoAllocateChunkSize !== undefined) {
          let buf: any;
          try {
            buf = new _ArrayBuffer(c.autoAllocateChunkSize);
          } catch (e) {
            readRequest.errorSteps(e);
            return;
          }
          const desc: any = {
            buffer: buf,
            bufferByteLength: c.autoAllocateChunkSize,
            byteOffset: 0,
            byteLength: c.autoAllocateChunkSize,
            bytesFilled: 0,
            minimumFill: 1,
            elementSize: 1,
            viewConstructor: _Uint8Array,
            isDataView: false,
            readerType: "default",
            type: "none",
          };
          listPush(c.pendingPullIntos, desc);
        }
        const dr = _wmGet(_rsDefReaderState, rsSt.reader);
        listPush(dr.readRequests, readRequest);
        byteCtrlCallPullIfNeeded(c);
      },
      pullInto(view: any, min: number, req: any): void {
        byteCtrlPullInto(c, view, min, req);
      },
      releaseSteps(): void {
        if (listLen(c.pendingPullIntos) > 0) {
          const firstDesc = listPeek(c.pendingPullIntos);
          firstDesc.readerType = "none";
          listClear(c.pendingPullIntos);
          listPush(c.pendingPullIntos, firstDesc);
        }
      },
    };
    _wmSet(_rsByteCtrlState, ctrlObj, c);
    rsSt.controller = c;
    const startResult = startAlg();
    const startPromise = promiseResolvedWith(startResult);
    uponPromise(
      startPromise,
      () => {
        c.started = true;
        byteCtrlCallPullIfNeeded(c);
      },
      (r: any) => {
        byteCtrlError(c, r);
      }
    );
  }

  function ReadableStreamBYOBRequest(this: any): void {
    if (arguments.length === 1 && arguments[0] === _tok) return;
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(ReadableStreamBYOBRequest, "ReadableStreamBYOBRequest", _ObjectProto);
  _defineProperty(ReadableStreamBYOBRequest, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ReadableStreamBYOBRequest.prototype, "view", function (this: any): any {
    const st = _wmGet(_byobReqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.view;
  });
  _defineWebMethod(ReadableStreamBYOBRequest.prototype, "respond", function (this: any, bytesWritten: any): void {
    const st = _wmGet(_byobReqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const n = toEnforceRangeU64(bytesWritten, "bytesWritten");
    if (!st.controller) throw new _TypeError("BYOB request is no longer active.");
    if (isViewDetached(st.view)) throw new _TypeError("BYOB request view is detached.");
    byteCtrlRespondInternal(st.controller, n);
  }, 1);
  _defineWebMethod(ReadableStreamBYOBRequest.prototype, "respondWithNewView", function (this: any, view: any): void {
    const st = _wmGet(_byobReqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    if (typeof view !== "object" || view === null || (!_isTypedArray(view) && !_isDataView(view))) {
      throw new _TypeError("view must be an ArrayBufferView.");
    }
    if (!st.controller) throw new _TypeError("BYOB request is no longer active.");
    const buf = viewBuffer(view);
    if (_isSharedArrayBuffer(buf)) throw new _TypeError("view must not be backed by a SharedArrayBuffer.");
    if (_isDetachedArrayBuffer(buf)) throw new _TypeError("view buffer is detached.");
    byteCtrlRespondWithNewView(st.controller, view);
  }, 1);

  function ReadableByteStreamController(this: any): void {
    if (arguments.length === 1 && arguments[0] === _tok) return;
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(ReadableByteStreamController, "ReadableByteStreamController", _ObjectProto);
  _defineProperty(ReadableByteStreamController, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ReadableByteStreamController.prototype, "byobRequest", function (this: any): any {
    const c = _wmGet(_rsByteCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    return byteCtrlGetByobRequest(c);
  });
  _defineWebGetter(ReadableByteStreamController.prototype, "desiredSize", function (this: any): number | null {
    const c = _wmGet(_rsByteCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    return byteCtrlGetDesiredSize(c);
  });
  _defineWebMethod(ReadableByteStreamController.prototype, "close", function (this: any): void {
    const c = _wmGet(_rsByteCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    if (c.closeRequested) throw new _TypeError("Stream is already closing.");
    if (c.streamState.state !== "readable") throw new _TypeError("Stream is not readable.");
    byteCtrlClose(c);
  }, 0);
  _defineWebMethod(ReadableByteStreamController.prototype, "enqueue", function (this: any, chunk: any): void {
    const c = _wmGet(_rsByteCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    if (typeof chunk !== "object" || chunk === null || (!_isTypedArray(chunk) && !_isDataView(chunk))) {
      throw new _TypeError("chunk must be an ArrayBufferView.");
    }
    const buf = viewBuffer(chunk);
    if (_isSharedArrayBuffer(buf)) throw new _TypeError("Cannot enqueue SharedArrayBuffer view.");
    if (_isDetachedArrayBuffer(buf)) throw new _TypeError("Cannot enqueue detached ArrayBuffer view.");
    if (viewByteLength(chunk) === 0) throw new _TypeError("Cannot enqueue zero-length view.");
    if (c.closeRequested) throw new _TypeError("Stream is already closing.");
    if (c.streamState.state !== "readable") throw new _TypeError("Stream is not readable.");
    byteCtrlEnqueue(c, chunk);
  }, 1);
  _defineWebMethod(ReadableByteStreamController.prototype, "error", function (this: any, e?: any): void {
    const c = _wmGet(_rsByteCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    byteCtrlError(c, e);
  }, 0);

  // ---- ReadableStreamDefaultReader & ReadableStreamBYOBReader ----
  function initReaderClosedPromise(rSt: any, rsSt: any): void {
    const d = newPromise();
    rSt.closedPromise = d.promise;
    rSt.closedResolve = d.resolve;
    rSt.closedReject = d.reject;
    if (rsSt.state === "closed") {
      d.resolve(undefined);
    } else if (rsSt.state === "errored") {
      d.reject(rsSt.storedError);
      setPromiseIsHandledToTrue(d.promise);
    }
  }

  function ReadableStreamDefaultReader(this: any, stream: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const rsSt = _wmGet(_rsState, stream);
    if (!rsSt) throw new _TypeError("stream must be a ReadableStream.");
    if (isReadableStreamLocked(rsSt)) throw new _TypeError("ReadableStream is locked.");
    const rSt: any = {
      stream,
      streamState: rsSt,
      readRequests: listNew(),
      closedPromise: null,
      closedResolve: null,
      closedReject: null,
    };
    initReaderClosedPromise(rSt, rsSt);
    rsSt.reader = this;
    _wmSet(_rsDefReaderState, this, rSt);
  }
  _defineWebInterface(ReadableStreamDefaultReader, "ReadableStreamDefaultReader", _ObjectProto);
  _defineProperty(ReadableStreamDefaultReader, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ReadableStreamDefaultReader.prototype, "closed", function (this: any): any {
    const rSt = _wmGet(_rsDefReaderState, this);
    if (!rSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    return rSt.closedPromise;
  });
  _defineWebMethod(ReadableStreamDefaultReader.prototype, "cancel", function (this: any, reason?: any): any {
    const rSt = _wmGet(_rsDefReaderState, this);
    if (!rSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (!rSt.streamState) return promiseRejectedWith(new _TypeError("Reader is released."));
    return readerGenericCancel(rSt, reason);
  }, 0);
  _defineWebMethod(ReadableStreamDefaultReader.prototype, "read", function (this: any): any {
    const rSt = _wmGet(_rsDefReaderState, this);
    if (!rSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (!rSt.streamState) return promiseRejectedWith(new _TypeError("Reader is released."));
    const d = newPromise();
    defaultReaderRead(rSt, {
      chunkSteps: (res: any) => d.resolve(res),
      closeSteps: () => d.resolve({ value: undefined, done: true }),
      errorSteps: (e: any) => d.reject(e),
    });
    return d.promise;
  }, 0);
  function defaultReaderReleaseLock(rSt: any): void {
    if (!rSt.streamState) return;
    defaultReaderErrorReadRequests(rSt, new _TypeError("Reader was released."));
    readerGenericRelease(rSt);
  }

  _defineWebMethod(ReadableStreamDefaultReader.prototype, "releaseLock", function (this: any): void {
    const rSt = _wmGet(_rsDefReaderState, this);
    if (!rSt) throw new _TypeError("Illegal invocation");
    defaultReaderReleaseLock(rSt);
  }, 0);

  function ReadableStreamBYOBReader(this: any, stream: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const rsSt = _wmGet(_rsState, stream);
    if (!rsSt) throw new _TypeError("stream must be a ReadableStream.");
    if (!_wmGet(_rsByteCtrlState, rsSt.controller.obj)) {
      throw new _TypeError("ReadableStreamBYOBReader requires a byte stream.");
    }
    if (isReadableStreamLocked(rsSt)) throw new _TypeError("ReadableStream is locked.");
    const rSt: any = {
      stream,
      streamState: rsSt,
      readIntoRequests: listNew(),
      closedPromise: null,
      closedResolve: null,
      closedReject: null,
    };
    initReaderClosedPromise(rSt, rsSt);
    rsSt.reader = this;
    _wmSet(_rsByobReaderState, this, rSt);
  }
  _defineWebInterface(ReadableStreamBYOBReader, "ReadableStreamBYOBReader", _ObjectProto);
  _defineProperty(ReadableStreamBYOBReader, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ReadableStreamBYOBReader.prototype, "closed", function (this: any): any {
    const rSt = _wmGet(_rsByobReaderState, this);
    if (!rSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    return rSt.closedPromise;
  });
  _defineWebMethod(ReadableStreamBYOBReader.prototype, "cancel", function (this: any, reason?: any): any {
    const rSt = _wmGet(_rsByobReaderState, this);
    if (!rSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (!rSt.streamState) return promiseRejectedWith(new _TypeError("Reader is released."));
    return readerGenericCancel(rSt, reason);
  }, 0);
  _defineWebMethod(ReadableStreamBYOBReader.prototype, "read", function (this: any, view: any, options?: any): any {
    const rSt = _wmGet(_rsByobReaderState, this);
    if (!rSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) return promiseRejectedWith(new _TypeError("1 argument required."));
    if (typeof view !== "object" || view === null || (!_isTypedArray(view) && !_isDataView(view))) {
      return promiseRejectedWith(new _TypeError("view must be an ArrayBufferView."));
    }
    let min = 1;
    try {
      const opts = checkDict(options, "ReadableStreamBYOBReaderReadOptions");
      if (opts.min !== undefined) min = toEnforceRangeU64(opts.min, "min");
    } catch (e) {
      return promiseRejectedWith(e);
    }
    if (min === 0) return promiseRejectedWith(new _TypeError("min must be greater than 0."));
    const buf = viewBuffer(view);
    if (_isSharedArrayBuffer(buf)) return promiseRejectedWith(new _TypeError("view buffer cannot be shared."));
    if (_isDetachedArrayBuffer(buf)) return promiseRejectedWith(new _TypeError("view buffer is detached."));
    if (viewByteLength(view) === 0) return promiseRejectedWith(new _TypeError("view byteLength must be > 0."));
    const elCount = _isDataView(view) ? viewByteLength(view) : _taLength(view);
    if (min > elCount) return promiseRejectedWith(new _RangeError("min exceeds view length."));
    if (!rSt.streamState) return promiseRejectedWith(new _TypeError("Reader is released."));
    const d = newPromise();
    byobReaderRead(rSt, view, min, {
      chunkSteps: (res: any) => d.resolve(res),
      closeSteps: (chunk: any) => d.resolve({ value: chunk, done: true }),
      errorSteps: (e: any) => d.reject(e),
    });
    return d.promise;
  }, 1);
  _defineWebMethod(ReadableStreamBYOBReader.prototype, "releaseLock", function (this: any): void {
    const rSt = _wmGet(_rsByobReaderState, this);
    if (!rSt) throw new _TypeError("Illegal invocation");
    if (!rSt.streamState) return;
    byobReaderErrorReadIntoRequests(rSt, new _TypeError("Reader was released."));
    readerGenericRelease(rSt);
  }, 0);

  // ---- ReadableStream AsyncIterator ----
  const _AsyncIteratorPrototype = (function (): any {
    try {
      const g = (async function* () {})();
      return _getProtoOf(_getProtoOf(_getProtoOf(g)));
    } catch (_e) {
      return _ObjectProto;
    }
  })();

  const _rsAsyncIterProto = _objectCreate(_AsyncIteratorPrototype);
  _defineWebMethod(_rsAsyncIterProto, "next", function (this: any): any {
    const st = _wmGet(_iterState, this);
    if (!st) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    const nextSteps = (): any => {
      if (st.isFinished) return promiseResolvedWith({ value: undefined, done: true });
      const dr = _wmGet(_rsDefReaderState, st.reader);
      if (!dr || !dr.streamState) return promiseRejectedWith(new _TypeError("Reader was released."));
      const d = newPromise();
      defaultReaderRead(dr, {
        chunkSteps: (res: any) => d.resolve(res),
        closeSteps: () => {
          st.isFinished = true;
          readerGenericRelease(dr);
          d.resolve({ value: undefined, done: true });
        },
        errorSteps: (e: any) => {
          st.isFinished = true;
          readerGenericRelease(dr);
          d.reject(e);
        },
      });
      return transformPromiseWith(d.promise, (res: any) => res);
    };
    const ongoing = st.ongoingPromise;
    const result = ongoing === null ? nextSteps() : transformPromiseWith(ongoing, nextSteps, nextSteps);
    st.ongoingPromise = result;
    return result;
  }, 0);
  _defineWebMethod(_rsAsyncIterProto, "return", function (this: any, value?: any): any {
    const st = _wmGet(_iterState, this);
    if (!st) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    const returnSteps = (): any => {
      if (st.isFinished) return promiseResolvedWith({ value, done: true });
      st.isFinished = true;
      const dr = _wmGet(_rsDefReaderState, st.reader);
      if (!dr || !dr.streamState) return promiseResolvedWith({ value, done: true });
      if (st.preventCancel) {
        readerGenericRelease(dr);
        return promiseResolvedWith({ value, done: true });
      }
      const cancelPromise = readerGenericCancel(dr, value);
      readerGenericRelease(dr);
      return transformPromiseWith(cancelPromise, () => ({ value, done: true }));
    };
    const ongoing = st.ongoingPromise;
    const result = ongoing === null ? returnSteps() : transformPromiseWith(ongoing, returnSteps, returnSteps);
    st.ongoingPromise = result;
    return result;
  }, 1);
  _defineProperty(_rsAsyncIterProto, _symToStringTag, {
    value: "ReadableStream AsyncIterator",
    writable: false,
    enumerable: false,
    configurable: true,
  });

  // ---- ReadableStream tee ----
  function rsDefaultTee(rsSt: any, cloneForBranch2: boolean): any[] {
    const reader = new ReadableStreamDefaultReader(rsSt.obj);
    const dr = _wmGet(_rsDefReaderState, reader);
    let reading = false;
    let readAgain = false;
    let canceled1 = false;
    let canceled2 = false;
    let reason1: any;
    let reason2: any;
    let branch1Ctrl: any;
    let branch2Ctrl: any;
    const cancelDeferred = newPromise();

    function pullAlgorithm(): any {
      if (reading) {
        readAgain = true;
        return promiseResolvedWith(undefined);
      }
      reading = true;
      defaultReaderRead(dr, {
        chunkSteps(res: any): void {
          uponFulfillment(promiseResolvedWith(undefined), () => {
            readAgain = false;
            const chunk = res.value;
            let chunk1 = chunk;
            let chunk2 = chunk;
            if (!canceled1 && !canceled2 && cloneForBranch2) {
              try {
                chunk2 = W.structuredClone(chunk);
              } catch (e) {
                defCtrlError(branch1Ctrl, e);
                defCtrlError(branch2Ctrl, e);
                cancelDeferred.resolve(rsCancel(rsSt, e));
                return;
              }
            }
            if (!canceled1) defCtrlEnqueue(branch1Ctrl, chunk1);
            if (!canceled2) defCtrlEnqueue(branch2Ctrl, chunk2);
            reading = false;
            if (readAgain) pullAlgorithm();
          });
        },
        closeSteps(): void {
          reading = false;
          if (!canceled1) defCtrlClose(branch1Ctrl);
          if (!canceled2) defCtrlClose(branch2Ctrl);
          if (!canceled1 || !canceled2) cancelDeferred.resolve(undefined);
        },
        errorSteps(): void {
          reading = false;
        },
      });
      return promiseResolvedWith(undefined);
    }

    function cancel1Alg(reason: any): any {
      canceled1 = true;
      reason1 = reason;
      if (canceled2) {
        cancelDeferred.resolve(rsCancel(rsSt, [reason1, reason2]));
      }
      return cancelDeferred.promise;
    }
    function cancel2Alg(reason: any): any {
      canceled2 = true;
      reason2 = reason;
      if (canceled1) {
        cancelDeferred.resolve(rsCancel(rsSt, [reason1, reason2]));
      }
      return cancelDeferred.promise;
    }

    const b1 = createReadableStream(noop, pullAlgorithm, cancel1Alg, 1, () => 1);
    const b2 = createReadableStream(noop, pullAlgorithm, cancel2Alg, 1, () => 1);
    branch1Ctrl = _wmGet(_rsState, b1).controller;
    branch2Ctrl = _wmGet(_rsState, b2).controller;
    uponRejection(dr.closedPromise, (r: any) => {
      defCtrlError(branch1Ctrl, r);
      defCtrlError(branch2Ctrl, r);
      if (!canceled1 || !canceled2) cancelDeferred.resolve(undefined);
    });
    return [b1, b2];
  }

  function rsByteTee(rsSt: any): any[] {
    let reader: any = new ReadableStreamDefaultReader(rsSt.obj);
    let reading = false;
    let readAgainForBranch1 = false;
    let readAgainForBranch2 = false;
    let canceled1 = false;
    let canceled2 = false;
    let reason1: any;
    let reason2: any;
    let branch1Ctrl: any;
    let branch2Ctrl: any;
    const cancelDeferred = newPromise();

    function forwardReaderError(thisReader: any): void {
      const rSt = _wmGet(_rsDefReaderState, thisReader) || _wmGet(_rsByobReaderState, thisReader);
      if (!rSt) return;
      uponRejection(rSt.closedPromise, (r: any) => {
        if (thisReader !== reader) return;
        byteCtrlError(branch1Ctrl, r);
        byteCtrlError(branch2Ctrl, r);
        if (!canceled1 || !canceled2) cancelDeferred.resolve(undefined);
      });
    }

    function pullWithDefaultReader(): void {
      if (_wmGet(_rsByobReaderState, reader)) {
        reader.releaseLock();
        reader = new ReadableStreamDefaultReader(rsSt.obj);
        forwardReaderError(reader);
      }
      const dr = _wmGet(_rsDefReaderState, reader);
      defaultReaderRead(dr, {
        chunkSteps(res: any): void {
          uponFulfillment(promiseResolvedWith(undefined), () => {
            readAgainForBranch1 = false;
            readAgainForBranch2 = false;
            const chunk = res.value;
            let chunk1 = chunk;
            let chunk2 = chunk;
            if (!canceled1 && !canceled2) {
              try {
                chunk2 = cloneAsUint8Array(chunk);
              } catch (e) {
                byteCtrlError(branch1Ctrl, e);
                byteCtrlError(branch2Ctrl, e);
                cancelDeferred.resolve(rsCancel(rsSt, e));
                return;
              }
            }
            if (!canceled1) byteCtrlEnqueue(branch1Ctrl, chunk1);
            if (!canceled2) byteCtrlEnqueue(branch2Ctrl, chunk2);
            reading = false;
            if (readAgainForBranch1) pull1Alg();
            else if (readAgainForBranch2) pull2Alg();
          });
        },
        closeSteps(): void {
          reading = false;
          if (!canceled1) byteCtrlClose(branch1Ctrl);
          if (!canceled2) byteCtrlClose(branch2Ctrl);
          if (!canceled1 && listLen(branch1Ctrl.pendingPullIntos) > 0) byteCtrlRespondInternal(branch1Ctrl, 0);
          if (!canceled2 && listLen(branch2Ctrl.pendingPullIntos) > 0) byteCtrlRespondInternal(branch2Ctrl, 0);
          if (!canceled1 || !canceled2) cancelDeferred.resolve(undefined);
        },
        errorSteps(): void {
          reading = false;
        },
      });
    }

    function pullWithBYOBReader(view: any, forBranch2: boolean): void {
      if (_wmGet(_rsDefReaderState, reader)) {
        reader.releaseLock();
        reader = new ReadableStreamBYOBReader(rsSt.obj);
        forwardReaderError(reader);
      }
      const br = _wmGet(_rsByobReaderState, reader);
      const byobBranchCtrl = forBranch2 ? branch2Ctrl : branch1Ctrl;
      const otherBranchCtrl = forBranch2 ? branch1Ctrl : branch2Ctrl;
      byobReaderRead(br, view, 1, {
        chunkSteps(res: any): void {
          uponFulfillment(promiseResolvedWith(undefined), () => {
            readAgainForBranch1 = false;
            readAgainForBranch2 = false;
            const chunk = res.value;
            const byobCanceled = forBranch2 ? canceled2 : canceled1;
            const otherCanceled = forBranch2 ? canceled1 : canceled2;
            if (!otherCanceled) {
              let clone: any;
              try {
                clone = cloneAsUint8Array(chunk);
              } catch (e) {
                byteCtrlError(branch1Ctrl, e);
                byteCtrlError(branch2Ctrl, e);
                cancelDeferred.resolve(rsCancel(rsSt, e));
                return;
              }
              if (!byobCanceled) byteCtrlRespondWithNewView(byobBranchCtrl, chunk);
              byteCtrlEnqueue(otherBranchCtrl, clone);
            } else if (!byobCanceled) {
              byteCtrlRespondWithNewView(byobBranchCtrl, chunk);
            }
            reading = false;
            if (readAgainForBranch1) pull1Alg();
            else if (readAgainForBranch2) pull2Alg();
          });
        },
        closeSteps(chunk: any): void {
          reading = false;
          const byobCanceled = forBranch2 ? canceled2 : canceled1;
          const otherCanceled = forBranch2 ? canceled1 : canceled2;
          if (!byobCanceled) byteCtrlClose(byobBranchCtrl);
          if (!otherCanceled) byteCtrlClose(otherBranchCtrl);
          if (chunk !== undefined) {
            if (!byobCanceled) byteCtrlRespondWithNewView(byobBranchCtrl, chunk);
            if (!otherCanceled && listLen(otherBranchCtrl.pendingPullIntos) > 0) {
              byteCtrlRespondInternal(otherBranchCtrl, 0);
            }
          }
          if (!canceled1 || !canceled2) cancelDeferred.resolve(undefined);
        },
        errorSteps(): void {
          reading = false;
        },
      });
    }

    function pull1Alg(): any {
      if (reading) {
        readAgainForBranch1 = true;
        return promiseResolvedWith(undefined);
      }
      reading = true;
      const req = byteCtrlGetByobRequest(branch1Ctrl);
      if (req === null) pullWithDefaultReader();
      else pullWithBYOBReader(req.view, false);
      return promiseResolvedWith(undefined);
    }

    function pull2Alg(): any {
      if (reading) {
        readAgainForBranch2 = true;
        return promiseResolvedWith(undefined);
      }
      reading = true;
      const req = byteCtrlGetByobRequest(branch2Ctrl);
      if (req === null) pullWithDefaultReader();
      else pullWithBYOBReader(req.view, true);
      return promiseResolvedWith(undefined);
    }

    function cancel1Alg(reason: any): any {
      canceled1 = true;
      reason1 = reason;
      if (canceled2) cancelDeferred.resolve(rsCancel(rsSt, [reason1, reason2]));
      return cancelDeferred.promise;
    }
    function cancel2Alg(reason: any): any {
      canceled2 = true;
      reason2 = reason;
      if (canceled1) cancelDeferred.resolve(rsCancel(rsSt, [reason1, reason2]));
      return cancelDeferred.promise;
    }

    const b1 = createReadableByteStream(noop, pull1Alg, cancel1Alg);
    const b2 = createReadableByteStream(noop, pull2Alg, cancel2Alg);
    branch1Ctrl = _wmGet(_rsState, b1).controller;
    branch2Ctrl = _wmGet(_rsState, b2).controller;
    forwardReaderError(reader);
    return [b1, b2];
  }

  // ---- Internal stream creators ----
  function createReadableStream(startAlg: any, pullAlg: any, cancelAlg: any, hwm: number = 1, sizeAlg: any = () => 1): any {
    const obj = new ReadableStream(_tok);
    const rsSt: any = {
      obj,
      state: "readable",
      reader: undefined,
      storedError: undefined,
      disturbed: false,
      controller: undefined,
    };
    _wmSet(_rsState, obj, rsSt);
    setupDefCtrl(obj, rsSt, startAlg, pullAlg, cancelAlg, hwm, sizeAlg);
    return obj;
  }

  function createReadableByteStream(startAlg: any, pullAlg: any, cancelAlg: any): any {
    const obj = new ReadableStream(_tok);
    const rsSt: any = {
      obj,
      state: "readable",
      reader: undefined,
      storedError: undefined,
      disturbed: false,
      controller: undefined,
    };
    _wmSet(_rsState, obj, rsSt);
    setupByteCtrl(obj, rsSt, startAlg, pullAlg, cancelAlg, 0, undefined);
    return obj;
  }

  // ---- ReadableStream ----
  function ReadableStream(this: any, underlyingSource?: any, strategy?: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    if (underlyingSource === null) throw new _TypeError("underlyingSource cannot be null.");
    const src = underlyingSource === undefined ? _objectCreate(null) : checkDict(underlyingSource, "underlyingSource");
    const rsSt: any = {
      obj: this,
      state: "readable",
      reader: undefined,
      storedError: undefined,
      disturbed: false,
      controller: undefined,
    };
    _wmSet(_rsState, this, rsSt);
    const type = src.type;
    if (type !== undefined) {
      const typeStr = _toWebIDLString(type);
      if (typeStr !== "bytes") throw new _TypeError("Invalid ReadableStream type: " + typeStr);
      const strat = strategy === undefined ? _objectCreate(null) : checkDict(strategy, "QueuingStrategy");
      if (strat.size !== undefined) throw new _RangeError("Byte streams do not accept a size strategy.");
      const hwm = strat.highWaterMark === undefined ? 0 : validateAndNormalizeHighWaterMark(strat.highWaterMark);
      let autoAlloc: number | undefined;
      if (src.autoAllocateChunkSize !== undefined) {
        autoAlloc = toEnforceRangeU64(src.autoAllocateChunkSize, "autoAllocateChunkSize");
        if (autoAlloc === 0) throw new _TypeError("autoAllocateChunkSize must be > 0.");
      }
      const startAlg = () => invokeOrNoop(src, "start", [rsSt.controller.obj]);
      const pullAlg = createAlgorithmFromUnderlyingMethod(src, "pull", 1, []);
      const cancelAlg = createAlgorithmFromUnderlyingMethod(src, "cancel", 0, []);
      setupByteCtrl(
        this,
        rsSt,
        startAlg,
        () => pullAlg(rsSt.controller.obj),
        cancelAlg,
        hwm,
        autoAlloc
      );
    } else {
      const qs = extractQueuingStrategy(strategy, 1);
      const startAlg = () => invokeOrNoop(src, "start", [rsSt.controller.obj]);
      const pullAlg = createAlgorithmFromUnderlyingMethod(src, "pull", 1, []);
      const cancelAlg = createAlgorithmFromUnderlyingMethod(src, "cancel", 0, []);
      setupDefCtrl(
        this,
        rsSt,
        startAlg,
        () => pullAlg(rsSt.controller.obj),
        cancelAlg,
        qs.highWaterMark,
        qs.size
      );
    }
  }
  _defineWebInterface(ReadableStream, "ReadableStream", _ObjectProto);
  _defineProperty(ReadableStream, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(ReadableStream.prototype, "locked", function (this: any): boolean {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) throw new _TypeError("Illegal invocation");
    return isReadableStreamLocked(rsSt);
  });
  _defineWebMethod(ReadableStream.prototype, "cancel", function (this: any, reason?: any): any {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (isReadableStreamLocked(rsSt)) return promiseRejectedWith(new _TypeError("Cannot cancel a locked stream."));
    return rsCancel(rsSt, reason);
  }, 0);
  _defineWebMethod(ReadableStream.prototype, "getReader", function (this: any, options?: any): any {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) throw new _TypeError("Illegal invocation");
    const opts = checkDict(options, "ReadableStreamGetReaderOptions");
    const mode = opts.mode;
    if (mode === undefined) return new ReadableStreamDefaultReader(this);
    const modeStr = _toWebIDLString(mode);
    if (modeStr === "byob") return new ReadableStreamBYOBReader(this);
    throw new _TypeError("Invalid reader mode: " + modeStr);
  }, 0);
  _defineWebMethod(ReadableStream.prototype, "tee", function (this: any): any[] {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) throw new _TypeError("Illegal invocation");
    if (isReadableStreamLocked(rsSt)) throw new _TypeError("Cannot tee a locked stream.");
    if (_wmGet(_rsByteCtrlState, rsSt.controller.obj)) return rsByteTee(rsSt);
    return rsDefaultTee(rsSt, false);
  }, 0);

  const rsValues = function (this: any, options?: any): any {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) throw new _TypeError("Illegal invocation");
    const opts = checkDict(options, "ReadableStreamIteratorOptions");
    const preventCancel = !!opts.preventCancel;
    const reader = new ReadableStreamDefaultReader(this);
    const iter = _objectCreate(_rsAsyncIterProto);
    _wmSet(_iterState, iter, { reader, preventCancel, isFinished: false, ongoingPromise: null });
    return iter;
  };
  _defineWebMethod(ReadableStream.prototype, "values", rsValues, 0);
  _defineProperty(ReadableStream.prototype, _symAsyncIterator, {
    value: rsValues,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  _defineWebMethod(ReadableStream, "from", function (asyncIterable: any): any {
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    let iter: any;
    let nextMethod: any;
    if (asyncIterable !== null && (typeof asyncIterable === "object" || typeof asyncIterable === "function")) {
      const asyncMethod = asyncIterable[_symAsyncIterator];
      if (asyncMethod !== undefined && asyncMethod !== null) {
        if (typeof asyncMethod !== "function") throw new _TypeError("Symbol.asyncIterator is not callable.");
        iter = _safeCall(asyncMethod, asyncIterable);
      } else {
        const syncMethod = asyncIterable[_symIterator];
        if (typeof syncMethod !== "function") throw new _TypeError("Value is not iterable.");
        iter = _safeCall(syncMethod, asyncIterable);
      }
      if (iter === null || (typeof iter !== "object" && typeof iter !== "function")) {
        throw new _TypeError("Iterator must be an object.");
      }
      nextMethod = iter.next;
    } else {
      throw new _TypeError("Value is not iterable.");
    }
    let ctrl: any;
    const stream = createReadableStream(
      noop,
      () => {
        let result: any;
        try {
          result = _safeCall(nextMethod, iter);
        } catch (e) {
          return promiseRejectedWith(e);
        }
        return transformPromiseWith(promiseResolvedWith(result), (step: any) => {
          if (step === null || typeof step !== "object") {
            throw new _TypeError("Iterator result must be an object.");
          }
          if (step.done) {
            defCtrlClose(ctrl);
            return undefined;
          }
          return transformPromiseWith(promiseResolvedWith(step.value), (val: any) => {
            defCtrlEnqueue(ctrl, val);
          });
        });
      },
      (reason: any) => {
        const ret = iter.return;
        if (ret === undefined || ret === null) return promiseResolvedWith(undefined);
        if (typeof ret !== "function") return promiseRejectedWith(new _TypeError("iterator.return is not a function."));
        return transformPromiseWith(promiseCall(ret, iter, [reason]), (res: any) => {
          if (res === null || typeof res !== "object") {
            throw new _TypeError("iterator.return result must be an object.");
          }
        });
      },
      0,
      () => 1
    );
    ctrl = _wmGet(_rsState, stream).controller;
    return stream;
  }, 1);

  // ---- WritableStream & WritableStreamDefaultWriter & WritableStreamDefaultController ----
  function isWritableStreamLocked(wsSt: any): boolean {
    return wsSt.writer !== undefined;
  }

  function wsCloseQueuedOrInFlight(wsSt: any): boolean {
    return wsSt.closeRequest !== undefined || wsSt.inFlightCloseRequest !== undefined;
  }

  function wsDealWithRejection(wsSt: any, error: any): void {
    if (wsSt.state === "writable") {
      wsStartErroring(wsSt, error);
    } else {
      wsFinishErroring(wsSt);
    }
  }

  function wsStartErroring(wsSt: any, reason: any): void {
    wsSt.state = "erroring";
    wsSt.storedError = reason;
    const wSt = wsSt.writer ? _wmGet(_wsWriterState, wsSt.writer) : undefined;
    if (wSt) wsWriterEnsureReadyPromiseRejected(wSt, reason);
    if (!wsSt.inFlightWriteRequest && !wsSt.inFlightCloseRequest && wsSt.controller.started) {
      wsFinishErroring(wsSt);
    }
  }

  function wsRejectCloseAndClosedPromiseIfNeeded(wsSt: any): void {
    if (wsSt.closeRequest) {
      wsSt.closeRequest.reject(wsSt.storedError);
      wsSt.closeRequest = undefined;
    }
    const wSt = wsSt.writer ? _wmGet(_wsWriterState, wsSt.writer) : undefined;
    if (wSt) {
      wSt.closedSettled = true;
      wSt.closedReject(wsSt.storedError);
      setPromiseIsHandledToTrue(wSt.closedPromise);
    }
  }

  function wsFinishErroring(wsSt: any): void {
    wsSt.state = "errored";
    wsSt.controller.errorSteps();
    const storedError = wsSt.storedError;
    while (listLen(wsSt.writeRequests) > 0) {
      listShift(wsSt.writeRequests).reject(storedError);
    }
    if (!wsSt.pendingAbortRequest) {
      wsRejectCloseAndClosedPromiseIfNeeded(wsSt);
      return;
    }
    const abortReq = wsSt.pendingAbortRequest;
    wsSt.pendingAbortRequest = undefined;
    if (abortReq.wasAlreadyErroring) {
      abortReq.reject(storedError);
      wsRejectCloseAndClosedPromiseIfNeeded(wsSt);
      return;
    }
    const p = wsSt.controller.abortSteps(abortReq.reason);
    uponPromise(
      p,
      () => {
        abortReq.resolve(undefined);
        wsRejectCloseAndClosedPromiseIfNeeded(wsSt);
      },
      (r: any) => {
        abortReq.reject(r);
        wsRejectCloseAndClosedPromiseIfNeeded(wsSt);
      }
    );
  }

  function wsFinishInFlightWrite(wsSt: any): void {
    wsSt.inFlightWriteRequest.resolve(undefined);
    wsSt.inFlightWriteRequest = undefined;
  }

  function wsFinishInFlightWriteWithError(wsSt: any, error: any): void {
    wsSt.inFlightWriteRequest.reject(error);
    wsSt.inFlightWriteRequest = undefined;
    wsDealWithRejection(wsSt, error);
  }

  function wsFinishInFlightClose(wsSt: any): void {
    wsSt.inFlightCloseRequest.resolve(undefined);
    wsSt.inFlightCloseRequest = undefined;
    if (wsSt.state === "erroring") {
      wsSt.storedError = undefined;
      if (wsSt.pendingAbortRequest) {
        wsSt.pendingAbortRequest.resolve(undefined);
        wsSt.pendingAbortRequest = undefined;
      }
    }
    wsSt.state = "closed";
    const wSt = wsSt.writer ? _wmGet(_wsWriterState, wsSt.writer) : undefined;
    if (wSt) {
      wSt.closedSettled = true;
      wSt.closedResolve(undefined);
    }
  }

  function wsFinishInFlightCloseWithError(wsSt: any, error: any): void {
    wsSt.inFlightCloseRequest.reject(error);
    wsSt.inFlightCloseRequest = undefined;
    if (wsSt.pendingAbortRequest) {
      wsSt.pendingAbortRequest.reject(error);
      wsSt.pendingAbortRequest = undefined;
    }
    wsDealWithRejection(wsSt, error);
  }

  function wsHasOperationMarkedInFlight(wsSt: any): boolean {
    return wsSt.inFlightWriteRequest !== undefined || wsSt.inFlightCloseRequest !== undefined;
  }

  function wsMarkFirstWriteRequestInFlight(wsSt: any): void {
    wsSt.inFlightWriteRequest = listShift(wsSt.writeRequests);
  }

  function wsMarkCloseRequestInFlight(wsSt: any): void {
    wsSt.inFlightCloseRequest = wsSt.closeRequest;
    wsSt.closeRequest = undefined;
  }

  function wsUpdateBackpressure(wsSt: any, backpressure: boolean): void {
    const wSt = wsSt.writer ? _wmGet(_wsWriterState, wsSt.writer) : undefined;
    if (wSt && backpressure !== wsSt.backpressure) {
      if (backpressure) {
        const d = newPromise();
        wSt.readyPromise = d.promise;
        wSt.readyResolve = d.resolve;
        wSt.readyReject = d.reject;
        wSt.readySettled = false;
      } else {
        wsWriterEnsureReadyPromiseFulfilled(wSt);
      }
    }
    wsSt.backpressure = backpressure;
  }

  function wsWriterEnsureReadyPromiseFulfilled(wSt: any): void {
    if (wSt.readySettled) return;
    wSt.readySettled = true;
    wSt.readyResolve(undefined);
  }

  function wsWriterEnsureReadyPromiseRejected(wSt: any, error: any): void {
    if (wSt.readySettled) {
      const d = newPromise();
      wSt.readyPromise = d.promise;
      wSt.readyResolve = d.resolve;
      wSt.readyReject = d.reject;
    }
    wSt.readySettled = true;
    wSt.readyReject(error);
    setPromiseIsHandledToTrue(wSt.readyPromise);
  }

  function wsCtrlClearAlgorithms(c: any): void {
    c.writeAlgorithm = undefined;
    c.closeAlgorithm = undefined;
    c.abortAlgorithm = undefined;
    c.strategySizeAlgorithm = undefined;
  }

  function wsCtrlGetDesiredSize(c: any): number {
    return c.strategyHWM - c.queueContainer.totalSize;
  }

  function wsCtrlGetBackpressure(c: any): boolean {
    return wsCtrlGetDesiredSize(c) <= 0;
  }

  function wsCtrlAdvanceQueueIfNeeded(c: any): void {
    const wsSt = c.streamState;
    if (!c.started || wsSt.inFlightWriteRequest) return;
    if (wsSt.state === "erroring") {
      wsFinishErroring(wsSt);
      return;
    }
    if (listLen(c.queueContainer.queue) === 0) return;
    const value = peekQueueValue(c.queueContainer);
    if (value === _closeSentinel) {
      wsMarkCloseRequestInFlight(wsSt);
      dequeueValue(c.queueContainer);
      const p = c.closeAlgorithm();
      wsCtrlClearAlgorithms(c);
      uponPromise(
        p,
        () => wsFinishInFlightClose(wsSt),
        (r: any) => wsFinishInFlightCloseWithError(wsSt, r)
      );
    } else {
      wsMarkFirstWriteRequestInFlight(wsSt);
      const p = c.writeAlgorithm(value);
      uponPromise(
        p,
        () => {
          wsFinishInFlightWrite(wsSt);
          const state = wsSt.state;
          dequeueValue(c.queueContainer);
          if (!wsCloseQueuedOrInFlight(wsSt) && state === "writable") {
            wsUpdateBackpressure(wsSt, wsCtrlGetBackpressure(c));
          }
          wsCtrlAdvanceQueueIfNeeded(c);
        },
        (r: any) => {
          if (wsSt.state === "writable") wsCtrlClearAlgorithms(c);
          wsFinishInFlightWriteWithError(wsSt, r);
        }
      );
    }
  }

  function wsCtrlError(c: any, e: any): void {
    const wsSt = c.streamState;
    if (wsSt.state !== "writable") return;
    wsCtrlClearAlgorithms(c);
    wsStartErroring(wsSt, e);
  }

  function wsAbort(wsSt: any, reason: any): any {
    if (wsSt.state === "closed" || wsSt.state === "errored") {
      return promiseResolvedWith(undefined);
    }
    _signalAbort(wsSt.controller.abortSignal, reason, true);
    if (wsSt.state === "closed" || wsSt.state === "errored") {
      return promiseResolvedWith(undefined);
    }
    if (wsSt.pendingAbortRequest) return wsSt.pendingAbortRequest.promise;
    let wasAlreadyErroring = false;
    if (wsSt.state === "erroring") {
      wasAlreadyErroring = true;
      reason = undefined;
    }
    const d = newPromise();
    wsSt.pendingAbortRequest = {
      promise: d.promise,
      resolve: d.resolve,
      reject: d.reject,
      reason,
      wasAlreadyErroring,
    };
    if (!wasAlreadyErroring) {
      wsStartErroring(wsSt, reason);
    }
    return d.promise;
  }

  function wsClose(wsSt: any): any {
    if (wsSt.state === "closed" || wsSt.state === "errored") {
      return promiseRejectedWith(new _TypeError("Stream is closed or errored."));
    }
    if (wsCloseQueuedOrInFlight(wsSt)) {
      return promiseRejectedWith(new _TypeError("Stream is already closing."));
    }
    const d = newPromise();
    wsSt.closeRequest = d;
    if (wsSt.backpressure && wsSt.state === "writable") {
      const wSt = wsSt.writer ? _wmGet(_wsWriterState, wsSt.writer) : undefined;
      if (wSt) wsWriterEnsureReadyPromiseFulfilled(wSt);
    }
    enqueueValueWithSize(wsSt.controller.queueContainer, _closeSentinel, 0);
    wsCtrlAdvanceQueueIfNeeded(wsSt.controller);
    return d.promise;
  }

  const _closeSentinel = _objectCreate(null);

  function setupWsCtrl(wsSt: any, startAlg: any, writeAlg: any, closeAlg: any, abortAlg: any, hwm: number, sizeAlg: any): void {
    const ctrlObj = new WritableStreamDefaultController(_tok);
    const abortCtrl = new _AbortController();
    const abortSignal = _safeCall(_acSignalGet, abortCtrl);
    const c: any = {
      obj: ctrlObj,
      streamState: wsSt,
      abortCtrl,
      abortSignal,
      queueContainer: queueWithSizesNew(),
      started: false,
      strategyHWM: hwm,
      strategySizeAlgorithm: sizeAlg,
      writeAlgorithm: writeAlg,
      closeAlgorithm: closeAlg,
      abortAlgorithm: abortAlg,
      abortSteps(reason: any): any {
        const res = c.abortAlgorithm ? c.abortAlgorithm(reason) : promiseResolvedWith(undefined);
        wsCtrlClearAlgorithms(c);
        return res;
      },
      errorSteps(): void {
        resetQueue(c.queueContainer);
      },
    };
    _wmSet(_wsCtrlState, ctrlObj, c);
    wsSt.controller = c;
    wsUpdateBackpressure(wsSt, wsCtrlGetBackpressure(c));
    const startPromise = promiseResolvedWith(startAlg());
    uponPromise(
      startPromise,
      () => {
        c.started = true;
        wsCtrlAdvanceQueueIfNeeded(c);
      },
      (r: any) => {
        c.started = true;
        wsDealWithRejection(wsSt, r);
      }
    );
  }

  function WritableStreamDefaultController(this: any): void {
    if (arguments.length === 1 && arguments[0] === _tok) return;
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(WritableStreamDefaultController, "WritableStreamDefaultController", _ObjectProto);
  _defineProperty(WritableStreamDefaultController, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(WritableStreamDefaultController.prototype, "signal", function (this: any): any {
    const c = _wmGet(_wsCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    return c.abortSignal;
  });
  _defineWebMethod(WritableStreamDefaultController.prototype, "error", function (this: any, e?: any): void {
    const c = _wmGet(_wsCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    if (c.streamState.state !== "writable") return;
    wsCtrlError(c, e);
  }, 0);

  function WritableStreamDefaultWriter(this: any, stream: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const wsSt = _wmGet(_wsState, stream);
    if (!wsSt) throw new _TypeError("stream must be a WritableStream.");
    if (isWritableStreamLocked(wsSt)) throw new _TypeError("WritableStream is locked.");
    const rd = newPromise();
    const cd = newPromise();
    const wSt: any = {
      stream,
      streamState: wsSt,
      readyPromise: rd.promise,
      readyResolve: rd.resolve,
      readyReject: rd.reject,
      readySettled: false,
      closedPromise: cd.promise,
      closedResolve: cd.resolve,
      closedReject: cd.reject,
      closedSettled: false,
    };
    if (wsSt.state === "writable") {
      if (!wsCloseQueuedOrInFlight(wsSt) && wsSt.backpressure) {
        // ready stays pending
      } else {
        wSt.readySettled = true;
        rd.resolve(undefined);
      }
    } else if (wsSt.state === "erroring") {
      wSt.readySettled = true;
      rd.reject(wsSt.storedError);
      setPromiseIsHandledToTrue(rd.promise);
    } else if (wsSt.state === "closed") {
      wSt.readySettled = true;
      wSt.closedSettled = true;
      rd.resolve(undefined);
      cd.resolve(undefined);
    } else {
      wSt.readySettled = true;
      wSt.closedSettled = true;
      rd.reject(wsSt.storedError);
      setPromiseIsHandledToTrue(rd.promise);
      cd.reject(wsSt.storedError);
      setPromiseIsHandledToTrue(cd.promise);
    }
    wsSt.writer = this;
    _wmSet(_wsWriterState, this, wSt);
  }
  _defineWebInterface(WritableStreamDefaultWriter, "WritableStreamDefaultWriter", _ObjectProto);
  _defineProperty(WritableStreamDefaultWriter, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(WritableStreamDefaultWriter.prototype, "closed", function (this: any): any {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    return wSt.closedPromise;
  });
  _defineWebGetter(WritableStreamDefaultWriter.prototype, "ready", function (this: any): any {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    return wSt.readyPromise;
  });
  _defineWebGetter(WritableStreamDefaultWriter.prototype, "desiredSize", function (this: any): number | null {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) throw new _TypeError("Illegal invocation");
    const wsSt = wSt.streamState;
    if (!wsSt) throw new _TypeError("Writer is released.");
    if (wsSt.state === "errored" || wsSt.state === "erroring") return null;
    if (wsSt.state === "closed") return 0;
    return wsCtrlGetDesiredSize(wsSt.controller);
  });
  _defineWebMethod(WritableStreamDefaultWriter.prototype, "abort", function (this: any, reason?: any): any {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (!wSt.streamState) return promiseRejectedWith(new _TypeError("Writer is released."));
    return wsAbort(wSt.streamState, reason);
  }, 0);
  _defineWebMethod(WritableStreamDefaultWriter.prototype, "close", function (this: any): any {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (!wSt.streamState) return promiseRejectedWith(new _TypeError("Writer is released."));
    if (wsCloseQueuedOrInFlight(wSt.streamState)) {
      return promiseRejectedWith(new _TypeError("Stream is already closing."));
    }
    return wsClose(wSt.streamState);
  }, 0);
  function wsWriterReleaseLock(wSt: any): void {
    const wsSt = wSt.streamState;
    if (!wsSt) return;
    const relErr = new _TypeError("Writer was released.");
    wsWriterEnsureReadyPromiseRejected(wSt, relErr);
    if (wSt.closedSettled) {
      // closedPromise already settled; replace with rejected
      const cd = newPromise();
      wSt.closedPromise = cd.promise;
      wSt.closedResolve = cd.resolve;
      wSt.closedReject = cd.reject;
    }
    wSt.closedSettled = true;
    wSt.closedReject(relErr);
    setPromiseIsHandledToTrue(wSt.closedPromise);
    wsSt.writer = undefined;
    wSt.stream = undefined;
    wSt.streamState = undefined;
  }

  function wsWriterWrite(wSt: any, chunk: any): any {
    const wsSt = wSt.streamState;
    if (!wsSt) return promiseRejectedWith(new _TypeError("Writer is released."));
    const c = wsSt.controller;
    let chunkSize: number;
    try {
      chunkSize = c.strategySizeAlgorithm ? c.strategySizeAlgorithm(chunk) : 1;
    } catch (e) {
      wsCtrlError(c, e);
      return promiseRejectedWith(e);
    }
    if (!wSt.streamState) {
      return promiseRejectedWith(new _TypeError("Writer was released."));
    }
    if (wsCloseQueuedOrInFlight(wsSt) || wsSt.state === "closed") {
      return promiseRejectedWith(new _TypeError("Cannot write to a closing or closed stream."));
    }
    if (wsSt.state === "errored" || wsSt.state === "erroring") {
      return promiseRejectedWith(wsSt.storedError);
    }
    const d = newPromise();
    try {
      enqueueValueWithSize(c.queueContainer, chunk, chunkSize);
    } catch (e) {
      wsCtrlError(c, e);
      return promiseRejectedWith(e);
    }
    listPush(wsSt.writeRequests, d);
    if (!wsCloseQueuedOrInFlight(wsSt) && wsSt.state === "writable") {
      wsUpdateBackpressure(wsSt, wsCtrlGetBackpressure(c));
    }
    wsCtrlAdvanceQueueIfNeeded(c);
    return d.promise;
  }

  _defineWebMethod(WritableStreamDefaultWriter.prototype, "releaseLock", function (this: any): void {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) throw new _TypeError("Illegal invocation");
    wsWriterReleaseLock(wSt);
  }, 0);
  _defineWebMethod(WritableStreamDefaultWriter.prototype, "write", function (this: any, chunk?: any): any {
    const wSt = _wmGet(_wsWriterState, this);
    if (!wSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    return wsWriterWrite(wSt, chunk);
  }, 0);

  function createWritableStream(startAlg: any, writeAlg: any, closeAlg: any, abortAlg: any, hwm: number = 1, sizeAlg: any = () => 1): any {
    const obj = new WritableStream(_tok);
    const wsSt: any = {
      obj,
      state: "writable",
      storedError: undefined,
      writer: undefined,
      controller: undefined,
      inFlightWriteRequest: undefined,
      closeRequest: undefined,
      inFlightCloseRequest: undefined,
      pendingAbortRequest: undefined,
      writeRequests: listNew(),
      backpressure: false,
    };
    _wmSet(_wsState, obj, wsSt);
    setupWsCtrl(wsSt, startAlg, writeAlg, closeAlg, abortAlg, hwm, sizeAlg);
    return obj;
  }

  function WritableStream(this: any, underlyingSink?: any, strategy?: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    const sink = underlyingSink === undefined ? _objectCreate(null) : checkDict(underlyingSink, "underlyingSink");
    if (sink.type !== undefined) throw new _RangeError("WritableStream type is not supported.");
    const qs = extractQueuingStrategy(strategy, 1);
    const wsSt: any = {
      obj: this,
      state: "writable",
      storedError: undefined,
      writer: undefined,
      controller: undefined,
      inFlightWriteRequest: undefined,
      closeRequest: undefined,
      inFlightCloseRequest: undefined,
      pendingAbortRequest: undefined,
      writeRequests: listNew(),
      backpressure: false,
    };
    _wmSet(_wsState, this, wsSt);
    const startAlg = () => invokeOrNoop(sink, "start", [wsSt.controller.obj]);
    const writeAlg = createAlgorithmFromUnderlyingMethod(sink, "write", 1, []);
    const closeAlg = createAlgorithmFromUnderlyingMethod(sink, "close", 0, []);
    const abortAlg = createAlgorithmFromUnderlyingMethod(sink, "abort", 0, []);
    setupWsCtrl(
      wsSt,
      startAlg,
      (chunk: any) => writeAlg(chunk, wsSt.controller.obj),
      closeAlg,
      abortAlg,
      qs.highWaterMark,
      qs.size
    );
  }
  _defineWebInterface(WritableStream, "WritableStream", _ObjectProto);
  _defineProperty(WritableStream, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(WritableStream.prototype, "locked", function (this: any): boolean {
    const wsSt = _wmGet(_wsState, this);
    if (!wsSt) throw new _TypeError("Illegal invocation");
    return isWritableStreamLocked(wsSt);
  });
  _defineWebMethod(WritableStream.prototype, "abort", function (this: any, reason?: any): any {
    const wsSt = _wmGet(_wsState, this);
    if (!wsSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (isWritableStreamLocked(wsSt)) return promiseRejectedWith(new _TypeError("Cannot abort a locked stream."));
    return wsAbort(wsSt, reason);
  }, 0);
  _defineWebMethod(WritableStream.prototype, "close", function (this: any): any {
    const wsSt = _wmGet(_wsState, this);
    if (!wsSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (isWritableStreamLocked(wsSt)) return promiseRejectedWith(new _TypeError("Cannot close a locked stream."));
    if (wsCloseQueuedOrInFlight(wsSt)) return promiseRejectedWith(new _TypeError("Stream is already closing."));
    return wsClose(wsSt);
  }, 0);
  _defineWebMethod(WritableStream.prototype, "getWriter", function (this: any): any {
    const wsSt = _wmGet(_wsState, this);
    if (!wsSt) throw new _TypeError("Illegal invocation");
    return new WritableStreamDefaultWriter(this);
  }, 0);

  // ---- pipeTo & pipeThrough ----
  function rsPipeTo(source: any, dest: any, preventClose: boolean, preventAbort: boolean, preventCancel: boolean, signal: any): any {
    const srcSt = _wmGet(_rsState, source);
    const dstSt = _wmGet(_wsState, dest);
    const reader = new ReadableStreamDefaultReader(source);
    const writer = new WritableStreamDefaultWriter(dest);
    const dr = _wmGet(_rsDefReaderState, reader);
    const wr = _wmGet(_wsWriterState, writer);
    const d = newPromise();
    let shuttingDown = false;
    let currentWrite = promiseResolvedWith(undefined);
    let abortStep: any = null;

    function finalize(isError: boolean, error?: any): void {
      if (abortStep && signal) _removeAbortStep(signal, abortStep);
      try {
        wsWriterReleaseLock(wr);
      } catch (_e) {}
      try {
        defaultReaderReleaseLock(dr);
      } catch (_e) {}
      if (isError) d.reject(error);
      else d.resolve(undefined);
    }

    function shutdownWithAction(action: () => any, originalIsError: boolean, originalError?: any): void {
      if (shuttingDown) return;
      shuttingDown = true;
      function doAction(): void {
        const p = promiseCall(action, undefined, []);
        uponPromise(
          p,
          () => finalize(originalIsError, originalError),
          (newErr: any) => finalize(true, newErr)
        );
      }
      if (dstSt.state === "writable" && !wsCloseQueuedOrInFlight(dstSt)) {
        uponPromise(currentWrite, doAction, doAction);
      } else {
        doAction();
      }
    }

    function shutdown(isError: boolean, error?: any): void {
      if (shuttingDown) return;
      shuttingDown = true;
      if (dstSt.state === "writable" && !wsCloseQueuedOrInFlight(dstSt)) {
        uponPromise(
          currentWrite,
          () => finalize(isError, error),
          () => finalize(isError, error)
        );
      } else {
        finalize(isError, error);
      }
    }

    if (signal) {
      abortStep = function (): void {
        const reason = signal.reason;
        const actions: any[] = [];
        if (!preventAbort) {
          actions[actions.length] = () => (dstSt.state === "writable" ? wsAbort(dstSt, reason) : promiseResolvedWith(undefined));
        }
        if (!preventCancel) {
          actions[actions.length] = () => (srcSt.state === "readable" ? rsCancel(srcSt, reason) : promiseResolvedWith(undefined));
        }
        shutdownWithAction(
          () => {
            if (actions.length === 0) return promiseResolvedWith(undefined);
            const allP = newPromise();
            let remaining = actions.length;
            let firstRejected = false;
            let firstErr: any;
            for (let i = 0; i < actions.length; i++) {
              const p = promiseCall(actions[i], undefined, []);
              uponPromise(
                p,
                () => {
                  remaining--;
                  if (remaining === 0) {
                    if (firstRejected) allP.reject(firstErr);
                    else allP.resolve(undefined);
                  }
                },
                (e: any) => {
                  if (!firstRejected) {
                    firstRejected = true;
                    firstErr = e;
                  }
                  remaining--;
                  if (remaining === 0) allP.reject(firstErr);
                }
              );
            }
            return allP.promise;
          },
          true,
          reason
        );
      };
      if (signal.aborted) {
        abortStep();
        return d.promise;
      }
      _addAbortStep(signal, abortStep);
    }

    function isOrBecomesErrored(closedPromise: any, st: any, action: (err: any) => void): void {
      if (st.state === "errored") action(st.storedError);
      else uponRejection(closedPromise, action);
    }

    function isOrBecomesClosed(closedPromise: any, st: any, action: () => void): void {
      if (st.state === "closed") action();
      else uponFulfillment(closedPromise, action);
    }

    isOrBecomesErrored(dr.closedPromise, srcSt, (err: any) => {
      if (!preventAbort) shutdownWithAction(() => wsAbort(dstSt, err), true, err);
      else shutdown(true, err);
    });
    isOrBecomesErrored(wr.closedPromise, dstSt, (err: any) => {
      if (!preventCancel) shutdownWithAction(() => rsCancel(srcSt, err), true, err);
      else shutdown(true, err);
    });
    isOrBecomesClosed(dr.closedPromise, srcSt, () => {
      if (!preventClose) {
        shutdownWithAction(() => {
          if (dstSt.state === "errored") return promiseRejectedWith(dstSt.storedError);
          if (dstSt.state === "erroring") return wr.closedPromise;
          if (dstSt.state === "closed" || wsCloseQueuedOrInFlight(dstSt)) return promiseResolvedWith(undefined);
          return wsClose(dstSt);
        }, false);
      } else {
        shutdown(false);
      }
    });
    if (wsCloseQueuedOrInFlight(dstSt) || dstSt.state === "closed") {
      const destClosed = new _TypeError("Destination stream closed.");
      if (!preventCancel && srcSt.state === "readable") {
        shutdownWithAction(() => rsCancel(srcSt, destClosed), true, destClosed);
      } else {
        shutdown(true, destClosed);
      }
    }

    function pipeStep(): void {
      if (shuttingDown) return;
      defaultReaderRead(dr, {
        chunkSteps(res: any): void {
          if (shuttingDown) return;
          const wDef = newPromise();
          currentWrite = wDef.promise;
          setPromiseIsHandledToTrue(wDef.promise);
          uponFulfillment(promiseResolvedWith(undefined), () => {
            const wp = wsWriterWrite(wr, res.value);
            uponPromise(wp, (v: any) => wDef.resolve(v), (e: any) => wDef.reject(e));
            pipeLoop();
          });
        },
        closeSteps(): void {},
        errorSteps(): void {},
      });
    }

    function pipeLoop(): void {
      if (shuttingDown) return;
      if (dstSt.state !== "writable" || dstSt.backpressure) {
        uponPromise(
          wr.readyPromise,
          () => {
            if (!shuttingDown) pipeStep();
          },
          () => {}
        );
      } else {
        pipeStep();
      }
    }
    if (srcSt.controller && !srcSt.controller.started && dstSt.state === "writable" && !dstSt.backpressure) {
      pipeLoop();
    } else {
      uponFulfillment(promiseResolvedWith(undefined), () => {
        if (!shuttingDown) pipeLoop();
      });
    }
    return d.promise;
  }

  _defineWebMethod(ReadableStream.prototype, "pipeTo", function (this: any, destination: any, options?: any): any {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) return promiseRejectedWith(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) return promiseRejectedWith(new _TypeError("1 argument required."));
    const dstSt = _wmGet(_wsState, destination);
    if (!dstSt) return promiseRejectedWith(new _TypeError("destination must be a WritableStream."));
    let preventClose = false;
    let preventAbort = false;
    let preventCancel = false;
    let signal: any;
    try {
      const opts = checkDict(options, "StreamPipeOptions");
      preventAbort = !!opts.preventAbort;
      preventCancel = !!opts.preventCancel;
      preventClose = !!opts.preventClose;
      if (opts.signal !== undefined) {
        if (!_isAbortSignal(opts.signal)) throw new _TypeError("signal must be an AbortSignal.");
        signal = opts.signal;
      }
    } catch (e) {
      return promiseRejectedWith(e);
    }
    if (isReadableStreamLocked(rsSt)) return promiseRejectedWith(new _TypeError("Source stream is locked."));
    if (isWritableStreamLocked(dstSt)) return promiseRejectedWith(new _TypeError("Destination stream is locked."));
    return rsPipeTo(this, destination, preventClose, preventAbort, preventCancel, signal);
  }, 1);

  _defineWebMethod(ReadableStream.prototype, "pipeThrough", function (this: any, transform: any, options?: any): any {
    const rsSt = _wmGet(_rsState, this);
    if (!rsSt) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const t = checkDict(transform, "ReadableWritablePair");
    const readable = t.readable;
    if (!_wmGet(_rsState, readable)) throw new _TypeError("transform.readable must be a ReadableStream.");
    const writable = t.writable;
    if (!_wmGet(_wsState, writable)) throw new _TypeError("transform.writable must be a WritableStream.");
    const opts = checkDict(options, "StreamPipeOptions");
    const preventAbort = !!opts.preventAbort;
    const preventCancel = !!opts.preventCancel;
    const preventClose = !!opts.preventClose;
    let signal: any;
    if (opts.signal !== undefined) {
      if (!_isAbortSignal(opts.signal)) throw new _TypeError("signal must be an AbortSignal.");
      signal = opts.signal;
    }
    if (isReadableStreamLocked(rsSt)) throw new _TypeError("Source stream is locked.");
    if (isWritableStreamLocked(_wmGet(_wsState, writable))) throw new _TypeError("Destination stream is locked.");
    // Stateless one-shot fast path for pristine static-body byte streams piped through
    // an unmodified CompressionStream/DecompressionStream (runs after all spec validation).
    if (!signal && !preventClose && !preventAbort && !preventCancel && typeof W.tryFastCompressPipe === "function") {
      const wsSt = _wmGet(_wsState, writable);
      const rOutSt = _wmGet(_rsState, readable);
      const bCtrl = _wmGet(_rsByteCtrlState, rsSt.controller.obj);
      if (
        bCtrl !== undefined &&
        rsSt.state === "readable" &&
        !rsSt.disturbed &&
        bCtrl.queueTotalSize === 0 &&
        !bCtrl.closeRequested &&
        wsSt.state === "writable" &&
        !wsCloseQueuedOrInFlight(wsSt) &&
        wsSt.writer === undefined &&
        rOutSt.state === "readable" &&
        !rOutSt.disturbed &&
        rOutSt.reader === undefined &&
        !rOutSt.controller.closeRequested &&
        _hasOwn(this, "__jamRawBody")
      ) {
        const rawDesc = _getOwnPropDesc(this, "__jamRawBody");
        if (rawDesc && rawDesc.writable === false && rawDesc.enumerable === false && _hasOwn(rawDesc, "value")) {
          const rawVal = rawDesc.value;
          let rawBytes: Uint8Array | null = null;
          if (typeof rawVal === "string") {
            rawBytes = _opsTextEncodeUtf16(rawVal);
          } else if (_isTypedArray(rawVal) && _typedArrayTag(rawVal) === "Uint8Array") {
            const rb = _taBuffer(rawVal);
            if (!_isSharedArrayBuffer(rb) && !(_isArrayBuffer(rb) && _isDetachedArrayBuffer(rb))) {
              rawBytes = new _Uint8Array(rb, _taByteOffset(rawVal), _taByteLength(rawVal));
            }
          }
          if (rawBytes !== null) {
            const fastRes = W.tryFastCompressPipe(transform, readable, writable, rawBytes);
            if (fastRes !== null) {
              rsSt.disturbed = true;
              byteCtrlClose(bCtrl);
              if (fastRes.status === "ok") {
                wsCtrlClearAlgorithms(wsSt.controller);
                wsSt.controller.started = true;
                wsSt.state = "closed";
                if (fastRes.out !== null) {
                  defCtrlEnqueue(rOutSt.controller, fastRes.out);
                }
                defCtrlClose(rOutSt.controller);
              } else {
                wsSt.controller.started = true;
                wsCtrlError(wsSt.controller, fastRes.error);
                defCtrlError(rOutSt.controller, fastRes.error);
              }
              return readable;
            }
          }
        }
      }
    }
    const p = rsPipeTo(this, writable, preventClose, preventAbort, preventCancel, signal);
    setPromiseIsHandledToTrue(p);
    return readable;
  }, 1);

  // ---- TransformStream & TransformStreamDefaultController ----
  function tsSetBackpressure(tsSt: any, backpressure: boolean): void {
    if (tsSt.backpressureChangePromise) tsSt.backpressureChangeResolve(undefined);
    const d = newPromise();
    tsSt.backpressureChangePromise = d.promise;
    tsSt.backpressureChangeResolve = d.resolve;
    tsSt.backpressure = backpressure;
  }

  function tsError(tsSt: any, e: any): void {
    defCtrlError(_wmGet(_rsState, tsSt.readable).controller, e);
    tsErrorWritableAndUnblockWrite(tsSt, e);
  }

  function tsErrorWritableAndUnblockWrite(tsSt: any, e: any): void {
    tsCtrlClearAlgorithms(tsSt.controller);
    wsCtrlError(_wmGet(_wsState, tsSt.writable).controller, e);
    if (tsSt.backpressure) tsSetBackpressure(tsSt, false);
  }

  function tsCtrlClearAlgorithms(c: any): void {
    c.transformAlgorithm = undefined;
    c.flushAlgorithm = undefined;
    c.cancelAlgorithm = undefined;
  }

  function tsCtrlEnqueue(c: any, chunk: any): void {
    const tsSt = c.streamState;
    const rCtrl = _wmGet(_rsState, tsSt.readable).controller;
    if (!defCtrlCanCloseOrEnqueue(rCtrl)) {
      throw new _TypeError("TransformStream readable side is not readable.");
    }
    try {
      defCtrlEnqueue(rCtrl, chunk);
    } catch (e) {
      const firstErr = rCtrl.streamState.state === "errored" ? rCtrl.streamState.storedError : e;
      tsErrorWritableAndUnblockWrite(tsSt, firstErr);
      throw firstErr;
    }
    const ds = defCtrlGetDesiredSize(rCtrl);
    const bp = ds !== null && ds <= 0;
    if (bp !== tsSt.backpressure) tsSetBackpressure(tsSt, bp);
  }

  function tsCtrlTerminate(c: any): void {
    const tsSt = c.streamState;
    defCtrlClose(_wmGet(_rsState, tsSt.readable).controller);
    const err = new _TypeError("TransformStream has been terminated.");
    tsErrorWritableAndUnblockWrite(tsSt, err);
  }

  function TransformStreamDefaultController(this: any): void {
    if (arguments.length === 1 && arguments[0] === _tok) return;
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(TransformStreamDefaultController, "TransformStreamDefaultController", _ObjectProto);
  _defineProperty(TransformStreamDefaultController, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(TransformStreamDefaultController.prototype, "desiredSize", function (this: any): number | null {
    const c = _wmGet(_tsCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    return defCtrlGetDesiredSize(_wmGet(_rsState, c.streamState.readable).controller);
  });
  _defineWebMethod(TransformStreamDefaultController.prototype, "enqueue", function (this: any, chunk?: any): void {
    const c = _wmGet(_tsCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    tsCtrlEnqueue(c, chunk);
  }, 0);
  _defineWebMethod(TransformStreamDefaultController.prototype, "error", function (this: any, reason?: any): void {
    const c = _wmGet(_tsCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    tsError(c.streamState, reason);
  }, 0);
  _defineWebMethod(TransformStreamDefaultController.prototype, "terminate", function (this: any): void {
    const c = _wmGet(_tsCtrlState, this);
    if (!c) throw new _TypeError("Illegal invocation");
    tsCtrlTerminate(c);
  }, 0);

  function TransformStream(this: any, transformer?: any, writableStrategy?: any, readableStrategy?: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    const tr = transformer === undefined ? _objectCreate(null) : checkDict(transformer, "transformer");
    if (tr.readableType !== undefined) throw new _RangeError("TransformStream readableType is not supported.");
    if (tr.writableType !== undefined) throw new _RangeError("TransformStream writableType is not supported.");
    const wqs = extractQueuingStrategy(writableStrategy, 1);
    const rqs = extractQueuingStrategy(readableStrategy, 0);
    const startDeferred = newPromise();
    const tsSt: any = {
      readable: undefined,
      writable: undefined,
      controller: undefined,
      backpressure: undefined,
      backpressureChangePromise: undefined,
      backpressureChangeResolve: undefined,
    };
    const ctrlObj = new TransformStreamDefaultController(_tok);
    const c: any = {
      obj: ctrlObj,
      streamState: tsSt,
      transformAlgorithm: undefined,
      flushAlgorithm: undefined,
      cancelAlgorithm: undefined,
      finishPromise: undefined,
    };
    _wmSet(_tsCtrlState, ctrlObj, c);
    tsSt.controller = c;

    const rs = createReadableStream(
      () => startDeferred.promise,
      () => {
        tsSetBackpressure(tsSt, false);
        return tsSt.backpressureChangePromise;
      },
      (reason: any) => {
        if (c.finishPromise !== undefined) return c.finishPromise;
        const fp = newPromise();
        c.finishPromise = fp.promise;
        const cancelPromise = c.cancelAlgorithm ? c.cancelAlgorithm(reason) : promiseResolvedWith(undefined);
        tsCtrlClearAlgorithms(c);
        uponPromise(
          cancelPromise,
          () => {
            const wsSt = _wmGet(_wsState, ws);
            if (wsSt.state === "errored") {
              fp.reject(wsSt.storedError);
            } else {
              tsErrorWritableAndUnblockWrite(tsSt, reason);
              fp.resolve(undefined);
            }
          },
          (r: any) => {
            tsError(tsSt, r);
            fp.reject(r);
          }
        );
        return c.finishPromise;
      },
      rqs.highWaterMark,
      rqs.size
    );
    const ws = createWritableStream(
      () => startDeferred.promise,
      (chunk: any) => {
        if (tsSt.backpressure) {
          return transformPromiseWith(tsSt.backpressureChangePromise, () => {
            const wsSt = _wmGet(_wsState, ws);
            if (wsSt.state === "erroring") throw wsSt.storedError;
            return c.transformAlgorithm(chunk);
          });
        }
        return c.transformAlgorithm(chunk);
      },
      () => {
        if (c.finishPromise !== undefined) return c.finishPromise;
        const fp = newPromise();
        c.finishPromise = fp.promise;
        const flushPromise = c.flushAlgorithm ? c.flushAlgorithm() : promiseResolvedWith(undefined);
        tsCtrlClearAlgorithms(c);
        uponPromise(
          flushPromise,
          () => {
            const rsSt = _wmGet(_rsState, rs);
            if (rsSt.state === "errored") {
              fp.reject(rsSt.storedError);
            } else {
              defCtrlClose(rsSt.controller);
              fp.resolve(undefined);
            }
          },
          (r: any) => {
            tsError(tsSt, r);
            fp.reject(r);
          }
        );
        return c.finishPromise;
      },
      (reason: any) => {
        if (c.finishPromise !== undefined) return c.finishPromise;
        const fp = newPromise();
        c.finishPromise = fp.promise;
        const abortPromise = c.cancelAlgorithm ? c.cancelAlgorithm(reason) : promiseResolvedWith(undefined);
        tsCtrlClearAlgorithms(c);
        uponPromise(
          abortPromise,
          () => {
            const rsSt = _wmGet(_rsState, rs);
            if (rsSt.state === "errored") {
              fp.reject(rsSt.storedError);
            } else {
              defCtrlError(rsSt.controller, reason);
              fp.resolve(undefined);
            }
          },
          (r: any) => {
            tsError(tsSt, r);
            fp.reject(r);
          }
        );
        return c.finishPromise;
      },
      wqs.highWaterMark,
      wqs.size
    );

    tsSt.readable = rs;
    tsSt.writable = ws;
    tsSetBackpressure(tsSt, true);
    _wmSet(_tsState, this, tsSt);

    const trMethod = tr.transform;
    if (trMethod === undefined) {
      c.transformAlgorithm = (chunk: any) => {
        try {
          tsCtrlEnqueue(c, chunk);
          return promiseResolvedWith(undefined);
        } catch (e) {
          return promiseRejectedWith(e);
        }
      };
    } else if (typeof trMethod !== "function") {
      throw new _TypeError("transformer.transform must be a function.");
    } else {
      c.transformAlgorithm = (chunk: any) =>
        transformPromiseWith(
          promiseCall(trMethod, tr, [chunk, ctrlObj]),
          undefined,
          (r: any) => {
            tsError(tsSt, r);
            throw r;
          }
        );
    }
    c.flushAlgorithm = createAlgorithmFromUnderlyingMethod(tr, "flush", 1, [ctrlObj]);
    c.cancelAlgorithm = createAlgorithmFromUnderlyingMethod(tr, "cancel", 0, []);

    const startResult = invokeOrNoop(tr, "start", [ctrlObj]);
    startDeferred.resolve(startResult);
  }
  _defineWebInterface(TransformStream, "TransformStream", _ObjectProto);
  _defineProperty(TransformStream, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebGetter(TransformStream.prototype, "readable", function (this: any): any {
    const st = _wmGet(_tsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.readable;
  });
  _defineWebGetter(TransformStream.prototype, "writable", function (this: any): any {
    const st = _wmGet(_tsState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.writable;
  });

  // Mark streams non-serializable for structuredClone without transfer (transferable tests).
  W.registerNonSerializable(function (v: any): boolean {
    return (
      _wmGet(_rsState, v) !== undefined ||
      _wmGet(_wsState, v) !== undefined ||
      _wmGet(_tsState, v) !== undefined ||
      _wmGet(_rsDefReaderState, v) !== undefined ||
      _wmGet(_rsByobReaderState, v) !== undefined ||
      _wmGet(_wsWriterState, v) !== undefined
    );
  });

  // ---- Transferable Streams (WHATWG Streams §4.5, §5.5, §6.4, §8.4) ----
  function packAndPostMessage(port: any, type: string, value: any): void {
    const msg: any = _objectCreate(null);
    msg.type = type;
    msg.value = value;
    _safeCall(_mpPostMessage, port, msg);
  }

  function packAndPostMessageHandlingError(port: any, type: string, value: any): void {
    try {
      packAndPostMessage(port, type, value);
    } catch (e) {
      try {
        packAndPostMessage(port, "error", e);
      } catch (e2) {
        try {
          packAndPostMessage(port, "error", e2);
        } catch (_e3) {}
      }
      throw e;
    }
  }

  function closePortAndClearHandlers(port: any): void {
    _safeCall(_mpClose, port);
    _safeCall(_mpSetOnMessage, port, null);
    _safeCall(_mpSetOnMessageError, port, null);
  }

  function setUpCrossRealmTransformReadable(port: any): any {
    let backpressureDeferred: any = undefined;

    function resolveBackpressureIfPending(): void {
      if (backpressureDeferred !== undefined) {
        const bp = backpressureDeferred;
        backpressureDeferred = undefined;
        bp.resolve(undefined);
      }
    }

    const startAlg = (): any => undefined;
    const pullAlg = (): any => {
      backpressureDeferred = newPromise();
      packAndPostMessage(port, "pull", undefined);
      return backpressureDeferred.promise;
    };
    const cancelAlg = (reason: any): any => {
      resolveBackpressureIfPending();
      try {
        packAndPostMessageHandlingError(port, "error", reason);
      } catch (e) {
        closePortAndClearHandlers(port);
        return promiseRejectedWith(e);
      }
      closePortAndClearHandlers(port);
      return promiseResolvedWith(undefined);
    };

    const streamObj = createReadableStream(startAlg, pullAlg, cancelAlg, 0, () => 1);
    const ctrl = _wmGet(_rsState, streamObj).controller;

    _safeCall(_mpSetOnMessage, port, function (ev: any): void {
      const data = _safeCall(_meDataGet, ev);
      const type = data.type;
      const value = data.value;
      if (type === "chunk") {
        resolveBackpressureIfPending();
        defCtrlEnqueue(ctrl, value);
      } else if (type === "close") {
        resolveBackpressureIfPending();
        defCtrlClose(ctrl);
        closePortAndClearHandlers(port);
      } else if (type === "error") {
        resolveBackpressureIfPending();
        defCtrlError(ctrl, value);
        closePortAndClearHandlers(port);
      }
    });

    _safeCall(_mpSetOnMessageError, port, function (): void {
      const error = new _DOMException("Failed to deserialize message.", "DataCloneError");
      try {
        packAndPostMessage(port, "error", error);
      } catch (_e) {}
      resolveBackpressureIfPending();
      defCtrlError(ctrl, error);
      closePortAndClearHandlers(port);
    });

    _safeCall(_mpStart, port);
    return streamObj;
  }

  function setUpCrossRealmTransformWritable(port: any): any {
    let backpressureDeferred = newPromise();
    let errored = false;
    let errorValue: any = undefined;
    let wsSt: any = undefined;
    let wsCtrl: any = undefined;
    let abortStep: any = null;

    function cleanup(): void {
      if (abortStep !== null && wsCtrl !== undefined) {
        _removeAbortStep(wsCtrl.abortSignal, abortStep);
        abortStep = null;
      }
      closePortAndClearHandlers(port);
    }

    const startAlg = (): any => undefined;
    const writeAlg = (chunk: any): any =>
      transformPromiseWith(backpressureDeferred.promise, () => {
        if (errored) throw errorValue;
        if (wsSt.state !== "writable") throw wsSt.storedError;
        backpressureDeferred = newPromise();
        try {
          packAndPostMessageHandlingError(port, "chunk", chunk);
        } catch (e) {
          cleanup();
          throw e;
        }
      });
    const closeAlg = (): any => {
      packAndPostMessage(port, "close", undefined);
      cleanup();
      return promiseResolvedWith(undefined);
    };
    const abortAlg = (reason: any): any => {
      try {
        packAndPostMessageHandlingError(port, "error", reason);
      } catch (e) {
        cleanup();
        return promiseRejectedWith(e);
      }
      cleanup();
      return promiseResolvedWith(undefined);
    };

    const streamObj = createWritableStream(startAlg, writeAlg, closeAlg, abortAlg, 1, () => 1);
    wsSt = _wmGet(_wsState, streamObj);
    wsCtrl = wsSt.controller;

    abortStep = function (): void {
      backpressureDeferred.resolve(undefined);
    };
    _addAbortStep(wsCtrl.abortSignal, abortStep);

    _safeCall(_mpSetOnMessage, port, function (ev: any): void {
      const data = _safeCall(_meDataGet, ev);
      const type = data.type;
      const value = data.value;
      if (type === "pull") {
        if (!errored) {
          backpressureDeferred.resolve(undefined);
        }
      } else if (type === "error") {
        errored = true;
        errorValue = value;
        wsCtrlError(wsCtrl, value);
        backpressureDeferred.resolve(undefined);
        cleanup();
      }
    });

    _safeCall(_mpSetOnMessageError, port, function (): void {
      const error = new _DOMException("Failed to deserialize message.", "DataCloneError");
      try {
        packAndPostMessage(port, "error", error);
      } catch (_e) {}
      errored = true;
      errorValue = error;
      wsCtrlError(wsCtrl, error);
      backpressureDeferred.resolve(undefined);
      cleanup();
    });

    _safeCall(_mpStart, port);
    return streamObj;
  }

  function transferReadableStream(rs: any): any {
    const ch = new _MessageChannel();
    const port1 = _safeCall(_mcPort1, ch);
    const port2 = _safeCall(_mcPort2, ch);
    const writable = setUpCrossRealmTransformWritable(port1);
    const readable = setUpCrossRealmTransformReadable(port2);
    const p = rsPipeTo(rs, writable, false, false, false, undefined);
    setPromiseIsHandledToTrue(p);
    return readable;
  }

  function transferWritableStream(ws: any): any {
    const ch = new _MessageChannel();
    const port1 = _safeCall(_mcPort1, ch);
    const port2 = _safeCall(_mcPort2, ch);
    const readable = setUpCrossRealmTransformReadable(port1);
    const writable = setUpCrossRealmTransformWritable(port2);
    const p = rsPipeTo(readable, ws, false, false, false, undefined);
    setPromiseIsHandledToTrue(p);
    return writable;
  }

  function createTransferredTransformStream(readable: any, writable: any): any {
    const obj = new TransformStream(_tok);
    const tsSt: any = {
      readable,
      writable,
      controller: undefined,
      backpressure: undefined,
      backpressureChangePromise: undefined,
      backpressureChangeResolve: undefined,
    };
    _wmSet(_tsState, obj, tsSt);
    return obj;
  }

  function transferTransformStream(ts: any): any {
    const st = _wmGet(_tsState, ts);
    const newReadable = transferReadableStream(st.readable);
    const newWritable = transferWritableStream(st.writable);
    return createTransferredTransformStream(newReadable, newWritable);
  }

  const _rsTransferHandler: any = _objectCreate(null);
  _rsTransferHandler.test = (v: any): boolean => _wmGet(_rsState, v) !== undefined;
  _rsTransferHandler.isDetached = (rs: any): boolean => {
    const st = _wmGet(_rsState, rs);
    return st === undefined || isReadableStreamLocked(st);
  };
  _rsTransferHandler.transfer = transferReadableStream;
  _registerTransferHandler(_rsTransferHandler);

  const _wsTransferHandler: any = _objectCreate(null);
  _wsTransferHandler.test = (v: any): boolean => _wmGet(_wsState, v) !== undefined;
  _wsTransferHandler.isDetached = (ws: any): boolean => {
    const st = _wmGet(_wsState, ws);
    return st === undefined || isWritableStreamLocked(st);
  };
  _wsTransferHandler.transfer = transferWritableStream;
  _registerTransferHandler(_wsTransferHandler);

  const _tsTransferHandler: any = _objectCreate(null);
  _tsTransferHandler.test = (v: any): boolean => _wmGet(_tsState, v) !== undefined;
  _tsTransferHandler.isDetached = (ts: any): boolean => {
    const st = _wmGet(_tsState, ts);
    if (st === undefined) return true;
    const rSt = _wmGet(_rsState, st.readable);
    const wSt = _wmGet(_wsState, st.writable);
    return (
      rSt === undefined ||
      wSt === undefined ||
      isReadableStreamLocked(rSt) ||
      isWritableStreamLocked(wSt)
    );
  };
  _tsTransferHandler.checkConflict = (ts: any, transferSet: any): boolean => {
    const st = _wmGet(_tsState, ts);
    if (st === undefined) return false;
    return _setHas(transferSet, st.readable) || _setHas(transferSet, st.writable);
  };
  _tsTransferHandler.transfer = transferTransformStream;
  _registerTransferHandler(_tsTransferHandler);

  // ---- Response(ReadableStream) bridge via `__jamStreamPull` -> Blood ByteStreamStore ----
  function attachResponseStreamPull(rs: any): void {
    const rsSt = _wmGet(_rsState, rs);
    if (!rsSt) return;
    let reader: any = null;
    const pullFn = function (enqueue: any, close: any, error: any): void {
      if (!reader) {
        try {
          reader = new ReadableStreamDefaultReader(rs);
        } catch (e) {
          if (typeof error === "function") error(e);
          return;
        }
      }
      const dr = _wmGet(_rsDefReaderState, reader);
      function step(): void {
        defaultReaderRead(dr, {
          chunkSteps(res: any): void {
            const chunk = res.value;
            try {
              if (_isTypedArray(chunk)) {
                enqueue(new _Uint8Array(_taBuffer(chunk), _taByteOffset(chunk), _taByteLength(chunk)));
              } else if (_isArrayBuffer(chunk)) {
                enqueue(new _Uint8Array(chunk));
              } else if (_isDataView(chunk)) {
                enqueue(new _Uint8Array(_dvBuffer(chunk), _dvByteOffset(chunk), _dvByteLength(chunk)));
              } else if (typeof chunk === "string") {
                enqueue(ops.textEncodeUtf16(chunk));
              } else {
                enqueue(ops.textEncodeUtf16(_String(chunk)));
              }
            } catch (e) {
              if (typeof error === "function") error(e);
            }
          },
          closeSteps(): void {
            if (typeof close === "function") close();
          },
          errorSteps(e: any): void {
            if (typeof error === "function") error(e);
          },
        });
      }
      step();
    };
    _defineProperty(rs, "__jamStreamPull", {
      value: pullFn,
      writable: false,
      enumerable: false,
      configurable: true,
    });
  }

  // Publish on private `ops._` for Encoding Streams / Fetch / Response.
  W.ReadableStream = ReadableStream;
  W.WritableStream = WritableStream;
  W.TransformStream = TransformStream;
  W.ReadableStreamDefaultReader = ReadableStreamDefaultReader;
  W.ReadableStreamBYOBReader = ReadableStreamBYOBReader;
  W.ByteLengthQueuingStrategy = ByteLengthQueuingStrategy;
  W.CountQueuingStrategy = CountQueuingStrategy;
  W.isReadableStream = (v: any): boolean => _wmGet(_rsState, v) !== undefined;
  W.isReadableStreamDisturbed = (v: any): boolean => {
    const s = _wmGet(_rsState, v);
    return s ? !!s.disturbed : false;
  };
  W.isReadableStreamLocked = (v: any): boolean => {
    const s = _wmGet(_rsState, v);
    return s ? s.reader !== undefined : false;
  };
  W.teeReadableStream = (v: any, cloneForBranch2: boolean): any[] => {
    const s = _wmGet(_rsState, v);
    if (!s) throw new _TypeError("Expected a ReadableStream.");
    if (_wmGet(_rsByteCtrlState, s.controller.obj)) return rsByteTee(s);
    return rsDefaultTee(s, cloneForBranch2);
  };
  W.isWritableStream = (v: any): boolean => _wmGet(_wsState, v) !== undefined;
  W.isTransformStream = (v: any): boolean => _wmGet(_tsState, v) !== undefined;
  W.attachResponseStreamPull = attachResponseStreamPull;

  void _promiseResolveStatic;
  void _promiseRejectStatic;
  void _mathMax;
  void setObjectReadOnly;
  void wsHasOperationMarkedInFlight;
});
