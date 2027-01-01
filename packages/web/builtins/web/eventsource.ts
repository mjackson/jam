// WHATWG HTML §9.2 Server-Sent Events (`EventSource`).
// Pure precompiled TypeScript built on captured primordials (`ops._`), streaming `fetch()`,
// and pure-Blood `@c_fn` SSE parser via `ops.sseDispatch`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _objectCreate = W.objectCreate;
  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _setProtoOf = W.setProtoOf;
  const _reflectConstruct = W.reflectConstruct;
  const _safeCall = W.call;
  const _uncurry = W.uncurry;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _defineWebConstant = W.defineWebConstant;
  const _toUSVString = W.toUSVString;
  const _toWebIDLBoolean = W.toWebIDLBoolean;
  const _toWebIDLDictionary = W.toWebIDLDictionary;
  const _registerNonSerializable = W.registerNonSerializable;
  const _defineEventHandler = W.defineEventHandler;
  const _createTrustedMessageEvent = W.createTrustedMessageEvent;
  const _createTrustedEvent =
    typeof W.createTrustedEvent === "function" ? W.createTrustedEvent : null;
  const _promiseThen = W.promiseThen;
  const _taSet: any = W.taSet;
  const _taSubarray: any = W.taSubarray;
  const _taByteLength: any = W.taByteLength;
  const _isUint8Array = W.isUint8Array;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strFromCharCode = W.strFromCharCode;
  const _bytesToAsciiString = W.bytesToAsciiString;
  const _decodeUtf8Slice = W.decodeUtf8Slice;
  const _readU32Le = W.readU32Le;

  const _Event = W.Event;
  const _EventTarget = W.EventTarget;
  const _dispatchEvent: any = _EventTarget.prototype.dispatchEvent;

  const _AbortController = W.AbortController;
  const _acSignalGet: any = _uncurry(_getOwnPropDesc(_AbortController.prototype, "signal").get);
  const _acAbort: any = _uncurry(_AbortController.prototype.abort);

  const _URL = W.URL;
  const _urlHrefGet: any = _uncurry(_getOwnPropDesc(_URL.prototype, "href").get);
  const _urlOriginGet: any = _uncurry(_getOwnPropDesc(_URL.prototype, "origin").get);

  const _Headers = W.Headers;
  const _headersGet: any = _uncurry(_Headers.prototype.get);

  const _Response = W.Response;
  const _resStatusGet: any = _uncurry(_getOwnPropDesc(_Response.prototype, "status").get);
  const _resHeadersGet: any = _uncurry(_getOwnPropDesc(_Response.prototype, "headers").get);
  const _resBodyGet: any = _uncurry(_getOwnPropDesc(_Response.prototype, "body").get);
  const _resUrlGet: any = _uncurry(_getOwnPropDesc(_Response.prototype, "url").get);

  const _ReadableStream = W.ReadableStream;
  const _rsGetReader: any = _uncurry(_ReadableStream.prototype.getReader);

  const _ReadableStreamDefaultReader = W.ReadableStreamDefaultReader;
  const _readerRead: any = _uncurry(_ReadableStreamDefaultReader.prototype.read);
  const _readerCancel: any = _uncurry(_ReadableStreamDefaultReader.prototype.cancel);

  const _fetch = _g.fetch;
  const _opsSetTimer = ops.setTimer;
  const _opsClearTimer = ops.clearTimer;
  const _opsQueueTask = ops.queueTask;
  const _opsSseDispatch = ops.sseDispatch;

  const CONNECTING = 0;
  const OPEN = 1;
  const CLOSED = 2;

  const SSE_OP_INIT = 0;
  const SSE_OP_FEED = 1;
  const SSE_OP_FINISH = 2;

  const DEFAULT_RECONNECTION_TIME = 3000;
  const MAX_TIMER_MS = 86400000; // Matches op_set_timer cap in web_ops.c.

  const _sseInitReq = new _Uint8Array(4);
  const _esState = new _WeakMap();

  function _noop(): void {
    // Intentionally empty.
  }

  function isEventSource(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    return _wmGet(_esState, v) !== undefined;
  }

  function getEsState(receiver: any): any {
    if (typeof receiver !== "object" || receiver === null) {
      throw new _TypeError("Illegal invocation");
    }
    const st = _wmGet(_esState, receiver);
    if (st === undefined) {
      throw new _TypeError("Illegal invocation");
    }
    return st;
  }

  function makeEvent(type: string): any {
    if (_createTrustedEvent !== null) {
      return _createTrustedEvent(type);
    }
    return new _Event(type);
  }

  function isHttpWhitespace(c: number): boolean {
    return c === 0x09 || c === 0x0a || c === 0x0c || c === 0x0d || c === 0x20;
  }

  function isEventStreamMimeType(contentType: any): boolean {
    if (typeof contentType !== "string") return false;
    const n = contentType.length;
    let end = n;
    for (let i = 0; i < n; i++) {
      if (_strCharCodeAt(contentType, i) === 0x3b) {
        end = i;
        break;
      }
    }
    let start = 0;
    while (start < end && isHttpWhitespace(_strCharCodeAt(contentType, start))) {
      start++;
    }
    while (end > start && isHttpWhitespace(_strCharCodeAt(contentType, end - 1))) {
      end--;
    }
    if (end - start !== 17) return false;
    let essence = "";
    for (let i = start; i < end; i++) {
      let c = _strCharCodeAt(contentType, i);
      if (c >= 0x41 && c <= 0x5a) c += 0x20;
      essence += _strFromCharCode(c);
    }
    return essence === "text/event-stream";
  }

  function copyBytes(src: Uint8Array, start: number, len: number): Uint8Array {
    const out = new _Uint8Array(len);
    if (len > 0) {
      _taSet(out, _taSubarray(src, start, start + len));
    }
    return out;
  }

  function packSseReq(state: Uint8Array | null, chunk: Uint8Array | null): Uint8Array {
    const slen = state !== null ? _taByteLength(state) : 0;
    const clen = chunk !== null ? _taByteLength(chunk) : 0;
    const req = new _Uint8Array(4 + slen + clen);
    req[0] = slen & 0xff;
    req[1] = (slen >>> 8) & 0xff;
    req[2] = (slen >>> 16) & 0xff;
    req[3] = (slen >>> 24) & 0xff;
    if (slen > 0 && state !== null) {
      _taSet(_taSubarray(req, 4, 4 + slen), state);
    }
    if (clen > 0 && chunk !== null) {
      _taSet(_taSubarray(req, 4 + slen, 4 + slen + clen), chunk);
    }
    return req;
  }

  function sseInit(initialLastEventId: Uint8Array | null): Uint8Array | null {
    let req: Uint8Array = _sseInitReq;
    if (initialLastEventId !== null) {
      const idLen = _taByteLength(initialLastEventId);
      if (idLen > 0) {
        const chunk = new _Uint8Array(12 + idLen);
        // [max_bytes:u64 LE = 0 (default)][id_len:u32 LE][initial_last_event_id]
        chunk[8] = idLen & 0xff;
        chunk[9] = (idLen >>> 8) & 0xff;
        chunk[10] = (idLen >>> 16) & 0xff;
        chunk[11] = (idLen >>> 24) & 0xff;
        _taSet(_taSubarray(chunk, 12, 12 + idLen), initialLastEventId);
        req = packSseReq(null, chunk);
      }
    }
    const res = _opsSseDispatch(SSE_OP_INIT, req);
    if (typeof res === "number" || !res || !_isUint8Array(res)) return null;
    const blen = _taByteLength(res);
    if (blen < 4) return null;
    const slen = _readU32Le(res, 0);
    if (4 + slen > blen) return null;
    return copyBytes(res, 4, slen);
  }

  // Extract `committed_last_event_id` (5th length-prefixed field) from packed SSE1 v2 state
  // so empty-data `id:\n\n` frames commit cleanly without committing incomplete EOF blocks.
  function syncLastEventIdFromState(st: any, state: Uint8Array): void {
    const blen = _taByteLength(state);
    if (blen < 60) return;
    if (
      state[0] !== 0x53 || // 'S'
      state[1] !== 0x53 || // 'S'
      state[2] !== 0x45 || // 'E'
      state[3] !== 0x31 || // '1'
      state[4] !== 2
    ) {
      return;
    }
    let pos = 40;
    for (let i = 0; i < 4; i++) {
      if (pos + 4 > blen) return;
      const n = _readU32Le(state, pos);
      pos += 4;
      if (n > blen - pos) return;
      pos += n;
    }
    if (pos + 4 > blen) return;
    const idLen = _readU32Le(state, pos);
    pos += 4;
    if (idLen > blen - pos || pos + idLen !== blen) return;
    if (idLen === 0) {
      st.lastEventId = "";
      st.lastEventIdBytes = null;
    } else {
      st.lastEventIdBytes = copyBytes(state, pos, idLen);
      st.lastEventId = _decodeUtf8Slice(state, pos, pos + idLen);
    }
  }

  function sseFinish(st: any): void {
    const state = st.sseState;
    st.sseState = null;
    if (state === null) return;
    const res = _opsSseDispatch(SSE_OP_FINISH, packSseReq(state, null));
    if (typeof res === "number" || !res || !_isUint8Array(res)) return;
    const blen = _taByteLength(res);
    if (blen < 4) return;
    const slen = _readU32Le(res, 0);
    if (4 + slen > blen) return;
    const finished = copyBytes(res, 4, slen);
    syncLastEventIdFromState(st, finished);
  }

  function sseFeed(state: Uint8Array, chunk: Uint8Array): any {
    const res = _opsSseDispatch(SSE_OP_FEED, packSseReq(state, chunk));
    if (typeof res === "number" || !res || !_isUint8Array(res)) return null;
    const blen = _taByteLength(res);
    if (blen < 17) return null;
    const slen = _readU32Le(res, 0);
    if (slen > blen - 17) return null;
    let pos = 4 + slen;
    const nextState = copyBytes(res, 4, slen);
    const flags = res[pos];
    const hasRetry = (flags & 1) !== 0;
    const retryLo = _readU32Le(res, pos + 1);
    const retryHi = _readU32Le(res, pos + 5);
    const evCount = _readU32Le(res, pos + 9);
    pos += 13;

    const events: any = _arrNew();
    events.length = evCount;
    for (let i = 0; i < evCount; i++) {
      if (pos + 4 > blen) return null;
      const typeLen = _readU32Le(res, pos);
      pos += 4;
      if (typeLen > blen - pos) return null;
      const evType = typeLen > 0 ? _decodeUtf8Slice(res, pos, pos + typeLen) : "message";
      pos += typeLen;

      if (pos + 4 > blen) return null;
      const dataLen = _readU32Le(res, pos);
      pos += 4;
      if (dataLen > blen - pos) return null;
      const evData = dataLen > 0 ? _decodeUtf8Slice(res, pos, pos + dataLen) : "";
      pos += dataLen;

      if (pos + 4 > blen) return null;
      const idLen = _readU32Le(res, pos);
      pos += 4;
      if (idLen > blen - pos) return null;
      let evIdBytes: Uint8Array | null = null;
      let evId = "";
      if (idLen > 0) {
        evIdBytes = copyBytes(res, pos, idLen);
        evId = _decodeUtf8Slice(res, pos, pos + idLen);
      }
      pos += idLen;

      const evRec: any = _objectCreate(null);
      evRec.type = evType;
      evRec.data = evData;
      evRec.id = evId;
      evRec.idBytes = evIdBytes;
      _arrSet(events, i, evRec);
    }
    if (pos !== blen) return null;

    const out: any = _objectCreate(null);
    out.nextState = nextState;
    out.hasRetry = hasRetry;
    out.retryLo = retryLo;
    out.retryHi = retryHi;
    out.events = events;
    out.evCount = evCount;
    return out;
  }

  function releaseActiveIo(st: any): void {
    if (st.timerId !== 0) {
      _opsClearTimer(st.timerId);
      st.timerId = 0;
    }
    const reader = st.reader;
    if (reader !== null) {
      st.reader = null;
      try {
        _promiseThen(_readerCancel(reader), _noop, _noop);
      } catch (_e) {
        // Ignore cancel failure during teardown.
      }
    }
    const ac = st.abortController;
    if (ac !== null) {
      st.abortController = null;
      try {
        _acAbort(ac);
      } catch (_e) {
        // Ignore abort failure during teardown.
      }
    }
  }

  function failConnection(self: any, st: any, ioGen: number): void {
    if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== ioGen) return;
    const taskCloseGen = ++st.closeGen;
    st.ioGen++;
    st.readyState = CLOSED;
    releaseActiveIo(st);
    st.sseState = null;
    _opsQueueTask(function (): void {
      if (st.closedByUser || st.closeGen !== taskCloseGen) return;
      _safeCall(_dispatchEvent, self, makeEvent("error"));
    });
  }

  function reestablishConnection(self: any, st: any, ioGen: number): void {
    if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== ioGen) return;
    sseFinish(st);
    const nextIoGen = ++st.ioGen;
    releaseActiveIo(st);
    _opsQueueTask(function (): void {
      if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== nextIoGen) return;
      st.readyState = CONNECTING;
      _safeCall(_dispatchEvent, self, makeEvent("error"));
      if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== nextIoGen) return;
      const delay = st.reconnectionTime;
      st.timerId = _opsSetTimer(
        function (): void {
          st.timerId = 0;
          if (st.closedByUser || st.readyState !== CONNECTING || st.ioGen !== nextIoGen) {
            return;
          }
          connect(self, st);
        },
        delay,
        false
      );
    });
  }

  function pumpReader(
    self: any,
    st: any,
    ioGen: number,
    closeGen: number,
    reader: any,
    eventOrigin: string
  ): void {
    if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== ioGen) return;
    let readPromise: any;
    try {
      readPromise = _readerRead(reader);
    } catch (_e) {
      reestablishConnection(self, st, ioGen);
      return;
    }
    _promiseThen(
      readPromise,
      function (result: any): void {
        if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== ioGen) return;
        if (!result || result.done) {
          reestablishConnection(self, st, ioGen);
          return;
        }
        const chunk = result.value;
        if (chunk !== undefined && chunk !== null && _isUint8Array(chunk)) {
          const clen = _taByteLength(chunk);
          if (clen > 0) {
            const curState = st.sseState;
            if (curState === null) {
              failConnection(self, st, ioGen);
              return;
            }
            let parsed: any;
            try {
              parsed = sseFeed(curState, chunk);
            } catch (_e) {
              failConnection(self, st, ioGen);
              return;
            }
            if (parsed === null) {
              failConnection(self, st, ioGen);
              return;
            }
            st.sseState = parsed.nextState;
            if (parsed.hasRetry) {
              st.reconnectionTime =
                parsed.retryHi > 0 || parsed.retryLo > MAX_TIMER_MS
                  ? MAX_TIMER_MS
                  : parsed.retryLo;
            }
            const evCount = parsed.evCount;
            const events = parsed.events;
            for (let i = 0; i < evCount; i++) {
              const evRec = events[i];
              st.lastEventId = evRec.id;
              st.lastEventIdBytes = evRec.idBytes;
              const evType = evRec.type;
              const evData = evRec.data;
              const evLastId = evRec.id;
              _opsQueueTask(function (): void {
                if (st.closedByUser || st.readyState === CLOSED || st.closeGen !== closeGen) {
                  return;
                }
                const ev = _createTrustedMessageEvent(evType, evData, eventOrigin, evLastId);
                _safeCall(_dispatchEvent, self, ev);
              });
            }
          }
        }
        pumpReader(self, st, ioGen, closeGen, reader, eventOrigin);
      },
      function (): void {
        reestablishConnection(self, st, ioGen);
      }
    );
  }

  function resolveBaseUrl(): string {
    try {
      const loc = _g.location;
      if (loc && typeof loc.href === "string") {
        return loc.href;
      }
    } catch (_e) {
      // Ignore throwing location getter.
    }
    return "http://localhost/";
  }

  function connect(self: any, st: any): void {
    if (st.closedByUser || st.readyState === CLOSED) return;
    const ioGen = ++st.ioGen;
    const closeGen = st.closeGen;
    st.readyState = CONNECTING;
    const ac = new _AbortController();
    st.abortController = ac;

    const headers: any = _objectCreate(null);
    headers["accept"] = "text/event-stream";
    headers["cache-control"] = "no-store";
    if (st.lastEventIdBytes !== null && _taByteLength(st.lastEventIdBytes) > 0) {
      headers["last-event-id"] = _bytesToAsciiString(st.lastEventIdBytes);
    }

    const init: any = _objectCreate(null);
    init.method = "GET";
    init.mode = "cors";
    init.credentials = st.withCredentials ? "include" : "same-origin";
    init.cache = "no-store";
    init.redirect = "follow";
    init.headers = headers;
    init.signal = _acSignalGet(ac);

    let fetchPromise: any;
    try {
      fetchPromise = _safeCall(_fetch, _g, st.url, init);
    } catch (_e) {
      reestablishConnection(self, st, ioGen);
      return;
    }

    _promiseThen(
      fetchPromise,
      function (res: any): void {
        if (st.closedByUser || st.readyState === CLOSED || st.ioGen !== ioGen) return;
        let status = 0;
        let ct: any = null;
        let body: any = null;
        let resUrl = "";
        try {
          status = _resStatusGet(res);
          ct = _headersGet(_resHeadersGet(res), "content-type");
          body = _resBodyGet(res);
          resUrl = _resUrlGet(res);
        } catch (_e) {
          failConnection(self, st, ioGen);
          return;
        }
        if (status !== 200 || !isEventStreamMimeType(ct)) {
          failConnection(self, st, ioGen);
          return;
        }
        let eventOrigin = st.origin;
        if (typeof resUrl === "string" && resUrl.length > 0) {
          try {
            const parsedResUrl = new _URL(resUrl);
            eventOrigin = _urlOriginGet(parsedResUrl);
          } catch (_e) {
            eventOrigin = st.origin;
          }
        }
        let initialSseState: Uint8Array | null = null;
        try {
          initialSseState = sseInit(st.lastEventIdBytes);
        } catch (_e) {
          initialSseState = null;
        }
        if (initialSseState === null) {
          failConnection(self, st, ioGen);
          return;
        }
        st.sseState = initialSseState;

        _opsQueueTask(function (): void {
          if (st.closedByUser || st.readyState === CLOSED || st.closeGen !== closeGen) return;
          st.readyState = OPEN;
          _safeCall(_dispatchEvent, self, makeEvent("open"));
        });

        if (body === null || body === undefined) {
          reestablishConnection(self, st, ioGen);
          return;
        }
        let reader: any;
        try {
          reader = _rsGetReader(body);
        } catch (_e) {
          reestablishConnection(self, st, ioGen);
          return;
        }
        st.reader = reader;
        pumpReader(self, st, ioGen, closeGen, reader, eventOrigin);
      },
      function (): void {
        reestablishConnection(self, st, ioGen);
      }
    );
  }

  function EventSource(this: any): any {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'EventSource': Please use the 'new' operator."
      );
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'EventSource': 1 argument required, but only 0 present."
      );
    }
    const rawUrl = _toUSVString(arguments[0]);
    const init =
      arguments.length >= 2
        ? _toWebIDLDictionary(arguments[1], "EventSource")
        : _objectCreate(null);
    const withCredentials = _toWebIDLBoolean(init.withCredentials);

    let parsed: any;
    try {
      parsed = new _URL(rawUrl, resolveBaseUrl());
    } catch (_e) {
      throw new _DOMException(
        "Failed to construct 'EventSource': The URL '" + rawUrl + "' is invalid.",
        "SyntaxError"
      );
    }

    const self = _reflectConstruct(_EventTarget, [], new.target);
    const st: any = _objectCreate(null);
    st.url = _urlHrefGet(parsed);
    st.origin = _urlOriginGet(parsed);
    st.withCredentials = withCredentials;
    st.readyState = CONNECTING;
    st.reconnectionTime = DEFAULT_RECONNECTION_TIME;
    st.lastEventId = "";
    st.lastEventIdBytes = null;
    st.sseState = null;
    st.abortController = null;
    st.reader = null;
    st.timerId = 0;
    st.ioGen = 0;
    st.closeGen = 0;
    st.closedByUser = false;
    _wmSet(_esState, self, st);

    connect(self, st);
    return self;
  }
  _setProtoOf(EventSource, _EventTarget);
  _defineWebInterface(EventSource, "EventSource", _EventTarget.prototype);
  _defineProperty(EventSource, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebConstant(EventSource, EventSource.prototype, "CONNECTING", CONNECTING);
  _defineWebConstant(EventSource, EventSource.prototype, "OPEN", OPEN);
  _defineWebConstant(EventSource, EventSource.prototype, "CLOSED", CLOSED);

  _defineWebGetter(EventSource.prototype, "url", function (this: any): string {
    return getEsState(this).url;
  });
  _defineWebGetter(EventSource.prototype, "withCredentials", function (this: any): boolean {
    return getEsState(this).withCredentials;
  });
  _defineWebGetter(EventSource.prototype, "readyState", function (this: any): number {
    return getEsState(this).readyState;
  });

  _defineEventHandler(EventSource.prototype, "open", { brandCheck: isEventSource });
  _defineEventHandler(EventSource.prototype, "message", { brandCheck: isEventSource });
  _defineEventHandler(EventSource.prototype, "error", { brandCheck: isEventSource });

  _defineWebMethod(
    EventSource.prototype,
    "close",
    function (this: any): void {
      const st = getEsState(this);
      st.closedByUser = true;
      st.readyState = CLOSED;
      st.ioGen++;
      st.closeGen++;
      releaseActiveIo(st);
      st.sseState = null;
      st.lastEventIdBytes = null;
      st.lastEventId = "";
    },
    0
  );

  _registerNonSerializable(function (v: any): boolean {
    return isEventSource(v);
  });

  W.EventSource = EventSource;
});
