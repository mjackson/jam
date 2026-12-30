// DOM Events (`Event`, `CustomEvent`, `EventTarget`) and Abort (`AbortController`, `AbortSignal`).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and flat timer/clock ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _Number = W.Number;
  const _isFinite = _Number.isFinite;
  const _mathTrunc = Math.trunc;
  const _Set = W.Set;
  const _setAdd = W.setAdd;
  const _setHas = W.setHas;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _setProtoOf = W.setProtoOf;
  const _reflectConstruct = W.reflectConstruct;
  const _fnCall = W.fnCall;
  const _symIterator = W.Symbol.iterator;
  const _arrPush = W.arrPush;

  const _arrSet = W.arrSet;
  const _setFnMeta = W.setFnMeta;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebAccessor = W.defineWebAccessor;
  const _defineWebMethod = W.defineWebMethod;
  const _defineWebConstant = W.defineWebConstant;
  const _toWebIDLString = W.toWebIDLString;
  const _toWebIDLDictionary = W.toWebIDLDictionary;

  const _opsClockMonoNs = ops.clockMonoNs;
  const _opsSetTimer = ops.setTimer;
  const _bootMonoNs = _opsClockMonoNs();

  function nowTimeStamp(): number {
    const ms = (_opsClockMonoNs() - _bootMonoNs) / 1000000;
    return ms > 0 ? ms : 0.1;
  }

  // ---- Event & CustomEvent ----
  const _eventState = new _WeakMap();
  const _trustedEventToken = Object.create(null);

  const _isTrustedGetter = function (this: any): boolean {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.isTrusted;
  };
  _setFnMeta(_isTrustedGetter, "get isTrusted", 0);

  function initEventInternal(
    self: any,
    typeStr: string,
    bubbles: boolean,
    cancelable: boolean,
    composed: boolean,
    isTrusted: boolean
  ): void {
    _wmSet(_eventState, self, {
      type: typeStr,
      target: null,
      currentTarget: null,
      eventPhase: 0,
      bubbles,
      cancelable,
      composed,
      defaultPrevented: false,
      isTrusted,
      timeStamp: nowTimeStamp(),
      dispatchFlag: false,
      stopPropagationFlag: false,
      stopImmediatePropagationFlag: false,
      inPassiveListener: false,
      path: [],
    });
    _defineProperty(self, "isTrusted", {
      get: _isTrustedGetter,
      set: undefined,
      enumerable: true,
      configurable: false,
    });
  }

  function Event(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'Event': Please use the 'new' operator.");
    }
    if (arguments.length >= 2 && arguments[0] === _trustedEventToken) {
      initEventInternal(this, arguments[1], false, false, false, true);
      return;
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'Event': 1 argument required, but only 0 present."
      );
    }
    const typeStr = _toWebIDLString(arguments[0]);
    const init =
      arguments.length >= 2 ? _toWebIDLDictionary(arguments[1], "Event") : null;
    // WebIDL dictionary members must be read in lexicographical order.
    const bubbles = !!(init && init.bubbles);
    const cancelable = !!(init && init.cancelable);
    const composed = !!(init && init.composed);
    initEventInternal(this, typeStr, bubbles, cancelable, composed, false);
  }
  _defineWebInterface(Event, "Event", _ObjectProto);
  _defineProperty(Event, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebConstant(Event, Event.prototype, "NONE", 0);
  _defineWebConstant(Event, Event.prototype, "CAPTURING_PHASE", 1);
  _defineWebConstant(Event, Event.prototype, "AT_TARGET", 2);
  _defineWebConstant(Event, Event.prototype, "BUBBLING_PHASE", 3);

  _defineWebGetter(Event.prototype, "type", function (this: any): string {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.type;
  });
  _defineWebGetter(Event.prototype, "target", function (this: any): any {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.target;
  });
  _defineWebGetter(Event.prototype, "srcElement", function (this: any): any {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.target;
  });
  _defineWebGetter(Event.prototype, "currentTarget", function (this: any): any {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.currentTarget;
  });
  _defineWebGetter(Event.prototype, "eventPhase", function (this: any): number {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.eventPhase;
  });
  _defineWebGetter(Event.prototype, "bubbles", function (this: any): boolean {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.bubbles;
  });
  _defineWebGetter(Event.prototype, "cancelable", function (this: any): boolean {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.cancelable;
  });
  _defineWebGetter(Event.prototype, "defaultPrevented", function (this: any): boolean {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.defaultPrevented;
  });
  _defineWebGetter(Event.prototype, "composed", function (this: any): boolean {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.composed;
  });
  _defineWebGetter(Event.prototype, "timeStamp", function (this: any): number {
    const st = _wmGet(_eventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.timeStamp;
  });

  _defineWebAccessor(
    Event.prototype,
    "returnValue",
    function (this: any): boolean {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return !st.defaultPrevented;
    },
    function (this: any, val: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (!val && st.cancelable && !st.inPassiveListener) {
        st.defaultPrevented = true;
      }
    }
  );

  _defineWebAccessor(
    Event.prototype,
    "cancelBubble",
    function (this: any): boolean {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return st.stopPropagationFlag;
    },
    function (this: any, val: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (val) {
        st.stopPropagationFlag = true;
      }
    }
  );

  _defineWebMethod(
    Event.prototype,
    "composedPath",
    function (this: any): any[] {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      const out: any[] = [];
      for (let i = 0; i < st.path.length; i++) {
        _arrSet(out, i, st.path[i]);
      }
      return out;
    },
    0
  );

  _defineWebMethod(
    Event.prototype,
    "stopPropagation",
    function (this: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      st.stopPropagationFlag = true;
    },
    0
  );

  _defineWebMethod(
    Event.prototype,
    "stopImmediatePropagation",
    function (this: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      st.stopPropagationFlag = true;
      st.stopImmediatePropagationFlag = true;
    },
    0
  );

  _defineWebMethod(
    Event.prototype,
    "preventDefault",
    function (this: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (st.cancelable && !st.inPassiveListener) {
        st.defaultPrevented = true;
      }
    },
    0
  );

  _defineWebMethod(
    Event.prototype,
    "initEvent",
    function (this: any, type: any, bubbles: any, cancelable: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'initEvent' on 'Event': 1 argument required, but only 0 present."
        );
      }
      if (st.dispatchFlag) return;
      st.type = _toWebIDLString(type);
      st.bubbles = !!bubbles;
      st.cancelable = !!cancelable;
      st.stopPropagationFlag = false;
      st.stopImmediatePropagationFlag = false;
      st.defaultPrevented = false;
      st.isTrusted = false;
      st.target = null;
    },
    1
  );

  // ---- CustomEvent ----
  const _customEventDetail = new _WeakMap();

  function CustomEvent(this: any): any {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'CustomEvent': Please use the 'new' operator.");
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'CustomEvent': 1 argument required, but only 0 present."
      );
    }
    const initArgs = arguments.length >= 2 ? [arguments[0], arguments[1]] : [arguments[0]];
    const self = _reflectConstruct(Event, initArgs, new.target);
    const init =
      arguments.length >= 2 ? _toWebIDLDictionary(arguments[1], "CustomEvent") : null;
    const detail = init && init.detail !== undefined ? init.detail : null;
    _wmSet(_customEventDetail, self, detail);
    return self;
  }
  _setProtoOf(CustomEvent, Event);
  _defineWebInterface(CustomEvent, "CustomEvent", Event.prototype);
  _defineProperty(CustomEvent, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(CustomEvent.prototype, "detail", function (this: any): any {
    if (_wmGet(_eventState, this) === undefined) throw new _TypeError("Illegal invocation");
    const has = _wmGet(_customEventDetail, this);
    return has === undefined ? null : has;
  });

  _defineWebMethod(
    CustomEvent.prototype,
    "initCustomEvent",
    function (this: any, type: any, bubbles: any, cancelable: any, detail: any): void {
      const st = _wmGet(_eventState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'initCustomEvent' on 'CustomEvent': 1 argument required, but only 0 present."
        );
      }
      if (st.dispatchFlag) return;
      _fnCall.call(Event.prototype.initEvent, this, type, bubbles, cancelable);
      _wmSet(_customEventDetail, this, detail === undefined ? null : detail);
    },
    1
  );

  // ---- EventTarget & AbortSignal forward state ----
  const _etState = new _WeakMap();
  const _signalState = new _WeakMap();

  function removeListenerEntry(listeners: any[], entry: any): void {
    entry.removed = true;
    const len = listeners.length;
    for (let i = 0; i < len; i++) {
      if (listeners[i] === entry) {
        for (let j = i; j + 1 < len; j++) {
          listeners[j] = listeners[j + 1];
        }
        listeners.length = len - 1;
        break;
      }
    }
  }

  function detachAbortStep(signal: any, step: any): void {
    if (!signal || !step) return;
    const sigSt = _wmGet(_signalState, signal);
    if (!sigSt) return;
    const steps = sigSt.abortSteps;
    const len = steps.length;
    for (let i = 0; i < len; i++) {
      if (steps[i] === step) {
        for (let j = i; j + 1 < len; j++) {
          steps[j] = steps[j + 1];
        }
        steps.length = len - 1;
        break;
      }
    }
  }

  function getEtState(receiver: any): { obj: any; st: any } {
    const obj = receiver === undefined || receiver === null ? _g : receiver;
    const st = _wmGet(_etState, obj);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return { obj, st };
  }

  function validateEventListener(cb: any, fnName: string): boolean {
    if (cb === null || cb === undefined) return false;
    if (typeof cb !== "function" && typeof cb !== "object") {
      throw new _TypeError(
        "Failed to execute '" +
          fnName +
          "' on 'EventTarget': parameter 2 is not of type 'Object'."
      );
    }
    return true;
  }

  function invokeListener(entry: any, targetObj: any, event: any): void {
    const cb = entry.callback;
    if (typeof cb === "function") {
      _fnCall.call(cb, targetObj, event);
    } else if (cb !== null && typeof cb === "object") {
      const handleEvent = cb.handleEvent;
      if (typeof handleEvent === "function") {
        _fnCall.call(handleEvent, cb, event);
      }
    }
  }

  function dispatchEventInternal(targetObj: any, st: any, event: any): boolean {
    const evSt = _wmGet(_eventState, event);
    if (evSt === undefined) {
      throw new _TypeError(
        "Failed to execute 'dispatchEvent' on 'EventTarget': parameter 1 is not of type 'Event'."
      );
    }
    if (evSt.dispatchFlag) {
      throw new _DOMException(
        "The event is already being dispatched.",
        "InvalidStateError"
      );
    }

    const listeners = st.listeners;
    const snapshot: any[] = [];
    for (let i = 0; i < listeners.length; i++) {
      const entry = listeners[i];
      if (!entry.removed && entry.type === evSt.type) {
        _arrSet(snapshot, snapshot.length, entry);
      }
    }

    evSt.dispatchFlag = true;
    evSt.target = targetObj;
    evSt.currentTarget = targetObj;
    evSt.eventPhase = 2; // AT_TARGET
    evSt.path = [targetObj];

    try {
      for (let i = 0; i < snapshot.length; i++) {
        if (evSt.stopImmediatePropagationFlag) break;
        const entry = snapshot[i];
        if (entry.removed) continue;
        if (entry.once) {
          removeListenerEntry(listeners, entry);
          if (entry.signal && entry.abortStep) {
            detachAbortStep(entry.signal, entry.abortStep);
            entry.abortStep = null;
          }
        }
        const prevPassive = evSt.inPassiveListener;
        evSt.inPassiveListener = entry.passive;
        try {
          invokeListener(entry, targetObj, event);
        } catch (_err) {
          // Per DOM dispatch, listener exceptions do not prevent subsequent listeners.
        } finally {
          evSt.inPassiveListener = prevPassive;
        }
      }
    } finally {
      evSt.dispatchFlag = false;
      evSt.stopPropagationFlag = false;
      evSt.stopImmediatePropagationFlag = false;
      evSt.eventPhase = 0;
      evSt.currentTarget = null;
      evSt.path = [];
    }

    return !evSt.defaultPrevented;
  }

  function EventTarget(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'EventTarget': Please use the 'new' operator.");
    }
    _wmSet(_etState, this, { listeners: [] });
  }
  _defineWebInterface(EventTarget, "EventTarget", _ObjectProto);
  _defineProperty(EventTarget, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebMethod(
    EventTarget.prototype,
    "addEventListener",
    function (this: any, type: any, callback: any, options: any): void {
      const ctx = getEtState(this);
      if (arguments.length < 2) {
        throw new _TypeError(
          "Failed to execute 'addEventListener' on 'EventTarget': 2 arguments required, but only " +
            arguments.length +
            " present."
        );
      }
      const typeStr = _toWebIDLString(type);
      const hasCb = validateEventListener(callback, "addEventListener");
      let capture = false;
      let once = false;
      let passive = false;
      let signal: any = undefined;
      if ((typeof options === "object" && options !== null) || typeof options === "function") {
        capture = !!options.capture;
        once = !!options.once;
        passive = options.passive !== undefined ? !!options.passive : false;
        if (options.signal !== undefined) {
          signal = options.signal;
          if (_wmGet(_signalState, signal) === undefined) {
            throw new _TypeError(
              "Failed to execute 'addEventListener' on 'EventTarget': member signal is not of type AbortSignal."
            );
          }
        }
      } else {
        capture = !!options;
      }

      if (!hasCb) return;
      if (signal !== undefined) {
        const sigSt = _wmGet(_signalState, signal);
        if (sigSt.aborted) return;
      }

      const listeners = ctx.st.listeners;
      for (let i = 0; i < listeners.length; i++) {
        const e = listeners[i];
        if (!e.removed && e.type === typeStr && e.callback === callback && e.capture === capture) {
          return;
        }
      }

      const entry: any = {
        type: typeStr,
        callback,
        capture,
        passive,
        once,
        removed: false,
        signal,
        abortStep: null,
      };
      _arrSet(listeners, listeners.length, entry);

      if (signal !== undefined) {
        const sigSt = _wmGet(_signalState, signal);
        const step = function (): void {
          entry.abortStep = null;
          removeListenerEntry(listeners, entry);
        };
        entry.abortStep = step;
        _arrPush(sigSt.abortSteps, step);
      }
    },
    2
  );

  _defineWebMethod(
    EventTarget.prototype,
    "removeEventListener",
    function (this: any, type: any, callback: any, options: any): void {
      const ctx = getEtState(this);
      if (arguments.length < 2) {
        throw new _TypeError(
          "Failed to execute 'removeEventListener' on 'EventTarget': 2 arguments required, but only " +
            arguments.length +
            " present."
        );
      }
      const typeStr = _toWebIDLString(type);
      const hasCb = validateEventListener(callback, "removeEventListener");
      let capture = false;
      if ((typeof options === "object" && options !== null) || typeof options === "function") {
        // Per DOM spec, removeEventListener ONLY reads `capture` (never `passive`).
        capture = !!options.capture;
      } else {
        capture = !!options;
      }
      if (!hasCb) return;

      const listeners = ctx.st.listeners;
      for (let i = 0; i < listeners.length; i++) {
        const e = listeners[i];
        if (!e.removed && e.type === typeStr && e.callback === callback && e.capture === capture) {
          removeListenerEntry(listeners, e);
          if (e.signal && e.abortStep) {
            detachAbortStep(e.signal, e.abortStep);
            e.abortStep = null;
          }
          return;
        }
      }
    },
    2
  );

  _defineWebMethod(
    EventTarget.prototype,
    "dispatchEvent",
    function (this: any, event: any): boolean {
      const ctx = getEtState(this);
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'dispatchEvent' on 'EventTarget': 1 argument required, but only 0 present."
        );
      }
      return dispatchEventInternal(ctx.obj, ctx.st, event);
    },
    1
  );

  // Wire globalThis onto EventTarget.prototype so global add/remove/dispatchEvent work.
  try {
    _setProtoOf(_g, EventTarget.prototype);
  } catch (_e) {
    // Fallback if global prototype is already immutable.
  }
  _wmSet(_etState, _g, { listeners: [] });

  // ---- AbortSignal & AbortController ----
  function AbortSignal(this: any): void {
    throw new _TypeError("Illegal constructor");
  }
  _setProtoOf(AbortSignal, EventTarget);
  _defineWebInterface(AbortSignal, "AbortSignal", EventTarget.prototype);
  _defineProperty(AbortSignal, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function createAbortSignal(dependent: boolean): any {
    const sig = _reflectConstruct(EventTarget, [], AbortSignal);
    _wmSet(_signalState, sig, {
      aborted: false,
      reason: undefined,
      dependent,
      sourceSignals: new _Set(),
      dependentSignals: [],
      abortSteps: [],
      onabort: null,
      onabortWrapper: null,
    });
    return sig;
  }

  function runAbortStepsAndFire(sig: any): void {
    const sigSt = _wmGet(_signalState, sig);
    if (!sigSt) return;
    const steps = sigSt.abortSteps;
    if (steps.length > 0) {
      const snap: any[] = [];
      for (let i = 0; i < steps.length; i++) {
        _arrSet(snap, i, steps[i]);
      }
      steps.length = 0;
      for (let i = 0; i < snap.length; i++) {
        try {
          snap[i]();
        } catch (_err) {
          // Continue executing remaining abort steps.
        }
      }
    }
    const etSt = _wmGet(_etState, sig);
    if (etSt) {
      const ev = new Event(_trustedEventToken, "abort");
      dispatchEventInternal(sig, etSt, ev);
    }
  }

  function signalAbort(sig: any, reason: any, hasReason: boolean): void {
    const sigSt = _wmGet(_signalState, sig);
    if (!sigSt || sigSt.aborted) return;
    const finalReason =
      hasReason && reason !== undefined
        ? reason
        : new _DOMException("signal is aborted without reason", "AbortError");
    sigSt.aborted = true;
    sigSt.reason = finalReason;

    // Phase 1: mark every non-aborted dependent signal aborted BEFORE any step/event runs.
    const depsToNotify: any[] = [];
    const deps = sigSt.dependentSignals;
    for (let i = 0; i < deps.length; i++) {
      const dep = deps[i];
      const depSt = _wmGet(_signalState, dep);
      if (depSt && !depSt.aborted) {
        depSt.aborted = true;
        depSt.reason = finalReason;
        _arrPush(depsToNotify, dep);
      }
    }
    deps.length = 0;

    // Phase 2: notify originating signal, then dependent signals in order.
    runAbortStepsAndFire(sig);
    for (let i = 0; i < depsToNotify.length; i++) {
      runAbortStepsAndFire(depsToNotify[i]);
    }
  }

  function addUniqueDependent(sourceSt: any, dep: any): void {
    const deps = sourceSt.dependentSignals;
    for (let i = 0; i < deps.length; i++) {
      if (deps[i] === dep) return;
    }
    _arrPush(deps, dep);
  }

  _defineWebGetter(AbortSignal.prototype, "aborted", function (this: any): boolean {
    const st = _wmGet(_signalState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.aborted;
  });

  _defineWebGetter(AbortSignal.prototype, "reason", function (this: any): any {
    const st = _wmGet(_signalState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.reason;
  });

  _defineWebAccessor(
    AbortSignal.prototype,
    "onabort",
    function (this: any): any {
      const st = _wmGet(_signalState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return st.onabort;
    },
    function (this: any, val: any): void {
      const st = _wmGet(_signalState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (typeof val === "function") {
        st.onabort = val;
        if (st.onabortWrapper === null) {
          const self = this;
          const wrapper = function (ev: any): void {
            const fn = st.onabort;
            if (typeof fn === "function") {
              _fnCall.call(fn, self, ev);
            }
          };
          st.onabortWrapper = wrapper;
          _fnCall.call(EventTarget.prototype.addEventListener, this, "abort", wrapper);
        }
      } else {
        st.onabort = null;
        if (st.onabortWrapper !== null) {
          _fnCall.call(
            EventTarget.prototype.removeEventListener,
            this,
            "abort",
            st.onabortWrapper
          );
          st.onabortWrapper = null;
        }
      }
    }
  );

  _defineWebMethod(
    AbortSignal.prototype,
    "throwIfAborted",
    function (this: any): void {
      const st = _wmGet(_signalState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (st.aborted) {
        throw st.reason;
      }
    },
    0
  );

  _defineWebMethod(
    AbortSignal,
    "abort",
    function (reason: any): any {
      const sig = createAbortSignal(false);
      const st = _wmGet(_signalState, sig);
      st.aborted = true;
      st.reason =
        arguments.length > 0 && reason !== undefined
          ? reason
          : new _DOMException("signal is aborted without reason", "AbortError");
      return sig;
    },
    0
  );

  _defineWebMethod(
    AbortSignal,
    "timeout",
    function (milliseconds: any): any {
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'timeout' on 'AbortSignal': 1 argument required, but only 0 present."
        );
      }
      if (typeof milliseconds === "bigint") {
        throw new _TypeError("Cannot convert a BigInt value to a number");
      }
      const n = _Number(milliseconds);
      if (!_isFinite(n) || n < 0 || n > 9007199254740991) {
        throw new _TypeError(
          "Failed to execute 'timeout' on 'AbortSignal': Value is outside the 'unsigned long long' value range."
        );
      }
      const delay = _mathTrunc(n);
      const sig = createAbortSignal(false);
      _opsSetTimer(
        function (): void {
          signalAbort(sig, new _DOMException("signal timed out", "TimeoutError"), true);
        },
        delay,
        false
      );
      return sig;
    },
    1
  );

  _defineWebMethod(
    AbortSignal,
    "any",
    function (signals: any): any {
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'any' on 'AbortSignal': 1 argument required, but only 0 present."
        );
      }
      if ((typeof signals !== "object" && typeof signals !== "function") || signals === null) {
        throw new _TypeError(
          "Failed to execute 'any' on 'AbortSignal': The provided value cannot be converted to a sequence."
        );
      }
      const iterMethod = signals[_symIterator];
      if (typeof iterMethod !== "function") {
        throw new _TypeError(
          "Failed to execute 'any' on 'AbortSignal': The object must have a callable @@iterator property."
        );
      }
      const iter = _fnCall.call(iterMethod, signals);
      const list: any[] = [];
      while (true) {
        const step = _fnCall.call(iter.next, iter);
        if (step.done) break;
        const s = step.value;
        if (_wmGet(_signalState, s) === undefined) {
          throw new _TypeError(
            "Failed to execute 'any' on 'AbortSignal': Failed to convert value to 'AbortSignal'."
          );
        }
        _arrPush(list, s);
      }

      const result = createAbortSignal(true);
      const resSt = _wmGet(_signalState, result);
      for (let i = 0; i < list.length; i++) {
        const sSt = _wmGet(_signalState, list[i]);
        if (sSt.aborted) {
          resSt.aborted = true;
          resSt.reason = sSt.reason;
          resSt.dependent = false;
          return result;
        }
      }

      for (let i = 0; i < list.length; i++) {
        const s = list[i];
        const sSt = _wmGet(_signalState, s);
        if (!sSt.dependent) {
          if (!_setHas(resSt.sourceSignals, s)) {
            _setAdd(resSt.sourceSignals, s);
            addUniqueDependent(sSt, result);
          }
        } else {
          sSt.sourceSignals.forEach(function (root: any): void {
            const rootSt = _wmGet(_signalState, root);
            if (rootSt && !_setHas(resSt.sourceSignals, root)) {
              _setAdd(resSt.sourceSignals, root);
              addUniqueDependent(rootSt, result);
            }
          });
        }
      }
      return result;
    },
    1
  );

  // ---- AbortController ----
  const _acState = new _WeakMap();

  function AbortController(this: any): void {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'AbortController': Please use the 'new' operator."
      );
    }
    _wmSet(_acState, this, { signal: createAbortSignal(false) });
  }
  _defineWebInterface(AbortController, "AbortController", _ObjectProto);
  _defineProperty(AbortController, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(AbortController.prototype, "signal", function (this: any): any {
    const st = _wmGet(_acState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.signal;
  });

  _defineWebMethod(
    AbortController.prototype,
    "abort",
    function (this: any, reason: any): void {
      const st = _wmGet(_acState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      signalAbort(st.signal, reason, arguments.length > 0);
    },
    0
  );

  // ---- ErrorEvent & reportError ----
  const _errorEventState = new _WeakMap();
  const _trustedErrorEventToken = Object.create(null);

  function ErrorEvent(this: any): any {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'ErrorEvent': Please use the 'new' operator.");
    }
    if (arguments.length >= 2 && arguments[0] === _trustedErrorEventToken) {
      const info = arguments[1];
      const self = _reflectConstruct(Event, [_trustedEventToken, "error"], new.target);
      const evSt = _wmGet(_eventState, self);
      if (evSt) evSt.cancelable = true;
      _wmSet(_errorEventState, self, {
        message: info.message,
        filename: info.filename,
        lineno: info.lineno,
        colno: info.colno,
        error: info.error,
      });
      return self;
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'ErrorEvent': 1 argument required, but only 0 present."
      );
    }
    const initArgs = arguments.length >= 2 ? [arguments[0], arguments[1]] : [arguments[0]];
    const self = _reflectConstruct(Event, initArgs, new.target);
    const init =
      arguments.length >= 2 ? _toWebIDLDictionary(arguments[1], "ErrorEvent") : null;
    const message =
      init && init.message !== undefined ? _toWebIDLString(init.message) : "";
    const filename =
      init && init.filename !== undefined ? _toWebIDLString(init.filename) : "";
    const lineno =
      init && init.lineno !== undefined ? (_Number(init.lineno) >>> 0) : 0;
    const colno =
      init && init.colno !== undefined ? (_Number(init.colno) >>> 0) : 0;
    const error = init && init.error !== undefined ? init.error : null;
    _wmSet(_errorEventState, self, { message, filename, lineno, colno, error });
    return self;
  }
  _setProtoOf(ErrorEvent, Event);
  _defineWebInterface(ErrorEvent, "ErrorEvent", Event.prototype);
  _defineProperty(ErrorEvent, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(ErrorEvent.prototype, "message", function (this: any): string {
    const st = _wmGet(_errorEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.message;
  });
  _defineWebGetter(ErrorEvent.prototype, "filename", function (this: any): string {
    const st = _wmGet(_errorEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.filename;
  });
  _defineWebGetter(ErrorEvent.prototype, "lineno", function (this: any): number {
    const st = _wmGet(_errorEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.lineno;
  });
  _defineWebGetter(ErrorEvent.prototype, "colno", function (this: any): number {
    const st = _wmGet(_errorEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.colno;
  });
  _defineWebGetter(ErrorEvent.prototype, "error", function (this: any): any {
    const st = _wmGet(_errorEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.error;
  });

  function reportException(err: any): void {
    let msg = "";
    try {
      if (err !== null && typeof err === "object" && "message" in err) {
        msg = W.String(err.message);
      } else {
        msg = W.String(err);
      }
    } catch (_e) {
      msg = "";
    }
    const ev = new ErrorEvent(_trustedErrorEventToken, {
      message: msg,
      filename: "",
      lineno: 0,
      colno: 0,
      error: err,
    });
    const etSt = _wmGet(_etState, _g);
    if (etSt) {
      dispatchEventInternal(_g, etSt, ev);
    }
  }

  function reportError(e: any): void {
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to execute 'reportError': 1 argument required, but only 0 present."
      );
    }
    reportException(e);
  }
  _setFnMeta(reportError, "reportError", 1);
  W.defineGlobal("reportError", reportError);

  // Publish helpers on private `ops._` for Streams / Fetch / timers in later PRs.
  W.Event = Event;
  W.CustomEvent = CustomEvent;
  W.ErrorEvent = ErrorEvent;
  W.EventTarget = EventTarget;
  W.AbortController = AbortController;
  W.AbortSignal = AbortSignal;
  W.reportException = reportException;
  W.isAbortSignal = function (v: any): boolean {
    return _wmGet(_signalState, v) !== undefined;
  };
  W.addAbortStep = function (signal: any, step: any): void {
    const sigSt = _wmGet(_signalState, signal);
    if (sigSt) _arrPush(sigSt.abortSteps, step);
  };
  W.removeAbortStep = detachAbortStep;
  W.signalAbort = signalAbort;

  W.registerNonSerializable(function (v: any): boolean {
    return (
      _wmGet(_eventState, v) !== undefined ||
      _wmGet(_etState, v) !== undefined ||
      _wmGet(_acState, v) !== undefined
    );
  });
});
