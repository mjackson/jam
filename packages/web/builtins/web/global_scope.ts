// Worker Global Scope hierarchy (`WorkerGlobalScope`, `DedicatedWorkerGlobalScope`),
// minimal `Navigator` (WinterTC ECMA-429 `userAgent` only), and standard global attributes
// (`self`, `isSecureContext`, `origin`, `navigator`).
// Pure precompiled TypeScript built on captured primordials (`ops._`).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _WeakSet = W.WeakSet;
  const _wsAdd = W.wsAdd;
  const _wsHas = W.wsHas;
  const _objectCreate = W.objectCreate;
  const _defineProperty = W.defineProperty;
  const _setProtoOf = W.setProtoOf;
  const _safeCall = W.call;
  const _checkGlobalThis = W.checkGlobalThis;
  const _defineGlobalMethod = W.defineGlobalMethod;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebAccessor = W.defineWebAccessor;
  const _registerNonSerializable = W.registerNonSerializable;
  const _EventTarget = W.EventTarget;

  // ---- WorkerGlobalScope & DedicatedWorkerGlobalScope ----
  function WorkerGlobalScope(this: any): void {
    throw new _TypeError("Illegal constructor");
  }
  _setProtoOf(WorkerGlobalScope, _EventTarget);
  _defineWebInterface(WorkerGlobalScope, "WorkerGlobalScope", _EventTarget.prototype);
  _defineProperty(WorkerGlobalScope, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function DedicatedWorkerGlobalScope(this: any): void {
    throw new _TypeError("Illegal constructor");
  }
  _setProtoOf(DedicatedWorkerGlobalScope, WorkerGlobalScope);
  _defineWebInterface(
    DedicatedWorkerGlobalScope,
    "DedicatedWorkerGlobalScope",
    WorkerGlobalScope.prototype
  );
  _defineProperty(DedicatedWorkerGlobalScope, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  // Wire globalThis -> DedicatedWorkerGlobalScope.prototype -> WorkerGlobalScope.prototype -> EventTarget.prototype.
  // EventTarget WeakMap state on globalThis is keyed by object identity and remains intact.
  try {
    _setProtoOf(_g, DedicatedWorkerGlobalScope.prototype);
  } catch (_e) {
    // Fallback if global prototype is already immutable.
  }

  function defineWorkerGlobalGetter(name: string, getter: any): void {
    const holder = {
      g(this: any): any {
        const self = _checkGlobalThis(this, name);
        return _safeCall(getter, self);
      },
    };
    _defineWebGetter(WorkerGlobalScope.prototype, name, holder.g);
  }

  function defineWorkerGlobalReplaceable(name: string, getter: any): void {
    const holder = {
      g(this: any): any {
        const self = _checkGlobalThis(this, name);
        return _safeCall(getter, self);
      },
      s(this: any, value: any): void {
        const self = _checkGlobalThis(this, name);
        const desc: any = _objectCreate(null);
        desc.value = value;
        desc.writable = true;
        desc.enumerable = true;
        desc.configurable = true;
        _defineProperty(self, name, desc);
      },
    };
    _defineWebAccessor(WorkerGlobalScope.prototype, name, holder.g, holder.s);
  }

  // ---- Minimal Navigator (WinterTC ECMA-429: userAgent only) ----
  const _navigatorBrand = new _WeakSet();
  const _navigatorToken = _objectCreate(null);

  function Navigator(this: any): void {
    if (arguments.length === 1 && arguments[0] === _navigatorToken) {
      _wsAdd(_navigatorBrand, this);
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(Navigator, "Navigator", _ObjectProto);
  _defineProperty(Navigator, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  const _navUserAgentHolder = {
    userAgent(this: any): string {
      if (!_wsHas(_navigatorBrand, this)) {
        throw new _TypeError("Illegal invocation");
      }
      return "Jam";
    },
  };
  _defineWebGetter(Navigator.prototype, "userAgent", _navUserAgentHolder.userAgent);

  const _navigatorSingleton = new Navigator(_navigatorToken);

  _registerNonSerializable(function (v: any): boolean {
    return _wsHas(_navigatorBrand, v);
  });

  // ---- Standard WorkerGlobalScope attributes (WebIDL implicit-this compliant) ----
  defineWorkerGlobalGetter("self", function (): any {
    return _g;
  });
  defineWorkerGlobalGetter("isSecureContext", function (): boolean {
    return true;
  });
  defineWorkerGlobalReplaceable("origin", function (): string {
    return "null";
  });
  defineWorkerGlobalGetter("navigator", function (): any {
    return _navigatorSingleton;
  });

  // DedicatedWorkerGlobalScope [Global] operation required by WPT testharness.js
  // DedicatedWorkerTestEnvironment (no-op when running without a parent worker host).
  function postMessage(message: any): void {
    void message;
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to execute 'postMessage': 1 argument required, but only 0 present."
      );
    }
  }
  _defineGlobalMethod("postMessage", postMessage, 1);

  // Publish on private `ops._` for downstream builtins.
  W.WorkerGlobalScope = WorkerGlobalScope;
  W.DedicatedWorkerGlobalScope = DedicatedWorkerGlobalScope;
  W.Navigator = Navigator;
  W.defineWorkerGlobalGetter = defineWorkerGlobalGetter;
  W.defineWorkerGlobalReplaceable = defineWorkerGlobalReplaceable;
});
