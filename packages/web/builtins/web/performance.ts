// W3C Performance Timeline Level 2 & User Timing Level 3
// (`PerformanceEntry`, `PerformanceMark`, `PerformanceMeasure`,
// `PerformanceObserver`, `PerformanceObserverEntryList`, and `Performance` extensions).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and flat scheduler hooks.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _isFinite = W.isFinite;
  const _Array = W.Array;
  const _Set = W.Set;
  const _setAdd = W.setAdd;
  const _setHas = W.setHas;
  const _setClear = W.setClear;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _WeakSet = W.WeakSet;
  const _wsAdd = W.wsAdd;
  const _wsHas = W.wsHas;
  const _objectCreate = W.objectCreate;
  const _freeze = W.freeze;
  const _defineProperty = W.defineProperty;
  const _setProtoOf = W.setProtoOf;
  const _reflectConstruct = W.reflectConstruct;
  const _safeCall = W.call;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;
  const _toWebIDLSequence = W.toWebIDLSequence;
  const _toWebIDLDictionary = W.toWebIDLDictionary;
  const _reportException = W.reportException;
  const _registerNonSerializable = W.registerNonSerializable;

  const _Performance = W.Performance;
  const _perfState = W.perfState;
  const _perfNow = W.perfNow;

  const _opsQueueTask = ops.queueTask;
  const _opsSetMicrotaskCheckpointHook = ops.setMicrotaskCheckpointHook;

  // Bounded per-type timeline buffer for warm-worker memory hygiene (P4).
  const MAX_ENTRIES_PER_TYPE = 4096;
  const MAX_OBSERVER_BUFFER = MAX_ENTRIES_PER_TYPE * 2;

  function toDOMHighResTimeStamp(v: any): number {
    const n = +v;
    if (!_isFinite(n)) {
      throw new _TypeError("The provided double value is non-finite.");
    }
    return n === 0 ? 0 : n;
  }

  function isSupportedEntryType(typeStr: string): boolean {
    return typeStr === "mark" || typeStr === "measure";
  }

  // ---- Internal WeakMap/WeakSet state ----
  const _entryState = new _WeakMap();
  const _markBrand = new _WeakSet();
  const _measureBrand = new _WeakSet();
  const _entryListState = new _WeakMap();
  const _observerState = new _WeakMap();

  const _entryTok = _objectCreate(null);
  const _measureTok = _objectCreate(null);
  const _entryListTok = _objectCreate(null);

  // ---- Ring buffers (CoW-clean at prewarm: empty null-prototype tables) ----
  let _nextEntrySeq = 0;

  function makeRing(): any {
    const r: any = _objectCreate(null);
    r.buf = _arrNew();
    r.head = 0;
    r.len = 0;
    return r;
  }

  const _markRing = makeRing();
  const _measureRing = makeRing();

  function ringPush(ring: any, item: any): void {
    if (ring.len < MAX_ENTRIES_PER_TYPE) {
      ring.buf[(ring.head + ring.len) % MAX_ENTRIES_PER_TYPE] = item;
      ring.len++;
    } else {
      ring.buf[ring.head] = item;
      ring.head = (ring.head + 1) % MAX_ENTRIES_PER_TYPE;
    }
  }

  function ringClear(ring: any, nameFilter: string | undefined): void {
    const len = ring.len;
    if (len === 0) return;
    if (nameFilter === undefined) {
      const buf = ring.buf;
      const head = ring.head;
      for (let i = 0; i < len; i++) {
        buf[(head + i) % MAX_ENTRIES_PER_TYPE] = undefined;
      }
      ring.head = 0;
      ring.len = 0;
      return;
    }
    const nextBuf = _arrNew();
    let nextLen = 0;
    const buf = ring.buf;
    const head = ring.head;
    for (let i = 0; i < len; i++) {
      const entry = buf[(head + i) % MAX_ENTRIES_PER_TYPE];
      const st = _wmGet(_entryState, entry);
      if (st !== undefined && st.name !== nameFilter) {
        nextBuf[nextLen++] = entry;
      }
    }
    ring.buf = nextBuf;
    ring.head = 0;
    ring.len = nextLen;
  }

  function ringFindLastMarkStartTime(nameStr: string): number {
    const buf = _markRing.buf;
    const head = _markRing.head;
    for (let i = _markRing.len - 1; i >= 0; i--) {
      const entry = buf[(head + i) % MAX_ENTRIES_PER_TYPE];
      const st = _wmGet(_entryState, entry);
      if (st !== undefined && st.name === nameStr) {
        return st.startTime;
      }
    }
    throw new _DOMException("The mark '" + nameStr + "' does not exist.", "SyntaxError");
  }

  function ringCollect(ring: any, out: any, nameFilter: string | undefined): void {
    const buf = ring.buf;
    const head = ring.head;
    const len = ring.len;
    for (let i = 0; i < len; i++) {
      const entry = buf[(head + i) % MAX_ENTRIES_PER_TYPE];
      if (nameFilter !== undefined) {
        const st = _wmGet(_entryState, entry);
        if (st === undefined || st.name !== nameFilter) continue;
      }
      out[out.length++] = entry;
    }
  }

  // ---- Primordial-free stable bottom-up merge sort by (startTime, seq) ----
  function entryPrecedes(a: any, b: any): boolean {
    const sa = _wmGet(_entryState, a);
    const sb = _wmGet(_entryState, b);
    if (sa.startTime !== sb.startTime) {
      return sa.startTime < sb.startTime;
    }
    return sa.seq <= sb.seq;
  }

  function sortEntriesInPlace(list: any): void {
    const n = list.length;
    if (n <= 1) return;
    const aux: any = _arrNew();
    for (let width = 1; width < n; width *= 2) {
      for (let left = 0; left < n; left += width * 2) {
        const mid = left + width < n ? left + width : n;
        const right = left + width * 2 < n ? left + width * 2 : n;
        let i = left;
        let j = mid;
        let k = left;
        while (i < mid && j < right) {
          if (entryPrecedes(list[i], list[j])) {
            aux[k++] = list[i++];
          } else {
            aux[k++] = list[j++];
          }
        }
        while (i < mid) aux[k++] = list[i++];
        while (j < right) aux[k++] = list[j++];
        for (let t = left; t < right; t++) {
          list[t] = aux[t];
          aux[t] = undefined;
        }
      }
    }
  }

  function toFreshEntryArray(list: any): any[] {
    const n = list.length;
    const out = new _Array(n);
    for (let i = 0; i < n; i++) {
      _arrSet(out, i, list[i]);
    }
    return out;
  }

  // ---- PerformanceEntry ----
  function PerformanceEntry(this: any): void {
    if (arguments.length === 7 && arguments[0] === _entryTok) {
      const st: any = _objectCreate(null);
      st.name = arguments[1];
      st.entryType = arguments[2];
      st.startTime = arguments[3];
      st.duration = arguments[4];
      st.hasDetail = arguments[5];
      st.detail = arguments[6];
      st.seq = 0;
      _wmSet(_entryState, this, st);
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(PerformanceEntry, "PerformanceEntry", _ObjectProto);
  _defineProperty(PerformanceEntry, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(PerformanceEntry.prototype, "name", function (this: any): string {
    const st = _wmGet(_entryState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.name;
  });
  _defineWebGetter(PerformanceEntry.prototype, "entryType", function (this: any): string {
    const st = _wmGet(_entryState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.entryType;
  });
  _defineWebGetter(PerformanceEntry.prototype, "startTime", function (this: any): number {
    const st = _wmGet(_entryState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.startTime;
  });
  _defineWebGetter(PerformanceEntry.prototype, "duration", function (this: any): number {
    const st = _wmGet(_entryState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.duration;
  });
  _defineWebGetter(PerformanceEntry.prototype, "navigationId", function (this: any): number {
    const st = _wmGet(_entryState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return 0;
  });
  _defineWebMethod(
    PerformanceEntry.prototype,
    "toJSON",
    function (this: any): any {
      const st = _wmGet(_entryState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (st.hasDetail) {
        return {
          name: st.name,
          entryType: st.entryType,
          startTime: st.startTime,
          duration: st.duration,
          navigationId: 0,
          detail: st.detail,
        };
      }
      return {
        name: st.name,
        entryType: st.entryType,
        startTime: st.startTime,
        duration: st.duration,
        navigationId: 0,
      };
    },
    0
  );

  // ---- PerformanceMark ----
  function PerformanceMark(this: any): any {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'PerformanceMark': Please use the 'new' operator."
      );
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'PerformanceMark': 1 argument required, but only 0 present."
      );
    }
    const nameStr = _toWebIDLString(arguments[0]);
    const opts =
      arguments.length >= 2 && arguments[1] !== undefined && arguments[1] !== null
        ? _toWebIDLDictionary(arguments[1], "PerformanceMark")
        : null;

    // WebIDL single-read dictionary access in lexicographical order: detail, startTime.
    const rawDetail = opts !== null ? opts.detail : undefined;
    const rawStartTime = opts !== null ? opts.startTime : undefined;
    let startTime: number;
    if (rawStartTime !== undefined) {
      startTime = toDOMHighResTimeStamp(rawStartTime);
      if (startTime < 0) {
        throw new _TypeError(
          "Failed to construct 'PerformanceMark': startTime cannot be negative."
        );
      }
    } else {
      startTime = _perfNow();
    }

    // Dynamic W.structuredClone lookup because web/clone loads after web/performance.
    const detail = rawDetail !== undefined ? W.structuredClone(rawDetail) : null;

    const self = _reflectConstruct(
      PerformanceEntry,
      [_entryTok, nameStr, "mark", startTime, 0, true, detail],
      new.target
    );
    _wsAdd(_markBrand, self);
    return self;
  }
  _setProtoOf(PerformanceMark, PerformanceEntry);
  _defineWebInterface(PerformanceMark, "PerformanceMark", PerformanceEntry.prototype);
  _defineProperty(PerformanceMark, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(PerformanceMark.prototype, "detail", function (this: any): any {
    if (!_wsHas(_markBrand, this)) throw new _TypeError("Illegal invocation");
    return _wmGet(_entryState, this).detail;
  });

  // ---- PerformanceMeasure ----
  function PerformanceMeasure(this: any): any {
    if (arguments.length === 5 && arguments[0] === _measureTok) {
      const self = _reflectConstruct(
        PerformanceEntry,
        [_entryTok, arguments[1], "measure", arguments[2], arguments[3], true, arguments[4]],
        new.target || PerformanceMeasure
      );
      _wsAdd(_measureBrand, self);
      return self;
    }
    throw new _TypeError("Illegal constructor");
  }
  _setProtoOf(PerformanceMeasure, PerformanceEntry);
  _defineWebInterface(PerformanceMeasure, "PerformanceMeasure", PerformanceEntry.prototype);
  _defineProperty(PerformanceMeasure, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(PerformanceMeasure.prototype, "detail", function (this: any): any {
    if (!_wsHas(_measureBrand, this)) throw new _TypeError("Illegal invocation");
    return _wmGet(_entryState, this).detail;
  });

  // ---- PerformanceObserverEntryList ----
  function PerformanceObserverEntryList(this: any): void {
    if (arguments.length === 2 && arguments[0] === _entryListTok) {
      const st: any = _objectCreate(null);
      st.entries = arguments[1];
      _wmSet(_entryListState, this, st);
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(
    PerformanceObserverEntryList,
    "PerformanceObserverEntryList",
    _ObjectProto
  );
  _defineProperty(PerformanceObserverEntryList, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebMethod(
    PerformanceObserverEntryList.prototype,
    "getEntries",
    function (this: any): any[] {
      const st = _wmGet(_entryListState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return toFreshEntryArray(st.entries);
    },
    0
  );
  _defineWebMethod(
    PerformanceObserverEntryList.prototype,
    "getEntriesByType",
    function (this: any, type: any): any[] {
      const st = _wmGet(_entryListState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'getEntriesByType' on 'PerformanceObserverEntryList': 1 argument required, but only 0 present."
        );
      }
      const typeStr = _toWebIDLString(type);
      const src = st.entries;
      const matched: any = _arrNew();
      matched.length = 0;
      for (let i = 0; i < src.length; i++) {
        const entry = src[i];
        const est = _wmGet(_entryState, entry);
        if (est !== undefined && est.entryType === typeStr) {
          matched[matched.length++] = entry;
        }
      }
      return toFreshEntryArray(matched);
    },
    1
  );
  _defineWebMethod(
    PerformanceObserverEntryList.prototype,
    "getEntriesByName",
    function (this: any, name: any, type: any): any[] {
      const st = _wmGet(_entryListState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'getEntriesByName' on 'PerformanceObserverEntryList': 1 argument required, but only 0 present."
        );
      }
      const nameStr = _toWebIDLString(name);
      const hasType = arguments.length >= 2 && type !== undefined;
      const typeStr = hasType ? _toWebIDLString(type) : "";
      const src = st.entries;
      const matched: any = _arrNew();
      matched.length = 0;
      for (let i = 0; i < src.length; i++) {
        const entry = src[i];
        const est = _wmGet(_entryState, entry);
        if (
          est !== undefined &&
          est.name === nameStr &&
          (!hasType || est.entryType === typeStr)
        ) {
          matched[matched.length++] = entry;
        }
      }
      return toFreshEntryArray(matched);
    },
    1
  );

  // ---- PerformanceObserver & Task/Checkpoint Delivery ----
  const _registeredObservers: any = _arrNew();
  _registeredObservers.length = 0;
  let _observerPendingCheckpoint = false;
  let _observerTaskQueued = false;

  function observerBufferPush(st: any, entry: any): void {
    if (st.bufferLen < MAX_OBSERVER_BUFFER) {
      st.buffer[(st.bufferHead + st.bufferLen) % MAX_OBSERVER_BUFFER] = entry;
      st.bufferLen++;
    } else {
      st.buffer[st.bufferHead] = entry;
      st.bufferHead = (st.bufferHead + 1) % MAX_OBSERVER_BUFFER;
    }
  }

  function observerBufferDrain(st: any, sort: boolean): any {
    const out: any = _arrNew();
    const len = st.bufferLen;
    out.length = len;
    const buf = st.buffer;
    const head = st.bufferHead;
    for (let i = 0; i < len; i++) {
      const slot = (head + i) % MAX_OBSERVER_BUFFER;
      out[i] = buf[slot];
      buf[slot] = undefined;
    }
    st.bufferHead = 0;
    st.bufferLen = 0;
    if (sort) {
      sortEntriesInPlace(out);
    }
    return out;
  }

  function observerBufferClear(st: any): void {
    const len = st.bufferLen;
    if (len === 0) return;
    const buf = st.buffer;
    const head = st.bufferHead;
    for (let i = 0; i < len; i++) {
      buf[(head + i) % MAX_OBSERVER_BUFFER] = undefined;
    }
    st.bufferHead = 0;
    st.bufferLen = 0;
  }

  function registerObserver(obs: any, st: any): void {
    if (st.registered) return;
    _registeredObservers[_registeredObservers.length++] = obs;
    st.registered = true;
  }

  function unregisterObserver(obs: any, st: any): void {
    if (!st.registered) return;
    st.registered = false;
    const len = _registeredObservers.length;
    for (let i = 0; i < len; i++) {
      if (_registeredObservers[i] === obs) {
        for (let j = i; j + 1 < len; j++) {
          _registeredObservers[j] = _registeredObservers[j + 1];
        }
        _registeredObservers[len - 1] = undefined;
        _registeredObservers.length = len - 1;
        return;
      }
    }
  }

  function deliverPerformanceObservers(): void {
    _observerTaskQueued = false;
    const len = _registeredObservers.length;
    if (len === 0) return;
    const snapshot: any = _arrNew();
    snapshot.length = len;
    for (let i = 0; i < len; i++) {
      snapshot[i] = _registeredObservers[i];
    }
    for (let i = 0; i < len; i++) {
      const obs = snapshot[i];
      snapshot[i] = undefined;
      const st = _wmGet(_observerState, obs);
      if (st === undefined || st.bufferLen === 0) continue;
      const drained = observerBufferDrain(st, true);
      const entryList = new PerformanceObserverEntryList(_entryListTok, drained);
      try {
        _safeCall(st.callback, obs, entryList, obs);
      } catch (err) {
        _reportException(err);
      }
    }
  }

  function hasPendingObserverRecords(): boolean {
    const len = _registeredObservers.length;
    for (let i = 0; i < len; i++) {
      const st = _wmGet(_observerState, _registeredObservers[i]);
      if (st !== undefined && st.bufferLen > 0) return true;
    }
    return false;
  }

  function onMicrotaskCheckpoint(): void {
    if (!_observerPendingCheckpoint || _observerTaskQueued) return;
    _observerPendingCheckpoint = false;
    if (!hasPendingObserverRecords()) return;
    if (typeof _opsQueueTask !== "function") return;
    _observerTaskQueued = true;
    try {
      _opsQueueTask(deliverPerformanceObservers);
    } catch (_e) {
      _observerTaskQueued = false;
    }
  }

  const _hasCheckpointHook =
    typeof _opsSetMicrotaskCheckpointHook === "function" &&
    _opsSetMicrotaskCheckpointHook(onMicrotaskCheckpoint) === 1;

  function scheduleObserverDelivery(): void {
    if (_hasCheckpointHook) {
      _observerPendingCheckpoint = true;
      return;
    }
    if (_observerTaskQueued || typeof _opsQueueTask !== "function") return;
    _observerTaskQueued = true;
    try {
      _opsQueueTask(deliverPerformanceObservers);
    } catch (_e) {
      _observerTaskQueued = false;
    }
  }

  function queueEntryToObservers(entry: any, entryType: string): void {
    const len = _registeredObservers.length;
    if (len === 0) return;
    let queuedAny = false;
    for (let i = 0; i < len; i++) {
      const st = _wmGet(_observerState, _registeredObservers[i]);
      if (st !== undefined && _setHas(st.entryTypes, entryType)) {
        observerBufferPush(st, entry);
        queuedAny = true;
      }
    }
    if (queuedAny) {
      scheduleObserverDelivery();
    }
  }

  const _supportedEntryTypesArr = new _Array(2);
  _arrSet(_supportedEntryTypesArr, 0, "mark");
  _arrSet(_supportedEntryTypesArr, 1, "measure");
  _freeze(_supportedEntryTypesArr);

  function PerformanceObserver(this: any): void {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'PerformanceObserver': Please use the 'new' operator."
      );
    }
    if (arguments.length < 1 || typeof arguments[0] !== "function") {
      throw new _TypeError(
        "Failed to construct 'PerformanceObserver': parameter 1 is not of type 'Function'."
      );
    }
    const st: any = _objectCreate(null);
    st.callback = arguments[0];
    st.buffer = _arrNew();
    st.bufferHead = 0;
    st.bufferLen = 0;
    st.observerType = 0; // 0 = undefined, 1 = "multiple" (entryTypes), 2 = "single" (type)
    st.entryTypes = new _Set();
    st.registered = false;
    _wmSet(_observerState, this, st);
  }
  _defineWebInterface(PerformanceObserver, "PerformanceObserver", _ObjectProto);
  _defineProperty(PerformanceObserver, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(PerformanceObserver, "supportedEntryTypes", function (): any {
    return _supportedEntryTypesArr;
  });

  _defineWebMethod(
    PerformanceObserver.prototype,
    "observe",
    function (this: any): void {
      const st = _wmGet(_observerState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      const opts =
        arguments.length >= 1 && arguments[0] !== undefined && arguments[0] !== null
          ? _toWebIDLDictionary(arguments[0], "observe")
          : null;

      // Single-read WebIDL dictionary access in lexicographical order: buffered, entryTypes, type.
      const rawBuffered = opts !== null ? opts.buffered : undefined;
      const hasBuffered = rawBuffered !== undefined;
      const buffered = hasBuffered ? !!rawBuffered : false;

      const rawEntryTypes = opts !== null ? opts.entryTypes : undefined;
      const hasEntryTypes = rawEntryTypes !== undefined;
      const entryTypesList = hasEntryTypes
        ? _toWebIDLSequence(rawEntryTypes, "observe", _toWebIDLString)
        : null;

      const rawType = opts !== null ? opts.type : undefined;
      const hasType = rawType !== undefined;
      const typeStr = hasType ? _toWebIDLString(rawType) : "";

      if (!hasEntryTypes && !hasType) {
        throw new _TypeError(
          "Failed to execute 'observe' on 'PerformanceObserver': An observe() call must include either entryTypes or type arguments."
        );
      }
      if (hasEntryTypes && hasType) {
        throw new _TypeError(
          "Failed to execute 'observe' on 'PerformanceObserver': An observe() call must not include both entryTypes and type arguments."
        );
      }
      if (hasEntryTypes && hasBuffered) {
        throw new _TypeError(
          "Failed to execute 'observe' on 'PerformanceObserver': The buffered option cannot be used with entryTypes."
        );
      }

      if (hasEntryTypes) {
        if (st.observerType === 2) {
          throw new _DOMException(
            "This PerformanceObserver is already observing with 'type'; call disconnect() before switching to 'entryTypes'.",
            "InvalidModificationError"
          );
        }
        st.observerType = 1;
        const filtered: any = _arrNew();
        filtered.length = 0;
        for (let i = 0; i < entryTypesList!.length; i++) {
          const t = entryTypesList![i];
          if (isSupportedEntryType(t)) {
            filtered[filtered.length++] = t;
          }
        }
        if (filtered.length === 0) return;
        _setClear(st.entryTypes);
        for (let i = 0; i < filtered.length; i++) {
          _setAdd(st.entryTypes, filtered[i]);
        }
        registerObserver(this, st);
        return;
      }

      // Single-type mode (`options.type`).
      if (st.observerType === 1) {
        throw new _DOMException(
          "This PerformanceObserver is already observing with 'entryTypes'; call disconnect() before switching to 'type'.",
          "InvalidModificationError"
        );
      }
      st.observerType = 2;
      if (!isSupportedEntryType(typeStr)) return;
      _setAdd(st.entryTypes, typeStr);
      registerObserver(this, st);
      if (buffered) {
        const ring = typeStr === "mark" ? _markRing : _measureRing;
        const buf = ring.buf;
        const head = ring.head;
        const len = ring.len;
        if (len > 0) {
          for (let i = 0; i < len; i++) {
            observerBufferPush(st, buf[(head + i) % MAX_ENTRIES_PER_TYPE]);
          }
          scheduleObserverDelivery();
        }
      }
    },
    0
  );

  _defineWebMethod(
    PerformanceObserver.prototype,
    "disconnect",
    function (this: any): void {
      const st = _wmGet(_observerState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      unregisterObserver(this, st);
      observerBufferClear(st);
      _setClear(st.entryTypes);
      st.observerType = 0;
    },
    0
  );

  _defineWebMethod(
    PerformanceObserver.prototype,
    "takeRecords",
    function (this: any): any[] {
      const st = _wmGet(_observerState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (st.bufferLen === 0) return new _Array(0);
      return toFreshEntryArray(observerBufferDrain(st, false));
    },
    0
  );

  // ---- Performance.prototype Extensions (Timeline L2 + User Timing L3) ----
  const _windowOnlyTimingAttrs: any = _objectCreate(null);
  _windowOnlyTimingAttrs.navigationStart = true;
  _windowOnlyTimingAttrs.unloadEventStart = true;
  _windowOnlyTimingAttrs.unloadEventEnd = true;
  _windowOnlyTimingAttrs.redirectStart = true;
  _windowOnlyTimingAttrs.redirectEnd = true;
  _windowOnlyTimingAttrs.fetchStart = true;
  _windowOnlyTimingAttrs.domainLookupStart = true;
  _windowOnlyTimingAttrs.domainLookupEnd = true;
  _windowOnlyTimingAttrs.connectStart = true;
  _windowOnlyTimingAttrs.connectEnd = true;
  _windowOnlyTimingAttrs.secureConnectionStart = true;
  _windowOnlyTimingAttrs.requestStart = true;
  _windowOnlyTimingAttrs.responseStart = true;
  _windowOnlyTimingAttrs.responseEnd = true;
  _windowOnlyTimingAttrs.domLoading = true;
  _windowOnlyTimingAttrs.domInteractive = true;
  _windowOnlyTimingAttrs.domContentLoadedEventStart = true;
  _windowOnlyTimingAttrs.domContentLoadedEventEnd = true;
  _windowOnlyTimingAttrs.domComplete = true;
  _windowOnlyTimingAttrs.loadEventStart = true;
  _windowOnlyTimingAttrs.loadEventEnd = true;

  function convertMarkToTimestamp(val: any): number {
    if (typeof val === "number") {
      const ts = toDOMHighResTimeStamp(val);
      if (ts < 0) {
        throw new _TypeError(
          "Failed to execute 'measure' on 'Performance': Timestamp cannot be negative."
        );
      }
      return ts;
    }
    const nameStr = _toWebIDLString(val);
    if (_windowOnlyTimingAttrs[nameStr] === true) {
      throw new _TypeError(
        "Failed to execute 'measure' on 'Performance': Cannot convert PerformanceTiming attribute '" +
          nameStr +
          "' to a timestamp outside a Window global."
      );
    }
    return ringFindLastMarkStartTime(nameStr);
  }

  _defineWebMethod(
    _Performance.prototype,
    "mark",
    function (this: any): any {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'mark' on 'Performance': 1 argument required, but only 0 present."
        );
      }
      const mark =
        arguments.length >= 2
          ? new PerformanceMark(arguments[0], arguments[1])
          : new PerformanceMark(arguments[0]);
      _wmGet(_entryState, mark).seq = ++_nextEntrySeq;
      ringPush(_markRing, mark);
      queueEntryToObservers(mark, "mark");
      return mark;
    },
    1
  );

  _defineWebMethod(
    _Performance.prototype,
    "clearMarks",
    function (this: any): void {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      const nameFilter =
        arguments.length >= 1 && arguments[0] !== undefined
          ? _toWebIDLString(arguments[0])
          : undefined;
      ringClear(_markRing, nameFilter);
    },
    0
  );

  _defineWebMethod(
    _Performance.prototype,
    "measure",
    function (this: any): any {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'measure' on 'Performance': 1 argument required, but only 0 present."
        );
      }
      const nameStr = _toWebIDLString(arguments[0]);
      const rawStartOrOpts = arguments.length >= 2 ? arguments[1] : undefined;
      const hasEndMarkArg = arguments.length >= 3 && arguments[2] !== undefined;

      const isOptionsObj =
        rawStartOrOpts === undefined ||
        rawStartOrOpts === null ||
        typeof rawStartOrOpts === "object" ||
        typeof rawStartOrOpts === "function";

      let startTime: number;
      let endTime: number;
      let detail: any = null;

      if (isOptionsObj) {
        const opts =
          rawStartOrOpts !== undefined && rawStartOrOpts !== null ? rawStartOrOpts : null;

        // Single-read WebIDL dictionary access in lexicographical order: detail, duration, end, start.
        const rawDetail = opts !== null ? opts.detail : undefined;
        const rawDuration = opts !== null ? opts.duration : undefined;
        const hasDuration = rawDuration !== undefined;
        const durVal = hasDuration ? toDOMHighResTimeStamp(rawDuration) : 0;

        const rawEnd = opts !== null ? opts.end : undefined;
        const hasEnd = rawEnd !== undefined;
        const endVal = hasEnd
          ? typeof rawEnd === "number"
            ? toDOMHighResTimeStamp(rawEnd)
            : _toWebIDLString(rawEnd)
          : undefined;

        const rawStart = opts !== null ? opts.start : undefined;
        const hasStart = rawStart !== undefined;
        const startVal = hasStart
          ? typeof rawStart === "number"
            ? toDOMHighResTimeStamp(rawStart)
            : _toWebIDLString(rawStart)
          : undefined;

        const endMarkStr = hasEndMarkArg ? _toWebIDLString(arguments[2]) : undefined;
        const hasAnyOption =
          rawDetail !== undefined || hasDuration || hasEnd || hasStart;

        if (hasAnyOption) {
          if (hasEndMarkArg) {
            throw new _TypeError(
              "Failed to execute 'measure' on 'Performance': Cannot pass both PerformanceMeasureOptions and endMark."
            );
          }
          if (!hasStart && !hasEnd) {
            throw new _TypeError(
              "Failed to execute 'measure' on 'Performance': At least one of 'start' or 'end' must be specified."
            );
          }
          if (hasStart && hasDuration && hasEnd) {
            throw new _TypeError(
              "Failed to execute 'measure' on 'Performance': Cannot specify 'start', 'duration', and 'end' simultaneously."
            );
          }
        }

        // Compute endTime and startTime per W3C User Timing L3 §3.2.
        let computedStart = false;
        startTime = 0;
        if (hasEndMarkArg) {
          endTime = convertMarkToTimestamp(endMarkStr);
        } else if (hasAnyOption && hasEnd) {
          endTime = convertMarkToTimestamp(endVal);
        } else if (hasAnyOption && hasStart && hasDuration) {
          startTime = convertMarkToTimestamp(startVal);
          computedStart = true;
          endTime = startTime + durVal;
        } else {
          endTime = _perfNow();
        }

        if (!computedStart) {
          if (hasAnyOption && hasStart) {
            startTime = convertMarkToTimestamp(startVal);
          } else if (hasAnyOption && hasDuration && hasEnd) {
            startTime = endTime - durVal;
          } else {
            startTime = 0;
          }
        }

        if (hasAnyOption && rawDetail !== undefined) {
          detail = W.structuredClone(rawDetail);
        }
      } else {
        const startMarkStr = _toWebIDLString(rawStartOrOpts);
        const endMarkStr = hasEndMarkArg ? _toWebIDLString(arguments[2]) : undefined;
        endTime = hasEndMarkArg ? convertMarkToTimestamp(endMarkStr) : _perfNow();
        startTime = convertMarkToTimestamp(startMarkStr);
      }

      const duration = endTime - startTime;
      const measure = new PerformanceMeasure(_measureTok, nameStr, startTime, duration, detail);
      _wmGet(_entryState, measure).seq = ++_nextEntrySeq;
      ringPush(_measureRing, measure);
      queueEntryToObservers(measure, "measure");
      return measure;
    },
    1
  );

  _defineWebMethod(
    _Performance.prototype,
    "clearMeasures",
    function (this: any): void {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      const nameFilter =
        arguments.length >= 1 && arguments[0] !== undefined
          ? _toWebIDLString(arguments[0])
          : undefined;
      ringClear(_measureRing, nameFilter);
    },
    0
  );

  _defineWebMethod(
    _Performance.prototype,
    "getEntries",
    function (this: any): any[] {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      const list: any = _arrNew();
      list.length = 0;
      ringCollect(_markRing, list, undefined);
      ringCollect(_measureRing, list, undefined);
      sortEntriesInPlace(list);
      return toFreshEntryArray(list);
    },
    0
  );

  _defineWebMethod(
    _Performance.prototype,
    "getEntriesByType",
    function (this: any, type: any): any[] {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'getEntriesByType' on 'Performance': 1 argument required, but only 0 present."
        );
      }
      const typeStr = _toWebIDLString(type);
      const list: any = _arrNew();
      list.length = 0;
      if (typeStr === "mark") {
        ringCollect(_markRing, list, undefined);
      } else if (typeStr === "measure") {
        ringCollect(_measureRing, list, undefined);
      } else {
        return new _Array(0);
      }
      sortEntriesInPlace(list);
      return toFreshEntryArray(list);
    },
    1
  );

  _defineWebMethod(
    _Performance.prototype,
    "getEntriesByName",
    function (this: any, name: any, type: any): any[] {
      if (!_wmGet(_perfState, this)) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'getEntriesByName' on 'Performance': 1 argument required, but only 0 present."
        );
      }
      const nameStr = _toWebIDLString(name);
      const hasType = arguments.length >= 2 && type !== undefined;
      const typeStr = hasType ? _toWebIDLString(type) : "";
      const list: any = _arrNew();
      list.length = 0;
      if (!hasType || typeStr === "mark") {
        ringCollect(_markRing, list, nameStr);
      }
      if (!hasType || typeStr === "measure") {
        ringCollect(_measureRing, list, nameStr);
      }
      if (list.length === 0) return new _Array(0);
      sortEntriesInPlace(list);
      return toFreshEntryArray(list);
    },
    1
  );

  // Register Performance interfaces as non-serializable for structuredClone.
  _registerNonSerializable(function (v: any): boolean {
    return (
      _wmGet(_perfState, v) !== undefined ||
      _wmGet(_entryState, v) !== undefined ||
      _wmGet(_observerState, v) !== undefined ||
      _wmGet(_entryListState, v) !== undefined
    );
  });

  // Publish interfaces on private `ops._`.
  W.PerformanceEntry = PerformanceEntry;
  W.PerformanceMark = PerformanceMark;
  W.PerformanceMeasure = PerformanceMeasure;
  W.PerformanceObserver = PerformanceObserver;
  W.PerformanceObserverEntryList = PerformanceObserverEntryList;
});
