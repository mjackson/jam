// WHATWG Console Standard (`console` namespace object).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and `ops.pushLog`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _Error = W.Error;
  const _String = W.String;
  const _Number = W.Number;
  const _parseInt = parseInt;
  const _parseFloat = parseFloat;
  const _Map = W.Map;
  const _mapGet = W.mapGet;
  const _mapSet = W.mapSet;
  const _mapHas = W.mapHas;
  const _mapDelete = W.mapDelete;
  const _defineProperty = W.defineProperty;
  const _objectCreate = W.objectCreate;
  const _objToString = W.uncurry(Object.prototype.toString);
  const _symToString = W.uncurry(Symbol.prototype.toString);
  const _symToStringTag = W.symToStringTag;
  const _stringifyJSON = W.stringifyJSON;
  const _arrJoin = W.arrJoin;
  const _arrSet = W.arrSet;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strSlice = W.strSlice;
  const _defineGlobal = W.defineGlobal;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;

  const _opsPushLog = ops.pushLog;
  const _opsClockMonoNs = ops.clockMonoNs;

  const _counts = new _Map();
  const _timers = new _Map();
  let _groupDepth = 0;

  function formatValue(v: any): string {
    const t = typeof v;
    if (t === "string") return v;
    if (t === "undefined") return "undefined";
    if (v === null) return "null";
    if (t === "boolean" || t === "number") return _String(v);
    if (t === "bigint") return _String(v) + "n";
    if (t === "symbol") {
      try {
        return _symToString(v);
      } catch (_e) {
        return "Symbol()";
      }
    }
    if (t === "function") {
      try {
        const name = v.name;
        return name ? "[Function: " + _String(name) + "]" : "[Function]";
      } catch (_e) {
        return "[Function]";
      }
    }
    try {
      if (v instanceof _Error) {
        const n = v.name === undefined ? "Error" : _String(v.name);
        const m = v.message === undefined ? "" : _String(v.message);
        return m ? n + ": " + m : n;
      }
    } catch (_e) {
      // Fall through to generic formatting.
    }
    try {
      const j = _stringifyJSON(v);
      if (j !== undefined) return j;
    } catch (_e) {
      // Circular or non-JSON-serializable object.
    }
    try {
      return _objToString(v);
    } catch (_e) {
      return "[Object]";
    }
  }

  function formatArgs(argsObj: IArguments, startIdx: number): string {
    const argc = argsObj.length;
    if (startIdx >= argc) return "";
    const first = argsObj[startIdx];
    const parts: string[] = [];
    let pLen = 0;
    if (typeof first === "string" && startIdx + 1 < argc) {
      const s = first;
      const n = s.length;
      let out = "";
      let idx = startIdx + 1;
      let i = 0;
      while (i < n) {
        if (_strCharCodeAt(s, i) === 37 && i + 1 < n && idx < argc) {
          const spec = _strCharCodeAt(s, i + 1);
          if (spec === 37) {
            out += "%";
            i += 2;
            continue;
          }
          if (spec === 115) { // %s
            const a = argsObj[idx++];
            out += typeof a === "symbol" ? formatValue(a) : _String(a);
            i += 2;
            continue;
          }
          if (spec === 100 || spec === 105) { // %d, %i
            const a = argsObj[idx++];
            out += typeof a === "symbol" ? "NaN" : _String(_parseInt(_String(a), 10));
            i += 2;
            continue;
          }
          if (spec === 102) { // %f
            const a = argsObj[idx++];
            out += typeof a === "symbol" ? "NaN" : _String(_parseFloat(_String(a)));
            i += 2;
            continue;
          }
          if (spec === 111 || spec === 79) { // %o, %O
            out += formatValue(argsObj[idx++]);
            i += 2;
            continue;
          }
        }
        out += _strSlice(s, i, i + 1);
        i++;
      }
      _arrSet(parts, pLen++, out);
      while (idx < argc) {
        _arrSet(parts, pLen++, formatValue(argsObj[idx++]));
      }
      return _arrJoin(parts, " ");
    }
    for (let i = startIdx; i < argc; i++) {
      _arrSet(parts, pLen++, formatValue(argsObj[i]));
    }
    return _arrJoin(parts, " ");
  }

  function emit(level: number, msg: string): void {
    if (_groupDepth > 0) {
      let pad = "";
      for (let i = 0; i < _groupDepth; i++) pad += "  ";
      _opsPushLog(level, pad + msg);
    } else {
      _opsPushLog(level, msg);
    }
  }

  function convertLabel(argsObj: IArguments): string {
    if (argsObj.length < 1 || argsObj[0] === undefined) return "default";
    return _toWebIDLString(argsObj[0]);
  }

  // Namespace object requirements (WebIDL #es-namespaces):
  // [[Prototype]] is an empty object whose [[Prototype]] is %ObjectPrototype%.
  const consoleProto = _objectCreate(_ObjectProto);
  const consoleObj: any = _objectCreate(consoleProto);
  _defineProperty(consoleObj, _symToStringTag, {
    value: "console",
    writable: false,
    enumerable: false,
    configurable: true,
  });

  // Logging
  _defineWebMethod(consoleObj, "log", function (): void {
    emit(0, formatArgs(arguments, 0));
  }, 0);
  _defineWebMethod(consoleObj, "info", function (): void {
    emit(1, formatArgs(arguments, 0));
  }, 0);
  _defineWebMethod(consoleObj, "warn", function (): void {
    emit(2, formatArgs(arguments, 0));
  }, 0);
  _defineWebMethod(consoleObj, "error", function (): void {
    emit(3, formatArgs(arguments, 0));
  }, 0);
  _defineWebMethod(consoleObj, "debug", function (): void {
    emit(4, formatArgs(arguments, 0));
  }, 0);
  _defineWebMethod(consoleObj, "assert", function (): void {
    if (arguments.length > 0 && arguments[0]) return;
    if (arguments.length <= 1) {
      emit(3, "Assertion failed");
    } else {
      emit(3, "Assertion failed: " + formatArgs(arguments, 1));
    }
  }, 0);
  _defineWebMethod(consoleObj, "clear", function (): void {
    // No-op in headless worker runtime.
  }, 0);
  _defineWebMethod(consoleObj, "trace", function (): void {
    const label = arguments.length > 0 ? "Trace: " + formatArgs(arguments, 0) : "Trace";
    let stack = "";
    try {
      const s = new _Error().stack;
      if (typeof s === "string") stack = "\n" + s;
    } catch (_e) {
      // Ignore.
    }
    emit(0, label + stack);
  }, 0);
  _defineWebMethod(consoleObj, "dir", function (): void {
    emit(0, arguments.length > 0 ? formatValue(arguments[0]) : "undefined");
  }, 0);
  _defineWebMethod(consoleObj, "dirxml", function (): void {
    emit(0, formatArgs(arguments, 0));
  }, 0);
  _defineWebMethod(consoleObj, "table", function (): void {
    emit(0, arguments.length > 0 ? formatValue(arguments[0]) : "undefined");
  }, 0);

  // Counting
  _defineWebMethod(consoleObj, "count", function (): void {
    const label = convertLabel(arguments);
    const prev = _mapHas(_counts, label) ? _mapGet(_counts, label) : 0;
    const next = prev + 1;
    _mapSet(_counts, label, next);
    emit(0, label + ": " + _String(next));
  }, 0);
  _defineWebMethod(consoleObj, "countReset", function (): void {
    const label = convertLabel(arguments);
    if (_mapHas(_counts, label)) {
      _mapDelete(_counts, label);
    } else {
      emit(2, "Count for '" + label + "' does not exist");
    }
  }, 0);

  // Grouping
  _defineWebMethod(consoleObj, "group", function (): void {
    if (arguments.length > 0) emit(0, formatArgs(arguments, 0));
    _groupDepth++;
  }, 0);
  _defineWebMethod(consoleObj, "groupCollapsed", function (): void {
    if (arguments.length > 0) emit(0, formatArgs(arguments, 0));
    _groupDepth++;
  }, 0);
  _defineWebMethod(consoleObj, "groupEnd", function (): void {
    if (_groupDepth > 0) _groupDepth--;
  }, 0);

  // Timing
  _defineWebMethod(consoleObj, "time", function (): void {
    const label = convertLabel(arguments);
    if (_mapHas(_timers, label)) {
      emit(2, "Timer '" + label + "' already exists");
      return;
    }
    _mapSet(_timers, label, _opsClockMonoNs());
  }, 0);
  _defineWebMethod(consoleObj, "timeLog", function (): void {
    const label = convertLabel(arguments);
    if (!_mapHas(_timers, label)) {
      emit(2, "Timer '" + label + "' does not exist");
      return;
    }
    const elapsedMs = (_opsClockMonoNs() - _mapGet(_timers, label)) / 1000000;
    const rest = arguments.length > 1 ? " " + formatArgs(arguments, 1) : "";
    emit(0, label + ": " + _String(elapsedMs) + "ms" + rest);
  }, 0);
  _defineWebMethod(consoleObj, "timeEnd", function (): void {
    const label = convertLabel(arguments);
    if (!_mapHas(_timers, label)) {
      emit(2, "Timer '" + label + "' does not exist");
      return;
    }
    const elapsedMs = (_opsClockMonoNs() - _mapGet(_timers, label)) / 1000000;
    _mapDelete(_timers, label);
    emit(0, label + ": " + _String(elapsedMs) + "ms");
  }, 0);

  _defineGlobal("console", consoleObj);
});
