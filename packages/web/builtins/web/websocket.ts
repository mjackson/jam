// WHATWG WebSockets Standard (`WebSocket`).
// Pure precompiled TypeScript built on captured primordials (`ops._`), `EventTarget`,
// `URL`, `Blob`, `CloseEvent`, `MessageEvent`, and flat `ops.ws*` IPC bridges.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _Uint8Array = W.Uint8Array;
  const _ArrayBuffer = W.ArrayBuffer;
  const _Map = W.Map;
  const _mapGet = W.mapGet;
  const _mapSet = W.mapSet;
  const _mapDelete = W.mapDelete;
  const _Set = W.Set;
  const _setAdd = W.setAdd;
  const _setHas = W.setHas;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _objectCreate = W.objectCreate;
  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _setProtoOf = W.setProtoOf;
  const _reflectConstruct = W.reflectConstruct;
  const _uncurry = W.uncurry;
  const _symIterator = W.symIterator;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _taSet: any = W.taSet;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;
  const _abByteLength = W.abByteLength;
  const _emptyU8 = W.emptyU8;

  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _isTypedArray = W.isTypedArray;
  const _isDataView = W.isDataView;
  const _isBlob = W.isBlob;
  const _blobBytes = W.blobBytes;
  const _createBlobRaw = W.createBlobRaw;
  const _decodeUtf8Bytes = W.decodeUtf8Bytes;

  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebAccessor = W.defineWebAccessor;
  const _defineWebMethod = W.defineWebMethod;
  const _defineWebConstant = W.defineWebConstant;
  const _toWebIDLString = W.toWebIDLString;
  const _toUSVString = W.toUSVString;
  const _toWebIDLSequence = W.toWebIDLSequence;
  const _toWebIDLUnsignedShort = W.toWebIDLUnsignedShort;
  const _registerNonSerializable = W.registerNonSerializable;

  const _EventTarget = W.EventTarget;
  const _dispatchEvent = _uncurry(_EventTarget.prototype.dispatchEvent);
  const _defineEventHandler = W.defineEventHandler;
  const _createTrustedEvent = W.createTrustedEvent;
  const _createTrustedCloseEvent = W.createTrustedCloseEvent;
  const _createTrustedMessageEvent = W.createTrustedMessageEvent;

  const _URL = W.URL;
  const _urlProto = _URL.prototype;
  const _urlHrefDesc = _getOwnPropDesc(_urlProto, "href");
  const _urlProtocolDesc = _getOwnPropDesc(_urlProto, "protocol");
  const _urlHostDesc = _getOwnPropDesc(_urlProto, "host");
  const _urlHrefGet: any = _uncurry(_urlHrefDesc && _urlHrefDesc.get);
  const _urlProtocolGet: any = _uncurry(_urlProtocolDesc && _urlProtocolDesc.get);
  const _urlHostGet: any = _uncurry(_urlHostDesc && _urlHostDesc.get);

  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsQueueTask = ops.queueTask;
  const _opsSetWsDeliver = ops.setWsDeliver;
  const _opsWsOpen = ops.wsOpen;
  const _opsWsSend = ops.wsSend;
  const _opsWsClose = ops.wsClose;
  const _opsWsPullCredit = ops.wsPullCredit;

  // WebSocket readyState constants (WHATWG WebSockets §9.3).
  const CONNECTING = 0;
  const OPEN = 1;
  const CLOSING = 2;
  const CLOSED = 3;

  // IPC wire constants matching `packages/runtime/src/ipc/host_ipc.blood`.
  const WS_SEND_KIND_TEXT = 1;
  const WS_SEND_KIND_BINARY = 2;

  const WS_EVENT_OPEN = 1;
  const WS_EVENT_TEXT = 2;
  const WS_EVENT_BINARY = 3;
  const WS_EVENT_CLOSE = 4;
  const WS_EVENT_ERROR = 5;
  const WS_EVENT_WINDOW = 6;

  const WS_EVENT_FLAG_WAS_CLEAN = 1;
  const WS_WINDOW_DIR_SEND = 0;

  const MAX_URL_BYTES = 16384;
  const MAX_PROTOCOLS = 64;
  const MAX_PROTOCOL_BYTES = 1024;
  // Matches `WS_EGRESS_INITIAL_SEND_CREDIT` (`egress_ws.blood`) and `WS_DEFAULT_WS_WINDOW_BYTES` (`worker_scheduler.blood`).
  const DEFAULT_SEND_WINDOW = 262144;
  const MAX_SEND_PAYLOAD_BYTES = DEFAULT_SEND_WINDOW;
  const MAX_CLOSE_REASON_BYTES = 123;
  const MAX_WINDOW_DELTA = 67108864;

  const _clampOpts: any = _objectCreate(null);
  _clampOpts.clamp = true;

  // Internal per-instance state and live socket table (keyed by wsId, deleted on CLOSE/ERROR).
  const _wsState = new _WeakMap();
  const _activeSockets = new _Map();

  function isWebSocket(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    return _wmGet(_wsState, v) !== undefined;
  }

  function getState(receiver: any): any {
    if (typeof receiver !== "object" || receiver === null) {
      throw new _TypeError("Illegal invocation");
    }
    const st = _wmGet(_wsState, receiver);
    if (st === undefined) {
      throw new _TypeError("Illegal invocation");
    }
    return st;
  }

  function encodeUtf8(s: string): Uint8Array {
    if (s.length === 0) return _emptyU8;
    return _opsTextEncodeUtf16(s);
  }

  function writeU16Le(dst: Uint8Array, off: number, val: number): void {
    dst[off] = val & 0xff;
    dst[off + 1] = (val >>> 8) & 0xff;
  }

  // RFC 7230 §3.2.6 tchar check for subprotocol tokens.
  function isTokenChar(cc: number): boolean {
    if (cc >= 0x30 && cc <= 0x39) return true; // 0-9
    if (cc >= 0x41 && cc <= 0x5a) return true; // A-Z
    if (cc >= 0x61 && cc <= 0x7a) return true; // a-z
    switch (cc) {
      case 0x21: // !
      case 0x23: // #
      case 0x24: // $
      case 0x25: // %
      case 0x26: // &
      case 0x27: // '
      case 0x2a: // *
      case 0x2b: // +
      case 0x2d: // -
      case 0x2e: // .
      case 0x5e: // ^
      case 0x5f: // _
      case 0x60: // `
      case 0x7c: // |
      case 0x7e: // ~
        return true;
      default:
        return false;
    }
  }

  function isValidProtocolToken(token: string): boolean {
    const len = token.length;
    if (len === 0 || len > MAX_PROTOCOL_BYTES) return false;
    for (let i = 0; i < len; i++) {
      if (!isTokenChar(_strCharCodeAt(token, i))) return false;
    }
    return true;
  }

  function makeIndexedStore(): any {
    const out: any = _objectCreate(null);
    out.length = 0;
    return out;
  }

  function normalizeProtocols(raw: any): any {
    const out = makeIndexedStore();
    if (raw === undefined) return out;
    let list: any;
    if ((typeof raw === "object" && raw !== null) || typeof raw === "function") {
      const iterMethod = raw[_symIterator];
      if (iterMethod !== undefined && iterMethod !== null) {
        list = _toWebIDLSequence(raw, "WebSocket", _toUSVString);
      } else {
        list = makeIndexedStore();
        list[0] = _toUSVString(raw);
        list.length = 1;
      }
    } else {
      list = makeIndexedStore();
      list[0] = _toUSVString(raw);
      list.length = 1;
    }
    const len = list.length;
    if (len > MAX_PROTOCOLS) {
      throw new _DOMException(
        "Failed to construct 'WebSocket': Too many subprotocols.",
        "SyntaxError"
      );
    }
    const seen = new _Set();
    for (let i = 0; i < len; i++) {
      const proto = list[i];
      if (!isValidProtocolToken(proto)) {
        throw new _DOMException(
          "Failed to construct 'WebSocket': The subprotocol '" + proto + "' is invalid.",
          "SyntaxError"
        );
      }
      if (_setHas(seen, proto)) {
        throw new _DOMException(
          "Failed to construct 'WebSocket': The subprotocol '" + proto + "' is duplicated.",
          "SyntaxError"
        );
      }
      _setAdd(seen, proto);
      out[i] = proto;
    }
    out.length = len;
    return out;
  }

  function parseWebSocketUrl(rawUrl: string): any {
    let parsed: any;
    try {
      parsed = new _URL(rawUrl);
    } catch (_err) {
      throw new _DOMException(
        "Failed to construct 'WebSocket': The URL '" + rawUrl + "' is invalid.",
        "SyntaxError"
      );
    }
    let protocol = _urlProtocolGet(parsed);
    let href = _urlHrefGet(parsed);
    if (protocol === "http:") {
      parsed = new _URL("ws:" + _strSlice(href, 5));
      protocol = _urlProtocolGet(parsed);
      href = _urlHrefGet(parsed);
    } else if (protocol === "https:") {
      parsed = new _URL("wss:" + _strSlice(href, 6));
      protocol = _urlProtocolGet(parsed);
      href = _urlHrefGet(parsed);
    } else if (protocol !== "ws:" && protocol !== "wss:") {
      throw new _DOMException(
        "Failed to construct 'WebSocket': The URL's scheme must be either 'ws' or 'wss'. '" +
          protocol +
          "' is not allowed.",
        "SyntaxError"
      );
    }
    // Check href for '#' to reject empty fragments (`ws://example.com/#`) as well as non-empty ones.
    if (_strIndexOf(href, "#") >= 0) {
      throw new _DOMException(
        "Failed to construct 'WebSocket': The URL contains a fragment identifier ('" +
          href +
          "'). Fragment identifiers are not allowed in WebSocket URLs.",
        "SyntaxError"
      );
    }
    const host = _urlHostGet(parsed);
    const out: any = _objectCreate(null);
    out.href = href;
    out.origin = protocol + "//" + host;
    return out;
  }

  function encodeWsOpen(urlBytes: Uint8Array, protocols: any): Uint8Array | null {
    const urlLen = _taByteLength(urlBytes);
    if (urlLen === 0 || urlLen > MAX_URL_BYTES) return null;
    const protoCount = protocols.length;
    let total = 14 + urlLen;
    for (let i = 0; i < protoCount; i++) {
      total += 2 + protocols[i].length;
    }
    const out = new _Uint8Array(total);
    // [ws_id:u32(0)][flags:u16(0)][url_len:u16][proto_cnt:u16][hdr_cnt:u16(0)][reserved:u16(0)]
    writeU16Le(out, 6, urlLen);
    writeU16Le(out, 8, protoCount);
    let off = 14;
    _taSet(out, urlBytes, off);
    off += urlLen;
    for (let i = 0; i < protoCount; i++) {
      const p = protocols[i];
      const plen = p.length;
      writeU16Le(out, off, plen);
      off += 2;
      for (let j = 0; j < plen; j++) {
        out[off + j] = _strCharCodeAt(p, j);
      }
      off += plen;
    }
    return out;
  }

  function resetSendQueue(st: any): void {
    st.sendQueue = makeIndexedStore();
    st.queueHead = 0;
    st.queuedBytes = 0;
  }

  function clearUnsentQueue(st: any): void {
    const unsent = st.queuedBytes;
    resetSendQueue(st);
    const next = st.bufferedAmount - unsent;
    st.bufferedAmount = next > 0 ? next : 0;
  }

  function pullRecvCredit(wsId: number, totalBytes: number): void {
    let rem = totalBytes;
    while (rem > 0) {
      const delta = rem > MAX_WINDOW_DELTA ? MAX_WINDOW_DELTA : rem;
      if (!_opsWsPullCredit(wsId, delta)) return;
      rem -= delta;
    }
  }

  function failSocket(ws: any, st: any): void {
    if (st.wsId !== 0) {
      _mapDelete(_activeSockets, st.wsId);
    }
    st.closedByHost = true;
    clearUnsentQueue(st);
    _opsQueueTask(function (): void {
      if (st.readyState === CLOSED) return;
      st.readyState = CLOSED;
      st.inFlightBytes = 0;
      st.bufferedAmount = 0;
      _dispatchEvent(ws, _createTrustedEvent("error"));
      _dispatchEvent(
        ws,
        _createTrustedCloseEvent("close", { wasClean: false, code: 1006, reason: "" })
      );
    });
  }

  function flushSendQueue(ws: any, st: any): void {
    if (st.flushing) return;
    st.flushing = true;
    try {
      while (
        st.readyState === OPEN &&
        !st.closedByHost &&
        st.queueHead < st.sendQueue.length
      ) {
        const q = st.sendQueue;
        const item = q[st.queueHead];
        const len = item.len;
        if (len > MAX_SEND_PAYLOAD_BYTES) {
          q[st.queueHead] = undefined;
          st.queueHead++;
          st.queuedBytes = st.queuedBytes > len ? st.queuedBytes - len : 0;
          const next = st.bufferedAmount - len;
          st.bufferedAmount = next > 0 ? next : 0;
          failSocket(ws, st);
          break;
        }
        if (len > 0 && len > st.sendCredit) {
          break;
        }
        q[st.queueHead] = undefined;
        st.queueHead++;
        st.queuedBytes = st.queuedBytes > len ? st.queuedBytes - len : 0;
        if (st.queueHead >= q.length) {
          resetSendQueue(st);
        } else if (st.queueHead >= 64 && st.queueHead * 2 >= q.length) {
          const rem = q.length - st.queueHead;
          const fresh = makeIndexedStore();
          for (let i = 0; i < rem; i++) {
            fresh[i] = q[st.queueHead + i];
          }
          fresh.length = rem;
          st.sendQueue = fresh;
          st.queueHead = 0;
        }
        if (
          typeof _opsWsSend !== "function" ||
          !_opsWsSend(st.wsId, item.kind, len > 0 ? item.bytes : null)
        ) {
          const next = st.bufferedAmount - len;
          st.bufferedAmount = next > 0 ? next : 0;
          failSocket(ws, st);
          break;
        }
        if (len > 0) {
          st.sendCredit = st.sendCredit > len ? st.sendCredit - len : 0;
          st.inFlightBytes += len;
        }
      }
    } finally {
      st.flushing = false;
    }
  }

  function copyBytes(src: Uint8Array): Uint8Array {
    const len = _taByteLength(src);
    if (len === 0) return _emptyU8;
    const copy = new _Uint8Array(len);
    _taSet(copy, src);
    return copy;
  }

  function extractSendBytes(data: any): any {
    const out: any = _objectCreate(null);
    if (_isBlob(data)) {
      out.kind = WS_SEND_KIND_BINARY;
      out.bytes = _blobBytes(data);
      return out;
    }
    if (_isArrayBuffer(data)) {
      out.kind = WS_SEND_KIND_BINARY;
      if (_isDetachedArrayBuffer(data) || _abByteLength(data) === 0) {
        out.bytes = _emptyU8;
      } else {
        out.bytes = copyBytes(new _Uint8Array(data));
      }
      return out;
    }
    if (_isTypedArray(data)) {
      const buf = _taBuffer(data);
      if (!_isArrayBuffer(buf)) {
        throw new _TypeError(
          "Failed to execute 'send' on 'WebSocket': SharedArrayBuffer views are not supported."
        );
      }
      out.kind = WS_SEND_KIND_BINARY;
      if (_isDetachedArrayBuffer(buf)) {
        out.bytes = _emptyU8;
      } else {
        const len = _taByteLength(data);
        out.bytes = len === 0 ? _emptyU8 : copyBytes(new _Uint8Array(buf, _taByteOffset(data), len));
      }
      return out;
    }
    if (_isDataView(data)) {
      const buf = _dvBuffer(data);
      if (!_isArrayBuffer(buf)) {
        throw new _TypeError(
          "Failed to execute 'send' on 'WebSocket': SharedArrayBuffer views are not supported."
        );
      }
      out.kind = WS_SEND_KIND_BINARY;
      if (_isDetachedArrayBuffer(buf)) {
        out.bytes = _emptyU8;
      } else {
        const len = _dvByteLength(data);
        out.bytes = len === 0 ? _emptyU8 : copyBytes(new _Uint8Array(buf, _dvByteOffset(data), len));
      }
      return out;
    }
    if (_isSharedArrayBuffer(data)) {
      throw new _TypeError(
        "Failed to execute 'send' on 'WebSocket': SharedArrayBuffer is not supported."
      );
    }
    out.kind = WS_SEND_KIND_TEXT;
    out.bytes = encodeUtf8(_toUSVString(data));
    return out;
  }

  function onWsEvent(
    kind: number,
    wsId: number,
    flags: number,
    code: number,
    _errorCode: number,
    protocolOrNull: Uint8Array | null,
    dataOrNull: Uint8Array | null
  ): void {
    const entry = _mapGet(_activeSockets, wsId);
    if (entry === undefined) return;
    const ws = entry.ws;
    const st = entry.st;

    if (kind === WS_EVENT_OPEN) {
      const protoStr = protocolOrNull !== null ? _decodeUtf8Bytes(protocolOrNull) : "";
      _opsQueueTask(function (): void {
        if (st.readyState !== CONNECTING) return;
        st.readyState = OPEN;
        st.protocol = protoStr;
        _dispatchEvent(ws, _createTrustedEvent("open"));
        flushSendQueue(ws, st);
      });
      return;
    }

    if (kind === WS_EVENT_TEXT) {
      const byteLen = dataOrNull !== null ? _taByteLength(dataOrNull) : 0;
      const text = byteLen > 0 ? _decodeUtf8Bytes(dataOrNull!) : "";
      _opsQueueTask(function (): void {
        if (st.readyState !== OPEN) return;
        if (byteLen > 0 && !st.closedByHost && typeof _opsWsPullCredit === "function") {
          pullRecvCredit(wsId, byteLen);
        }
        _dispatchEvent(ws, _createTrustedMessageEvent("message", text, st.origin));
      });
      return;
    }

    if (kind === WS_EVENT_BINARY) {
      const byteLen = dataOrNull !== null ? _taByteLength(dataOrNull) : 0;
      const copy = byteLen > 0 ? copyBytes(dataOrNull!) : _emptyU8;
      _opsQueueTask(function (): void {
        if (st.readyState !== OPEN) return;
        if (byteLen > 0 && !st.closedByHost && typeof _opsWsPullCredit === "function") {
          pullRecvCredit(wsId, byteLen);
        }
        let payload: any;
        if (st.binaryType === "arraybuffer") {
          const ab = new _ArrayBuffer(byteLen);
          if (byteLen > 0) _taSet(new _Uint8Array(ab), copy);
          payload = ab;
        } else {
          payload = _createBlobRaw(copy, "");
        }
        _dispatchEvent(ws, _createTrustedMessageEvent("message", payload, st.origin));
      });
      return;
    }

    if (kind === WS_EVENT_CLOSE) {
      _mapDelete(_activeSockets, wsId);
      st.closedByHost = true;
      clearUnsentQueue(st);
      const wasClean = (flags & WS_EVENT_FLAG_WAS_CLEAN) !== 0;
      const closeCode = code & 0xffff;
      const reasonStr =
        dataOrNull !== null && _taByteLength(dataOrNull) > 0
          ? _decodeUtf8Bytes(dataOrNull)
          : "";
      _opsQueueTask(function (): void {
        if (st.readyState === CLOSED) return;
        st.readyState = CLOSED;
        st.inFlightBytes = 0;
        st.bufferedAmount = 0;
        _dispatchEvent(
          ws,
          _createTrustedCloseEvent("close", { wasClean, code: closeCode, reason: reasonStr })
        );
      });
      return;
    }

    if (kind === WS_EVENT_ERROR) {
      failSocket(ws, st);
      return;
    }

    if (kind === WS_EVENT_WINDOW) {
      if (flags === WS_WINDOW_DIR_SEND) {
        const delta = code >>> 0;
        if (delta > 0) {
          const refunded = delta < st.inFlightBytes ? delta : st.inFlightBytes;
          st.inFlightBytes -= refunded;
          const nextBuf = st.bufferedAmount - refunded;
          st.bufferedAmount = nextBuf > 0 ? nextBuf : 0;
          const nextCredit = st.sendCredit + delta;
          st.sendCredit = nextCredit > DEFAULT_SEND_WINDOW ? DEFAULT_SEND_WINDOW : nextCredit;
          flushSendQueue(ws, st);
        }
      }
    }
  }

  if (typeof _opsSetWsDeliver === "function") {
    _opsSetWsDeliver(onWsEvent);
  }

  // ---- WebSocket constructor ----
  function WebSocket(this: any, _url: any, _protocols?: any): any {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'WebSocket': Please use the 'new' operator."
      );
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'WebSocket': 1 argument required, but only 0 present."
      );
    }
    const urlStr = _toUSVString(arguments[0]);
    const parsed = parseWebSocketUrl(urlStr);
    const protocols = normalizeProtocols(arguments.length >= 2 ? arguments[1] : undefined);
    const urlBytes = encodeUtf8(parsed.href);
    const openPayload = encodeWsOpen(urlBytes, protocols);

    const self = _reflectConstruct(_EventTarget, [], new.target);
    const st: any = _objectCreate(null);
    st.wsId = 0;
    st.url = parsed.href;
    st.origin = parsed.origin;
    st.readyState = CONNECTING;
    st.bufferedAmount = 0;
    st.inFlightBytes = 0;
    st.queuedBytes = 0;
    st.sendCredit = DEFAULT_SEND_WINDOW;
    st.sendQueue = makeIndexedStore();
    st.queueHead = 0;
    st.flushing = false;
    st.closedByHost = false;
    st.extensions = "";
    st.protocol = "";
    st.binaryType = "blob";
    _wmSet(_wsState, self, st);

    if (openPayload === null || typeof _opsWsOpen !== "function") {
      failSocket(self, st);
      return self;
    }
    const wsId = _opsWsOpen(openPayload) >>> 0;
    if (wsId === 0) {
      failSocket(self, st);
      return self;
    }
    st.wsId = wsId;
    const entry: any = _objectCreate(null);
    entry.ws = self;
    entry.st = st;
    _mapSet(_activeSockets, wsId, entry);
    return self;
  }

  _setProtoOf(WebSocket, _EventTarget);
  _defineWebInterface(WebSocket, "WebSocket", _EventTarget.prototype);
  _defineProperty(WebSocket, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebConstant(WebSocket, WebSocket.prototype, "CONNECTING", CONNECTING);
  _defineWebConstant(WebSocket, WebSocket.prototype, "OPEN", OPEN);
  _defineWebConstant(WebSocket, WebSocket.prototype, "CLOSING", CLOSING);
  _defineWebConstant(WebSocket, WebSocket.prototype, "CLOSED", CLOSED);

  _defineWebGetter(WebSocket.prototype, "url", function (this: any): string {
    return getState(this).url;
  });
  _defineWebGetter(WebSocket.prototype, "readyState", function (this: any): number {
    return getState(this).readyState;
  });
  _defineWebGetter(WebSocket.prototype, "bufferedAmount", function (this: any): number {
    return getState(this).bufferedAmount;
  });
  _defineWebGetter(WebSocket.prototype, "extensions", function (this: any): string {
    return getState(this).extensions;
  });
  _defineWebGetter(WebSocket.prototype, "protocol", function (this: any): string {
    return getState(this).protocol;
  });

  _defineWebAccessor(
    WebSocket.prototype,
    "binaryType",
    function (this: any): string {
      return getState(this).binaryType;
    },
    function (this: any, val: any): void {
      const st = getState(this);
      const s = _toWebIDLString(val);
      if (s === "blob" || s === "arraybuffer") {
        st.binaryType = s;
      }
    }
  );

  _defineWebMethod(
    WebSocket.prototype,
    "send",
    function (this: any, data: any): void {
      const st = getState(this);
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'send' on 'WebSocket': 1 argument required, but only 0 present."
        );
      }
      if (st.readyState === CONNECTING) {
        throw new _DOMException(
          "Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.",
          "InvalidStateError"
        );
      }
      if (st.readyState === CLOSING || st.readyState === CLOSED || st.closedByHost) {
        return;
      }
      const encoded = extractSendBytes(data);
      if (st.readyState !== OPEN || st.closedByHost) {
        return;
      }
      const len = _taByteLength(encoded.bytes);
      const item: any = _objectCreate(null);
      item.kind = encoded.kind;
      item.bytes = encoded.bytes;
      item.len = len;
      st.bufferedAmount += len;
      st.queuedBytes += len;
      st.sendQueue[st.sendQueue.length++] = item;
      flushSendQueue(this, st);
    },
    1
  );

  _defineWebMethod(
    WebSocket.prototype,
    "close",
    function (this: any, code?: any, reason?: any): void {
      const st = getState(this);
      let hasCode = false;
      let closeCode = 0;
      if (code !== undefined) {
        hasCode = true;
        closeCode = _toWebIDLUnsignedShort(code, _clampOpts);
        if (closeCode !== 1000 && (closeCode < 3000 || closeCode > 4999)) {
          throw new _DOMException(
            "Failed to execute 'close' on 'WebSocket': The close code must be either 1000, or between 3000 and 4999. " +
              closeCode +
              " is neither.",
            "InvalidAccessError"
          );
        }
      }
      let reasonBytes: Uint8Array | null = null;
      if (reason !== undefined) {
        const reasonStr = _toUSVString(reason);
        const enc = encodeUtf8(reasonStr);
        if (_taByteLength(enc) > MAX_CLOSE_REASON_BYTES) {
          throw new _DOMException(
            "Failed to execute 'close' on 'WebSocket': The close reason must not be greater than 123 UTF-8 bytes.",
            "SyntaxError"
          );
        }
        if (_taByteLength(enc) > 0) {
          reasonBytes = enc;
          if (!hasCode) {
            hasCode = true;
            closeCode = 1000;
          }
        }
      }
      if (st.readyState === CLOSING || st.readyState === CLOSED) {
        return;
      }
      st.readyState = CLOSING;
      clearUnsentQueue(st);
      if (st.closedByHost) return;
      if (
        typeof _opsWsClose !== "function" ||
        !_opsWsClose(st.wsId, hasCode ? closeCode : 0, reasonBytes)
      ) {
        failSocket(this, st);
      }
    },
    0
  );

  _defineEventHandler(WebSocket.prototype, "open", { brandCheck: isWebSocket });
  _defineEventHandler(WebSocket.prototype, "message", { brandCheck: isWebSocket });
  _defineEventHandler(WebSocket.prototype, "error", { brandCheck: isWebSocket });
  _defineEventHandler(WebSocket.prototype, "close", { brandCheck: isWebSocket });

  _registerNonSerializable(isWebSocket);
});
