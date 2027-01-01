// Adversarial ops-isolation, primordial-tampering, and 1,000-iteration handle-leak fixture.
(() => {
  // 1. Verify no internal op bridges leaked onto globalThis.
  const forbidden = ["ops", "__jam_ops", "__jamOps", "__jam_builtins", "__jamCryptoDispatch", "__jamCompressDispatch", "__jamIntlDispatch", "__jamTemporalDispatch", "TemporalInternal", "IntlInternal"];
  for (const k of forbidden) {
    if (k in globalThis) return "LEAK_" + k;
  }

  // 2. Verify Performance extends EventTarget and is monotonic.
  if (!(performance instanceof EventTarget)) return "PERF_NOT_ET";
  if (!(performance instanceof Performance)) return "PERF_NOT_INST";
  const t0 = performance.now();
  const t1 = performance.now();
  if (!(t0 > 0) || !(t1 >= t0)) return "PERF_MONO";
  let etOk = false;
  performance.addEventListener("jam-test", () => { etOk = true; }, { once: true });
  performance.dispatchEvent(new Event("jam-test"));
  if (!etOk) return "PERF_ET";
  let perfCtorThrew = false;
  try { new Performance(); } catch (e) { perfCtorThrew = e instanceof TypeError; }
  if (!perfCtorThrew) return "PERF_CTOR";

  // Capture pristine helpers for assertions before aggressive primordial tampering.
  const _origDefProp = Object.defineProperty;
  const _origGetOwnPropDesc = Object.getOwnPropertyDescriptor;
  const _origGetProtoOf = Object.getPrototypeOf;
  const _origHasOwn = Object.hasOwn;
  const _origIsFrozen = Object.isFrozen;
  const _origCreate = Object.create;
  const _origIsArray = Array.isArray;
  const _call = Function.prototype.call.bind(Function.prototype.call);
  const _origEtAdd = EventTarget.prototype.addEventListener;
  const _origEtRemove = EventTarget.prototype.removeEventListener;
  const _origEtDispatch = EventTarget.prototype.dispatchEvent;
  const _isDC = (e) => e instanceof DOMException && e.name === "DataCloneError" && e.code === 25;
  const _throwsTE = (fn) => {
    try { fn(); return false; } catch (e) { return e instanceof TypeError; }
  };
  const _throwsDC = (fn) => {
    try { fn(); return false; } catch (e) { return _isDC(e); }
  };
  const _expectGetterBrand = (proto, prop, recv) => {
    const desc = _origGetOwnPropDesc(proto, prop);
    if (!desc || typeof desc.get !== "function") return false;
    return _throwsTE(() => _call(desc.get, recv));
  };
  const _expectSetterBrand = (proto, prop, recv, val) => {
    const desc = _origGetOwnPropDesc(proto, prop);
    if (!desc || typeof desc.set !== "function") return false;
    return _throwsTE(() => _call(desc.set, recv, val));
  };
  const _expectSetter0Arg = (proto, prop, recv) => {
    const desc = _origGetOwnPropDesc(proto, prop);
    if (!desc || typeof desc.set !== "function") return false;
    return _throwsTE(() => _call(desc.set, recv));
  };
  function _expectMethodBrand(proto, name, recv, a1, a2) {
    const desc = _origGetOwnPropDesc(proto, name);
    if (!desc || typeof desc.value !== "function") return false;
    const fn = desc.value;
    if (arguments.length >= 5) return _throwsTE(() => _call(fn, recv, a1, a2));
    if (arguments.length >= 4) return _throwsTE(() => _call(fn, recv, a1));
    return _throwsTE(() => _call(fn, recv));
  }

  // 2b. Verify WorkerGlobalScope / DedicatedWorkerGlobalScope / Navigator hierarchy & descriptors.
  if (self !== globalThis) return "GS_SELF";
  if (isSecureContext !== true) return "GS_SECURE";
  if (origin !== "null") return "GS_ORIGIN";
  if (!(globalThis instanceof DedicatedWorkerGlobalScope)) return "GS_DWGS_INST";
  if (!(globalThis instanceof WorkerGlobalScope)) return "GS_WGS_INST";
  if (!(globalThis instanceof EventTarget)) return "GS_ET_INST";
  if (_origGetProtoOf(globalThis) !== DedicatedWorkerGlobalScope.prototype) return "GS_PROTO_1";
  if (_origGetProtoOf(DedicatedWorkerGlobalScope.prototype) !== WorkerGlobalScope.prototype) return "GS_PROTO_2";
  if (_origGetProtoOf(WorkerGlobalScope.prototype) !== EventTarget.prototype) return "GS_PROTO_3";
  if (!_throwsTE(() => new WorkerGlobalScope())) return "GS_WGS_CTOR";
  if (!_throwsTE(() => new DedicatedWorkerGlobalScope())) return "GS_DWGS_CTOR";
  if (!_throwsTE(() => new Navigator())) return "GS_NAV_CTOR";
  if (!(navigator instanceof Navigator) || navigator.userAgent !== "Jam") return "GS_NAV_UA";
  if ("language" in navigator || "languages" in navigator || "platform" in navigator || "hardwareConcurrency" in navigator) {
    return "GS_NAV_BROWSER_LEAK";
  }
  if (navigator.language !== undefined || navigator.platform !== undefined || navigator.hardwareConcurrency !== undefined) {
    return "GS_NAV_BROWSER_VAL";
  }
  if (!_throwsDC(() => structuredClone(navigator))) return "GS_NAV_CLONE";

  // Incompatible receiver TypeError on Object.create(globalThis) and {}.
  const fakeGlobal = _origCreate(globalThis);
  const badRecvs = [fakeGlobal, {}];
  const wgsGetters = ["self", "isSecureContext", "origin", "navigator", "onerror", "onunhandledrejection", "onrejectionhandled"];
  for (let i = 0; i < wgsGetters.length; i++) {
    const desc = _origGetOwnPropDesc(WorkerGlobalScope.prototype, wgsGetters[i]);
    if (!desc || typeof desc.get !== "function") return "GS_DESC_" + wgsGetters[i];
    for (let j = 0; j < badRecvs.length; j++) {
      if (!_throwsTE(() => _call(desc.get, badRecvs[j]))) return "GS_RECV_GET_" + wgsGetters[i];
    }
    if (typeof desc.set === "function") {
      for (let j = 0; j < badRecvs.length; j++) {
        if (!_throwsTE(() => _call(desc.set, badRecvs[j], null))) return "GS_RECV_SET_" + wgsGetters[i];
      }
      // 0-arg setter must throw TypeError.
      if (!_throwsTE(() => _call(desc.set, globalThis))) return "GS_SET_0ARG_" + wgsGetters[i];
    }
  }
  for (let j = 0; j < badRecvs.length; j++) {
    if (!_expectMethodBrand(WorkerGlobalScope.prototype, "btoa", badRecvs[j], "a")) return "GS_RECV_BTOA";
    if (!_expectMethodBrand(WorkerGlobalScope.prototype, "atob", badRecvs[j], "YQ==")) return "GS_RECV_ATOB";
    if (!_expectMethodBrand(WorkerGlobalScope.prototype, "reportError", badRecvs[j], new Error("x"))) return "GS_RECV_REPORTERR";
  }
  if (!_expectGetterBrand(Navigator.prototype, "userAgent", {})) return "GS_NAV_RECV_OBJ";
  if (!_expectGetterBrand(Navigator.prototype, "userAgent", _origCreate(navigator))) return "GS_NAV_RECV_SUB";

  // 3. Tamper with primordials aggressively before running every Web API.
  const _proto0Desc = {
    __proto__: null,
    set() { throw new Error("protoIdx0Set"); },
    configurable: true,
  };
  _origDefProp(Object.prototype, 0, _proto0Desc);
  let leakedThis = null;
  Function.prototype.apply = function () { leakedThis = this; throw new Error("apply"); };
  Function.prototype.call = function () { throw new Error("call"); };
  Array.prototype.push = () => { throw new Error("push"); };
  Array.prototype.sort = () => { throw new Error("sort"); };
  Object.defineProperty = () => { throw new Error("defProp"); };
  Object.prototype["content-type"] = "text/evil";
  Object.prototype.get = () => { throw new Error("protoGet"); };
  Object.prototype.set = () => { throw new Error("protoSet"); };
  Object.prototype.value = "polluted";
  Object.prototype.writable = false;
  Object.prototype.enumerable = true;
  RegExp.prototype.exec = () => { throw new Error("exec"); };
  String.prototype.slice = () => "evil";
  String.prototype.charCodeAt = () => 65;
  String.prototype.toLowerCase = () => "evil";
  Promise.prototype.then = () => { throw new Error("then"); };
  Map.prototype.get = () => { throw new Error("mapGet"); };

  // 4. Smoke-check all Web APIs under hostile primordials.
  // 4a. origin [Replaceable] under tampered Object.defineProperty & Object.prototype pollution.
  if (self !== globalThis || isSecureContext !== true || origin !== "null" || navigator.userAgent !== "Jam") {
    return "TAMPER_GS_ATTR";
  }
  globalThis.origin = "https://replaced.example";
  if (!_origHasOwn(globalThis, "origin") || globalThis.origin !== "https://replaced.example") {
    return "TAMPER_ORIGIN_REPLACE";
  }
  delete globalThis.origin;
  if (_origHasOwn(globalThis, "origin") || globalThis.origin !== "null") {
    return "TAMPER_ORIGIN_RESTORE";
  }

  // 4b. MessageEvent, CloseEvent, PromiseRejectionEvent & global event handlers under tampering.
  const chEv = new MessageChannel();
  const meDef = new MessageEvent("msg");
  if (meDef.data !== null || meDef.origin !== "" || meDef.lastEventId !== "" || meDef.source !== null || !_origIsArray(meDef.ports) || meDef.ports.length !== 0 || !_origIsFrozen(meDef.ports)) {
    return "TAMPER_ME_DEF";
  }
  const meFull = new MessageEvent("msg", { data: { k: 1 }, origin: "https://a.test", lastEventId: "id-1", source: chEv.port1, ports: [chEv.port2] });
  if (meFull.data.k !== 1 || meFull.origin !== "https://a.test" || meFull.lastEventId !== "id-1" || meFull.source !== chEv.port1 || meFull.ports.length !== 1 || meFull.ports[0] !== chEv.port2 || !_origIsFrozen(meFull.ports)) {
    return "TAMPER_ME_FULL";
  }
  meDef.initMessageEvent("m2", true, true, "hi", "https://b.test", "id-2", chEv.port1, [chEv.port2]);
  if (meDef.type !== "m2" || !meDef.bubbles || !meDef.cancelable || meDef.data !== "hi" || meDef.origin !== "https://b.test" || meDef.lastEventId !== "id-2" || meDef.source !== chEv.port1 || meDef.ports[0] !== chEv.port2) {
    return "TAMPER_ME_INIT";
  }
  if (!_throwsTE(() => new MessageEvent("m", { source: {} }))) return "TAMPER_ME_BAD_SRC";
  if (!_throwsTE(() => new MessageEvent("m", { ports: [{}] }))) return "TAMPER_ME_BAD_PORT";
  const plainEv = new Event("plain");
  for (const prop of ["data", "origin", "lastEventId", "source", "ports"]) {
    if (!_expectGetterBrand(MessageEvent.prototype, prop, {}) || !_expectGetterBrand(MessageEvent.prototype, prop, plainEv)) {
      return "TAMPER_ME_BRAND_" + prop;
    }
  }
  if (!_expectMethodBrand(MessageEvent.prototype, "initMessageEvent", {}, "x")) return "TAMPER_ME_BRAND_INIT";

  const ceDef = new CloseEvent("close");
  if (ceDef.wasClean !== false || ceDef.code !== 0 || ceDef.reason !== "") return "TAMPER_CE_DEF";
  const ceFull = new CloseEvent("close", { wasClean: 1, code: 65536 + 1000, reason: "bye" });
  if (ceFull.wasClean !== true || ceFull.code !== 1000 || ceFull.reason !== "bye") return "TAMPER_CE_FULL";
  for (const prop of ["wasClean", "code", "reason"]) {
    if (!_expectGetterBrand(CloseEvent.prototype, prop, {}) || !_expectGetterBrand(CloseEvent.prototype, prop, plainEv)) {
      return "TAMPER_CE_BRAND_" + prop;
    }
  }

  const dummyP = Promise.resolve(1);
  if (!_throwsTE(() => new PromiseRejectionEvent("unhandledrejection"))) return "TAMPER_PRE_1ARG";
  if (!_throwsTE(() => new PromiseRejectionEvent("unhandledrejection", { promise: {} }))) return "TAMPER_PRE_NOTP";
  const preEv = new PromiseRejectionEvent("unhandledrejection", { promise: dummyP, reason: "boom", cancelable: true });
  if (preEv.promise !== dummyP || preEv.reason !== "boom" || !preEv.cancelable) return "TAMPER_PRE_VAL";
  for (const prop of ["promise", "reason"]) {
    if (!_expectGetterBrand(PromiseRejectionEvent.prototype, prop, {}) || !_expectGetterBrand(PromiseRejectionEvent.prototype, prop, plainEv)) {
      return "TAMPER_PRE_BRAND_" + prop;
    }
  }
  // Events / EventTarget / AbortController are non-serializable (DataCloneError).
  if (!_throwsDC(() => structuredClone(meFull))) return "TAMPER_CLONE_ME";
  if (!_throwsDC(() => structuredClone(ceFull))) return "TAMPER_CLONE_CE";
  if (!_throwsDC(() => structuredClone(preEv))) return "TAMPER_CLONE_PRE";
  if (!_throwsDC(() => structuredClone(new ErrorEvent("error")))) return "TAMPER_CLONE_EE";
  if (!_throwsDC(() => structuredClone(new EventTarget()))) return "TAMPER_CLONE_ET";

  // Global event handler slot ordering, 5-arg onerror cancellation, and listener exception + re-entrancy guard.
  let orderLog = "";
  const errF1 = () => { orderLog += "f1,"; };
  const errF2 = () => { orderLog += "f2,"; };
  let onErrArgsOk = false;
  addEventListener("error", errF1);
  globalThis.onerror = () => { orderLog += "h1,"; };
  addEventListener("error", errF2);
  globalThis.onerror = (msg, file, line, col, err) => {
    onErrArgsOk = msg === "m" && file === "f.js" && line === 12 && col === 3 && err === "eObj";
    orderLog += "h2,";
    return true;
  };
  const ee1 = new ErrorEvent("error", { cancelable: true, message: "m", filename: "f.js", lineno: 12, colno: 3, error: "eObj" });
  dispatchEvent(ee1);
  if (orderLog !== "f1,h2,f2," || !onErrArgsOk || !ee1.defaultPrevented) {
    return "TAMPER_ONERROR_SLOT1:" + orderLog;
  }
  // Non-function coerces to null and removes slot; re-setting appends at end.
  globalThis.onerror = 123;
  if (globalThis.onerror !== null) return "TAMPER_ONERROR_NONFN";
  globalThis.onerror = () => { orderLog += "h3,"; };
  orderLog = "";
  dispatchEvent(new ErrorEvent("error"));
  if (orderLog !== "f1,f2,h3,") return "TAMPER_ONERROR_SLOT2:" + orderLog;
  removeEventListener("error", errF1);
  removeEventListener("error", errF2);
  globalThis.onerror = null;

  // Slot ordering & return-false cancellation for onunhandledrejection and onrejectionhandled.
  for (const kind of ["unhandledrejection", "rejectionhandled"]) {
    const prop = "on" + kind;
    let lg = "";
    const l1 = () => { lg += "a,"; };
    const l2 = () => { lg += "b,"; };
    addEventListener(kind, l1);
    globalThis[prop] = () => { lg += "h1,"; };
    addEventListener(kind, l2);
    globalThis[prop] = () => { lg += "h2,"; return false; };
    const ev1 = new PromiseRejectionEvent(kind, { promise: dummyP, reason: "r", cancelable: true });
    dispatchEvent(ev1);
    if (lg !== "a,h2,b," || !ev1.defaultPrevented) return "TAMPER_SLOT_" + kind;
    globalThis[prop] = null;
    globalThis[prop] = () => { lg += "h3,"; };
    lg = "";
    dispatchEvent(new PromiseRejectionEvent(kind, { promise: dummyP, reason: "r" }));
    if (lg !== "a,b,h3,") return "TAMPER_SLOT2_" + kind;
    removeEventListener(kind, l1);
    removeEventListener(kind, l2);
    globalThis[prop] = null;
  }

  // Listener exception reporting + re-entrancy guard.
  const reported = _origCreate(null);
  let reportedLen = 0;
  const sentinelErr1 = new Error("listener-boom");
  const sentinelErr2 = new Error("reentrant-boom");
  const sentinelErr3 = new Error("after-reentry");
  let reentryAttempted = false;
  const errCatcher = (ev) => {
    reported[reportedLen++] = ev.error;
    if (!ev.isTrusted) reported[reportedLen++] = "UNTRUSTED";
    if (ev.error === sentinelErr1 && !reentryAttempted) {
      reentryAttempted = true;
      reportError(sentinelErr2);
      throw sentinelErr2;
    }
  };
  addEventListener("error", errCatcher);
  const etThrow = new EventTarget();
  let secondListenerRan = false;
  etThrow.addEventListener("go", () => { throw sentinelErr1; });
  etThrow.addEventListener("go", () => { secondListenerRan = true; });
  etThrow.dispatchEvent(new Event("go"));
  if (!secondListenerRan || reportedLen !== 1 || reported[0] !== sentinelErr1) {
    removeEventListener("error", errCatcher);
    return "TAMPER_REENTRY_1";
  }
  // Guard must reset cleanly after re-entrant throw so subsequent reportError dispatches.
  reportError(sentinelErr3);
  removeEventListener("error", errCatcher);
  if (reportedLen !== 2 || reported[1] !== sentinelErr3) return "TAMPER_REENTRY_2";
  chEv.port1.close();
  chEv.port2.close();

  // 4c. MessageChannel / MessagePort under Array.prototype & EventTarget.prototype tampering.
  const savedArrIterEarly = Array.prototype[Symbol.iterator];
  EventTarget.prototype.addEventListener = () => { throw new Error("etAdd"); };
  EventTarget.prototype.removeEventListener = () => { throw new Error("etRem"); };
  EventTarget.prototype.dispatchEvent = () => { throw new Error("etDisp"); };
  if (!_throwsTE(() => MessageChannel())) return "TAMPER_MC_NONEW";
  if (!_throwsTE(() => new MessagePort())) return "TAMPER_MP_CTOR";
  const mc1 = new MessageChannel();
  const mc2 = new MessageChannel();
  if (!(mc1.port1 instanceof MessagePort) || !(mc1.port2 instanceof EventTarget)) return "TAMPER_MC_INST";
  if (!_expectGetterBrand(MessageChannel.prototype, "port1", {})) return "TAMPER_MC_BRAND1";
  if (!_expectGetterBrand(MessageChannel.prototype, "port2", {})) return "TAMPER_MC_BRAND2";
  if (!_expectMethodBrand(MessagePort.prototype, "postMessage", {}, 1)) return "TAMPER_MP_BRAND_PM";
  if (!_expectMethodBrand(MessagePort.prototype, "start", {})) return "TAMPER_MP_BRAND_ST";
  if (!_expectMethodBrand(MessagePort.prototype, "close", {})) return "TAMPER_MP_BRAND_CL";
  for (const hName of ["onmessage", "onmessageerror"]) {
    if (!_expectGetterBrand(MessagePort.prototype, hName, {})) return "TAMPER_MP_BRAND_G_" + hName;
    if (!_expectSetterBrand(MessagePort.prototype, hName, {}, null)) return "TAMPER_MP_BRAND_S_" + hName;
    if (!_expectSetter0Arg(MessagePort.prototype, hName, mc1.port1)) return "TAMPER_MP_0ARG_" + hName;
  }
  if (!_throwsTE(() => mc1.port1.postMessage())) return "TAMPER_MP_PM_0ARG";
  // postMessage(undefined) succeeds.
  mc1.port1.postMessage(undefined);
  // Self-transfer throws DataCloneError atomically without detaching other buffers or neutering self.
  const atomBuf = new Uint8Array([1, 2, 3, 4]).buffer;
  if (!_throwsDC(() => mc1.port1.postMessage({ a: atomBuf }, [atomBuf, mc1.port1]))) return "TAMPER_MP_SELF_XFER";
  if (atomBuf.byteLength !== 4) return "TAMPER_MP_SELF_DETACHED";
  // Port transfer neuters transferred port (mc2.port1) cleanly.
  mc1.port1.postMessage({ p: mc2.port1 }, [mc2.port1]);
  if (!_throwsDC(() => mc1.port1.postMessage({ p: mc2.port1 }, [mc2.port1]))) return "TAMPER_MP_NEUTERED";
  if (!_throwsDC(() => structuredClone(mc1.port1))) return "TAMPER_MP_CLONE";
  if (!_throwsDC(() => structuredClone(mc1))) return "TAMPER_MC_CLONE";
  // Doomed peer transfer runs transfer (detaches atomBuf and neuters mc1.port2) without throwing.
  mc1.port1.postMessage({ b: atomBuf, peer: mc1.port2 }, [atomBuf, mc1.port2]);
  if (atomBuf.byteLength !== 0) return "TAMPER_MP_DOOMED_BUF";
  if (!_throwsDC(() => mc1.port1.postMessage({ peer: mc1.port2 }, [mc1.port2]))) return "TAMPER_MP_DOOMED_PEER";
  // Verify onmessage setter works even with tampered EventTarget.prototype & Array.prototype[Symbol.iterator].
  const mc3 = new MessageChannel();
  const abSet = new Uint8Array([9, 8]).buffer;
  const abSetTransfer = new Set();
  abSetTransfer.add(abSet);
  Array.prototype[Symbol.iterator] = () => { throw new Error("arrIter"); };
  mc3.port1.postMessage({ ab: abSet }, { transfer: abSetTransfer });
  if (abSet.byteLength !== 0) return "TAMPER_MP_SET_XFER";
  mc3.port1.onmessage = () => {};
  if (typeof mc3.port1.onmessage !== "function") return "TAMPER_MP_ONMSG";
  mc3.port1.onmessage = null;
  mc1.port1.close();
  mc1.port2.close();
  mc2.port1.close();
  mc2.port2.close();
  mc3.port1.close();
  mc3.port2.close();
  Array.prototype[Symbol.iterator] = savedArrIterEarly;
  EventTarget.prototype.addEventListener = _origEtAdd;
  EventTarget.prototype.removeEventListener = _origEtRemove;
  EventTarget.prototype.dispatchEvent = _origEtDispatch;

  // 4d. PerformanceEntry / Mark / Measure / Observer / 4096 FIFO ring cap under Array.prototype.sort tampering.
  if (!_throwsTE(() => new PerformanceEntry())) return "TAMPER_PE_CTOR";
  if (!_throwsTE(() => new PerformanceMeasure())) return "TAMPER_PMS_CTOR";
  if (!_throwsTE(() => new PerformanceObserverEntryList())) return "TAMPER_POEL_CTOR";
  if (!_throwsTE(() => PerformanceMark("x"))) return "TAMPER_PMK_NONEW";
  if (!_throwsTE(() => PerformanceObserver(() => {}))) return "TAMPER_PO_NONEW";
  const supTypes = PerformanceObserver.supportedEntryTypes;
  if (!_origIsArray(supTypes) || !_origIsFrozen(supTypes) || supTypes.length !== 2 || supTypes[0] !== "mark" || supTypes[1] !== "measure") {
    return "TAMPER_PO_SUP";
  }
  // BigInt & valueOf() -> BigInt must throw TypeError on startTime and duration.
  if (!_throwsTE(() => new PerformanceMark("bi1", { startTime: 1n }))) return "TAMPER_PMK_BIGINT";
  if (!_throwsTE(() => new PerformanceMark("bi2", { startTime: { valueOf() { return 1n; } } }))) return "TAMPER_PMK_BIGINT_VOF";
  if (!_throwsTE(() => performance.mark("bi3", { startTime: { valueOf() { return 1n; } } }))) return "TAMPER_PM_BIGINT_VOF";
  if (!_throwsTE(() => performance.measure("bi4", { start: 0, duration: { valueOf() { return 1n; } } }))) return "TAMPER_PMS_BIGINT_VOF";
  // Non-serializable detail throws DataCloneError.
  if (!_throwsDC(() => new PerformanceMark("bad-d", { detail: () => {} }))) return "TAMPER_PMK_DC_DETAIL";
  if (!_throwsDC(() => performance.measure("bad-d", { start: 0, end: 1, detail: () => {} }))) return "TAMPER_PMS_DC_DETAIL";

  performance.clearMarks();
  performance.clearMeasures();
  // Out-of-order startTimes must sort cleanly without touching tampered Array.prototype.sort.
  const mk30 = performance.mark("m30", { startTime: 30, detail: { n: 30 } });
  const mk10a = performance.mark("m10a", { startTime: 10 });
  const mk20 = performance.mark("m20", { startTime: 20 });
  const mk10b = performance.mark("m10b", { startTime: 10 });
  const ms15 = performance.measure("ms15", { start: 15, duration: 5, detail: { d: 5 } });
  const sortedMarks = performance.getEntriesByType("mark");
  if (sortedMarks.length !== 4 || sortedMarks[0] !== mk10a || sortedMarks[1] !== mk10b || sortedMarks[2] !== mk20 || sortedMarks[3] !== mk30) {
    return "TAMPER_PERF_SORT_MARK";
  }
  const sortedAll = performance.getEntries();
  if (sortedAll.length !== 5 || sortedAll[0] !== mk10a || sortedAll[1] !== mk10b || sortedAll[2] !== ms15 || sortedAll[3] !== mk20 || sortedAll[4] !== mk30) {
    return "TAMPER_PERF_SORT_ALL";
  }
  // Cross-class and plain-object brand checks + DataCloneError on performance objects.
  if (!_expectGetterBrand(PerformanceEntry.prototype, "name", {})) return "TAMPER_PE_BRAND";
  if (!_expectGetterBrand(PerformanceMark.prototype, "detail", ms15)) return "TAMPER_PMK_CROSS_BRAND";
  if (!_expectGetterBrand(PerformanceMeasure.prototype, "detail", mk30)) return "TAMPER_PMS_CROSS_BRAND";
  if (!_expectMethodBrand(PerformanceObserverEntryList.prototype, "getEntries", {})) return "TAMPER_POEL_BRAND";
  if (!_expectMethodBrand(Performance.prototype, "mark", {}, "x")) return "TAMPER_P_BRAND";
  const po = new PerformanceObserver(() => {});
  if (!_expectMethodBrand(PerformanceObserver.prototype, "observe", {}, { type: "mark" })) return "TAMPER_PO_BRAND";
  if (!_throwsTE(() => po.observe({}))) return "TAMPER_PO_EMPTY";
  if (!_throwsTE(() => po.observe({ entryTypes: ["mark"], type: "mark" }))) return "TAMPER_PO_BOTH";
  if (!_throwsTE(() => po.observe({ entryTypes: ["mark"], buffered: true }))) return "TAMPER_PO_BUF_ET";
  po.observe({ type: "mark", buffered: true });
  const taken = po.takeRecords();
  if (taken.length !== 4) return "TAMPER_PO_TAKE";
  let modErr = false;
  try { po.observe({ entryTypes: ["mark"] }); } catch (e) { modErr = e instanceof DOMException && e.name === "InvalidModificationError"; }
  if (!modErr) return "TAMPER_PO_MODERR";
  po.disconnect();
  if (!_throwsDC(() => structuredClone(performance))) return "TAMPER_CLONE_PERF";
  if (!_throwsDC(() => structuredClone(mk30))) return "TAMPER_CLONE_MK";
  if (!_throwsDC(() => structuredClone(ms15))) return "TAMPER_CLONE_MS";
  if (!_throwsDC(() => structuredClone(po))) return "TAMPER_CLONE_PO";

  // 4096 FIFO ring cap per entry type (marks & measures).
  performance.clearMarks();
  performance.clearMeasures();
  for (let i = 0; i < 4120; i++) {
    performance.mark("cap-m-" + i, { startTime: i + 1 });
  }
  const capMarks = performance.getEntriesByType("mark");
  if (capMarks.length !== 4096 || capMarks[0].name !== "cap-m-24" || capMarks[4095].name !== "cap-m-4119") {
    return "TAMPER_PERF_CAP_M:" + capMarks.length;
  }
  for (let i = 0; i < 4110; i++) {
    performance.measure("cap-ms-" + i, { start: i + 1, duration: 1 });
  }
  const capMeasures = performance.getEntriesByType("measure");
  if (capMeasures.length !== 4096 || capMeasures[0].name !== "cap-ms-14" || capMeasures[4095].name !== "cap-ms-4109") {
    return "TAMPER_PERF_CAP_MS:" + capMeasures.length;
  }
  if (performance.getEntries().length !== 8192) return "TAMPER_PERF_CAP_ALL";
  performance.clearMarks();
  performance.clearMeasures();
  if (performance.getEntries().length !== 0) return "TAMPER_PERF_CLEAR_ALL";

  // 4e. WebSocket, EventSource, Cache / CacheStorage / caches under hostile primordials.
  const _savedObjThen = _origGetOwnPropDesc(Object.prototype, "then");
  const _savedArr0 = _origGetOwnPropDesc(Array.prototype, 0);
  const _objThenThrow = {
    __proto__: null,
    get() { throw new Error("objProtoThen"); },
    configurable: true,
  };
  const _arr0Throw = {
    __proto__: null,
    set() { throw new Error("arrProtoIdx0Set"); },
    configurable: true,
  };
  _origDefProp(Object.prototype, "then", _objThenThrow);
  _origDefProp(Array.prototype, 0, _arr0Throw);

  // WebSocket constants (ctor & prototype, non-writable/non-configurable).
  for (const [cname, cval] of [["CONNECTING", 0], ["OPEN", 1], ["CLOSING", 2], ["CLOSED", 3]]) {
    const dc = _origGetOwnPropDesc(WebSocket, cname);
    const dp = _origGetOwnPropDesc(WebSocket.prototype, cname);
    if (!dc || dc.value !== cval || dc.writable !== false || dc.configurable !== false) return "TAMPER_WS_CTOR_CONST_" + cname;
    if (!dp || dp.value !== cval || dp.writable !== false || dp.configurable !== false) return "TAMPER_WS_PROTO_CONST_" + cname;
  }
  if (!_throwsTE(() => WebSocket("ws://example.test/"))) return "TAMPER_WS_NONEW";
  if (!_throwsTE(() => new WebSocket())) return "TAMPER_WS_0ARG";
  const _isDomErr = (fn, name) => {
    try { fn(); return false; } catch (e) { return e instanceof DOMException && e.name === name; }
  };
  // URL upgrade (http->ws, https->wss per WHATWG WebSockets) and scheme/fragment/subprotocol rejections.
  const wsUpHttp = new WebSocket("http://example.test/up");
  if (wsUpHttp.url !== "ws://example.test/up") return "TAMPER_WS_HTTP_UP";
  wsUpHttp.close(1000);
  const wsUpHttps = new WebSocket("https://example.test/up");
  if (wsUpHttps.url !== "wss://example.test/up") return "TAMPER_WS_HTTPS_UP";
  wsUpHttps.close(1000);
  if (!_isDomErr(() => new WebSocket("ftp://example.test/"), "SyntaxError")) return "TAMPER_WS_FTP";
  if (!_isDomErr(() => new WebSocket("data:text/plain,hi"), "SyntaxError")) return "TAMPER_WS_DATA";
  if (!_isDomErr(() => new WebSocket("ws://example.test/#frag"), "SyntaxError")) return "TAMPER_WS_FRAG";
  if (!_isDomErr(() => new WebSocket("ws://example.test/", ""), "SyntaxError")) return "TAMPER_WS_EMPTY_PROTO";
  if (!_isDomErr(() => new WebSocket("ws://example.test/", ["a", "a"]), "SyntaxError")) return "TAMPER_WS_DUP_PROTO";
  if (!_isDomErr(() => new WebSocket("ws://example.test/", "bad proto"), "SyntaxError")) return "TAMPER_WS_BAD_PROTO";
  if (!_isDomErr(() => new WebSocket("ws://[::1"), "SyntaxError")) return "TAMPER_WS_BAD_URL";
  // Brand checks on getters, setters, and methods.
  for (const prop of ["url", "readyState", "bufferedAmount", "extensions", "protocol", "binaryType", "onopen", "onerror", "onclose", "onmessage"]) {
    if (!_expectGetterBrand(WebSocket.prototype, prop, {})) return "TAMPER_WS_GBRAND_" + prop;
    if (!_expectGetterBrand(WebSocket.prototype, prop, plainEv)) return "TAMPER_WS_GBRAND_EV_" + prop;
  }
  for (const prop of ["binaryType", "onopen", "onerror", "onclose", "onmessage"]) {
    if (!_expectSetterBrand(WebSocket.prototype, prop, {}, null)) return "TAMPER_WS_SBRAND_" + prop;
  }
  if (!_expectMethodBrand(WebSocket.prototype, "send", {}, "x")) return "TAMPER_WS_BRAND_SEND";
  if (!_expectMethodBrand(WebSocket.prototype, "close", {})) return "TAMPER_WS_BRAND_CLOSE";
  // Valid instance checks under tampering.
  const wsAdv = new WebSocket("ws://example.test/adv", ["chat.v1"]);
  if (wsAdv.readyState !== 0 || wsAdv.binaryType !== "blob" || wsAdv.extensions !== "" || wsAdv.protocol !== "") {
    return "TAMPER_WS_INIT";
  }
  wsAdv.binaryType = "arraybuffer";
  if (wsAdv.binaryType !== "arraybuffer") return "TAMPER_WS_BT_AB";
  wsAdv.binaryType = "invalid";
  if (wsAdv.binaryType !== "arraybuffer") return "TAMPER_WS_BT_IGN";
  if (!_isDomErr(() => wsAdv.send("hello"), "InvalidStateError")) return "TAMPER_WS_SEND_CONN";
  // close() [Clamp] & reason > 123 UTF-8 bytes.
  if (!_isDomErr(() => wsAdv.close(1001), "InvalidAccessError")) return "TAMPER_WS_CLOSE_1001";
  if (!_isDomErr(() => wsAdv.close(NaN), "InvalidAccessError")) return "TAMPER_WS_CLOSE_NAN";
  if (!_isDomErr(() => wsAdv.close(65536), "InvalidAccessError")) return "TAMPER_WS_CLOSE_65536";
  if (!_isDomErr(() => wsAdv.close(-5), "InvalidAccessError")) return "TAMPER_WS_CLOSE_NEG";
  let bigReason = "";
  for (let i = 0; i < 124; i++) bigReason += "x";
  if (!_isDomErr(() => wsAdv.close(1000, bigReason), "SyntaxError")) return "TAMPER_WS_CLOSE_124B";
  // 42 * 3-byte UTF-8 chars = 126 bytes > 123 bytes.
  let bigUtf8 = "";
  for (let i = 0; i < 42; i++) bigUtf8 += "\u20AC";
  if (!_isDomErr(() => wsAdv.close(1000, bigUtf8), "SyntaxError")) return "TAMPER_WS_CLOSE_UTF8";
  if (!_throwsDC(() => structuredClone(wsAdv))) return "TAMPER_WS_CLONE";
  wsAdv.close(1000, "bye");
  if (wsAdv.readyState !== 2 && wsAdv.readyState !== 3) return "TAMPER_WS_CLOSED";

  // EventSource constants, brand checks, invalid URL/dict, DataCloneError, and tampering.
  for (const [cname, cval] of [["CONNECTING", 0], ["OPEN", 1], ["CLOSED", 2]]) {
    const dc = _origGetOwnPropDesc(EventSource, cname);
    const dp = _origGetOwnPropDesc(EventSource.prototype, cname);
    if (!dc || dc.value !== cval || dc.writable !== false || dc.configurable !== false) return "TAMPER_ES_CTOR_CONST_" + cname;
    if (!dp || dp.value !== cval || dp.writable !== false || dp.configurable !== false) return "TAMPER_ES_PROTO_CONST_" + cname;
  }
  if (!_throwsTE(() => EventSource("http://example.test/sse"))) return "TAMPER_ES_NONEW";
  if (!_throwsTE(() => new EventSource())) return "TAMPER_ES_0ARG";
  if (!_isDomErr(() => new EventSource("http://[::1"), "SyntaxError")) return "TAMPER_ES_BAD_URL";
  if (!_throwsTE(() => new EventSource("http://example.test/sse", 123))) return "TAMPER_ES_BAD_DICT";
  for (const prop of ["url", "withCredentials", "readyState", "onopen", "onmessage", "onerror"]) {
    if (!_expectGetterBrand(EventSource.prototype, prop, {})) return "TAMPER_ES_GBRAND_" + prop;
    if (!_expectGetterBrand(EventSource.prototype, prop, plainEv)) return "TAMPER_ES_GBRAND_EV_" + prop;
  }
  for (const prop of ["onopen", "onmessage", "onerror"]) {
    if (!_expectSetterBrand(EventSource.prototype, prop, {}, null)) return "TAMPER_ES_SBRAND_" + prop;
  }
  if (!_expectMethodBrand(EventSource.prototype, "close", {})) return "TAMPER_ES_BRAND_CLOSE";
  const esAdv = new EventSource("http://example.test/sse", { withCredentials: true });
  if (esAdv.url !== "http://example.test/sse" || esAdv.withCredentials !== true || esAdv.readyState !== 0) {
    esAdv.close();
    return "TAMPER_ES_INIT";
  }
  if (!_throwsDC(() => structuredClone(esAdv))) {
    esAdv.close();
    return "TAMPER_ES_CLONE";
  }
  esAdv.close();
  if (esAdv.readyState !== 2) return "TAMPER_ES_CLOSED";

  // Cache / CacheStorage / caches illegal ctors, DataCloneError, and Promise brand check return type.
  if (!_throwsTE(() => new Cache())) return "TAMPER_CACHE_CTOR";
  if (!_throwsTE(() => new CacheStorage())) return "TAMPER_CACHES_CTOR";
  if (!(caches instanceof CacheStorage)) return "TAMPER_CACHES_INST";
  if (!_throwsDC(() => structuredClone(caches))) return "TAMPER_CACHES_CLONE";
  for (const m of ["match", "matchAll", "add", "addAll", "put", "delete", "keys"]) {
    const desc = _origGetOwnPropDesc(Cache.prototype, m);
    if (!desc || typeof desc.value !== "function") return "TAMPER_CACHE_NO_M_" + m;
    const p = _call(desc.value, {}, "https://example.test/x", new Response("ok"));
    if (!(p instanceof Promise)) return "TAMPER_CACHE_BRAND_NOP_" + m;
  }
  for (const m of ["open", "has", "delete", "keys", "match"]) {
    const desc = _origGetOwnPropDesc(CacheStorage.prototype, m);
    if (!desc || typeof desc.value !== "function") return "TAMPER_CS_NO_M_" + m;
    const p = _call(desc.value, {}, "x");
    if (!(p instanceof Promise)) return "TAMPER_CS_BRAND_NOP_" + m;
  }
  if (_savedObjThen !== undefined) _origDefProp(Object.prototype, "then", _savedObjThen);
  else delete Object.prototype.then;
  if (_savedArr0 !== undefined) _origDefProp(Array.prototype, 0, _savedArr0);
  else delete Array.prototype[0];

  if (btoa("Man") !== "TWFu" || atob("TWFu") !== "Man") return "TAMPER_B64";
  const te = new TextEncoder();
  const td = new TextDecoder();
  if (td.decode(te.encode("hello world!")) !== "hello world!") return "TAMPER_ENC";
  const eiDst = new Uint8Array(8);
  const eiRes = te.encodeInto("abcdefg!", eiDst);
  if (eiRes.read !== 8 || eiRes.written !== 8 || td.decode(eiDst) !== "abcdefg!") return "TAMPER_ENC_INTO";
  const u = new URL("/a/b?k=v&m=1", "https://example.com");
  if (u.pathname !== "/a/b" || u.searchParams.get("k") !== "v") return "TAMPER_URL";
  u.search = "?k=v2";
  if (u.searchParams.get("k") !== "v2") return "TAMPER_URL_SEARCH";
  u.searchParams.set("k", "v3");
  if (u.search !== "?k=v3" || u.searchParams.get("k") !== "v3") return "TAMPER_URL_SP_SET";
  // Pre-existing out-of-scope: urlpattern.ts assigns `out[out.length] = ...` on real `[]` arrays.
  delete Object.prototype[0];
  const pat = new URLPattern({ pathname: "/users/:id" });
  const m = pat.exec("https://example.com/users/42");
  _origDefProp(Object.prototype, 0, _proto0Desc);
  if (!m || m.pathname.groups.id !== "42") return "TAMPER_URLPATTERN";
  const ev = new CustomEvent("ping", { detail: 7 });
  if (ev.detail !== 7 || ev.isTrusted !== false) return "TAMPER_EVENT";
  const ac = new AbortController();
  ac.abort("stop");
  if (!ac.signal.aborted || ac.signal.reason !== "stop") return "TAMPER_ABORT";
  const b = new Blob(["abc"], { type: "text/plain" });
  if (b.size !== 3 || b.type !== "text/plain" || b.slice(1).size !== 2) return "TAMPER_BLOB";
  const f = new File(["xyz"], "f.txt", { type: "text/plain" });
  if (f.name !== "f.txt" || f.size !== 3) return "TAMPER_FILE";
  const fd = new FormData();
  fd.append("k", "v");
  if (fd.get("k") !== "v") return "TAMPER_FD";
  const hdr = new Headers([["X-A", "1"]]);
  if (hdr.get("x-a") !== "1") return "TAMPER_HDR";
  const req = new Request("https://example.com/x", { headers: hdr });
  if (req.headers.get("x-a") !== "1") return "TAMPER_REQ";
  // Pre-existing out-of-scope: vendored QuickJS-NG JSON.stringify stack triggers Object.prototype[0] setter.
  delete Object.prototype[0];
  const res = Response.json({ ok: true });
  _origDefProp(Object.prototype, 0, _proto0Desc);
  if (res.status !== 200 || res.headers.get("content-type") !== "application/json") return "TAMPER_RES";
  const cloned = structuredClone({ a: [1, 2], d: new Date(123) });
  if (cloned.a[1] !== 2 || cloned.d.getTime() !== 123) return "TAMPER_CLONE";
  if (structuredClone(new DOMException("x", "AbortError")).name !== "AbortError") return "TAMPER_CLONE_DOM";
  if (typeof crypto.randomUUID() !== "string" || crypto.getRandomValues(new Uint8Array(8)).byteLength !== 8) return "TAMPER_CRYPTO";
  const savedArrIter = Array.prototype[Symbol.iterator];
  Array.prototype[Symbol.iterator] = () => { throw new Error("arrIter"); };
  if (!(new TextEncoderStream().readable instanceof ReadableStream)) return "TAMPER_TES";
  const teed = new ReadableStream().tee();
  if (!(teed[0] instanceof ReadableStream) || !(teed[1] instanceof ReadableStream)) return "TAMPER_TEE";
  if (!(new CompressionStream("gzip").readable instanceof ReadableStream)) return "TAMPER_CS";
  if (!(new DecompressionStream("deflate").writable instanceof WritableStream)) return "TAMPER_DS";
  Array.prototype[Symbol.iterator] = savedArrIter;
  if (leakedThis !== null) return "LEAKED_APPLY";

  // 4f. Temporal.*, Intl.*, and ECMA-402 prototype bridges under hostile primordials.
  const _cleanDesc = (d) => {
    if (!d) return undefined;
    const o = _origCreate(null);
    if (_origHasOwn(d, "get")) o.get = d.get;
    if (_origHasOwn(d, "set")) o.set = d.set;
    if (_origHasOwn(d, "value")) o.value = d.value;
    if (_origHasOwn(d, "writable")) o.writable = d.writable;
    if (_origHasOwn(d, "enumerable")) o.enumerable = d.enumerable;
    if (_origHasOwn(d, "configurable")) o.configurable = d.configurable;
    return o;
  };
  const _savedObjProps = _origCreate(null);
  const _polluteKeys = ["timeZone", "calendar", "calendarId", "style", "source", "unit", "cal", "off", "zdt", "y", "m", "d"];
  for (let i = 0; i < _polluteKeys.length; i++) {
    const k = _polluteKeys[i];
    _savedObjProps[k] = _cleanDesc(_origGetOwnPropDesc(Object.prototype, k));
    _origDefProp(Object.prototype, k, { __proto__: null, value: "evil-" + k, writable: true, configurable: true, enumerable: true });
  }
  const _taProto = _origGetProtoOf(Uint8Array.prototype);
  const _savedU8ByteLen = _cleanDesc(_origGetOwnPropDesc(_taProto, "byteLength"));
  const _savedU8OwnByteLen = _cleanDesc(_origGetOwnPropDesc(Uint8Array.prototype, "byteLength"));
  const _savedU8Species = _cleanDesc(_origGetOwnPropDesc(Uint8Array, Symbol.species));
  const _savedArr0Intl = _cleanDesc(_origGetOwnPropDesc(Array.prototype, 0));
  const _savedReTest = RegExp.prototype.test;
  const _savedBigInt = globalThis.BigInt;
  const _savedNumber = globalThis.Number;
  const _savedDate = globalThis.Date;
  const _savedIntlCollator = Intl.Collator;
  const _savedStrNorm = String.prototype.normalize;
  const _restoreIntlTempTampers = () => {
    for (let i = 0; i < _polluteKeys.length; i++) {
      const k = _polluteKeys[i];
      if (_savedObjProps[k] !== undefined) _origDefProp(Object.prototype, k, _savedObjProps[k]);
      else delete Object.prototype[k];
    }
    if (_savedU8ByteLen !== undefined) _origDefProp(_taProto, "byteLength", _savedU8ByteLen);
    if (_savedU8OwnByteLen !== undefined) _origDefProp(Uint8Array.prototype, "byteLength", _savedU8OwnByteLen);
    else delete Uint8Array.prototype.byteLength;
    if (_savedU8Species !== undefined) _origDefProp(Uint8Array, Symbol.species, _savedU8Species);
    else delete Uint8Array[Symbol.species];
    if (_savedArr0Intl !== undefined) _origDefProp(Array.prototype, 0, _savedArr0Intl);
    else delete Array.prototype[0];
    RegExp.prototype.test = _savedReTest;
    globalThis.BigInt = _savedBigInt;
    globalThis.Number = _savedNumber;
    globalThis.Date = _savedDate;
    Intl.Collator = _savedIntlCollator;
    String.prototype.normalize = _savedStrNorm;
  };
  _origDefProp(Array.prototype, 0, { __proto__: null, set() { throw new Error("arr0Set"); }, configurable: true });
  _origDefProp(_taProto, "byteLength", { __proto__: null, get() { return 0; }, configurable: true });
  _origDefProp(Uint8Array, Symbol.species, { __proto__: null, get() { throw new Error("u8Species"); }, configurable: true });
  RegExp.prototype.test = () => { throw new Error("reTest"); };
  globalThis.BigInt = function () { throw new Error("evilBigInt"); };
  globalThis.Number = function () { throw new Error("evilNumber"); };
  globalThis.Date = function () { throw new Error("evilDate"); };
  Intl.Collator = function () { throw new Error("evilCollator"); };
  String.prototype.normalize = () => { throw new Error("evilNorm"); };

  try {
    // Temporal.Now & constructors under tampering.
    if (Temporal.Now.timeZoneId() !== "UTC") return "TEMP_NOW_TZ";
    const tInst = new Temporal.Instant(1710054000000000000n);
    const tInstNow = Temporal.Now.instant();
    if (!(tInstNow instanceof Temporal.Instant)) return "TEMP_NOW_INST";
    const tDur = new Temporal.Duration(1, 2, 0, 3, 4, 5, 6, 7, 8, 9);
    const tPd = new Temporal.PlainDate(2024, 3, 10);
    const tPt = new Temporal.PlainTime(12, 34, 56, 789, 12, 34);
    const tPdt = new Temporal.PlainDateTime(2024, 3, 10, 1, 30, 0);
    const tPym = new Temporal.PlainYearMonth(2024, 3);
    const tPmd = new Temporal.PlainMonthDay(3, 10);
    const tZdt = new Temporal.ZonedDateTime(1710054000000000000n, "America/New_York");
    const tDate = new _savedDate(1710054000000);
    const tFromDate = tDate.toTemporalInstant();
    if (!(tFromDate instanceof Temporal.Instant) || !tFromDate.equals(tInst)) return "TEMP_DATE_TO_INST";
    if (!(Temporal.Now.zonedDateTimeISO("America/New_York") instanceof Temporal.ZonedDateTime)) return "TEMP_NOW_ZDT";
    if (tPd.calendarId !== "iso8601" || tPd.year !== 2024 || tPd.month !== 3 || tPd.day !== 10) return "TEMP_PD_POLLUTE";
    if (tPt.hour !== 12 || tPt.minute !== 34 || tPt.second !== 56) return "TEMP_PT";
    if (tPdt.year !== 2024 || tPdt.hour !== 1 || tPdt.calendarId !== "iso8601") return "TEMP_PDT";
    if (tPym.year !== 2024 || tPym.month !== 3 || tPym.calendarId !== "iso8601") return "TEMP_PYM";
    if (tPmd.monthCode !== "M03" || tPmd.day !== 10 || tPmd.calendarId !== "iso8601") return "TEMP_PMD";
    if (tZdt.timeZoneId !== "America/New_York" || tZdt.calendarId !== "iso8601") return "TEMP_ZDT";
    if (tDur.years !== 1 || tDur.hours !== 4 || tDur.nanoseconds !== 9) return "TEMP_DUR";
    if (Temporal.Instant.from("2024-03-10T07:00:00Z").epochMilliseconds !== 1710054000000) return "TEMP_INST_FROM";
    // Object.prototype pollution must not leak into null-proto bags, and polluted plain bags must fail cleanly with RangeError.
    const _throwsRE = (fn) => {
      try { fn(); return false; } catch (e) { return e instanceof RangeError; }
    };
    if (!_throwsTE(() => Temporal.ZonedDateTime.from({ __proto__: null, year: 2024, month: 3, day: 10 }))) return "TEMP_ZDT_NULL_TZ";
    if (!_throwsRE(() => Temporal.ZonedDateTime.from({ year: 2024, month: 3, day: 10 }))) return "TEMP_ZDT_POLLUTE_TZ";
    if (Temporal.PlainDate.from({ __proto__: null, year: 2024, month: 3, day: 10 }).calendarId !== "iso8601") return "TEMP_PD_NULL_CAL";
    if (!_throwsRE(() => Temporal.PlainDate.from({ year: 2024, month: 3, day: 10 }))) return "TEMP_PD_POLLUTE_CAL";
    if (Temporal.PlainDate.from("2024-03-10").toString() !== "2024-03-10") return "TEMP_PD_STR";

    // Temporal brand checks, cross-brand spoofing, and structuredClone DataCloneError.
    const tInstances = [
      ["Instant", tInst, "epochNanoseconds", "add"],
      ["Duration", tDur, "years", "negated"],
      ["PlainDate", tPd, "year", "toPlainDateTime"],
      ["PlainTime", tPt, "hour", "toString"],
      ["PlainDateTime", tPdt, "year", "toPlainDate"],
      ["PlainYearMonth", tPym, "year", "toString"],
      ["PlainMonthDay", tPmd, "day", "toString"],
      ["ZonedDateTime", tZdt, "timeZoneId", "toInstant"],
    ];
    for (let i = 0; i < tInstances.length; i++) {
      const [name, inst, getter, method] = tInstances[i];
      const ctor = Temporal[name];
      if (!_throwsDC(() => structuredClone(inst))) return "TEMP_CLONE_" + name;
      const spoof = _origCreate(ctor.prototype);
      if (!_expectGetterBrand(ctor.prototype, getter, {})) return "TEMP_GBRAND_OBJ_" + name;
      if (!_expectGetterBrand(ctor.prototype, getter, spoof)) return "TEMP_GBRAND_SPOOF_" + name;
      const other = tInstances[(i + 1) % tInstances.length][1];
      if (!_expectGetterBrand(ctor.prototype, getter, other)) return "TEMP_GBRAND_CROSS_" + name;
      if (!_expectMethodBrand(ctor.prototype, method, spoof)) return "TEMP_MBRAND_SPOOF_" + name;
      if (!_expectMethodBrand(ctor.prototype, "toLocaleString", spoof)) return "TEMP_TLS_SPOOF_" + name;
      if (!_expectMethodBrand(ctor.prototype, "toLocaleString", other)) return "TEMP_TLS_CROSS_" + name;
      if (typeof inst.toLocaleString("en-US") !== "string") return "TEMP_TLS_OK_" + name;
    }
    if (!_expectMethodBrand(_savedDate.prototype, "toTemporalInstant", {})) return "TEMP_DATE_BRAND";

    // Intl.* construction, core operations, and Object.prototype pollution resistance.
    if (Intl.getCanonicalLocales(["en-us", "DE-de"]).join(",") !== "en-US,de-DE") return "INTL_CANON";
    const svTz = Intl.supportedValuesOf("timeZone");
    if (!_origIsArray(svTz) || svTz.length === 0) return "INTL_SV_TZ";
    if (!_throwsTE(() => new Intl.Locale())) return "INTL_LOC_0ARG";
    const iLoc = new Intl.Locale("en-US");
    const iPr = new Intl.PluralRules("en-US");
    const iCol = new _savedIntlCollator("en-US", { __proto__: null, numeric: true });
    const iSeg = new Intl.Segmenter("en-US", { __proto__: null, granularity: "grapheme" });
    const iRtf = new Intl.RelativeTimeFormat("en-US");
    const iLf = new Intl.ListFormat("en-US");
    const iDn = new Intl.DisplayNames("en-US", { __proto__: null, type: "region" });
    const iNf = new Intl.NumberFormat("de-DE", { __proto__: null, style: "currency", currency: "EUR" });
    const iDtf = new Intl.DateTimeFormat("en-US", { __proto__: null, timeZone: "UTC", year: "numeric", month: "2-digit", day: "2-digit" });
    const iDf = new Intl.DurationFormat("en-US");
    if (iLoc.baseName !== "en-US") return "INTL_LOC_VAL";
    if (iPr.select(1) !== "one" || iPr.select(2) !== "other") return "INTL_PR_VAL";
    if (!(iCol.compare("item2", "item10") < 0)) return "INTL_COL_VAL";
    let segCount = 0;
    for (const _seg of iSeg.segment("\u{1F468}\u200D\u{1F469}\u200D\u{1F467}\u200D\u{1F466}a")) segCount++;
    if (segCount !== 2) return "INTL_SEG_ZWJ:" + segCount;
    if (typeof iRtf.format(-1, "day") !== "string") return "INTL_RTF_VAL";
    if (iLf.format(["a", "b"]) !== "a and b") return "INTL_LF_VAL";
    if (typeof iDn.of("US") !== "string") return "INTL_DN_VAL";
    if (iNf.resolvedOptions().currency !== "EUR" || typeof iNf.format(12.5) !== "string") return "INTL_NF_VAL";
    if (iDtf.resolvedOptions().timeZone !== "UTC" || typeof iDtf.format(tInst) !== "string") return "INTL_DTF_VAL";
    if (typeof iDf.format({ hours: 1, minutes: 30 }) !== "string") return "INTL_DF_VAL";
    // Object.prototype.timeZone must not override omitted DateTimeFormat timeZone.
    if (new Intl.DateTimeFormat("en-US").resolvedOptions().timeZone === "evil-timeZone") return "INTL_DTF_POLLUTE_TZ";
    // Object.prototype.style must not leak into NumberFormat/RelativeTimeFormat/DurationFormat.
    if (new Intl.NumberFormat("en-US").resolvedOptions().style !== "decimal") return "INTL_NF_POLLUTE_STYLE";
    // Prototype bridges under tampered Intl.Collator, globalThis.Date, Number, BigInt, String.prototype.normalize.
    if (typeof tDate.toLocaleString("en-US", { __proto__: null, timeZone: "UTC" }) !== "string") return "BR_DATE_TLS";
    if (typeof tDate.toLocaleDateString("en-US", { __proto__: null, timeZone: "UTC" }) !== "string") return "BR_DATE_TLDS";
    if (typeof tDate.toLocaleTimeString("en-US", { __proto__: null, timeZone: "UTC" }) !== "string") return "BR_DATE_TLTS";
    if (typeof (1234.5).toLocaleString("de-DE") !== "string") return "BR_NUM_TLS";
    if (typeof (12345n).toLocaleString("en-US") !== "string") return "BR_BI_TLS";
    if (!("item2".localeCompare("item10", "en-US", { __proto__: null, numeric: true }) < 0)) return "BR_STR_CMP";
    if ("A\u0301".toLocaleLowerCase("en-US").length === 0) return "BR_STR_LC";
    if ("a".toLocaleUpperCase("tr-TR").length === 0) return "BR_STR_UC";
    if (!_expectMethodBrand(_savedDate.prototype, "toLocaleString", {})) return "BR_DATE_BRAND";
    if (!_expectMethodBrand(_savedNumber.prototype, "toLocaleString", {})) return "BR_NUM_BRAND";
    if (!_expectMethodBrand(_savedBigInt.prototype, "toLocaleString", {})) return "BR_BI_BRAND";

    // Intl brand checks, cross-brand spoofing, and structuredClone DataCloneError.
    const iInstances = [
      ["Locale", iLoc, "baseName", "toString"],
      ["PluralRules", iPr, null, "select"],
      ["Collator", iCol, "compare", "resolvedOptions"],
      ["Segmenter", iSeg, null, "segment"],
      ["RelativeTimeFormat", iRtf, null, "format"],
      ["ListFormat", iLf, null, "format"],
      ["DisplayNames", iDn, null, "of"],
      ["NumberFormat", iNf, "format", "resolvedOptions"],
      ["DateTimeFormat", iDtf, "format", "resolvedOptions"],
      ["DurationFormat", iDf, null, "format"],
    ];
    for (let i = 0; i < iInstances.length; i++) {
      const [name, inst, getter, method] = iInstances[i];
      const ctor = name === "Collator" ? _savedIntlCollator : Intl[name];
      if (!_throwsDC(() => structuredClone(inst))) return "INTL_CLONE_" + name;
      const spoof = _origCreate(ctor.prototype);
      const other = iInstances[(i + 1) % iInstances.length][1];
      if (getter !== null) {
        if (!_expectGetterBrand(ctor.prototype, getter, {})) return "INTL_GBRAND_OBJ_" + name;
        if (!_expectGetterBrand(ctor.prototype, getter, spoof)) return "INTL_GBRAND_SPOOF_" + name;
        if (!_expectGetterBrand(ctor.prototype, getter, other)) return "INTL_GBRAND_CROSS_" + name;
      }
      if (!_expectMethodBrand(ctor.prototype, method, spoof)) return "INTL_MBRAND_SPOOF_" + name;
      if (!_expectMethodBrand(ctor.prototype, method, other)) return "INTL_MBRAND_CROSS_" + name;
    }
    const segsObj = iSeg.segment("ab");
    const segIter = segsObj[Symbol.iterator]();
    if (!_throwsDC(() => structuredClone(segsObj))) return "INTL_CLONE_SEGS";
    if (!_throwsDC(() => structuredClone(segIter))) return "INTL_CLONE_SEGITER";
    if (!_expectMethodBrand(_origGetProtoOf(segsObj), "containing", {}, 0)) return "INTL_SEGS_BRAND";
    if (!_expectMethodBrand(_origGetProtoOf(segIter), "next", {})) return "INTL_SEGITER_BRAND";
  } finally {
    _restoreIntlTempTampers();
  }

  // 5. 1,000-iteration create/use/teardown handle-leak stress loop.
  for (let i = 0; i < 1000; i++) {
    delete Object.prototype[0];
    const p = new URLPattern("/items/:id", "https://example.com");
    _origDefProp(Object.prototype, 0, _proto0Desc);
    if (!p.test("https://example.com/items/" + i)) return "LOOP_PAT";
    const u2 = new URL("/x?i=" + i, "https://example.com");
    if (u2.searchParams.get("i") !== String(i)) return "LOOP_URL";
    const t2 = new TextDecoder("utf-8");
    if (t2.decode(te.encode("v" + i)) !== "v" + i) return "LOOP_TD";
    const c2 = new AbortController();
    c2.abort();
    const cs = new CompressionStream("gzip");
    const ds = new DecompressionStream("gzip");
    if (!cs.readable || !ds.writable) return "LOOP_CS";
    const h2 = new Headers({ "X-N": String(i) });
    const r2 = new Response("ok", { headers: h2 });
    if (r2.headers.get("x-n") !== String(i)) return "LOOP_RES";
  }
  return "OK";
})()
