// HTML Timers, `queueMicrotask`, and `performance.now()`.
// Pure precompiled TypeScript built on captured primordials (`ops._`) and flat timer/clock ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _Number = W.Number;
  const _isFinite = _Number.isFinite;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _setProtoOf = W.setProtoOf;
  const _defineProperty = W.defineProperty;
  const _reflectApply = W.reflectApply;
  const _reflectConstruct = W.reflectConstruct;
  const _safeCall = W.call;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _defineGlobalMethod = W.defineGlobalMethod;
  const _defineWorkerGlobalMethod = W.defineWorkerGlobalMethod;
  const _defineReplaceableGlobal = W.defineReplaceableGlobal;
  const _defineWorkerGlobalReplaceable = W.defineWorkerGlobalReplaceable;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;
  const _reportException = W.reportException;
  const _EventTarget = W.EventTarget;

  const _opsClockWallMs = ops.clockWallMs;
  const _opsClockMonoNs = ops.clockMonoNs;
  const _opsClockEpoch = ops.clockEpoch;
  const _opsClockOriginWallMs = ops.clockOriginWallMs;
  const _opsClockOriginMonoNs = ops.clockOriginMonoNs;
  const _opsSetTimer = ops.setTimer;
  const _opsClearTimer = ops.clearTimer;
  const _opsQueueMicrotask = ops.queueMicrotask;

  let _clockEpoch = _opsClockEpoch();
  let _originSynced = false;
  let _bootMonoNs = _opsClockMonoNs();
  let _timeOrigin = _opsClockWallMs();

  function toWebIDLLong(v: any): number {
    if (typeof v === "bigint") {
      throw new _TypeError("Cannot convert a BigInt value to a number");
    }
    const n = _Number(v);
    if (!_isFinite(n) || n === 0) return 0;
    return n | 0;
  }

  function armTimer(argsObj: IArguments, isInterval: boolean): number {
    const argc = argsObj.length;
    if (argc < 1) {
      throw new _TypeError(
        (isInterval ? "setInterval" : "setTimeout") + " requires at least 1 argument"
      );
    }
    // Convert non-function handler to string BEFORE converting timeout or arming
    // so side-effecting toString() calls (evil-spec-example.any.js) schedule earlier.
    const rawHandler = argsObj[0];
    const handler = typeof rawHandler === "function" ? rawHandler : _toWebIDLString(rawHandler);
    const rawDelay = argc > 1 && argsObj[1] !== undefined ? toWebIDLLong(argsObj[1]) : 0;
    const delayMs = rawDelay < 0 ? 0 : rawDelay;

    const args = _arrNew();
    const total = argc > 2 ? argc + 1 : 3;
    args.length = total;
    _arrSet(args, 0, handler);
    _arrSet(args, 1, delayMs);
    _arrSet(args, 2, isInterval);
    for (let i = 2; i < argc; i++) {
      _arrSet(args, i + 1, argsObj[i]);
    }
    return _reflectApply(_opsSetTimer, null, args);
  }

  function setTimeout(cb: any): number {
    void cb;
    return armTimer(arguments, false);
  }

  function setInterval(cb: any): number {
    void cb;
    return armTimer(arguments, true);
  }

  function clearTimeout(): void {
    const num = arguments.length > 0 && arguments[0] !== undefined ? toWebIDLLong(arguments[0]) : 0;
    if (num > 0) _opsClearTimer(num >>> 0);
  }

  function clearInterval(): void {
    const num = arguments.length > 0 && arguments[0] !== undefined ? toWebIDLLong(arguments[0]) : 0;
    if (num > 0) _opsClearTimer(num >>> 0);
  }

  function queueMicrotask(callback: any): void {
    if (arguments.length < 1 || typeof callback !== "function") {
      throw new _TypeError("Failed to execute 'queueMicrotask': parameter 1 is not of type 'Function'.");
    }
    _opsQueueMicrotask(function (): void {
      try {
        _safeCall(callback, undefined);
      } catch (err) {
        _reportException(err);
      }
    });
  }

  const _defGlobalMethod = _defineWorkerGlobalMethod || _defineGlobalMethod;
  _defGlobalMethod("setTimeout", setTimeout, 1);
  _defGlobalMethod("setInterval", setInterval, 1);
  _defGlobalMethod("clearTimeout", clearTimeout, 0);
  _defGlobalMethod("clearInterval", clearInterval, 0);
  _defGlobalMethod("queueMicrotask", queueMicrotask, 1);

  // ---- Performance (W3C High Resolution Time) ----
  const _perfState = new _WeakMap();
  const _perfTok = W.objectCreate(null);
  let _lastNow = 0.1;

  function Performance(this: any): void {
    if (arguments.length === 1 && arguments[0] === _perfTok) return;
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(Performance, "Performance", _EventTarget ? _EventTarget.prototype : _ObjectProto);
  if (_EventTarget) _setProtoOf(Performance, _EventTarget);
  _defineProperty(Performance, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  function syncClockOrigin(): void {
    if (_originSynced) return;
    const ep = _opsClockEpoch();
    if (ep !== _clockEpoch) {
      _originSynced = true;
      _clockEpoch = ep;
      _bootMonoNs = _opsClockOriginMonoNs();
      _timeOrigin = _opsClockOriginWallMs();
      _lastNow = 0.1;
    }
  }

  function perfNow(): number {
    syncClockOrigin();
    const delta = _opsClockMonoNs() - _bootMonoNs;
    const ms = delta > 0 ? delta / 1000000 : 0.1;
    if (ms >= _lastNow) _lastNow = ms;
    return _lastNow;
  }

  _defineWebGetter(Performance.prototype, "timeOrigin", function (this: any): number {
    if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
    syncClockOrigin();
    return _timeOrigin;
  });
  _defineWebMethod(Performance.prototype, "now", function (this: any): number {
    if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
    return perfNow();
  }, 0);
  _defineWebMethod(Performance.prototype, "toJSON", function (this: any): any {
    if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
    syncClockOrigin();
    return { timeOrigin: _timeOrigin };
  }, 0);

  const perfObj = _EventTarget
    ? _reflectConstruct(_EventTarget, [], Performance)
    : new Performance(_perfTok);
  _wmSet(_perfState, perfObj, true);
  // Remove QuickJS-NG's built-in own `globalThis.performance` object so the WebIDL
  // [Replaceable] getter on WorkerGlobalScope.prototype is inherited cleanly.
  delete _g.performance;
  if (_defineWorkerGlobalReplaceable) {
    _defineWorkerGlobalReplaceable("performance", function (): any {
      return perfObj;
    });
  } else {
    _defineReplaceableGlobal("performance", function (): any {
      return perfObj;
    });
  }

  // Publish Performance internals on private `ops._` for web/performance.ts.
  W.Performance = Performance;
  W.perfState = _perfState;
  W.perfObj = perfObj;
  W.perfNow = perfNow;
});
