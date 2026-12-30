// HTML Timers, `queueMicrotask`, and `performance.now()`.
// Pure precompiled TypeScript built on captured primordials (`ops._`) and flat timer/clock ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _TypeError = W.TypeError;
  const _Number = W.Number;
  const _isFinite = _Number.isFinite;
  const _reflectApply = W.reflectApply;
  const _fnCall = W.fnCall;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _setFnMeta = W.setFnMeta;
  const _defineGlobal = W.defineGlobal;
  const _toWebIDLString = W.toWebIDLString;
  const _reportException = W.reportException;

  const _opsClockWallMs = ops.clockWallMs;
  const _opsClockMonoNs = ops.clockMonoNs;
  const _opsSetTimer = ops.setTimer;
  const _opsClearTimer = ops.clearTimer;
  const _opsQueueMicrotask = ops.queueMicrotask;

  const _bootMonoNs = _opsClockMonoNs();
  const _timeOrigin = _opsClockWallMs();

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
  _setFnMeta(setTimeout, "setTimeout", 1);

  function setInterval(cb: any): number {
    void cb;
    return armTimer(arguments, true);
  }
  _setFnMeta(setInterval, "setInterval", 1);

  function clearTimeout(): void {
    const num = arguments.length > 0 && arguments[0] !== undefined ? toWebIDLLong(arguments[0]) : 0;
    if (num > 0) _opsClearTimer(num >>> 0);
  }
  _setFnMeta(clearTimeout, "clearTimeout", 0);

  function clearInterval(): void {
    const num = arguments.length > 0 && arguments[0] !== undefined ? toWebIDLLong(arguments[0]) : 0;
    if (num > 0) _opsClearTimer(num >>> 0);
  }
  _setFnMeta(clearInterval, "clearInterval", 0);

  function queueMicrotask(callback: any): void {
    if (arguments.length < 1 || typeof callback !== "function") {
      throw new _TypeError("Failed to execute 'queueMicrotask': parameter 1 is not of type 'Function'.");
    }
    _opsQueueMicrotask(function (): void {
      try {
        _fnCall.call(callback, undefined);
      } catch (err) {
        _reportException(err);
      }
    });
  }
  _setFnMeta(queueMicrotask, "queueMicrotask", 1);

  _defineGlobal("setTimeout", setTimeout);
  _defineGlobal("setInterval", setInterval);
  _defineGlobal("clearTimeout", clearTimeout);
  _defineGlobal("clearInterval", clearInterval);
  _defineGlobal("queueMicrotask", queueMicrotask);

  // ---- performance ----
  const perfObj = {
    timeOrigin: _timeOrigin,
    now(): number {
      const delta = _opsClockMonoNs() - _bootMonoNs;
      return delta > 0 ? delta / 1000000 : 0;
    },
  };
  _defineGlobal("performance", perfObj);
});
