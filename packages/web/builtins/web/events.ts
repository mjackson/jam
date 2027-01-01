// DOM Events (`Event`, `CustomEvent`, `ErrorEvent`, `MessageEvent`, `CloseEvent`,
// `PromiseRejectionEvent`, `EventTarget`), global event handlers, and Abort (`AbortController`, `AbortSignal`).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and flat timer/clock/hook ops.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _String = W.String;
  const _Number = W.Number;
  const _isFinite = _Number.isFinite;
  const _mathTrunc = W.mathTrunc;
  const _Array = W.Array;
  const _Set = W.Set;
  const _setAdd = W.setAdd;
  const _setHas = W.setHas;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _WeakSet = W.WeakSet;
  const _wsAdd = W.wsAdd;
  const _wsHas = W.wsHas;
  const _wsDelete = W.wsDelete;
  const _objectCreate = W.objectCreate;
  const _freeze = W.freeze;
  const _defineProperty = W.defineProperty;
  const _setProtoOf = W.setProtoOf;
  const _reflectConstruct = W.reflectConstruct;
  const _safeCall = W.call;
  const _symIterator = W.Symbol.iterator;
  const _arrPush = W.arrPush;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _setFnMeta = W.setFnMeta;
  const _checkGlobalThis = W.checkGlobalThis;
  const _defineGlobalAccessor = W.defineGlobalAccessor;
  const _defineGlobalMethod = W.defineGlobalMethod;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebAccessor = W.defineWebAccessor;
  const _defineWebMethod = W.defineWebMethod;
  const _defineWebConstant = W.defineWebConstant;
  const _toWebIDLString = W.toWebIDLString;
  const _toUSVString = W.toUSVString;
  const _toWebIDLBoolean = W.toWebIDLBoolean;
  const _toWebIDLUnsignedShort = W.toWebIDLUnsignedShort;
  const _toWebIDLUnsignedLong = W.toWebIDLUnsignedLong;
  const _toWebIDLSequence = W.toWebIDLSequence;
  const _toWebIDLDictionary = W.toWebIDLDictionary;
  const _isPromise = W.isPromise;

  const _opsClockMonoNs = ops.clockMonoNs;
  const _opsSetTimer = ops.setTimer;
  const _opsQueueTask = ops.queueTask;
  const _opsPushLog = ops.pushLog;
  const _bootMonoNs = _opsClockMonoNs();

  function nowTimeStamp(): number {
    const ms = (_opsClockMonoNs() - _bootMonoNs) / 1000000;
    return ms > 0 ? ms : 0.1;
  }

  // ---- Event & CustomEvent ----
  const _eventState = new _WeakMap();
  const _trustedEventToken = _objectCreate(null);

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
    let detail: any = null;
    if (init) {
      const rawDetail = init.detail;
      if (rawDetail !== undefined) detail = rawDetail;
    }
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
      _safeCall(Event.prototype.initEvent, this, type, bubbles, cancelable);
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
      _safeCall(cb, targetObj, event);
    } else if (cb !== null && typeof cb === "object") {
      const handleEvent = cb.handleEvent;
      if (typeof handleEvent === "function") {
        _safeCall(handleEvent, cb, event);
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
        } catch (err) {
          // Per DOM dispatch, report uncaught listener exceptions without stopping subsequent listeners.
          reportException(err);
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

  // ---- Shared EventHandler IDL Attribute Helper (HTML §8.1.7.2) ----
  const _eventHandlers = new _WeakMap();
  const _errorEventState = new _WeakMap();

  function getEventHandlerValue(target: any, eventType: string): any {
    const map = _wmGet(_eventHandlers, target);
    if (map === undefined) return null;
    const slot = map[eventType];
    return slot !== undefined ? slot.handler : null;
  }

  function setEventHandlerValue(
    target: any,
    etSt: any,
    eventType: string,
    val: any,
    isOnError: boolean
  ): void {
    const fn = typeof val === "function" ? val : null;
    if (fn !== null) {
      let map = _wmGet(_eventHandlers, target);
      if (map === undefined) {
        map = _objectCreate(null);
        _wmSet(_eventHandlers, target, map);
      }
      let slot = map[eventType];
      if (slot === undefined) {
        slot = { handler: fn, entry: null };
        map[eventType] = slot;
      } else {
        slot.handler = fn;
      }
      if (slot.entry === null) {
        const wrapper = function (this: any, ev: any): void {
          const handler = slot.handler;
          if (typeof handler !== "function") return;
          const evSt = _wmGet(_eventState, ev);
          let res: any;
          if (isOnError) {
            const errSt = _wmGet(_errorEventState, ev);
            if (errSt !== undefined) {
              res = _safeCall(
                handler,
                this,
                errSt.message,
                errSt.filename,
                errSt.lineno,
                errSt.colno,
                errSt.error
              );
              if (res === true && evSt && evSt.cancelable && !evSt.inPassiveListener) {
                evSt.defaultPrevented = true;
              }
              return;
            }
          }
          res = _safeCall(handler, this, ev);
          if (res === false && evSt && evSt.cancelable && !evSt.inPassiveListener) {
            evSt.defaultPrevented = true;
          }
        };
        const entry: any = {
          type: eventType,
          callback: wrapper,
          capture: false,
          passive: false,
          once: false,
          removed: false,
          signal: undefined,
          abortStep: null,
        };
        _arrSet(etSt.listeners, etSt.listeners.length, entry);
        slot.entry = entry;
      }
    } else {
      const map = _wmGet(_eventHandlers, target);
      if (map === undefined) return;
      const slot = map[eventType];
      if (slot === undefined) return;
      slot.handler = null;
      if (slot.entry !== null) {
        removeListenerEntry(etSt.listeners, slot.entry);
        slot.entry = null;
      }
    }
  }

  function defineEventHandler(targetObjOrProto: any, eventType: string, opts?: any): void {
    const propName = "on" + eventType;
    const isGlobal = !!(opts && opts.isGlobal);
    const isOnError = !!(opts && opts.isOnError);
    const brandCheck =
      opts && typeof opts.brandCheck === "function" ? opts.brandCheck : null;

    if (isGlobal) {
      const rawGet = function (this: any): any {
        return getEventHandlerValue(this, eventType);
      };
      const rawSet = function (this: any, val: any): void {
        if (arguments.length < 1) {
          throw new _TypeError(
            "Failed to set the '" + propName + "' property: 1 argument required, but only 0 present."
          );
        }
        const etSt = _wmGet(_etState, this);
        if (etSt === undefined) throw new _TypeError("Illegal invocation");
        setEventHandlerValue(this, etSt, eventType, val, isOnError);
      };
      if (targetObjOrProto === _g) {
        _defineGlobalAccessor(propName, rawGet, rawSet);
      } else {
        const holder = {
          g(this: any): any {
            const self = _checkGlobalThis(this, propName);
            return _safeCall(rawGet, self);
          },
          s(this: any, val: any): void {
            const self = _checkGlobalThis(this, propName);
            if (arguments.length < 1) {
              throw new _TypeError(
                "Failed to set the '" +
                  propName +
                  "' property: 1 argument required, but only 0 present."
              );
            }
            _safeCall(rawSet, self, val);
          },
        };
        _defineWebAccessor(targetObjOrProto, propName, holder.g, holder.s);
      }
      return;
    }

    const holder = {
      g(this: any): any {
        if (brandCheck !== null && !brandCheck(this)) {
          throw new _TypeError("Illegal invocation");
        }
        if (_wmGet(_etState, this) === undefined) {
          throw new _TypeError("Illegal invocation");
        }
        return getEventHandlerValue(this, eventType);
      },
      s(this: any, val: any): void {
        if (brandCheck !== null && !brandCheck(this)) {
          throw new _TypeError("Illegal invocation");
        }
        const etSt = _wmGet(_etState, this);
        if (etSt === undefined) {
          throw new _TypeError("Illegal invocation");
        }
        if (arguments.length < 1) {
          throw new _TypeError(
            "Failed to set the '" + propName + "' property: 1 argument required, but only 0 present."
          );
        }
        setEventHandlerValue(this, etSt, eventType, val, isOnError);
      },
    };
    _defineWebAccessor(targetObjOrProto, propName, holder.g, holder.s);
  }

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

  function isAbortSignal(v: any): boolean {
    return _wmGet(_signalState, v) !== undefined;
  }

  defineEventHandler(AbortSignal.prototype, "abort", {
    brandCheck: isAbortSignal,
  });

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
      const iter = _safeCall(iterMethod, signals);
      const list: any[] = [];
      while (true) {
        const step = _safeCall(iter.next, iter);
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
  const _trustedErrorEventToken = _objectCreate(null);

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
    const typeStr = _toWebIDLString(arguments[0]);
    const init =
      arguments.length >= 2 ? _toWebIDLDictionary(arguments[1], "ErrorEvent") : null;
    const self = _reflectConstruct(
      Event,
      arguments.length >= 2 ? [typeStr, init] : [typeStr],
      new.target
    );
    // Read ErrorEventInit members once in lexicographical order: colno, error, filename, lineno, message.
    let colno = 0;
    let error: any = null;
    let filename = "";
    let lineno = 0;
    let message = "";
    if (init) {
      const rawColno = init.colno;
      if (rawColno !== undefined) colno = _toWebIDLUnsignedLong(rawColno);
      const rawError = init.error;
      if (rawError !== undefined) error = rawError;
      const rawFilename = init.filename;
      if (rawFilename !== undefined) filename = _toUSVString(rawFilename);
      const rawLineno = init.lineno;
      if (rawLineno !== undefined) lineno = _toWebIDLUnsignedLong(rawLineno);
      const rawMessage = init.message;
      if (rawMessage !== undefined) message = _toWebIDLString(rawMessage);
    }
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

  // ---- MessageEvent ----
  const _messageEventState = new _WeakMap();
  const _trustedMessageEventToken = _objectCreate(null);

  if (typeof W.isMessagePort !== "function") {
    W.isMessagePort = function (_v: any): boolean {
      return false;
    };
  }

  function validateMessagePort(v: any): any {
    if (typeof W.isMessagePort === "function" && W.isMessagePort(v)) {
      return v;
    }
    throw new _TypeError("Failed to convert value to 'MessagePort'.");
  }

  function validateMessageEventSource(v: any, fnName: string): any {
    if (v === null || v === undefined) return null;
    if (typeof W.isMessagePort === "function" && W.isMessagePort(v)) {
      return v;
    }
    throw new _TypeError(
      "Failed to execute '" +
        fnName +
        "': The provided value is not of type '(MessagePort or ServiceWorker or WindowProxy)'."
    );
  }

  function MessageEvent(this: any): any {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'MessageEvent': Please use the 'new' operator.");
    }
    if (arguments.length >= 2 && arguments[0] === _trustedMessageEventToken) {
      const info = arguments[1];
      const self = _reflectConstruct(Event, [_trustedEventToken, info.type], new.target);
      _wmSet(_messageEventState, self, {
        data: info.data,
        origin: info.origin,
        lastEventId: info.lastEventId,
        source: info.source,
        ports: info.ports,
      });
      return self;
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'MessageEvent': 1 argument required, but only 0 present."
      );
    }
    const typeStr = _toWebIDLString(arguments[0]);
    const init =
      arguments.length >= 2 ? _toWebIDLDictionary(arguments[1], "MessageEvent") : null;
    const self = _reflectConstruct(
      Event,
      arguments.length >= 2 ? [typeStr, init] : [typeStr],
      new.target
    );
    // Read MessageEventInit members once in lexicographical order: data, lastEventId, origin, ports, source.
    let data: any = null;
    let lastEventId = "";
    let origin = "";
    let ports: any[];
    let source: any = null;
    if (init) {
      const rawData = init.data;
      if (rawData !== undefined) data = rawData;
      const rawLastEventId = init.lastEventId;
      if (rawLastEventId !== undefined) lastEventId = _toWebIDLString(rawLastEventId);
      const rawOrigin = init.origin;
      if (rawOrigin !== undefined) origin = _toUSVString(rawOrigin);
      const rawPorts = init.ports;
      ports =
        rawPorts !== undefined
          ? _freeze(_toWebIDLSequence(rawPorts, "MessageEvent", validateMessagePort))
          : _freeze(new _Array());
      const rawSource = init.source;
      if (rawSource !== undefined && rawSource !== null) {
        source = validateMessageEventSource(rawSource, "MessageEvent");
      }
    } else {
      ports = _freeze(new _Array());
    }
    _wmSet(_messageEventState, self, { data, origin, lastEventId, source, ports });
    return self;
  }
  _setProtoOf(MessageEvent, Event);
  _defineWebInterface(MessageEvent, "MessageEvent", Event.prototype);
  _defineProperty(MessageEvent, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(MessageEvent.prototype, "data", function (this: any): any {
    const st = _wmGet(_messageEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.data;
  });
  _defineWebGetter(MessageEvent.prototype, "origin", function (this: any): string {
    const st = _wmGet(_messageEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.origin;
  });
  _defineWebGetter(MessageEvent.prototype, "lastEventId", function (this: any): string {
    const st = _wmGet(_messageEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.lastEventId;
  });
  _defineWebGetter(MessageEvent.prototype, "source", function (this: any): any {
    const st = _wmGet(_messageEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.source;
  });
  _defineWebGetter(MessageEvent.prototype, "ports", function (this: any): any[] {
    const st = _wmGet(_messageEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.ports;
  });

  _defineWebMethod(
    MessageEvent.prototype,
    "initMessageEvent",
    function (
      this: any,
      type: any,
      bubbles: any,
      cancelable: any,
      data: any,
      origin: any,
      lastEventId: any,
      source: any,
      ports: any
    ): void {
      const st = _wmGet(_messageEventState, this);
      const evSt = _wmGet(_eventState, this);
      if (st === undefined || evSt === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'initMessageEvent' on 'MessageEvent': 1 argument required, but only 0 present."
        );
      }
      const typeStr = _toWebIDLString(type);
      const bubblesVal = _toWebIDLBoolean(bubbles);
      const cancelableVal = _toWebIDLBoolean(cancelable);
      const dataVal = arguments.length >= 4 && data !== undefined ? data : null;
      const originVal = arguments.length >= 5 && origin !== undefined ? _toUSVString(origin) : "";
      const lastEventIdVal =
        arguments.length >= 6 && lastEventId !== undefined ? _toWebIDLString(lastEventId) : "";
      const sourceVal =
        arguments.length >= 7 && source !== undefined && source !== null
          ? validateMessageEventSource(source, "initMessageEvent")
          : null;
      const portsVal =
        arguments.length >= 8 && ports !== undefined
          ? _freeze(_toWebIDLSequence(ports, "initMessageEvent", validateMessagePort))
          : _freeze(new _Array());
      if (evSt.dispatchFlag) return;
      evSt.type = typeStr;
      evSt.bubbles = bubblesVal;
      evSt.cancelable = cancelableVal;
      evSt.stopPropagationFlag = false;
      evSt.stopImmediatePropagationFlag = false;
      evSt.defaultPrevented = false;
      evSt.isTrusted = false;
      evSt.target = null;
      st.data = dataVal;
      st.origin = originVal;
      st.lastEventId = lastEventIdVal;
      st.source = sourceVal;
      st.ports = portsVal;
    },
    1
  );

  function createTrustedMessageEvent(
    type: string,
    data: any,
    origin?: string,
    lastEventId?: string,
    source?: any,
    frozenPorts?: any[]
  ): any {
    const ports = frozenPorts !== undefined ? _freeze(frozenPorts) : _freeze(new _Array());
    return new MessageEvent(_trustedMessageEventToken, {
      type,
      data: arguments.length >= 2 ? data : null,
      origin: origin !== undefined ? origin : "",
      lastEventId: lastEventId !== undefined ? lastEventId : "",
      source: source !== undefined ? source : null,
      ports,
    });
  }

  // ---- CloseEvent ----
  const _closeEventState = new _WeakMap();
  const _trustedCloseEventToken = _objectCreate(null);

  function CloseEvent(this: any): any {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'CloseEvent': Please use the 'new' operator.");
    }
    if (arguments.length >= 2 && arguments[0] === _trustedCloseEventToken) {
      const info = arguments[1];
      const self = _reflectConstruct(Event, [_trustedEventToken, info.type], new.target);
      _wmSet(_closeEventState, self, {
        wasClean: !!info.wasClean,
        code: info.code,
        reason: info.reason,
      });
      return self;
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'CloseEvent': 1 argument required, but only 0 present."
      );
    }
    const typeStr = _toWebIDLString(arguments[0]);
    const init =
      arguments.length >= 2 ? _toWebIDLDictionary(arguments[1], "CloseEvent") : null;
    const self = _reflectConstruct(
      Event,
      arguments.length >= 2 ? [typeStr, init] : [typeStr],
      new.target
    );
    // Read CloseEventInit members once in lexicographical order: code, reason, wasClean.
    let code = 0;
    let reason = "";
    let wasClean = false;
    if (init) {
      const rawCode = init.code;
      if (rawCode !== undefined) code = _toWebIDLUnsignedShort(rawCode);
      const rawReason = init.reason;
      if (rawReason !== undefined) reason = _toUSVString(rawReason);
      const rawWasClean = init.wasClean;
      if (rawWasClean !== undefined) wasClean = _toWebIDLBoolean(rawWasClean);
    }
    _wmSet(_closeEventState, self, { wasClean, code, reason });
    return self;
  }
  _setProtoOf(CloseEvent, Event);
  _defineWebInterface(CloseEvent, "CloseEvent", Event.prototype);
  _defineProperty(CloseEvent, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(CloseEvent.prototype, "wasClean", function (this: any): boolean {
    const st = _wmGet(_closeEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.wasClean;
  });
  _defineWebGetter(CloseEvent.prototype, "code", function (this: any): number {
    const st = _wmGet(_closeEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.code;
  });
  _defineWebGetter(CloseEvent.prototype, "reason", function (this: any): string {
    const st = _wmGet(_closeEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.reason;
  });

  // ---- PromiseRejectionEvent ----
  const _promiseRejectionEventState = new _WeakMap();
  const _trustedPromiseRejectionEventToken = _objectCreate(null);

  function PromiseRejectionEvent(this: any): any {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'PromiseRejectionEvent': Please use the 'new' operator."
      );
    }
    if (arguments.length >= 2 && arguments[0] === _trustedPromiseRejectionEventToken) {
      const info = arguments[1];
      const self = _reflectConstruct(Event, [_trustedEventToken, info.type], new.target);
      const evSt = _wmGet(_eventState, self);
      if (evSt) evSt.cancelable = !!info.cancelable;
      _wmSet(_promiseRejectionEventState, self, {
        promise: info.promise,
        reason: info.reason,
      });
      return self;
    }
    if (arguments.length < 2) {
      throw new _TypeError(
        "Failed to construct 'PromiseRejectionEvent': 2 arguments required, but only " +
          arguments.length +
          " present."
      );
    }
    const typeStr = _toWebIDLString(arguments[0]);
    const rawInit = arguments[1];
    if (rawInit === undefined || rawInit === null) {
      throw new _TypeError(
        "Failed to construct 'PromiseRejectionEvent': Failed to read the 'promise' property from 'PromiseRejectionEventInit': Required member is undefined."
      );
    }
    if (typeof rawInit !== "object" && typeof rawInit !== "function") {
      throw new _TypeError(
        "Failed to construct 'PromiseRejectionEvent': The provided value is not of type 'PromiseRejectionEventInit'."
      );
    }
    const self = _reflectConstruct(Event, [typeStr, rawInit], new.target);
    // Read PromiseRejectionEventInit members in lexicographical order: promise, reason.
    const promise = rawInit.promise;
    if (!_isPromise(promise)) {
      throw new _TypeError(
        "Failed to construct 'PromiseRejectionEvent': Failed to read the 'promise' property from 'PromiseRejectionEventInit': Value is not a Promise."
      );
    }
    const reason = rawInit.reason;
    _wmSet(_promiseRejectionEventState, self, { promise, reason });
    return self;
  }
  _setProtoOf(PromiseRejectionEvent, Event);
  _defineWebInterface(PromiseRejectionEvent, "PromiseRejectionEvent", Event.prototype);
  _defineProperty(PromiseRejectionEvent, "length", {
    value: 2,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(PromiseRejectionEvent.prototype, "promise", function (this: any): any {
    const st = _wmGet(_promiseRejectionEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.promise;
  });
  _defineWebGetter(PromiseRejectionEvent.prototype, "reason", function (this: any): any {
    const st = _wmGet(_promiseRejectionEventState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.reason;
  });

  // ---- Exception Reporting & Promise Rejection Lifecycle ----
  function safeDiagnosticString(val: any): string {
    try {
      if (val !== null && typeof val === "object") {
        if ("stack" in val && typeof val.stack === "string" && val.stack.length > 0) {
          return val.stack;
        }
        if ("message" in val && val.message !== undefined) {
          const name = "name" in val && val.name !== undefined ? _String(val.name) : "Error";
          return name + ": " + _String(val.message);
        }
      }
      return _String(val);
    } catch (_e) {
      return "[unprintable error]";
    }
  }

  let _inReportException = false;

  function reportException(err: any): boolean {
    if (_inReportException) {
      if (typeof _opsPushLog === "function") {
        try {
          _opsPushLog(3, "Uncaught exception: " + safeDiagnosticString(err));
        } catch (_e) {
          // Ignore logging failure during re-entrant exception reporting.
        }
      }
      return false;
    }
    _inReportException = true;
    try {
      let msg = "";
      let filename = "";
      let lineno = 0;
      let colno = 0;
      try {
        if (err !== null && typeof err === "object") {
          if ("message" in err && err.message !== undefined) {
            msg = _String(err.message);
          } else {
            msg = _String(err);
          }
          if ("fileName" in err && typeof err.fileName === "string") {
            filename = err.fileName;
          } else if ("filename" in err && typeof err.filename === "string") {
            filename = err.filename;
          }
          if ("lineNumber" in err && typeof err.lineNumber === "number") {
            lineno = err.lineNumber >>> 0;
          } else if ("lineno" in err && typeof err.lineno === "number") {
            lineno = err.lineno >>> 0;
          }
          if ("columnNumber" in err && typeof err.columnNumber === "number") {
            colno = err.columnNumber >>> 0;
          } else if ("colno" in err && typeof err.colno === "number") {
            colno = err.colno >>> 0;
          }
        } else {
          msg = _String(err);
        }
      } catch (_e) {
        msg = "";
      }
      const ev = new ErrorEvent(_trustedErrorEventToken, {
        message: msg,
        filename,
        lineno,
        colno,
        error: err,
      });
      const etSt = _wmGet(_etState, _g);
      if (etSt) {
        dispatchEventInternal(_g, etSt, ev);
      }
      const evSt = _wmGet(_eventState, ev);
      return evSt ? evSt.defaultPrevented : false;
    } finally {
      _inReportException = false;
    }
  }

  if (typeof ops.setErrorReportHook === "function") {
    ops.setErrorReportHook(reportException);
  }

  function reportError(e: any): void {
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to execute 'reportError': 1 argument required, but only 0 present."
      );
    }
    reportException(e);
  }
  _defineGlobalMethod("reportError", reportError, 1);

  const MAX_PENDING_REJECTIONS = 512;
  const _pendingRejections: any = _arrNew();
  _pendingRejections.length = 0;
  const _notifiedUnhandled = new _WeakSet();
  let _activeDrainBatch: any = null;

  function removePendingRejection(promise: any): boolean {
    const len = _pendingRejections.length;
    for (let i = 0; i < len; i++) {
      if (_pendingRejections[i].promise === promise) {
        for (let j = i; j + 1 < len; j++) {
          _pendingRejections[j] = _pendingRejections[j + 1];
        }
        _pendingRejections[len - 1] = undefined;
        _pendingRejections.length = len - 1;
        return true;
      }
    }
    return false;
  }

  function markActiveDrainHandled(promise: any): boolean {
    let cur = _activeDrainBatch;
    while (cur !== null) {
      const len = cur.length;
      for (let i = 0; i < len; i++) {
        const item = cur[i];
        if (item && !item.handled && item.promise === promise) {
          item.handled = true;
          return true;
        }
      }
      cur = cur.prev;
    }
    return false;
  }

  function handlePromiseRejectionHook(promise: any, reason: any, kind: number): void {
    if (kind === 0) {
      // Unhandled rejection observed during this checkpoint.
      const len = _pendingRejections.length;
      for (let i = 0; i < len; i++) {
        if (_pendingRejections[i].promise === promise) return;
      }
      if (len >= MAX_PENDING_REJECTIONS) return;
      _pendingRejections[len] = { promise, reason, handled: false };
      _pendingRejections.length = len + 1;
      return;
    }
    if (kind === 1) {
      // Rejection was handled.
      if (removePendingRejection(promise) || markActiveDrainHandled(promise)) {
        // Handled before its unhandledrejection event was dispatched; suppress both events.
        return;
      }
      if (_wsHas(_notifiedUnhandled, promise)) {
        _wsDelete(_notifiedUnhandled, promise);
        if (typeof _opsQueueTask === "function") {
          try {
            _opsQueueTask(function (): void {
              const etSt = _wmGet(_etState, _g);
              if (!etSt) return;
              const ev = new PromiseRejectionEvent(_trustedPromiseRejectionEventToken, {
                type: "rejectionhandled",
                promise,
                reason,
                cancelable: false,
              });
              dispatchEventInternal(_g, etSt, ev);
            });
          } catch (_e) {
            // Do not abort microtask checkpoint if scheduler task queue is unavailable.
          }
        }
      }
      return;
    }
    if (kind === -1) {
      // Microtask checkpoint end: drain pending unhandled rejections.
      const len = _pendingRejections.length;
      if (len === 0) return;
      const batch: any = _arrNew();
      batch.length = len;
      batch.prev = _activeDrainBatch;
      for (let i = 0; i < len; i++) {
        batch[i] = _pendingRejections[i];
        _pendingRejections[i] = undefined;
      }
      _pendingRejections.length = 0;
      _activeDrainBatch = batch;
      const etSt = _wmGet(_etState, _g);
      try {
        for (let i = 0; i < len; i++) {
          const item = batch[i];
          batch[i] = undefined;
          if (!item || item.handled) continue;
          _wsAdd(_notifiedUnhandled, item.promise);
          const ev = new PromiseRejectionEvent(_trustedPromiseRejectionEventToken, {
            type: "unhandledrejection",
            promise: item.promise,
            reason: item.reason,
            cancelable: true,
          });
          if (etSt) {
            dispatchEventInternal(_g, etSt, ev);
          }
          const evSt = _wmGet(_eventState, ev);
          if (!evSt || !evSt.defaultPrevented) {
            if (typeof _opsPushLog === "function") {
              try {
                _opsPushLog(3, "Unhandled promise rejection: " + safeDiagnosticString(item.reason));
              } catch (_e) {
                // Ignore logging failure.
              }
            }
          }
        }
      } finally {
        _activeDrainBatch = batch.prev;
      }
    }
  }

  if (typeof ops.setPromiseRejectionHook === "function") {
    ops.setPromiseRejectionHook(handlePromiseRejectionHook);
  }

  // Install global event handlers on globalThis (HTML §8.1.7.2).
  defineEventHandler(_g, "error", { isGlobal: true, isOnError: true });
  defineEventHandler(_g, "unhandledrejection", { isGlobal: true });
  defineEventHandler(_g, "rejectionhandled", { isGlobal: true });

  // Publish helpers on private `ops._` for Streams / Fetch / timers / MessageChannel / PerformanceObserver.
  W.Event = Event;
  W.CustomEvent = CustomEvent;
  W.ErrorEvent = ErrorEvent;
  W.MessageEvent = MessageEvent;
  W.CloseEvent = CloseEvent;
  W.PromiseRejectionEvent = PromiseRejectionEvent;
  W.EventTarget = EventTarget;
  W.AbortController = AbortController;
  W.AbortSignal = AbortSignal;
  function createTrustedEvent(type: string): any {
    return new Event(_trustedEventToken, type);
  }

  function createTrustedCloseEvent(type: string, init?: any): any {
    const wasClean = !!(init && init.wasClean);
    const code = init && init.code !== undefined ? init.code : 0;
    const reason = init && init.reason !== undefined ? init.reason : "";
    return new CloseEvent(_trustedCloseEventToken, { type, wasClean, code, reason });
  }

  W.defineEventHandler = defineEventHandler;
  W.reportException = reportException;
  W.reportError = reportError;
  W.createTrustedEvent = createTrustedEvent;
  W.createTrustedCloseEvent = createTrustedCloseEvent;
  W.createTrustedMessageEvent = createTrustedMessageEvent;
  W.isAbortSignal = isAbortSignal;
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
