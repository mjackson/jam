// WHATWG Fetch Standard data types: `Headers`, `Request`, `Response`.
// Pure precompiled TypeScript built on captured primordials (`ops._`), `URL`, `URLSearchParams`,
// `Blob`, `File`, `FormData`, `ReadableStream`, and `AbortSignal`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _Object = W.Object;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _RangeError = W.RangeError;
  const _Number = W.Number;
  const _String = W.String;
  const _Promise = W.Promise;
  const _promiseThen = W.promiseThen;
  const _Map = W.Map;
  const _mapGet = W.mapGet;
  const _mapSet = W.mapSet;
  const _mapDelete = W.mapDelete;
  const _DOMException = W.DOMException;
  const _Array = W.Array;
  const _ArrayBuffer = W.ArrayBuffer;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _WeakSet = W.WeakSet;
  const _wsAdd = W.wsAdd;
  const _wsHas = W.wsHas;
  const _readU32Le = W.readU32Le;
  const _defineProperty = W.defineProperty;
  const _objectCreate = W.objectCreate;
  const _getProtoOf = W.getProtoOf;
  const _keys = W.keys;
  const _hasOwn = W.hasOwn;
  const _safeCall = W.call;
  const _Symbol = W.Symbol;
  const _uncurry = W.uncurry;
  const _symIterator = W.symIterator;
  const _symToStringTag = W.symToStringTag;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strFromCharCode = W.strFromCharCode;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _strToLowerCase = W.strToLowerCase;
  const _strToUpperCase = W.strToUpperCase;
  const _parseJSON = W.parseJSON;
  const _stringifyJSON = W.stringifyJSON;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;

  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _isTypedArray = W.isTypedArray;
  const _isDataView = W.isDataView;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;
  const _taSet: any = W.taSet;
  const _taSubarray: any = W.taSubarray;
  const _reflectOwnKeys = W.reflectOwnKeys;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _dateNow = W.dateNow;
  const _reExec = W.reExec;
  const _uspForEachPair = W.uspForEachPair;

  const _URL = W.URL;
  const _URLSearchParams = W.URLSearchParams;
  const _isBlob = W.isBlob;
  const _isFile = W.isFile;
  const _isFormData = W.isFormData;
  const _isReadableStream = W.isReadableStream;
  const _isReadableStreamDisturbed = W.isReadableStreamDisturbed;
  const _isReadableStreamLocked = W.isReadableStreamLocked;
  const _staticStreamRaw = new _WeakMap();
  const _rsReaderRead: any = _uncurry(W.ReadableStreamDefaultReader.prototype.read);
  const _rsReaderCancel: any = _uncurry(W.ReadableStreamDefaultReader.prototype.cancel);
  const _rsCtrlProto = (W.g as any).ReadableStreamDefaultController.prototype;
  const _rsCtrlEnqueue: any = _uncurry(_rsCtrlProto.enqueue);
  const _rsCtrlClose: any = _uncurry(_rsCtrlProto.close);
  const _rsCtrlError: any = _uncurry(_rsCtrlProto.error);
  const _AbortController = W.AbortController;
  const _isAbortSignal = W.isAbortSignal;
  const _addAbortStep = W.addAbortStep;
  const _removeAbortStep = W.removeAbortStep;
  const _sigProto = W.AbortSignal.prototype;
  const _sigAbortedDesc = _getOwnPropDesc(_sigProto, "aborted");
  const _sigReasonDesc = _getOwnPropDesc(_sigProto, "reason");
  const _sigAbortedGet: any = _sigAbortedDesc && _sigAbortedDesc.get ? _uncurry(_sigAbortedDesc.get) : undefined;
  const _sigReasonGet: any = _sigReasonDesc && _sigReasonDesc.get ? _uncurry(_sigReasonDesc.get) : undefined;
  const _urlProto = _URL.prototype;
  const _urlHrefDesc = _getOwnPropDesc(_urlProto, "href");
  const _urlProtocolDesc = _getOwnPropDesc(_urlProto, "protocol");
  const _urlUsernameDesc = _getOwnPropDesc(_urlProto, "username");
  const _urlPasswordDesc = _getOwnPropDesc(_urlProto, "password");
  const _urlHrefGet: any = _urlHrefDesc && _urlHrefDesc.get ? _uncurry(_urlHrefDesc.get) : undefined;
  const _urlProtocolGet: any = _urlProtocolDesc && _urlProtocolDesc.get ? _uncurry(_urlProtocolDesc.get) : undefined;
  const _urlUsernameGet: any = _urlUsernameDesc && _urlUsernameDesc.get ? _uncurry(_urlUsernameDesc.get) : undefined;
  const _urlPasswordGet: any = _urlPasswordDesc && _urlPasswordDesc.get ? _uncurry(_urlPasswordDesc.get) : undefined;

  const _defineGlobal = W.defineGlobal;
  const _setFnMeta = W.setFnMeta;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;

  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsTextDecode = ops.textDecode;
  const _opsUtf8DecodeSlice = ops.utf8DecodeSlice;
  const _opsSetFetchDeliver = ops.setFetchDeliver;
  const _opsFetchStart = ops.fetchStart;
  const _opsFetchReqBody = ops.fetchReqBody;
  const _opsFetchPullCredit = ops.fetchPullCredit;
  const _opsFetchAbort = ops.fetchAbort;
  const _opsWaitUntilTrack = ops.waitUntilTrack;
  const _opsIsCtx = ops.isCtx;

  function pResolve(v: any): any {
    return new _Promise((res: any) => res(v));
  }
  function pReject(r: any): any {
    return new _Promise((_res: any, rej: any) => rej(r));
  }
  let _utf8DecScratch: Uint8Array | null = null;
  function utf8Encode(s: string): Uint8Array {
    return s.length === 0 ? new _Uint8Array(0) : _opsTextEncodeUtf16(s);
  }
  function utf8Decode(bytes: Uint8Array, ignoreBom: boolean = false, fatal: boolean = false): string {
    if (_taByteLength(bytes) === 0) return "";
    let stateBuf = _utf8DecScratch;
    if (stateBuf === null) {
      stateBuf = new _Uint8Array(16);
      _utf8DecScratch = stateBuf;
    }
    stateBuf[0] = 0;
    stateBuf[1] = (fatal ? 1 : 0) | (ignoreBom ? 2 : 0);
    stateBuf[2] = 0;
    stateBuf[3] = 0;
    stateBuf[4] = 0x80;
    stateBuf[5] = 0xbf;
    stateBuf[6] = 0;
    stateBuf[7] = 0;
    stateBuf[8] = 0;
    stateBuf[9] = 0;
    stateBuf[10] = 0;
    stateBuf[11] = 0;
    const out = _opsTextDecode(stateBuf, bytes, false);
    if (out === null) {
      if (fatal) throw new _TypeError("Invalid UTF-8.");
      return "";
    }
    return out;
  }
  function cloneU8(src: Uint8Array): Uint8Array {
    const len = _taByteLength(src);
    const copy = new _Uint8Array(len);
    if (len > 0) _taSet(copy, src);
    return copy;
  }
  function toByteString(v: any, label: string): string {
    const s = _toWebIDLString(v);
    for (let i = 0; i < s.length; i++) {
      if (_strCharCodeAt(s, i) > 0xff) {
        throw new _TypeError(label + " contains characters outside ByteString range (0x00..0xFF).");
      }
    }
    return s;
  }
  const _TOKEN_LUT = new _Uint8Array(128);
  for (let i = 0x30; i <= 0x39; i++) _TOKEN_LUT[i] = 1;
  for (let i = 0x41; i <= 0x5a; i++) _TOKEN_LUT[i] = 1;
  for (let i = 0x61; i <= 0x7a; i++) _TOKEN_LUT[i] = 1;
  const _tokExtra = [0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2a, 0x2b, 0x2d, 0x2e, 0x5e, 0x5f, 0x60, 0x7c, 0x7e];
  for (let i = 0; i < _tokExtra.length; i++) _TOKEN_LUT[_tokExtra[i]] = 1;
  function asciiLower(s: string): string {
    const n = s.length;
    let hasUpper = false;
    let isAscii = true;
    for (let i = 0; i < n; i++) {
      const c = _strCharCodeAt(s, i);
      if (c >= 0x41 && c <= 0x5a) hasUpper = true;
      else if (c >= 0x80) { isAscii = false; break; }
    }
    if (!hasUpper && isAscii) return s;
    if (isAscii) return _strToLowerCase(s);
    let out = "";
    let changed = false;
    for (let i = 0; i < n; i++) {
      const c = _strCharCodeAt(s, i);
      if (c >= 0x41 && c <= 0x5a) { out += _strFromCharCode(c + 32); changed = true; }
      else out += _strFromCharCode(c);
    }
    return changed ? out : s;
  }
  function asciiUpper(s: string): string {
    const n = s.length;
    let hasLower = false;
    let isAscii = true;
    for (let i = 0; i < n; i++) {
      const c = _strCharCodeAt(s, i);
      if (c >= 0x61 && c <= 0x7a) hasLower = true;
      else if (c >= 0x80) { isAscii = false; break; }
    }
    if (!hasLower && isAscii) return s;
    if (isAscii) return _strToUpperCase(s);
    let out = "";
    let changed = false;
    for (let i = 0; i < n; i++) {
      const c = _strCharCodeAt(s, i);
      if (c >= 0x61 && c <= 0x7a) { out += _strFromCharCode(c - 32); changed = true; }
      else out += _strFromCharCode(c);
    }
    return changed ? out : s;
  }
  function isTokenChar(c: number): boolean {
    return c < 128 && _TOKEN_LUT[c] === 1;
  }
  function isValidHeaderName(name: string): boolean {
    if (name.length === 0) return false;
    for (let i = 0; i < name.length; i++) {
      if (!isTokenChar(_strCharCodeAt(name, i))) return false;
    }
    return true;
  }
  function isHttpWhitespace(c: number): boolean {
    return c === 0x09 || c === 0x0a || c === 0x0d || c === 0x20;
  }
  function normalizeHeaderValue(raw: string): string {
    let start = 0;
    let end = raw.length;
    while (start < end && isHttpWhitespace(_strCharCodeAt(raw, start))) start++;
    while (end > start && isHttpWhitespace(_strCharCodeAt(raw, end - 1))) end--;
    return start === 0 && end === raw.length ? raw : _strSlice(raw, start, end);
  }
  function isValidHeaderValue(val: string): boolean {
    for (let i = 0; i < val.length; i++) {
      const c = _strCharCodeAt(val, i);
      if (c === 0x00 || c === 0x0a || c === 0x0d || c > 0xff) return false;
    }
    return true;
  }
  function isValidMethod(m: string): boolean {
    return isValidHeaderName(m);
  }
  function isForbiddenMethod(m: string): boolean {
    const u = asciiUpper(m);
    return u === "CONNECT" || u === "TRACE" || u === "TRACK";
  }
  function normalizeMethod(m: string): string {
    const u = asciiUpper(m);
    if (u === "DELETE" || u === "GET" || u === "HEAD" || u === "OPTIONS" || u === "POST" || u === "PUT") {
      return u;
    }
    return m;
  }
  function isValidStatusText(s: string): boolean {
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      if (c > 0xff) return false;
      if (c !== 0x09 && c !== 0x20 && c < 0x21) return false;
      if (c === 0x7f) return false;
    }
    return true;
  }
  function isNullBodyStatus(status: number): boolean {
    return status === 101 || status === 103 || status === 204 || status === 205 || status === 304;
  }
  function isRedirectStatus(status: number): boolean {
    return status === 301 || status === 302 || status === 303 || status === 307 || status === 308;
  }

  // ---- Header guard checks (WHATWG Fetch §2.2.2) ----
  const _forbiddenReqNames = _objectCreate(null);
  const _forbReqList = [
    "accept-charset", "accept-encoding", "access-control-request-headers",
    "access-control-request-method", "connection", "content-length", "cookie",
    "cookie2", "date", "dnt", "expect", "host", "keep-alive", "origin", "referer",
    "set-cookie", "te", "trailer", "transfer-encoding", "upgrade", "via",
  ];
  for (let i = 0; i < _forbReqList.length; i++) _forbiddenReqNames[_forbReqList[i]] = true;

  function isForbiddenRequestHeader(nameLower: string, val: string): boolean {
    if (_forbiddenReqNames[nameLower]) return true;
    if (nameLower.length >= 6 && _strSlice(nameLower, 0, 6) === "proxy-") return true;
    if (nameLower.length >= 4 && _strSlice(nameLower, 0, 4) === "sec-") return true;
    if (nameLower === "x-http-method" || nameLower === "x-http-method-override" || nameLower === "x-method-override") {
      const parts = splitComma(val);
      for (let i = 0; i < parts.length; i++) {
        if (isForbiddenMethod(parts[i])) return true;
      }
    }
    return false;
  }
  function splitComma(s: string): string[] {
    const out: string[] = [];
    let start = 0;
    for (let i = 0; i <= s.length; i++) {
      if (i === s.length || _strCharCodeAt(s, i) === 0x2c) {
        const part = normalizeHeaderValue(_strSlice(s, start, i));
        out[out.length] = part;
        start = i + 1;
      }
    }
    return out;
  }
  function isForbiddenResponseHeaderName(nameLower: string): boolean {
    return nameLower === "set-cookie" || nameLower === "set-cookie2";
  }
  function isNoCorsSafelistedMime(val: string): boolean {
    const semi = _strIndexOf(val, ";");
    const essence = normalizeHeaderValue(asciiLower(semi >= 0 ? _strSlice(val, 0, semi) : val));
    return (
      essence === "application/x-www-form-urlencoded" ||
      essence === "multipart/form-data" ||
      essence === "text/plain"
    );
  }
  const _validReferrerPolicies = _objectCreate(null);
  const _rpList = [
    "", "no-referrer", "no-referrer-when-downgrade", "same-origin", "origin",
    "strict-origin", "origin-when-cross-origin", "strict-origin-when-cross-origin", "unsafe-url",
  ];
  for (let i = 0; i < _rpList.length; i++) _validReferrerPolicies[_rpList[i]] = true;

  function isNoCorsSafelistedRequestHeader(nameLower: string, val: string): boolean {
    if (val.length > 128) return false;
    if (nameLower === "content-type") return isNoCorsSafelistedMime(val);
    if (nameLower === "accept") {
      for (let i = 0; i < val.length; i++) {
        const c = _strCharCodeAt(val, i);
        if (isCorsUnsafeByte(c, true)) return false;
      }
      return true;
    }
    if (nameLower === "accept-language" || nameLower === "content-language") {
      for (let i = 0; i < val.length; i++) {
        const c = _strCharCodeAt(val, i);
        const ok =
          (c >= 0x30 && c <= 0x39) || (c >= 0x41 && c <= 0x5a) || (c >= 0x61 && c <= 0x7a) ||
          c === 0x20 || c === 0x2a || c === 0x2c || c === 0x2d || c === 0x2e || c === 0x3b || c === 0x3d;
        if (!ok) return false;
      }
      return true;
    }
    if (nameLower === "range") {
      if (val.length < 7 || asciiLower(_strSlice(val, 0, 6)) !== "bytes=") return false;
      const dash = _strIndexOf(_strSlice(val, 6), "-");
      if (dash <= 0) return false;
      const first = _strSlice(val, 6, 6 + dash);
      const second = _strSlice(val, 6 + dash + 1);
      for (let i = 0; i < first.length; i++) {
        const c = _strCharCodeAt(first, i);
        if (c < 0x30 || c > 0x39) return false;
      }
      if (second.length === 0) return true;
      for (let i = 0; i < second.length; i++) {
        const c = _strCharCodeAt(second, i);
        if (c < 0x30 || c > 0x39) return false;
      }
      return _Number(first) <= _Number(second);
    }
    return false;
  }
  function isCorsUnsafeByte(c: number, isAccept: boolean): boolean {
    if ((c < 0x20 && c !== 0x09) || c === 0x7f) return true;
    if (
      c === 0x22 || c === 0x28 || c === 0x29 || c === 0x3a || c === 0x3c ||
      c === 0x3e || c === 0x3f || c === 0x40 || c === 0x5b || c === 0x5c ||
      c === 0x5d || c === 0x7b || c === 0x7d
    ) {
      return true;
    }
    void isAccept;
    return false;
  }

  // ---- Headers ----
  const _hdrState = new _WeakMap();
  const _hdrIterState = new _WeakMap();
  const _tok = _objectCreate(null);
  let _decodeWireInto: any = null;

  function ensureHdrItems(st: any): void {
    const buf = st.wireBuf;
    if (buf !== undefined) {
      if (st.items === null) st.items = _arrNew();
      st.wireBuf = undefined;
      st.wireBytes = null;
      if (_decodeWireInto !== null) _decodeWireInto(st, buf);
    } else if (st.items === null) {
      st.items = _arrNew();
    }
  }

  function hdrWireScan(st: any, lower: string, wantVal: boolean): string | boolean | null {
    const buf = st.wireBuf;
    if (!_isArrayBuffer(buf)) return wantVal ? null : false;
    let bytes = st.wireBytes;
    if (bytes === null) {
      bytes = new _Uint8Array(buf);
      st.wireBytes = bytes;
    }
    const blen = _taByteLength(bytes);
    if (blen < 2) return wantVal ? null : false;
    const count = bytes[0] | (bytes[1] << 8);
    const tlen = lower.length;
    let off = 2;
    let out: string | null = null;
    for (let i = 0; i < count; i++) {
      if (off + 4 > blen) break;
      const nlen = bytes[off] | (bytes[off + 1] << 8);
      const vlen = bytes[off + 2] | (bytes[off + 3] << 8);
      off += 4;
      if (off + nlen + vlen > blen) break;
      if (nlen === tlen) {
        let match = true;
        for (let j = 0; j < nlen; j++) {
          let c = bytes[off + j];
          if (c >= 0x41 && c <= 0x5a) c += 32;
          if (c !== _strCharCodeAt(lower, j)) { match = false; break; }
        }
        if (match) {
          const vStart = off + nlen;
          const vEnd = vStart + vlen;
          let ascii = true;
          for (let j = vStart; j < vEnd; j++) {
            if (bytes[j] >= 0x80) { ascii = false; break; }
          }
          const rawVal = ascii ? _opsUtf8DecodeSlice(bytes, vStart, vEnd) : utf8Decode(_taSubarray(bytes, vStart, vEnd));
          if (isValidHeaderValue(rawVal)) {
            if (!wantVal) return true;
            const nv = normalizeHeaderValue(rawVal);
            out = out === null ? nv : out + ", " + nv;
          }
        }
      }
      off += nlen + vlen;
    }
    return wantVal ? out : false;
  }

  function hdrAppendInternal(st: any, rawName: string, rawValue: string): void {
    const val = normalizeHeaderValue(rawValue);
    if (!isValidHeaderName(rawName)) {
      throw new _TypeError("Invalid header name: " + rawName);
    }
    if (!isValidHeaderValue(val)) {
      throw new _TypeError("Invalid header value.");
    }
    const lower = asciiLower(rawName);
    if (st.guard === "immutable") {
      throw new _TypeError("Headers are immutable.");
    }
    if (st.guard === "request" && isForbiddenRequestHeader(lower, val)) {
      return;
    }
    if (st.guard === "request-no-cors") {
      let temp = hdrGetInternal(st, lower);
      temp = temp === null ? val : temp + ", " + val;
      if (!isNoCorsSafelistedRequestHeader(lower, temp)) return;
    }
    if (st.guard === "response" && isForbiddenResponseHeaderName(lower)) {
      return;
    }
    ensureHdrItems(st);
    _arrSet(st.items, st.len++, { name: lower, value: val });
    st._ver++;
  }

  function hdrSetInternal(st: any, rawName: string, rawValue: string): void {
    const val = normalizeHeaderValue(rawValue);
    if (!isValidHeaderName(rawName)) {
      throw new _TypeError("Invalid header name: " + rawName);
    }
    if (!isValidHeaderValue(val)) {
      throw new _TypeError("Invalid header value.");
    }
    const lower = asciiLower(rawName);
    if (st.guard === "immutable") {
      throw new _TypeError("Headers are immutable.");
    }
    if (st.guard === "request" && isForbiddenRequestHeader(lower, val)) {
      return;
    }
    if (st.guard === "request-no-cors" && !isNoCorsSafelistedRequestHeader(lower, val)) {
      return;
    }
    if (st.guard === "response" && isForbiddenResponseHeaderName(lower)) {
      return;
    }
    ensureHdrItems(st);
    const items = st.items;
    const len = st.len;
    let k = 0;
    let replaced = false;
    for (let i = 0; i < len; i++) {
      const it = items[i];
      if (it.name === lower) {
        if (!replaced) {
          it.value = val;
          if (k !== i) _arrSet(items, k, it);
          k++;
          replaced = true;
        }
      } else {
        if (k !== i) _arrSet(items, k, it);
        k++;
      }
    }
    if (!replaced) {
      _arrSet(items, k++, { name: lower, value: val });
    } else {
      for (let i = k; i < len; i++) {
        _arrSet(items, i, undefined);
      }
    }
    st.len = k;
    st._ver++;
  }

  function hdrDeleteInternal(st: any, rawName: string): void {
    if (!isValidHeaderName(rawName)) {
      throw new _TypeError("Invalid header name: " + rawName);
    }
    const lower = asciiLower(rawName);
    if (st.guard === "immutable") {
      throw new _TypeError("Headers are immutable.");
    }
    if (st.guard === "request" && isForbiddenRequestHeader(lower, "")) {
      return;
    }
    if (
      st.guard === "request-no-cors" &&
      !isNoCorsSafelistedRequestHeader(lower, "invalid") &&
      lower !== "range"
    ) {
      return;
    }
    if (st.guard === "response" && isForbiddenResponseHeaderName(lower)) {
      return;
    }
    ensureHdrItems(st);
    const items = st.items;
    const len = st.len;
    let k = 0;
    for (let i = 0; i < len; i++) {
      const it = items[i];
      if (it.name !== lower) {
        if (k !== i) _arrSet(items, k, it);
        k++;
      }
    }
    if (k !== len) {
      for (let i = k; i < len; i++) {
        _arrSet(items, i, undefined);
      }
      st.len = k;
      st._ver++;
    }
  }

  function hdrGetInternal(st: any, rawName: string): string | null {
    if (!isValidHeaderName(rawName)) {
      throw new _TypeError("Invalid header name: " + rawName);
    }
    const lower = asciiLower(rawName);
    if (st.wireBuf !== undefined) {
      return hdrWireScan(st, lower, true) as string | null;
    }
    if (st.len === 0) return null;
    let out: string | null = null;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === lower) {
        out = out === null ? st.items[i].value : out + ", " + st.items[i].value;
      }
    }
    return out;
  }

  function hdrHasInternal(st: any, rawName: string): boolean {
    if (!isValidHeaderName(rawName)) {
      throw new _TypeError("Invalid header name: " + rawName);
    }
    const lower = asciiLower(rawName);
    if (st.wireBuf !== undefined) {
      return hdrWireScan(st, lower, false) as boolean;
    }
    if (st.len === 0) return false;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === lower) return true;
    }
    return false;
  }

  function hdrSortedPairs(st: any): { items: any; len: number } {
    ensureHdrItems(st);
    if (st._sortedVer === st._ver && st._sortedCache !== null) {
      return st._sortedCache;
    }
    const combined = _objectCreate(null);
    const names: string[] = [];
    const setCookies: string[] = [];
    for (let i = 0; i < st.len; i++) {
      const it = st.items[i];
      if (it.name === "set-cookie") {
        setCookies[setCookies.length] = it.value;
      } else if (_hasOwn(combined, it.name)) {
        combined[it.name] = combined[it.name] + ", " + it.value;
      } else {
        combined[it.name] = it.value;
        names[names.length] = it.name;
      }
    }
    if (setCookies.length > 0) {
      names[names.length] = "set-cookie";
    }
    // Simple insertion sort (ASCII code-unit order, immune to Array.prototype.sort tampering).
    for (let i = 1; i < names.length; i++) {
      const key = names[i];
      let j = i - 1;
      while (j >= 0 && names[j] > key) {
        names[j + 1] = names[j];
        j--;
      }
      names[j + 1] = key;
    }
    const out = _arrNew();
    let k = 0;
    for (let i = 0; i < names.length; i++) {
      const n = names[i];
      if (n === "set-cookie") {
        for (let s = 0; s < setCookies.length; s++) {
          _arrSet(out, k++, { name: "set-cookie", value: setCookies[s] });
        }
      } else {
        _arrSet(out, k++, { name: n, value: combined[n] });
      }
    }
    const res = { items: out, len: k };
    st._sortedCache = res;
    st._sortedVer = st._ver;
    return res;
  }

  function hdrFill(st: any, init: any): void {
    if (init === undefined) return;
    if (init === null || (typeof init !== "object" && typeof init !== "function")) {
      throw new _TypeError("HeadersInit must be a sequence or record.");
    }
    const srcSt = _wmGet(_hdrState, init);
    if (srcSt !== undefined && srcSt.wireBuf !== undefined) ensureHdrItems(srcSt);
    const iterMethod = init[_symIterator];
    if (srcSt !== undefined && iterMethod === _hdrProtoEntries && st.guard !== "request-no-cors") {
      if (st.guard === "immutable") {
        if (srcSt.len > 0) throw new _TypeError("Headers are immutable.");
        return;
      }
      const srcLen = srcSt.len;
      if (srcLen === 0) return;
      if (srcLen === 1) {
        const it = srcSt.items[0];
        if (st.guard === "none") {
          _arrSet(st.items, st.len++, { name: it.name, value: it.value });
          st._ver++;
        } else {
          hdrAppendInternal(st, it.name, it.value);
        }
        return;
      }
      const pairs = hdrSortedPairs(srcSt);
      const pItems = pairs.items;
      const pLen = pairs.len;
      if (st.guard === "none") {
        for (let i = 0; i < pLen; i++) {
          const p = pItems[i];
          _arrSet(st.items, st.len++, { name: p.name, value: p.value });
        }
        if (pLen > 0) st._ver++;
        return;
      }
      for (let i = 0; i < pLen; i++) {
        const p = pItems[i];
        hdrAppendInternal(st, p.name, p.value);
      }
      return;
    }
    if (iterMethod !== undefined) {
      if (typeof iterMethod !== "function") {
        throw new _TypeError("HeadersInit @@iterator is not callable.");
      }
      const iter = _safeCall(iterMethod, init);
      if (iter === null || (typeof iter !== "object" && typeof iter !== "function")) {
        throw new _TypeError("Iterator must be an object.");
      }
      const nextMethod = iter.next;
      if (typeof nextMethod !== "function") {
        throw new _TypeError("Iterator next is not callable.");
      }
      while (true) {
        const step = _safeCall(nextMethod, iter);
        if (step === null || (typeof step !== "object" && typeof step !== "function")) {
          throw new _TypeError("Iterator result must be an object.");
        }
        if (step.done) break;
        const pair = step.value;
        if (pair === null || (typeof pair !== "object" && typeof pair !== "function")) {
          throw new _TypeError("Header pair must be a sequence of length 2.");
        }
        const pIterFn = pair[_symIterator];
        if (typeof pIterFn !== "function") {
          throw new _TypeError("Header pair is not iterable.");
        }
        const pIter = _safeCall(pIterFn, pair);
        const pNext = pIter.next;
        const s1 = _safeCall(pNext, pIter);
        if (s1.done) throw new _TypeError("Header pair must have exactly 2 items.");
        const s2 = _safeCall(pNext, pIter);
        if (s2.done) throw new _TypeError("Header pair must have exactly 2 items.");
        const s3 = _safeCall(pNext, pIter);
        if (!s3.done) throw new _TypeError("Header pair must have exactly 2 items.");
        hdrAppendInternal(st, toByteString(s1.value, "Header name"), toByteString(s2.value, "Header value"));
      }
      return;
    }
    if (srcSt !== undefined) {
      for (let i = 0; i < srcSt.len; i++) {
        hdrAppendInternal(st, srcSt.items[i].name, srcSt.items[i].value);
      }
      return;
    }
    // WebIDL record<ByteString, ByteString>: ownKeys -> getOwnPropertyDescriptor -> if enumerable, Get -> convert!
    const ks = _reflectOwnKeys(init);
    for (let i = 0; i < ks.length; i++) {
      const k = ks[i];
      const desc = _getOwnPropDesc(init, k);
      if (desc && desc.enumerable) {
        const keyStr = toByteString(k, "Header name");
        const valStr = toByteString(init[k], "Header value");
        hdrAppendInternal(st, keyStr, valStr);
      }
    }
  }

  function createHeaders(guard: string, init?: any): any {
    const obj = new Headers(_tok);
    const st = { items: _arrNew(), len: 0, guard, _ver: 0, _sortedVer: -1, _sortedCache: null };
    _wmSet(_hdrState, obj, st);
    if (init !== undefined) hdrFill(st, init);
    return obj;
  }

  function hdrCopyRaw(dstSt: any, srcSt: any): void {
    ensureHdrItems(srcSt);
    dstSt.items = _arrNew();
    dstSt.len = srcSt.len;
    dstSt._ver++;
    dstSt._sortedVer = -1;
    dstSt._sortedCache = null;
    for (let i = 0; i < srcSt.len; i++) {
      _arrSet(dstSt.items, i, { name: srcSt.items[i].name, value: srcSt.items[i].value });
    }
  }

  const _IteratorProto = W.IteratorPrototype;
  const _hdrIterProto = _objectCreate(_IteratorProto);
  _defineWebMethod(_hdrIterProto, "next", function (this: any): any {
    const st = _wmGet(_hdrIterState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    const pairs = hdrSortedPairs(st.hdrState);
    if (st.index >= pairs.len) {
      return { value: undefined, done: true };
    }
    const p = pairs.items[st.index++];
    if (st.kind === "key") return { value: p.name, done: false };
    if (st.kind === "value") return { value: p.value, done: false };
    return { value: [p.name, p.value], done: false };
  }, 0);
  _defineProperty(_hdrIterProto, _symToStringTag, {
    value: "Headers Iterator",
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function createHdrIterator(hdr: any, kind: string): any {
    const st = _wmGet(_hdrState, hdr);
    if (!st) throw new _TypeError("Illegal invocation");
    const iter = _objectCreate(_hdrIterProto);
    _wmSet(_hdrIterState, iter, { hdrState: st, index: 0, kind });
    return iter;
  }

  function Headers(this: any, init?: any): void {
    if (!new.target) throw new _TypeError("Failed to construct 'Headers': Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    const st = { items: _arrNew(), len: 0, guard: "none", _ver: 0, _sortedVer: -1, _sortedCache: null };
    _wmSet(_hdrState, this, st);
    if (init !== undefined) hdrFill(st, init);
  }
  _defineWebInterface(Headers, "Headers", _ObjectProto);
  _defineProperty(Headers, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  _defineWebMethod(Headers.prototype, "append", function (this: any, name: any, value: any): void {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 2) throw new _TypeError("2 arguments required.");
    hdrAppendInternal(st, toByteString(name, "Header name"), toByteString(value, "Header value"));
  }, 2);
  _defineWebMethod(Headers.prototype, "delete", function (this: any, name: any): void {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    hdrDeleteInternal(st, toByteString(name, "Header name"));
  }, 1);
  _defineWebMethod(Headers.prototype, "get", function (this: any, name: any): string | null {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    return hdrGetInternal(st, toByteString(name, "Header name"));
  }, 1);
  _defineWebMethod(Headers.prototype, "getSetCookie", function (this: any): string[] {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    ensureHdrItems(st);
    const out: string[] = [];
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === "set-cookie") out[out.length] = st.items[i].value;
    }
    return out;
  }, 0);
  _defineWebMethod(Headers.prototype, "has", function (this: any, name: any): boolean {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    return hdrHasInternal(st, toByteString(name, "Header name"));
  }, 1);
  _defineWebMethod(Headers.prototype, "set", function (this: any, name: any, value: any): void {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 2) throw new _TypeError("2 arguments required.");
    hdrSetInternal(st, toByteString(name, "Header name"), toByteString(value, "Header value"));
  }, 2);
  _defineWebMethod(Headers.prototype, "entries", function (this: any): any {
    return createHdrIterator(this, "key+value");
  }, 0);
  _defineWebMethod(Headers.prototype, "keys", function (this: any): any {
    return createHdrIterator(this, "key");
  }, 0);
  _defineWebMethod(Headers.prototype, "values", function (this: any): any {
    return createHdrIterator(this, "value");
  }, 0);
  _defineWebMethod(Headers.prototype, "forEach", function (this: any, callback: any, thisArg?: any): void {
    const st = _wmGet(_hdrState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (typeof callback !== "function") throw new _TypeError("callback must be a function.");
    let i = 0;
    while (true) {
      const pairs = hdrSortedPairs(st);
      if (i >= pairs.len) break;
      const p = pairs.items[i++];
      _safeCall(callback, thisArg, p.value, p.name, this);
    }
  }, 1);
  const _hdrProtoEntries = Headers.prototype.entries;
  _defineProperty(Headers.prototype, _symIterator, {
    value: _hdrProtoEntries,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  // ---- Multipart / FormData body serialization & parsing ----
  let _boundaryCounter = 0;
  function makeBoundary(): string {
    _boundaryCounter++;
    return "----JamFormBoundary" + _boundaryCounter + "x7f9a";
  }
  function escapeMultipartParam(s: string): string {
    let out = "";
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      if (c === 0x0a) out += "%0A";
      else if (c === 0x0d) out += "%0D";
      else if (c === 0x22) out += "%22";
      else out += _strFromCharCode(c);
    }
    return out;
  }
  function serializeFormData(fd: any, boundary: string): Uint8Array {
    const entries = W.formDataEntries(fd);
    if (entries.length === 0) return new _Uint8Array(0);
    const chunks: Uint8Array[] = [];
    let total = 0;
    function pushBytes(b: Uint8Array): void {
      chunks[chunks.length] = b;
      total += b.byteLength;
    }
    for (let i = 0; i < entries.length; i++) {
      const e = entries[i];
      if (_isBlob(e.value)) {
        const fname = _isFile(e.value) ? W.fileName(e.value) : "blob";
        const ct = W.blobType(e.value) || "application/octet-stream";
        pushBytes(
          utf8Encode(
            "--" + boundary + '\r\nContent-Disposition: form-data; name="' +
              escapeMultipartParam(e.name) + '"; filename="' + escapeMultipartParam(fname) +
              '"\r\nContent-Type: ' + ct + "\r\n\r\n"
          )
        );
        pushBytes(W.blobBytes(e.value));
        pushBytes(utf8Encode("\r\n"));
      } else {
        pushBytes(
          utf8Encode(
            "--" + boundary + '\r\nContent-Disposition: form-data; name="' +
              escapeMultipartParam(e.name) + '"\r\n\r\n' + e.value + "\r\n"
          )
        );
      }
    }
    pushBytes(utf8Encode("--" + boundary + "--\r\n"));
    const out = new _Uint8Array(total);
    let off = 0;
    for (let i = 0; i < chunks.length; i++) {
      if (chunks[i].byteLength > 0) {
        _taSet(_taSubarray(out, off, off + chunks[i].byteLength), chunks[i]);
        off += chunks[i].byteLength;
      }
    }
    return out;
  }
  function findBytes(hay: Uint8Array, needle: Uint8Array, from: number): number {
    const nlen = needle.byteLength;
    const hlen = hay.byteLength;
    if (nlen === 0) return from;
    if (from + nlen > hlen) return -1;
    for (let i = from; i <= hlen - nlen; i++) {
      let ok = true;
      for (let j = 0; j < nlen; j++) {
        if (hay[i + j] !== needle[j]) {
          ok = false;
          break;
        }
      }
      if (ok) return i;
    }
    return -1;
  }
  function parseMultipartFormData(bytes: Uint8Array, boundary: string): any {
    const delim = utf8Encode("--" + boundary);
    const nextDelim = utf8Encode("\r\n--" + boundary);
    const crlf2 = utf8Encode("\r\n\r\n");
    const pos = findBytes(bytes, delim, 0);
    if (pos < 0) throw new _TypeError("Invalid multipart/form-data body.");
    const fd = new W.FormData();
    let cursor = pos + delim.byteLength;
    while (true) {
      if (cursor + 2 <= bytes.byteLength && bytes[cursor] === 0x2d && bytes[cursor + 1] === 0x2d) {
        return fd;
      }
      if (cursor + 2 > bytes.byteLength || bytes[cursor] !== 0x0d || bytes[cursor + 1] !== 0x0a) {
        throw new _TypeError("Invalid multipart/form-data delimiter.");
      }
      cursor += 2;
      const hdrEnd = findBytes(bytes, crlf2, cursor);
      if (hdrEnd < 0) throw new _TypeError("Invalid multipart/form-data headers.");
      const hdrStr = utf8Decode(_taSubarray(bytes, cursor, hdrEnd));
      const bodyStart = hdrEnd + 4;
      const bodyEnd = findBytes(bytes, nextDelim, bodyStart);
      if (bodyEnd < 0) throw new _TypeError("Unterminated multipart/form-data part.");
      const partBytes = cloneU8(_taSubarray(bytes, bodyStart, bodyEnd));
      let name: string | null = null;
      let filename: string | null = null;
      let partType = "";
      let posLine = 0;
      while (posLine <= hdrStr.length) {
        const nl = _strIndexOf(hdrStr, "\r\n", posLine);
        const line = nl < 0 ? _strSlice(hdrStr, posLine) : _strSlice(hdrStr, posLine, nl);
        posLine = nl < 0 ? hdrStr.length + 1 : nl + 2;
        const col = _strIndexOf(line, ":");
        if (col < 0) continue;
        const hn = asciiLower(normalizeHeaderValue(_strSlice(line, 0, col)));
        const hv = normalizeHeaderValue(_strSlice(line, col + 1));
        if (hn === "content-disposition") {
          const nm = _reExec(/name="([^"]*)"/i, hv);
          if (nm) name = nm[1];
          const fm = _reExec(/filename="([^"]*)"/i, hv);
          if (fm) filename = fm[1];
        } else if (hn === "content-type") {
          partType = hv;
        }
      }
      if (name === null) throw new _TypeError("Missing name in multipart/form-data part.");
      if (filename !== null) {
        W.formDataAppend(fd, name, W.createFileRaw(partBytes, partType, filename, _dateNow()));
      } else {
        W.formDataAppend(fd, name, utf8Decode(partBytes));
      }
      cursor = bodyEnd + nextDelim.byteLength;
    }
  }
  function extractBoundary(ct: string): string | null {
    const m = _reExec(/;\s*boundary=(?:"([^"]*)"|([^;\s]+))/i, ct);
    if (!m) return null;
    return m[1] !== undefined ? m[1] : m[2];
  }

  // ---- Shared Body extraction & consumption ----
  function streamFromBytes(bytes: Uint8Array, rawHint?: any): any {
    let sent = false;
    const rs = new W.ReadableStream({
      type: "bytes",
      pull(controller: any): void {
        if (sent) return;
        sent = true;
        if (bytes.byteLength > 0) controller.enqueue(cloneU8(bytes));
        controller.close();
        if (controller.byobRequest) controller.byobRequest.respond(0);
      },
    });
    W.attachResponseStreamPull(rs);
    _wmSet(_staticStreamRaw, rs, rawHint !== undefined ? rawHint : bytes);
    if (rawHint !== undefined) {
      _defineProperty(rs, "__jamRawBody", {
        value: rawHint,
        writable: false,
        enumerable: false,
        configurable: true,
      });
    }
    return rs;
  }

  function streamFromLazyString(s: string): any {
    let sent = false;
    const rs = new W.ReadableStream({
      type: "bytes",
      pull(controller: any): void {
        if (sent) return;
        sent = true;
        const b = utf8Encode(s);
        if (b.byteLength > 0) controller.enqueue(b);
        controller.close();
        if (controller.byobRequest) controller.byobRequest.respond(0);
      },
    });
    W.attachResponseStreamPull(rs);
    _wmSet(_staticStreamRaw, rs, s);
    _defineProperty(rs, "__jamRawBody", {
      value: s,
      writable: false,
      enumerable: false,
      configurable: true,
    });
    return rs;
  }

  function ensureBodyStream(bodyObj: any): any {
    if (!bodyObj) return null;
    if (bodyObj.stream !== null) return bodyObj.stream;
    if (bodyObj.lazyKind === "string") {
      bodyObj.stream = streamFromLazyString(bodyObj.lazyVal);
      bodyObj.rawHint = bodyObj.lazyVal;
    } else if (bodyObj.lazyKind === "bytes") {
      bodyObj.stream = streamFromBytes(bodyObj.lazyVal, bodyObj.rawHint !== undefined ? bodyObj.rawHint : bodyObj.lazyVal);
    }
    return bodyObj.stream;
  }

  function extractBody(object: any): { stream: any; source: any; contentType: string | null; lazyKind?: string; lazyVal?: any; rawHint?: any; emptyFormData?: boolean } {
    if (typeof object === "string") {
      return { stream: null, source: object, contentType: "text/plain;charset=UTF-8", lazyKind: "string", lazyVal: object, rawHint: object };
    }
    if (_isReadableStream(object)) {
      const sr = _wmGet(_staticStreamRaw, object);
      if (sr === undefined) {
        W.attachResponseStreamPull(object);
        return { stream: object, source: null, contentType: null };
      }
      const rawHint = !_isReadableStreamDisturbed(object) && !_isReadableStreamLocked(object) ? sr : undefined;
      return { stream: object, source: null, contentType: null, rawHint };
    }
    if (_isBlob(object)) {
      const b = W.blobBytes(object);
      const t = W.blobType(object);
      return { stream: null, source: object, contentType: t || null, lazyKind: "bytes", lazyVal: b, rawHint: b };
    }
    if (_isArrayBuffer(object)) {
      if (_isDetachedArrayBuffer(object)) throw new _TypeError("ArrayBuffer is detached.");
      const b = cloneU8(new _Uint8Array(object));
      return { stream: null, source: b, contentType: null, lazyKind: "bytes", lazyVal: b, rawHint: b };
    }
    if (_isSharedArrayBuffer(object)) {
      throw new _TypeError("Body cannot be a SharedArrayBuffer.");
    }
    if (_isTypedArray(object)) {
      const buf = _taBuffer(object);
      if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) throw new _TypeError("Buffer is detached.");
      if (_isSharedArrayBuffer(buf)) throw new _TypeError("Body cannot be a SharedArrayBuffer view.");
      const b = cloneU8(new _Uint8Array(buf, _taByteOffset(object), _taByteLength(object)));
      return { stream: null, source: b, contentType: null, lazyKind: "bytes", lazyVal: b, rawHint: b };
    }
    if (_isDataView(object)) {
      const buf = _dvBuffer(object);
      if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) throw new _TypeError("Buffer is detached.");
      if (_isSharedArrayBuffer(buf)) throw new _TypeError("Body cannot be a SharedArrayBuffer view.");
      const b = cloneU8(new _Uint8Array(buf, _dvByteOffset(object), _dvByteLength(object)));
      return { stream: null, source: b, contentType: null, lazyKind: "bytes", lazyVal: b, rawHint: b };
    }
    if (_isFormData(object)) {
      const boundary = makeBoundary();
      const b = serializeFormData(object, boundary);
      return {
        stream: null,
        source: b,
        contentType: "multipart/form-data; boundary=" + boundary,
        lazyKind: "bytes",
        lazyVal: b,
        rawHint: b,
        emptyFormData: _taByteLength(b) === 0,
      };
    }
    if (object instanceof _URLSearchParams) {
      const s = object.toString();
      return {
        stream: null,
        source: s,
        contentType: "application/x-www-form-urlencoded;charset=UTF-8",
        lazyKind: "string",
        lazyVal: s,
        rawHint: s,
      };
    }
    const s = _toWebIDLString(object);
    return { stream: null, source: s, contentType: "text/plain;charset=UTF-8", lazyKind: "string", lazyVal: s, rawHint: s };
  }

  function makeBodyObj(extracted: any): any {
    return {
      stream: extracted.stream,
      source: extracted.source,
      disturbed: false,
      rawHint: extracted.rawHint,
      lazyKind: extracted.lazyKind,
      lazyVal: extracted.lazyVal,
      emptyFormData: extracted.emptyFormData === true,
    };
  }

  function isBodyUnusable(bodyObj: any): boolean {
    if (!bodyObj) return false;
    return (
      !!bodyObj.disturbed ||
      (bodyObj.stream && (_isReadableStreamDisturbed(bodyObj.stream) || !!bodyObj.stream.locked))
    );
  }

  function consumeBodyBytes(bodyObj: any): any {
    if (!bodyObj) return pResolve(new _Uint8Array(0));
    if (isBodyUnusable(bodyObj)) return pReject(new _TypeError("Body is unusable: Body has already been read."));
    if (bodyObj.stream === null) {
      bodyObj.disturbed = true;
      if (bodyObj.lazyKind === "bytes") return pResolve(cloneU8(bodyObj.lazyVal));
      if (bodyObj.lazyKind === "string") return pResolve(utf8Encode(bodyObj.lazyVal));
      return pResolve(new _Uint8Array(0));
    }
    bodyObj.disturbed = true;
    const reader = new W.ReadableStreamDefaultReader(bodyObj.stream);
    const chunks: Uint8Array[] = [];
    let total = 0;
    function pump(): any {
      return _promiseThen(
        reader.read(),
        (res: any) => {
          if (res.done) {
            const out = new _Uint8Array(total);
            let off = 0;
            for (let i = 0; i < chunks.length; i++) {
              if (chunks[i].byteLength > 0) {
                _taSet(_taSubarray(out, off, off + chunks[i].byteLength), chunks[i]);
                off += chunks[i].byteLength;
              }
            }
            return out;
          }
          const val = res.value;
          if (_isTypedArray(val)) {
            const b = cloneU8(new _Uint8Array(_taBuffer(val), _taByteOffset(val), _taByteLength(val)));
            chunks[chunks.length] = b;
            total += b.byteLength;
          } else if (_isDataView(val)) {
            const b = cloneU8(new _Uint8Array(_dvBuffer(val), _dvByteOffset(val), _dvByteLength(val)));
            chunks[chunks.length] = b;
            total += b.byteLength;
          } else {
            throw new _TypeError("Body stream chunk must be a Uint8Array.");
          }
          return pump();
        },
        (e: any) => {
          throw e;
        }
      );
    }
    return pump();
  }

  function getMimeType(headersSt: any): string {
    const ct = hdrGetInternal(headersSt, "content-type");
    return ct ? ct : "";
  }

  function cloneBody(bodyObj: any): any {
    if (!bodyObj) return null;
    if (isBodyUnusable(bodyObj)) throw new _TypeError("Body is unusable.");
    if (bodyObj.stream === null) {
      if (bodyObj.lazyKind === "bytes") {
        const c = cloneU8(bodyObj.lazyVal);
        return { stream: null, source: bodyObj.source, disturbed: false, rawHint: c, lazyKind: "bytes", lazyVal: c, emptyFormData: bodyObj.emptyFormData === true };
      }
      if (bodyObj.lazyKind === "string") {
        return { stream: null, source: bodyObj.source, disturbed: false, rawHint: bodyObj.lazyVal, lazyKind: "string", lazyVal: bodyObj.lazyVal };
      }
      return null;
    }
    const branches = W.teeReadableStream(bodyObj.stream, true);
    bodyObj.stream = branches[0];
    W.attachResponseStreamPull(branches[0]);
    W.attachResponseStreamPull(branches[1]);
    if (bodyObj.rawHint !== undefined) {
      _wmSet(_staticStreamRaw, branches[0], bodyObj.rawHint);
      _wmSet(_staticStreamRaw, branches[1], bodyObj.rawHint);
      _defineProperty(branches[0], "__jamRawBody", { value: bodyObj.rawHint, writable: false, enumerable: false, configurable: true });
      _defineProperty(branches[1], "__jamRawBody", { value: bodyObj.rawHint, writable: false, enumerable: false, configurable: true });
    }
    return { stream: branches[1], source: bodyObj.source, disturbed: false, rawHint: bodyObj.rawHint };
  }

  function attachBodyMethods(proto: any, stateMap: any): void {
    _defineWebGetter(proto, "body", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) throw new _TypeError("Illegal invocation");
      clearFastResIf(this);
      return st.bodyObj ? ensureBodyStream(st.bodyObj) : null;
    });
    _defineWebGetter(proto, "bodyUsed", function (this: any): boolean {
      const st = _wmGet(stateMap, this);
      if (!st) throw new _TypeError("Illegal invocation");
      if (!st.bodyObj) return false;
      return !!st.bodyObj.disturbed || (st.bodyObj.stream ? _isReadableStreamDisturbed(st.bodyObj.stream) : false);
    });
    _defineWebMethod(proto, "arrayBuffer", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      clearFastResIf(this);
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => {
        const ab = new _ArrayBuffer(b.byteLength);
        if (b.byteLength > 0) _taSet(new _Uint8Array(ab), b);
        return ab;
      });
    }, 0);
    _defineWebMethod(proto, "bytes", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      clearFastResIf(this);
      return consumeBodyBytes(st.bodyObj);
    }, 0);
    _defineWebMethod(proto, "blob", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      clearFastResIf(this);
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => {
        const mime = asciiLower(st.headersState === null ? (st.defaultCt || "") : getMimeType(st.headersState));
        return W.createBlobRaw(b, mime);
      });
    }, 0);
    _defineWebMethod(proto, "text", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      clearFastResIf(this);
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => utf8Decode(b));
    }, 0);
    _defineWebMethod(proto, "json", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      clearFastResIf(this);
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => _parseJSON(utf8Decode(b)));
    }, 0);
    _defineWebMethod(proto, "formData", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      clearFastResIf(this);
      const ct = st.headersState === null ? (st.defaultCt || "") : getMimeType(st.headersState);
      const isEmptyFd = st.bodyObj !== null && st.bodyObj.emptyFormData === true;
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => {
        const semi = _strIndexOf(ct, ";");
        const essence = normalizeHeaderValue(asciiLower(semi >= 0 ? _strSlice(ct, 0, semi) : ct));
        if (essence === "multipart/form-data") {
          const boundary = extractBoundary(ct);
          if (!boundary) throw new _TypeError("Missing multipart/form-data boundary.");
          if (isEmptyFd && _taByteLength(b) === 0) return new W.FormData();
          return parseMultipartFormData(b, boundary);
        }
        if (essence === "application/x-www-form-urlencoded") {
          const sp = new _URLSearchParams(utf8Decode(b, true));
          const fd = new W.FormData();
          _uspForEachPair(sp, (k: string, v: string) => W.formDataAppend(fd, k, v));
          return fd;
        }
        throw new _TypeError("Unsupported Content-Type for formData(): " + ct);
      });
    }, 0);
  }

  function resolveUrl(raw: string): string {
    const base = W.g.location && typeof W.g.location.href === "string" ? W.g.location.href : "http://localhost/";
    const parsed = new _URL(raw, base);
    return _urlHrefGet ? _urlHrefGet(parsed) : parsed.href;
  }

  // ---- Request ----
  const _reqState = new _WeakMap();

  function Request(this: any, input: any, init?: any): void {
    if (!new.target) throw new _TypeError("Failed to construct 'Request': Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    if (init !== undefined && init !== null && typeof init !== "object" && typeof init !== "function") {
      throw new _TypeError("RequestInit must be an object.");
    }
    const opts = init !== undefined && init !== null ? init : _objectCreate(null);
    const inputReq = _wmGet(_reqState, input);

    let url: string;
    let method = "GET";
    let mode = "cors";
    let credentials = "same-origin";
    let cache = "default";
    let redirect = "follow";
    let referrer = "about:client";
    let referrerPolicy = "";
    let integrity = "";
    let keepalive = false;
    let duplex = "half";
    let bodyObj: any = null;
    let srcHeadersSt: any = null;
    let signal: any = null;

    const hasInitBody = opts.body !== undefined && opts.body !== null;
    if (inputReq) {
      if (!hasInitBody && isBodyUnusable(inputReq.bodyObj)) {
        throw new _TypeError("Cannot construct a Request with a disturbed or locked body.");
      }
      url = inputReq.url;
      method = inputReq.method;
      mode = inputReq.mode;
      credentials = inputReq.credentials;
      cache = inputReq.cache;
      redirect = inputReq.redirect;
      referrer = inputReq.referrer;
      referrerPolicy = inputReq.referrerPolicy;
      integrity = inputReq.integrity;
      keepalive = inputReq.keepalive;
      duplex = inputReq.duplex;
      srcHeadersSt = inputReq.headersState;
      bodyObj = inputReq.bodyObj;
      signal = inputReq.signal;
    } else {
      const urlStr = _toWebIDLString(input);
      const parsed = new _URL(urlStr, W.g.location && typeof W.g.location.href === "string" ? W.g.location.href : "http://localhost/");
      const uname = _urlUsernameGet ? _urlUsernameGet(parsed) : parsed.username;
      const pword = _urlPasswordGet ? _urlPasswordGet(parsed) : parsed.password;
      if (uname !== "" || pword !== "") {
        throw new _TypeError("Request URL cannot contain credentials.");
      }
      url = _urlHrefGet ? _urlHrefGet(parsed) : parsed.href;
    }

    if (opts.window !== undefined && opts.window !== null) {
      throw new _TypeError("RequestInit window must be null.");
    }
    if (opts.mode !== undefined) {
      const m = _toWebIDLString(opts.mode);
      if (m === "navigate") throw new _TypeError("mode 'navigate' is not allowed.");
      if (m !== "same-origin" && m !== "no-cors" && m !== "cors") throw new _TypeError("Invalid mode: " + m);
      mode = m;
    }
    if (opts.credentials !== undefined) {
      const c = _toWebIDLString(opts.credentials);
      if (c !== "omit" && c !== "same-origin" && c !== "include") throw new _TypeError("Invalid credentials: " + c);
      credentials = c;
    }
    if (opts.cache !== undefined) {
      const c = _toWebIDLString(opts.cache);
      if (
        c !== "default" && c !== "no-store" && c !== "reload" &&
        c !== "no-cache" && c !== "force-cache" && c !== "only-if-cached"
      ) {
        throw new _TypeError("Invalid cache mode: " + c);
      }
      cache = c;
    }
    if (cache === "only-if-cached" && mode !== "same-origin") {
      throw new _TypeError("only-if-cached requires same-origin mode.");
    }
    if (opts.redirect !== undefined) {
      const r = _toWebIDLString(opts.redirect);
      if (r !== "follow" && r !== "error" && r !== "manual") throw new _TypeError("Invalid redirect mode: " + r);
      redirect = r;
    }
    if (opts.integrity !== undefined) integrity = _toWebIDLString(opts.integrity);
    if (opts.keepalive !== undefined) keepalive = !!opts.keepalive;
    if (opts.duplex !== undefined) {
      const dx = _toWebIDLString(opts.duplex);
      if (dx !== "half") throw new _TypeError("Invalid duplex value: " + dx);
      duplex = dx;
    }
    if (opts.referrer !== undefined) {
      const ref = _toWebIDLString(opts.referrer);
      referrer = ref === "" ? "" : ref === "about:client" ? "about:client" : resolveUrl(ref);
    }
    if (opts.referrerPolicy !== undefined) {
      const rp = _toWebIDLString(opts.referrerPolicy);
      if (!_validReferrerPolicies[rp]) throw new _TypeError("Invalid referrerPolicy: " + rp);
      referrerPolicy = rp;
    }
    if (opts.method !== undefined) {
      const m = toByteString(opts.method, "Request method");
      if (!isValidMethod(m)) throw new _TypeError("Invalid HTTP method: " + m);
      if (isForbiddenMethod(m)) throw new _TypeError("Forbidden HTTP method: " + m);
      method = normalizeMethod(m);
    }
    if (opts.signal !== undefined && opts.signal !== null) {
      if (!_isAbortSignal(opts.signal)) throw new _TypeError("signal must be an AbortSignal.");
      signal = opts.signal;
    }
    if (signal === null) {
      signal = new _AbortController().signal;
    }

    const headers = createHeaders(mode === "no-cors" ? "request-no-cors" : "request");
    const headersSt = _wmGet(_hdrState, headers);
    if (srcHeadersSt) {
      if (headersSt.guard === "request-no-cors") {
        ensureHdrItems(srcHeadersSt);
        for (let i = 0; i < srcHeadersSt.len; i++) {
          hdrAppendInternal(headersSt, srcHeadersSt.items[i].name, srcHeadersSt.items[i].value);
        }
      } else {
        hdrCopyRaw(headersSt, srcHeadersSt);
      }
    }
    if (opts.headers !== undefined) {
      headersSt.items = _arrNew();
      headersSt.len = 0;
      headersSt._ver++;
      headersSt._sortedVer = -1;
      headersSt._sortedCache = null;
      hdrFill(headersSt, opts.headers);
    }

    if ((method === "GET" || method === "HEAD") && (hasInitBody || (!inputReq ? false : !!inputReq.bodyObj && opts.body !== null))) {
      throw new _TypeError("Request with GET/HEAD method cannot have body.");
    }
    if (mode === "no-cors" && method !== "GET" && method !== "HEAD" && method !== "POST") {
      throw new _TypeError("Invalid method for no-cors mode: " + method);
    }

    if (hasInitBody) {
      if (_isReadableStream(opts.body)) {
        if (opts.body.locked || _isReadableStreamDisturbed(opts.body)) {
          throw new _TypeError("Cannot construct Request with a locked or disturbed ReadableStream.");
        }
        if (opts.duplex === undefined) {
          throw new _TypeError("RequestInit: duplex option is required when sending a body.");
        }
      }
      const extracted = extractBody(opts.body);
      bodyObj = makeBodyObj(extracted);
      if (extracted.contentType !== null && !hdrHasInternal(headersSt, "content-type")) {
        hdrAppendInternal(headersSt, "content-type", extracted.contentType);
      }
    } else if (opts.body === null) {
      bodyObj = null;
    } else if (inputReq && inputReq.bodyObj) {
      const liveBody = inputReq.bodyObj;
      const liveStream = ensureBodyStream(liveBody);
      // Transfer body to a fresh ReadableStream proxy (Fetch §5.4 step 42) and mark input disturbed.
      const srcReader = new W.ReadableStreamDefaultReader(liveStream);
      const proxied = new W.ReadableStream({
        pull(controller: any): any {
          return _promiseThen(srcReader.read(), (res: any) => {
            if (res.done) controller.close();
            else controller.enqueue(res.value);
          });
        },
        cancel(reason: any): any {
          return srcReader.cancel(reason);
        },
      });
      W.attachResponseStreamPull(proxied);
      inputReq.bodyObj = { stream: liveStream, source: liveBody.source, disturbed: true };
      bodyObj = { stream: proxied, source: liveBody.source, disturbed: false };
    }

    _wmSet(_reqState, this, {
      url,
      method,
      headers,
      headersState: headersSt,
      destination: "",
      referrer,
      referrerPolicy,
      mode,
      credentials,
      cache,
      redirect,
      integrity,
      keepalive,
      duplex,
      isReloadNavigation: false,
      isHistoryNavigation: false,
      signal,
      bodyObj,
    });
  }
  _defineWebInterface(Request, "Request", _ObjectProto);
  _defineProperty(Request, "length", { value: 1, writable: false, enumerable: false, configurable: true });
  attachBodyMethods(Request.prototype, _reqState);
  _defineWebGetter(Request.prototype, "method", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.method;
  });
  _defineWebGetter(Request.prototype, "url", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.url;
  });
  _defineWebGetter(Request.prototype, "headers", function (this: any): any {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.headers;
  });
  _defineWebGetter(Request.prototype, "destination", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.destination;
  });
  _defineWebGetter(Request.prototype, "referrer", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.referrer;
  });
  _defineWebGetter(Request.prototype, "referrerPolicy", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.referrerPolicy;
  });
  _defineWebGetter(Request.prototype, "mode", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.mode;
  });
  _defineWebGetter(Request.prototype, "credentials", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.credentials;
  });
  _defineWebGetter(Request.prototype, "cache", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.cache;
  });
  _defineWebGetter(Request.prototype, "redirect", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.redirect;
  });
  _defineWebGetter(Request.prototype, "integrity", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.integrity;
  });
  _defineWebGetter(Request.prototype, "keepalive", function (this: any): boolean {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.keepalive;
  });
  _defineWebGetter(Request.prototype, "duplex", function (this: any): string {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.duplex;
  });
  _defineWebGetter(Request.prototype, "isReloadNavigation", function (this: any): boolean {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.isReloadNavigation;
  });
  _defineWebGetter(Request.prototype, "isHistoryNavigation", function (this: any): boolean {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.isHistoryNavigation;
  });
  _defineWebGetter(Request.prototype, "signal", function (this: any): any {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.signal;
  });
  _defineWebMethod(Request.prototype, "clone", function (this: any): any {
    const st = _wmGet(_reqState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (isBodyUnusable(st.bodyObj)) throw new _TypeError("Request body is unusable.");
    const clonedBody = cloneBody(st.bodyObj);
    const clonedHeaders = createHeaders(st.headersState.guard);
    hdrCopyRaw(_wmGet(_hdrState, clonedHeaders), st.headersState);
    const copy = new Request(_tok);
    _wmSet(_reqState, copy, {
      url: st.url,
      method: st.method,
      headers: clonedHeaders,
      headersState: _wmGet(_hdrState, clonedHeaders),
      destination: st.destination,
      referrer: st.referrer,
      referrerPolicy: st.referrerPolicy,
      mode: st.mode,
      credentials: st.credentials,
      cache: st.cache,
      redirect: st.redirect,
      integrity: st.integrity,
      keepalive: st.keepalive,
      duplex: st.duplex,
      isReloadNavigation: st.isReloadNavigation,
      isHistoryNavigation: st.isHistoryNavigation,
      signal: st.signal,
      bodyObj: clonedBody,
    });
    return copy;
  }, 0);

  // ---- Response ----
  const _resState = new _WeakMap();
  const _fastRes: any[] = [undefined, 200, "text/plain;charset=UTF-8", "", undefined];
  let _liLazy = false;
  let _liCt: string | null = null;
  let _liPairs: any[] | null = null;
  let _liKeys: any[] | null = null;
  function clearFastResIf(res: any): void {
    if (_fastRes[0] === res) {
      _fastRes[0] = undefined;
      _fastRes[2] = "";
      _fastRes[3] = "";
      _fastRes[4] = undefined;
    }
  }
  function ensureResponseHeaders(st: any, res?: any): any {
    if (st.headers === null) {
      const h = createHeaders("response");
      const hs = _wmGet(_hdrState, h);
      const lp = st.lazyPairs;
      if (lp !== null) {
        for (let i = 0; i < lp.length; i += 2) {
          _arrSet(hs.items, hs.len++, { name: lp[i], value: lp[i + 1] });
        }
        if (lp.length > 0) hs._ver++;
        st.lazyPairs = null;
      } else if (st.defaultCt !== null) {
        hdrAppendInternal(hs, "content-type", st.defaultCt);
      }
      st.headers = h;
      st.headersState = hs;
    }
    if (res !== undefined) clearFastResIf(res);
    return st.headers;
  }
  function isAsciiHeaderValue(s: string): boolean {
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      if (c === 0x00 || c === 0x0a || c === 0x0d || c >= 0x80) return false;
    }
    return true;
  }
  function hdrFillFromKeys(st: any, init: any, ks: any[]): void {
    for (let i = 0; i < ks.length; i++) {
      const k = ks[i];
      const desc = _getOwnPropDesc(init, k);
      if (desc && desc.enumerable) {
        const keyStr = toByteString(k, "Header name");
        const valStr = toByteString(init[k], "Header value");
        hdrAppendInternal(st, keyStr, valStr);
      }
    }
  }
  function clearLazyInitScratch(): void {
    _liLazy = false;
    _liCt = null;
    _liPairs = null;
    _liKeys = null;
  }
  function tryLazyHeadersInit(initHeaders: any): void {
    clearLazyInitScratch();
    if (initHeaders === undefined) { _liLazy = true; return; }
    if (initHeaders === null || (typeof initHeaders !== "object" && typeof initHeaders !== "function")) {
      return;
    }
    const srcSt = _wmGet(_hdrState, initHeaders);
    if (srcSt !== undefined) {
      const iterFn = initHeaders[_symIterator];
      clearLazyInitScratch();
      if (iterFn !== _hdrProtoEntries) return;
      if (srcSt.wireBuf !== undefined) ensureHdrItems(srcSt);
      const slen = srcSt.len;
      if (slen === 0) { _liLazy = true; return; }
      if (slen === 1 && srcSt.items[0].name === "content-type") {
        _liLazy = true;
        _liCt = srcSt.items[0].value;
        return;
      }
      if (slen <= 8) {
        const pairs: any[] = [];
        let ct: string | null = null;
        let pi = 0;
        let total = 2;
        for (let i = 0; i < slen; i++) {
          const it = srcSt.items[i];
          const nm = it.name;
          const vl = it.value;
          if (nm === "set-cookie" || nm === "set-cookie2" || !isAsciiHeaderValue(vl)) return;
          if (nm === "content-type") ct = ct === null ? vl : ct + ", " + vl;
          let dupIdx = -1;
          for (let j = 0; j < pi; j += 2) {
            if (pairs[j] === nm) { dupIdx = j; break; }
          }
          if (dupIdx >= 0) {
            const combined = pairs[dupIdx + 1] + ", " + vl;
            total += 2 + vl.length;
            if (combined.length > 0xffff || total > 16384) return;
            _arrSet(pairs, dupIdx + 1, combined);
          } else {
            total += 4 + nm.length + vl.length;
            if (nm.length > 0xffff || vl.length > 0xffff || total > 16384) return;
            _arrSet(pairs, pi++, nm);
            _arrSet(pairs, pi++, vl);
          }
        }
        _liLazy = true;
        _liCt = ct;
        if (pi === 2 && pairs[0] === "content-type") {
          _liPairs = null;
        } else {
          _liPairs = pi > 0 ? pairs : null;
        }
      }
      return;
    }
    if (typeof initHeaders === "object") {
      const proto = _getProtoOf(initHeaders);
      clearLazyInitScratch();
      if (proto === _ObjectProto || proto === null) {
        const iterFn = initHeaders[_symIterator];
        clearLazyInitScratch();
        if (iterFn !== undefined) return;
        const ks = _reflectOwnKeys(initHeaders);
        clearLazyInitScratch();
        const klen = ks.length;
        if (klen === 0) { _liLazy = true; _liKeys = ks; return; }
        if (klen === 1 && typeof ks[0] === "string") {
          const desc = _getOwnPropDesc(initHeaders, ks[0]);
          clearLazyInitScratch();
          if (desc && desc.enumerable && !desc.get && !desc.set && asciiLower(ks[0]) === "content-type") {
            const valStr = normalizeHeaderValue(toByteString(desc.value, "Header value"));
            clearLazyInitScratch();
            if (!isValidHeaderValue(valStr)) throw new _TypeError("Invalid header value.");
            _liLazy = true;
            _liCt = valStr;
            return;
          }
        }
        if (klen <= 8) {
          const pairs: any[] = [];
          let ct: string | null = null;
          let pi = 0;
          let total = 2;
          let ok = true;
          for (let i = 0; i < klen; i++) {
            const k = ks[i];
            if (typeof k !== "string") { ok = false; break; }
            const desc = _getOwnPropDesc(initHeaders, k);
            clearLazyInitScratch();
            if (!desc) { ok = false; break; }
            if (desc.get || desc.set) { ok = false; break; }
            if (!desc.enumerable) continue;
            const rawVal = desc.value;
            if (typeof rawVal !== "string") { ok = false; break; }
            if (!isValidHeaderName(k)) { ok = false; break; }
            const valStr = normalizeHeaderValue(rawVal);
            if (!isAsciiHeaderValue(valStr)) { ok = false; break; }
            const lower = asciiLower(k);
            if (lower === "set-cookie" || lower === "set-cookie2") { ok = false; break; }
            if (lower === "content-type") ct = ct === null ? valStr : ct + ", " + valStr;
            let dupIdx = -1;
            for (let j = 0; j < pi; j += 2) {
              if (pairs[j] === lower) { dupIdx = j; break; }
            }
            if (dupIdx >= 0) {
              const combined = pairs[dupIdx + 1] + ", " + valStr;
              total += 2 + valStr.length;
              if (combined.length > 0xffff || total > 16384) { ok = false; break; }
              _arrSet(pairs, dupIdx + 1, combined);
            } else {
              total += 4 + lower.length + valStr.length;
              if (lower.length > 0xffff || valStr.length > 0xffff || total > 16384) { ok = false; break; }
              _arrSet(pairs, pi++, lower);
              _arrSet(pairs, pi++, valStr);
            }
          }
          clearLazyInitScratch();
          if (ok) {
            _liLazy = true;
            _liCt = ct;
            if (pi === 2 && pairs[0] === "content-type") {
              _liPairs = null;
            } else {
              _liPairs = pi > 0 ? pairs : null;
            }
            return;
          }
        }
        clearLazyInitScratch();
        _liKeys = ks;
      }
    }
  }

  function Response(this: any, body?: any, init?: any): void {
    if (!new.target) throw new _TypeError("Failed to construct 'Response': Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    const hasInit = init !== undefined && init !== null;
    if (hasInit && typeof init !== "object" && typeof init !== "function") {
      throw new _TypeError("ResponseInit must be an object.");
    }
    let status = 200;
    let statusText = "";
    let initHeaders: any = undefined;
    if (hasInit) {
      const rawStatus = init.status;
      if (rawStatus !== undefined) {
        const n = _Number(rawStatus) >>> 0;
        if (n < 200 || n > 599) {
          throw new _RangeError("Response status (" + n + ") is outside [200, 599].");
        }
        status = n;
      }
      const rawStatusText = init.statusText;
      if (rawStatusText !== undefined) {
        statusText = toByteString(rawStatusText, "statusText");
        if (!isValidStatusText(statusText)) {
          throw new _TypeError("Invalid statusText.");
        }
      }
      initHeaders = init.headers;
    }
    let headers: any = null;
    let headersSt: any = null;
    let defaultCt: string | null = null;
    let lazyPairs: any[] | null = null;
    tryLazyHeadersInit(initHeaders);
    const liLazy = _liLazy;
    const liCt = _liCt;
    const liPairs = _liPairs;
    const liKeys = _liKeys;
    clearLazyInitScratch();
    if (liLazy) {
      defaultCt = liCt;
      lazyPairs = liPairs;
    } else {
      headers = createHeaders("response");
      headersSt = _wmGet(_hdrState, headers);
      if (liKeys !== null) hdrFillFromKeys(headersSt, initHeaders, liKeys);
      else hdrFill(headersSt, initHeaders);
    }
    let bodyObj: any = null;
    if (body !== undefined && body !== null) {
      if (isNullBodyStatus(status)) {
        throw new _TypeError("Response with null body status cannot have body.");
      }
      const extracted = extractBody(body);
      bodyObj = makeBodyObj(extracted);
      if (extracted.contentType !== null) {
        if (headers === null) {
          if (defaultCt === null) {
            defaultCt = extracted.contentType;
            if (lazyPairs !== null) {
              let lpTotal = 2 + 4 + 12 + defaultCt.length;
              for (let i = 0; i < lazyPairs.length; i += 2) lpTotal += 4 + lazyPairs[i].length + lazyPairs[i + 1].length;
              if (lazyPairs.length < 16 && isAsciiHeaderValue(defaultCt) && lpTotal <= 16384) {
                const lpl = lazyPairs.length;
                _arrSet(lazyPairs, lpl, "content-type");
                _arrSet(lazyPairs, lpl + 1, defaultCt);
              } else {
                headers = createHeaders("response");
                headersSt = _wmGet(_hdrState, headers);
                for (let i = 0; i < lazyPairs.length; i += 2) {
                  _arrSet(headersSt.items, headersSt.len++, { name: lazyPairs[i], value: lazyPairs[i + 1] });
                }
                hdrAppendInternal(headersSt, "content-type", defaultCt);
                lazyPairs = null;
              }
            }
          }
        } else if (!hdrHasInternal(headersSt, "content-type")) {
          hdrAppendInternal(headersSt, "content-type", extracted.contentType);
        }
      }
    }
    _wmSet(_resState, this, {
      type: "default",
      url: "",
      redirected: false,
      status,
      statusText,
      headers,
      headersState: headersSt,
      defaultCt,
      lazyPairs,
      bodyObj,
    });
    if (headers === null && (bodyObj === null || bodyObj.lazyKind === "string")) {
      _fastRes[0] = this;
      _fastRes[1] = status;
      _fastRes[2] = defaultCt !== null ? defaultCt : "text/plain;charset=UTF-8";
      _fastRes[3] = bodyObj === null ? "" : bodyObj.rawHint;
      _fastRes[4] = lazyPairs === null ? undefined : lazyPairs;
    }
  }
  _defineWebInterface(Response, "Response", _ObjectProto);
  _defineProperty(Response, "length", { value: 0, writable: false, enumerable: false, configurable: true });
  attachBodyMethods(Response.prototype, _resState);
  _defineWebGetter(Response.prototype, "type", function (this: any): string {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.type;
  });
  _defineWebGetter(Response.prototype, "url", function (this: any): string {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.url;
  });
  _defineWebGetter(Response.prototype, "redirected", function (this: any): boolean {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.redirected;
  });
  _defineWebGetter(Response.prototype, "status", function (this: any): number {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.status;
  });
  _defineWebGetter(Response.prototype, "ok", function (this: any): boolean {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.status >= 200 && st.status <= 299;
  });
  _defineWebGetter(Response.prototype, "statusText", function (this: any): string {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.statusText;
  });
  _defineWebGetter(Response.prototype, "headers", function (this: any): any {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return ensureResponseHeaders(st, this);
  });
  _defineProperty(Response.prototype, "__jamRawBody", {
    get(this: any): any {
      const st = _wmGet(_resState, this);
      if (!st || !st.bodyObj) return undefined;
      const bo = st.bodyObj;
      if (bo.rawHint === undefined) return undefined;
      if (bo.stream === null || (!_isReadableStreamDisturbed(bo.stream) && !_isReadableStreamLocked(bo.stream))) {
        return bo.rawHint;
      }
      return undefined;
    },
    enumerable: false,
    configurable: true,
  });
  _defineWebMethod(Response.prototype, "clone", function (this: any): any {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (isBodyUnusable(st.bodyObj)) throw new _TypeError("Response body is unusable.");
    ensureResponseHeaders(st, this);
    const clonedBody = cloneBody(st.bodyObj);
    const clonedHeaders = createHeaders(st.headersState.guard);
    hdrCopyRaw(_wmGet(_hdrState, clonedHeaders), st.headersState);
    const copy = new Response(_tok);
    _wmSet(_resState, copy, {
      type: st.type,
      url: st.url,
      redirected: st.redirected,
      status: st.status,
      statusText: st.statusText,
      headers: clonedHeaders,
      headersState: _wmGet(_hdrState, clonedHeaders),
      defaultCt: null,
      bodyObj: clonedBody,
    });
    return copy;
  }, 0);

  _defineWebMethod(Response, "error", function (): any {
    const r = new Response(_tok);
    const headers = createHeaders("immutable");
    _wmSet(_resState, r, {
      type: "error",
      url: "",
      redirected: false,
      status: 0,
      statusText: "",
      headers,
      headersState: _wmGet(_hdrState, headers),
      defaultCt: null,
      bodyObj: null,
    });
    return r;
  }, 0);

  _defineWebMethod(Response, "redirect", function (url: any, status: any = 302): any {
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const parsed = resolveUrl(_toWebIDLString(url));
    const stCode = status === undefined ? 302 : _Number(status) >>> 0;
    if (!isRedirectStatus(stCode)) {
      throw new _RangeError("Invalid redirect status: " + stCode);
    }
    const r = new Response(_tok);
    const headers = createHeaders("immutable");
    const hs = _wmGet(_hdrState, headers);
    _arrSet(hs.items, hs.len++, { name: "location", value: parsed });
    hs._ver++;
    _wmSet(_resState, r, {
      type: "default",
      url: "",
      redirected: false,
      status: stCode,
      statusText: "",
      headers,
      headersState: hs,
      defaultCt: null,
      bodyObj: null,
    });
    return r;
  }, 1);

  _defineWebMethod(Response, "json", function (data: any, init?: any): any {
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const encoded = _stringifyJSON(data);
    if (encoded === undefined) throw new _TypeError("Value is not JSON serializable.");
    const hasInit = init !== undefined && init !== null;
    if (hasInit && typeof init !== "object" && typeof init !== "function") {
      throw new _TypeError("ResponseInit must be an object.");
    }
    let status = 200;
    let statusText = "";
    let initHeaders: any = undefined;
    if (hasInit) {
      const rawStatus = init.status;
      if (rawStatus !== undefined) {
        const n = _Number(rawStatus) >>> 0;
        if (n < 200 || n > 599) throw new _RangeError("Invalid status: " + n);
        status = n;
      }
      if (isNullBodyStatus(status)) throw new _TypeError("Response.json cannot use null body status.");
      const rawStatusText = init.statusText;
      if (rawStatusText !== undefined) {
        statusText = toByteString(rawStatusText, "statusText");
        if (!isValidStatusText(statusText)) throw new _TypeError("Invalid statusText.");
      }
      initHeaders = init.headers;
    }
    let headers: any = null;
    let hs: any = null;
    let defaultCt: string | null = null;
    let lazyPairs: any[] | null = null;
    tryLazyHeadersInit(initHeaders);
    const liLazy = _liLazy;
    const liCt = _liCt;
    const liPairs = _liPairs;
    const liKeys = _liKeys;
    clearLazyInitScratch();
    if (liLazy) {
      defaultCt = liCt;
      lazyPairs = liPairs;
      if (defaultCt === null) {
        defaultCt = "application/json";
        if (lazyPairs !== null) {
          let lpTotal = 2 + 4 + 12 + 16;
          for (let i = 0; i < lazyPairs.length; i += 2) lpTotal += 4 + lazyPairs[i].length + lazyPairs[i + 1].length;
          if (lazyPairs.length < 16 && lpTotal <= 16384) {
            const lpl = lazyPairs.length;
            _arrSet(lazyPairs, lpl, "content-type");
            _arrSet(lazyPairs, lpl + 1, "application/json");
          } else {
            headers = createHeaders("response");
            hs = _wmGet(_hdrState, headers);
            for (let i = 0; i < lazyPairs.length; i += 2) {
              _arrSet(hs.items, hs.len++, { name: lazyPairs[i], value: lazyPairs[i + 1] });
            }
            hdrAppendInternal(hs, "content-type", "application/json");
            lazyPairs = null;
          }
        }
      }
    } else {
      headers = createHeaders("response");
      hs = _wmGet(_hdrState, headers);
      if (liKeys !== null) hdrFillFromKeys(hs, initHeaders, liKeys);
      else hdrFill(hs, initHeaders);
      if (!hdrHasInternal(hs, "content-type")) {
        hdrAppendInternal(hs, "content-type", "application/json");
      }
    }
    const r = new Response(_tok);
    _wmSet(_resState, r, {
      type: "default",
      url: "",
      redirected: false,
      status,
      statusText,
      headers,
      headersState: hs,
      defaultCt,
      lazyPairs,
      bodyObj: { stream: null, source: encoded, disturbed: false, rawHint: encoded, lazyKind: "string", lazyVal: encoded },
    });
    if (headers === null) {
      _fastRes[0] = r;
      _fastRes[1] = status;
      _fastRes[2] = defaultCt !== null ? defaultCt : "application/json";
      _fastRes[3] = encoded;
      _fastRes[4] = lazyPairs === null ? undefined : lazyPairs;
    }
    return r;
  }, 1);

  // ---- Outbound fetch() & OP_FETCH_* wire codec ----
  const FETCH_START_FLAG_NO_BODY = 1;
  const FETCH_START_FLAG_DUPLEX_HALF = 2;
  const FETCH_REDIRECT_FOLLOW = 0;
  const FETCH_REDIRECT_MANUAL = 1;
  const FETCH_REDIRECT_ERROR = 2;
  const FETCH_BODY_FLAG_END_STREAM = 1;
  const FETCH_BODY_FLAG_ERROR = 2;
  const FETCH_RES_FLAG_NO_BODY = 1;
  const FETCH_RES_FLAG_REDIRECTED = 2;
  const FETCH_RES_FLAG_ERROR = 4;
  const FETCH_RES_FLAG_HAS_FINAL_URL = 8;
  const FETCH_WINDOW_DIR_REQ = 0;
  const QJS_FETCH_EV_RES_HEAD = 1;
  const QJS_FETCH_EV_RES_BODY = 2;
  const QJS_FETCH_EV_WINDOW = 3;
  const QJS_FETCH_EV_ABORT = 4;
  const FETCH_DEFAULT_WINDOW = 65536;
  const FETCH_MAX_METHOD_BYTES = 64;
  const FETCH_MAX_URL_BYTES = 16384;
  const FETCH_MAX_HEADERS = 256;
  const FETCH_MAX_HEADER_NAME_BYTES = 4096;
  const FETCH_MAX_HEADER_VALUE_BYTES = 16384;
  const FETCH_MAX_HEAD_BYTES = 65536;
  const FETCH_MAX_BODY_CHUNK = 4194304;
  const FETCH_MAX_WINDOW_DELTA = 67108864;
  const FETCH_MAX_REASON_BYTES = 16384;
  const FETCH_ABORT_REASON_USER = 1;
  const FETCH_ABORT_REASON_CANCEL = 2;

  function readU16Le(b: Uint8Array, off: number): number {
    return (b[off] | (b[off + 1] << 8)) >>> 0;
  }
  function writeU16Le(b: Uint8Array, off: number, v: number): void {
    b[off] = v & 0xff;
    b[off + 1] = (v >>> 8) & 0xff;
  }
  function writeU32Le(b: Uint8Array, off: number, v: number): void {
    b[off] = v & 0xff;
    b[off + 1] = (v >>> 8) & 0xff;
    b[off + 2] = (v >>> 16) & 0xff;
    b[off + 3] = (v >>> 24) & 0xff;
  }
  function byteStringToU8(s: string): Uint8Array {
    const n = s.length;
    const out = new _Uint8Array(n);
    for (let i = 0; i < n; i++) out[i] = _strCharCodeAt(s, i) & 0xff;
    return out;
  }
  function bytesToByteString(b: Uint8Array, off: number, len: number): string {
    if (len === 0) return "";
    const end = off + len;
    let ascii = true;
    for (let i = off; i < end; i++) {
      if (b[i] >= 0x80) { ascii = false; break; }
    }
    if (ascii) return _opsUtf8DecodeSlice(b, off, end);
    let out = "";
    for (let i = off; i < end; i++) out += _strFromCharCode(b[i]);
    return out;
  }
  function isValidHeaderValBytes(b: Uint8Array, off: number, len: number): boolean {
    for (let i = 0; i < len; i++) {
      const c = b[off + i];
      if (!(c === 0x09 || (c >= 0x20 && c !== 0x7f))) return false;
    }
    return true;
  }
  function isValidTokenBytes(b: Uint8Array, off: number, len: number): boolean {
    if (len === 0) return false;
    for (let i = 0; i < len; i++) {
      if (!isTokenChar(b[off + i])) return false;
    }
    return true;
  }
  function isValidUrlBytes(b: Uint8Array): boolean {
    const n = _taByteLength(b);
    if (n === 0) return false;
    for (let i = 0; i < n; i++) {
      const c = b[i];
      if (c <= 0x20 || c === 0x7f) return false;
    }
    return true;
  }
  function isSignalAborted(sig: any): boolean {
    return _sigAbortedGet ? !!_sigAbortedGet(sig) : !!sig.aborted;
  }
  function getSignalReason(sig: any): any {
    const r = _sigReasonGet ? _sigReasonGet(sig) : sig.reason;
    return r !== undefined ? r : new _DOMException("The operation was aborted.", "AbortError");
  }
  function lastIndexOfChar(s: string, code: number): number {
    for (let i = s.length - 1; i >= 0; i--) {
      if (_strCharCodeAt(s, i) === code) return i;
    }
    return -1;
  }
  function hexVal(c: number): number {
    if (c >= 0x30 && c <= 0x39) return c - 0x30;
    if (c >= 0x41 && c <= 0x46) return c - 0x37;
    if (c >= 0x61 && c <= 0x66) return c - 0x57;
    return -1;
  }
  function percentDecodeBytes(str: string): Uint8Array {
    const utf8 = utf8Encode(str);
    const n = _taByteLength(utf8);
    const out = new _Uint8Array(n);
    let k = 0;
    for (let i = 0; i < n; i++) {
      const b = utf8[i];
      if (b === 0x25 && i + 2 < n) {
        const hi = hexVal(utf8[i + 1]);
        const lo = hexVal(utf8[i + 2]);
        if (hi >= 0 && lo >= 0) {
          out[k++] = (hi << 4) | lo;
          i += 2;
          continue;
        }
      }
      out[k++] = b;
    }
    return k === n ? out : cloneU8(_taSubarray(out, 0, k));
  }
  function b64CharVal(c: number): number {
    if (c >= 0x41 && c <= 0x5a) return c - 0x41;
    if (c >= 0x61 && c <= 0x7a) return c - 0x47;
    if (c >= 0x30 && c <= 0x39) return c + 4;
    if (c === 0x2b) return 62;
    if (c === 0x2f) return 63;
    return -1;
  }
  function decodeForgivingBase64Bytes(input: Uint8Array): Uint8Array | null {
    const n = _taByteLength(input);
    const clean = new _Uint8Array(n);
    let cleanLen = 0;
    for (let i = 0; i < n; i++) {
      const b = input[i];
      if (b === 0x09 || b === 0x0a || b === 0x0c || b === 0x0d || b === 0x20) continue;
      clean[cleanLen++] = b;
    }
    if (cleanLen === 0) return new _Uint8Array(0);
    if (cleanLen % 4 === 0) {
      if (clean[cleanLen - 1] === 0x3d) cleanLen--;
      if (cleanLen > 0 && clean[cleanLen - 1] === 0x3d) cleanLen--;
    }
    if (cleanLen % 4 === 1) return null;
    const outLen = ((cleanLen * 3) / 4) | 0;
    const out = new _Uint8Array(outLen);
    let o = 0;
    let i = 0;
    while (i + 4 <= cleanLen) {
      const a = b64CharVal(clean[i]);
      const b = b64CharVal(clean[i + 1]);
      const c = b64CharVal(clean[i + 2]);
      const d = b64CharVal(clean[i + 3]);
      if (a < 0 || b < 0 || c < 0 || d < 0) return null;
      const v = (a << 18) | (b << 12) | (c << 6) | d;
      out[o++] = (v >>> 16) & 0xff;
      out[o++] = (v >>> 8) & 0xff;
      out[o++] = v & 0xff;
      i += 4;
    }
    const rem = cleanLen - i;
    if (rem === 2) {
      const a = b64CharVal(clean[i]);
      const b = b64CharVal(clean[i + 1]);
      if (a < 0 || b < 0) return null;
      out[o++] = (((a << 18) | (b << 12)) >>> 16) & 0xff;
    } else if (rem === 3) {
      const a = b64CharVal(clean[i]);
      const b = b64CharVal(clean[i + 1]);
      const c = b64CharVal(clean[i + 2]);
      if (a < 0 || b < 0 || c < 0) return null;
      const v = (a << 18) | (b << 12) | (c << 6);
      out[o++] = (v >>> 16) & 0xff;
      out[o++] = (v >>> 8) & 0xff;
    }
    return o === outLen ? out : cloneU8(_taSubarray(out, 0, o));
  }
  function makeImmutableResponse(
    url: string,
    redirected: boolean,
    status: number,
    statusText: string,
    headers: any,
    bodyObj: any
  ): any {
    const r = new Response(_tok);
    const st = _objectCreate(null);
    st.type = "basic";
    st.url = url;
    st.redirected = redirected;
    st.status = status;
    st.statusText = statusText;
    st.headers = headers;
    st.headersState = _wmGet(_hdrState, headers);
    st.defaultCt = null;
    st.bodyObj = bodyObj;
    _wmSet(_resState, r, st);
    return r;
  }
  function handleDataUrl(href: string, method: string): any {
    const hashIdx = _strIndexOf(href, "#");
    const noHash = hashIdx >= 0 ? _strSlice(href, 0, hashIdx) : href;
    const commaIdx = _strIndexOf(noHash, ",");
    if (commaIdx < 0) return pReject(new _TypeError("Invalid data: URL."));
    let mimeRaw = normalizeHeaderValue(_strSlice(noHash, 5, commaIdx));
    const dataPart = _strSlice(noHash, commaIdx + 1);
    let isBase64 = false;
    const semiIdx = lastIndexOfChar(mimeRaw, 0x3b);
    if (semiIdx >= 0 && asciiLower(normalizeHeaderValue(_strSlice(mimeRaw, semiIdx + 1))) === "base64") {
      isBase64 = true;
      mimeRaw = normalizeHeaderValue(_strSlice(mimeRaw, 0, semiIdx));
    }
    if (mimeRaw.length === 0) {
      mimeRaw = "text/plain;charset=US-ASCII";
    } else if (_strCharCodeAt(mimeRaw, 0) === 0x3b) {
      mimeRaw = "text/plain" + mimeRaw;
    }
    if (!isValidHeaderValue(mimeRaw)) {
      mimeRaw = "text/plain;charset=US-ASCII";
    } else {
      const essSemi = _strIndexOf(mimeRaw, ";");
      const essence = normalizeHeaderValue(essSemi >= 0 ? _strSlice(mimeRaw, 0, essSemi) : mimeRaw);
      const slashIdx = _strIndexOf(essence, "/");
      if (slashIdx <= 0 || slashIdx >= essence.length - 1) {
        mimeRaw = "text/plain;charset=US-ASCII";
      }
    }
    const pctBytes = percentDecodeBytes(dataPart);
    const bodyBytes = isBase64 ? decodeForgivingBase64Bytes(pctBytes) : pctBytes;
    if (bodyBytes === null) return pReject(new _TypeError("Invalid base64 data in data: URL."));
    const headers = createHeaders("immutable");
    const hs = _wmGet(_hdrState, headers);
    const item = _objectCreate(null);
    item.name = "content-type";
    item.value = mimeRaw;
    _arrSet(hs.items, hs.len++, item);
    hs._ver++;
    if (method === "HEAD") {
      return pResolve(makeImmutableResponse(noHash, false, 200, "OK", headers, null));
    }
    const bodyObj = _objectCreate(null);
    bodyObj.stream = null;
    bodyObj.source = bodyBytes;
    bodyObj.disturbed = false;
    bodyObj.rawHint = bodyBytes;
    bodyObj.lazyKind = "bytes";
    bodyObj.lazyVal = bodyBytes;
    return pResolve(makeImmutableResponse(noHash, false, 200, "OK", headers, bodyObj));
  }
  function encodeFetchStart(reqSt: any, flags: number): Uint8Array | null {
    const methodBytes = byteStringToU8(reqSt.method);
    const methodLen = _taByteLength(methodBytes);
    const urlBytes = utf8Encode(reqSt.url);
    const urlLen = _taByteLength(urlBytes);
    if (methodLen === 0 || methodLen > FETCH_MAX_METHOD_BYTES) return null;
    if (!isValidTokenBytes(methodBytes, 0, methodLen)) return null;
    if (urlLen === 0 || urlLen > FETCH_MAX_URL_BYTES) return null;
    if (!isValidUrlBytes(urlBytes)) return null;
    const redirectMode =
      reqSt.redirect === "manual"
        ? FETCH_REDIRECT_MANUAL
        : reqSt.redirect === "error"
          ? FETCH_REDIRECT_ERROR
          : FETCH_REDIRECT_FOLLOW;
    const srcSt = reqSt.headersState;
    ensureHdrItems(srcSt);
    const encHdrs = _arrNew();
    let hdrCount = 0;
    let hdrTotal = 0;
    for (let i = 0; i < srcSt.len; i++) {
      const it = srcSt.items[i];
      if (isForbiddenRequestHeader(it.name, it.value)) continue;
      if (hdrCount >= FETCH_MAX_HEADERS) return null;
      const nb = byteStringToU8(it.name);
      const vb = byteStringToU8(it.value);
      const nLen = _taByteLength(nb);
      const vLen = _taByteLength(vb);
      if (nLen === 0 || nLen > FETCH_MAX_HEADER_NAME_BYTES) return null;
      if (vLen > FETCH_MAX_HEADER_VALUE_BYTES) return null;
      if (!isValidTokenBytes(nb, 0, nLen) || !isValidHeaderValBytes(vb, 0, vLen)) {
        return null;
      }
      const entryLen = 4 + nLen + vLen;
      if (hdrTotal + entryLen > FETCH_MAX_HEAD_BYTES) return null;
      hdrTotal += entryLen;
      const pair = _objectCreate(null);
      pair.n = nb;
      pair.nLen = nLen;
      pair.v = vb;
      pair.vLen = vLen;
      _arrSet(encHdrs, hdrCount++, pair);
    }
    const total = 14 + methodLen + urlLen + hdrTotal;
    const out = new _Uint8Array(total);
    writeU32Le(out, 0, 0);
    writeU16Le(out, 4, flags);
    out[6] = redirectMode;
    out[7] = 0;
    writeU16Le(out, 8, methodLen);
    writeU16Le(out, 10, urlLen);
    writeU16Le(out, 12, hdrCount);
    let pos = 14;
    _taSet(_taSubarray(out, pos, pos + methodLen), methodBytes);
    pos += methodLen;
    _taSet(_taSubarray(out, pos, pos + urlLen), urlBytes);
    pos += urlLen;
    for (let i = 0; i < hdrCount; i++) {
      const pair = encHdrs[i];
      writeU16Le(out, pos, pair.nLen);
      writeU16Le(out, pos + 2, pair.vLen);
      pos += 4;
      _taSet(_taSubarray(out, pos, pos + pair.nLen), pair.n);
      pos += pair.nLen;
      if (pair.vLen > 0) {
        _taSet(_taSubarray(out, pos, pos + pair.vLen), pair.v);
        pos += pair.vLen;
      }
    }
    return out;
  }
  function decodeFetchResHead(data: Uint8Array | null): any {
    if (data === null) return null;
    const n = _taByteLength(data);
    if (n < 16) return null;
    const subfetchId = _readU32Le(data, 0);
    if (subfetchId === 0) return null;
    const flags = readU16Le(data, 4);
    if ((flags & 0xfff0) !== 0) return null;
    const status = readU16Le(data, 6);
    const isErr = (flags & FETCH_RES_FLAG_ERROR) !== 0;
    if (isErr ? status > 599 : status < 100 || status > 599) return null;
    const errorCode = _readU32Le(data, 8);
    const reasonLen = readU16Le(data, 12);
    const headerCount = readU16Le(data, 14);
    if (reasonLen > FETCH_MAX_REASON_BYTES || headerCount > FETCH_MAX_HEADERS) return null;
    let pos = 16;
    if (n - pos < reasonLen) return null;
    if (!isValidHeaderValBytes(data, pos, reasonLen)) return null;
    const reason = bytesToByteString(data, pos, reasonLen);
    pos += reasonLen;
    if (((n - pos) / 5) < headerCount) return null;
    const headers = _arrNew();
    let headBytes = 0;
    for (let i = 0; i < headerCount; i++) {
      if (n - pos < 4) return null;
      const nameLen = readU16Le(data, pos);
      const valLen = readU16Le(data, pos + 2);
      pos += 4;
      if (nameLen === 0 || nameLen > FETCH_MAX_HEADER_NAME_BYTES || valLen > FETCH_MAX_HEADER_VALUE_BYTES) {
        return null;
      }
      const entryLen = 4 + nameLen + valLen;
      if (headBytes + entryLen > FETCH_MAX_HEAD_BYTES || n - pos < nameLen + valLen) return null;
      headBytes += entryLen;
      if (!isValidTokenBytes(data, pos, nameLen)) return null;
      const hName = asciiLower(bytesToByteString(data, pos, nameLen));
      pos += nameLen;
      if (!isValidHeaderValBytes(data, pos, valLen)) return null;
      const hVal = normalizeHeaderValue(bytesToByteString(data, pos, valLen));
      pos += valLen;
      const pair = _objectCreate(null);
      pair.name = hName;
      pair.value = hVal;
      _arrSet(headers, i, pair);
    }
    let finalUrl: string | null = null;
    if ((flags & FETCH_RES_FLAG_HAS_FINAL_URL) !== 0) {
      if (isErr || (flags & FETCH_RES_FLAG_REDIRECTED) === 0) return null;
      if (n - pos < 2) return null;
      const urlLen = readU16Le(data, pos);
      pos += 2;
      if (urlLen === 0 || urlLen > FETCH_MAX_URL_BYTES || n - pos < urlLen) return null;
      const urlBytes = _taSubarray(data, pos, pos + urlLen);
      if (!isValidUrlBytes(urlBytes)) return null;
      let decodedUrl: string;
      try {
        decodedUrl = utf8Decode(urlBytes, true, true);
        const parsed = new _URL(decodedUrl);
        const proto = _urlProtocolGet ? _urlProtocolGet(parsed) : parsed.protocol;
        if (proto !== "http:" && proto !== "https:") return null;
      } catch (_e) {
        return null;
      }
      finalUrl = decodedUrl;
      pos += urlLen;
    }
    if (pos !== n) return null;
    const out = _objectCreate(null);
    out.subfetchId = subfetchId;
    out.flags = flags;
    out.status = status;
    out.errorCode = errorCode;
    out.reason = reason;
    out.headers = headers;
    out.headerCount = headerCount;
    out.finalUrl = finalUrl;
    return out;
  }

  const _activeFetches = new _Map();

  function detachEntryAbort(entry: any): void {
    if (entry.signal !== null && entry.abortStep !== null) {
      _removeAbortStep(entry.signal, entry.abortStep);
      entry.abortStep = null;
    }
  }
  function cancelReqReader(entry: any, reason: any): void {
    const reader = entry.reqReader;
    if (reader !== null) {
      entry.reqReader = null;
      try {
        const p = _rsReaderCancel(reader, reason);
        _promiseThen(p, () => {}, () => {});
      } catch (_e) {}
    }
  }
  function wakeReqPump(entry: any): void {
    const wake = entry.reqWake;
    if (wake !== null) {
      entry.reqWake = null;
      wake();
    }
  }
  function maybeCleanupEntry(entry: any): void {
    if (entry.aborted || (entry.reqDone && entry.resDone)) {
      detachEntryAbort(entry);
      _mapDelete(_activeFetches, entry.id);
    }
  }
  function failEntry(entry: any, err: any, notifyHost: boolean, reasonCode: number): void {
    if (entry.aborted) return;
    entry.aborted = true;
    entry.reqDone = true;
    entry.resDone = true;
    _mapDelete(_activeFetches, entry.id);
    detachEntryAbort(entry);
    cancelReqReader(entry, err);
    wakeReqPump(entry);
    if (notifyHost && typeof _opsFetchAbort === "function") {
      _opsFetchAbort(entry.id, reasonCode);
    }
    if (!entry.settled) {
      entry.settled = true;
      entry.reject(err);
    } else if (entry.resCtrl !== null) {
      const ctrl = entry.resCtrl;
      entry.resCtrl = null;
      try { _rsCtrlError(ctrl, err); } catch (_e) {}
    }
  }
  function startRequestBodySend(entry: any, bodyObj: any): void {
    if (bodyObj === null) {
      entry.reqDone = true;
      return;
    }
    if (bodyObj.stream === null) {
      const bytes: Uint8Array =
        bodyObj.lazyKind === "bytes"
          ? bodyObj.lazyVal
          : bodyObj.lazyKind === "string"
            ? utf8Encode(bodyObj.lazyVal)
            : new _Uint8Array(0);
      bodyObj.disturbed = true;
      const total = _taByteLength(bytes);
      if (total === 0) {
        if (typeof _opsFetchReqBody !== "function" || !_opsFetchReqBody(entry.id, FETCH_BODY_FLAG_END_STREAM, null)) {
          failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_USER);
          return;
        }
        entry.reqDone = true;
        maybeCleanupEntry(entry);
        return;
      }
      let off = 0;
      const flush = (): void => {
        if (entry.aborted || entry.reqDone) return;
        while (off < total && entry.reqCredit > 0) {
          let take = total - off;
          if (take > entry.reqCredit) take = entry.reqCredit;
          if (take > FETCH_MAX_BODY_CHUNK) take = FETCH_MAX_BODY_CHUNK;
          const isLast = off + take === total;
          const slice = _taSubarray(bytes, off, off + take);
          if (typeof _opsFetchReqBody !== "function" || !_opsFetchReqBody(entry.id, isLast ? FETCH_BODY_FLAG_END_STREAM : 0, slice)) {
            failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_USER);
            return;
          }
          entry.reqCredit -= take;
          off += take;
          if (isLast) {
            entry.reqDone = true;
            maybeCleanupEntry(entry);
            return;
          }
        }
        if (off < total) entry.reqWake = flush;
      };
      flush();
      return;
    }
    const stream = bodyObj.stream;
    bodyObj.disturbed = true;
    let reader: any;
    try {
      reader = new W.ReadableStreamDefaultReader(stream);
    } catch (e) {
      if (typeof _opsFetchReqBody === "function") _opsFetchReqBody(entry.id, FETCH_BODY_FLAG_ERROR, null);
      failEntry(entry, e, true, FETCH_ABORT_REASON_USER);
      return;
    }
    entry.reqReader = reader;
    const pump = (): void => {
      if (entry.aborted || entry.reqDone) return;
      _promiseThen(
        _rsReaderRead(reader),
        (res: any): void => {
          if (entry.aborted || entry.reqDone) return;
          if (res.done) {
            entry.reqReader = null;
            entry.reqDone = true;
            if (typeof _opsFetchReqBody !== "function" || !_opsFetchReqBody(entry.id, FETCH_BODY_FLAG_END_STREAM, null)) {
              failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_USER);
              return;
            }
            maybeCleanupEntry(entry);
            return;
          }
          try {
            const val = res.value;
            let chunk: Uint8Array;
            if (_isTypedArray(val)) {
              const buf = _taBuffer(val);
              if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
                throw new _TypeError("Request body chunk buffer is detached.");
              }
              if (_isSharedArrayBuffer(buf)) {
                throw new _TypeError("Request body chunk cannot be a SharedArrayBuffer view.");
              }
              chunk = cloneU8(new _Uint8Array(buf, _taByteOffset(val), _taByteLength(val)));
            } else if (_isDataView(val)) {
              const buf = _dvBuffer(val);
              if (_isArrayBuffer(buf) && _isDetachedArrayBuffer(buf)) {
                throw new _TypeError("Request body chunk buffer is detached.");
              }
              if (_isSharedArrayBuffer(buf)) {
                throw new _TypeError("Request body chunk cannot be a SharedArrayBuffer view.");
              }
              chunk = cloneU8(new _Uint8Array(buf, _dvByteOffset(val), _dvByteLength(val)));
            } else {
              throw new _TypeError("Request body stream chunk must be a Uint8Array.");
            }
            const chunkLen = _taByteLength(chunk);
            if (chunkLen === 0) {
              pump();
              return;
            }
            let off = 0;
            const drain = (): void => {
              if (entry.aborted || entry.reqDone) return;
              while (off < chunkLen && entry.reqCredit > 0) {
                let take = chunkLen - off;
                if (take > entry.reqCredit) take = entry.reqCredit;
                if (take > FETCH_MAX_BODY_CHUNK) take = FETCH_MAX_BODY_CHUNK;
                const slice = _taSubarray(chunk, off, off + take);
                if (typeof _opsFetchReqBody !== "function" || !_opsFetchReqBody(entry.id, 0, slice)) {
                  failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_USER);
                  return;
                }
                entry.reqCredit -= take;
                off += take;
              }
              if (off < chunkLen) entry.reqWake = drain;
              else pump();
            };
            drain();
          } catch (e) {
            if (typeof _opsFetchReqBody === "function") _opsFetchReqBody(entry.id, FETCH_BODY_FLAG_ERROR, null);
            failEntry(entry, e, true, FETCH_ABORT_REASON_USER);
          }
        },
        (err: any): void => {
          if (entry.aborted || entry.reqDone) return;
          if (typeof _opsFetchReqBody === "function") _opsFetchReqBody(entry.id, FETCH_BODY_FLAG_ERROR, null);
          failEntry(entry, err !== undefined ? err : new _TypeError("Request body stream failed."), true, FETCH_ABORT_REASON_USER);
        }
      );
    };
    pump();
  }
  function onFetchEvent(kind: number, subfetchId: number, flags: number, code: number, data: Uint8Array | null): void {
    const entry = _mapGet(_activeFetches, subfetchId);
    if (entry === undefined) return;
    if (kind === QJS_FETCH_EV_RES_HEAD) {
      if (entry.settled || entry.resDone || entry.aborted) return;
      const head = decodeFetchResHead(data);
      if (head === null) {
        failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_CANCEL);
        return;
      }
      if ((head.flags & FETCH_RES_FLAG_ERROR) !== 0) {
        failEntry(entry, new _TypeError(head.reason.length > 0 ? head.reason : "fetch failed"), false, 0);
        return;
      }
      const status = head.status;
      if (entry.redirect === "manual" && isRedirectStatus(status)) {
        entry.resDone = true;
        entry.reqDone = true;
        entry.aborted = true;
        _mapDelete(_activeFetches, entry.id);
        detachEntryAbort(entry);
        cancelReqReader(entry, undefined);
        wakeReqPump(entry);
        if (typeof _opsFetchAbort === "function") {
          _opsFetchAbort(entry.id, FETCH_ABORT_REASON_CANCEL);
        }
        const r = new Response(_tok);
        const emptyHdrs = createHeaders("immutable");
        const rst = _objectCreate(null);
        rst.type = "opaqueredirect";
        rst.url = "";
        rst.redirected = false;
        rst.status = 0;
        rst.statusText = "";
        rst.headers = emptyHdrs;
        rst.headersState = _wmGet(_hdrState, emptyHdrs);
        rst.defaultCt = null;
        rst.bodyObj = null;
        _wmSet(_resState, r, rst);
        entry.settled = true;
        entry.resolve(r);
        return;
      }
      const headers = createHeaders("immutable");
      const hs = _wmGet(_hdrState, headers);
      for (let i = 0; i < head.headerCount; i++) {
        _arrSet(hs.items, hs.len++, head.headers[i]);
      }
      if (head.headerCount > 0) hs._ver++;
      const redirected = (head.flags & FETCH_RES_FLAG_REDIRECTED) !== 0;
      const resUrl = head.finalUrl !== null ? head.finalUrl : entry.url;
      const statusText = isValidStatusText(head.reason) ? head.reason : "";
      const noBody = (head.flags & FETCH_RES_FLAG_NO_BODY) !== 0 || isNullBodyStatus(status) || entry.method === "HEAD";
      if (noBody) {
        entry.resDone = true;
        entry.settled = true;
        entry.resolve(makeImmutableResponse(resUrl, redirected, status, statusText, headers, null));
        maybeCleanupEntry(entry);
        return;
      }
      const src = _objectCreate(null);
      src.start = (controller: any): void => {
        entry.resCtrl = controller;
      };
      src.pull = (_controller: any): void => {
        if (entry.aborted || entry.resDone) return;
        let pending = entry.unackedResBytes;
        if (pending <= 0) return;
        if (typeof _opsFetchPullCredit !== "function") {
          failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_CANCEL);
          return;
        }
        while (pending > 0) {
          const delta = pending > FETCH_MAX_WINDOW_DELTA ? FETCH_MAX_WINDOW_DELTA : pending;
          if (!_opsFetchPullCredit(entry.id, delta)) {
            failEntry(entry, new _TypeError("fetch failed"), true, FETCH_ABORT_REASON_CANCEL);
            return;
          }
          entry.unackedResBytes -= delta;
          pending -= delta;
        }
      };
      src.cancel = (reason: any): void => {
        if (entry.aborted || entry.resDone) return;
        entry.resDone = true;
        entry.resCtrl = null;
        entry.aborted = true;
        entry.reqDone = true;
        _mapDelete(_activeFetches, entry.id);
        detachEntryAbort(entry);
        cancelReqReader(entry, reason);
        wakeReqPump(entry);
        if (typeof _opsFetchAbort === "function") {
          _opsFetchAbort(entry.id, FETCH_ABORT_REASON_CANCEL);
        }
      };
      const rs = new W.ReadableStream(src);
      W.attachResponseStreamPull(rs);
      const bodyObj = _objectCreate(null);
      bodyObj.stream = rs;
      bodyObj.source = null;
      bodyObj.disturbed = false;
      bodyObj.rawHint = undefined;
      entry.settled = true;
      entry.resolve(makeImmutableResponse(resUrl, redirected, status, statusText, headers, bodyObj));
      return;
    }
    if (kind === QJS_FETCH_EV_RES_BODY) {
      if (entry.resDone || entry.aborted) return;
      const isErr = (flags & FETCH_BODY_FLAG_ERROR) !== 0;
      const isEnd = (flags & FETCH_BODY_FLAG_END_STREAM) !== 0;
      if (data !== null && entry.resCtrl !== null) {
        const dlen = _taByteLength(data);
        if (dlen > 0) {
          try {
            _rsCtrlEnqueue(entry.resCtrl, data);
            entry.unackedResBytes += dlen;
          } catch (_e) {}
        }
      }
      if (isErr) {
        entry.resDone = true;
        entry.aborted = true;
        entry.reqDone = true;
        _mapDelete(_activeFetches, entry.id);
        detachEntryAbort(entry);
        cancelReqReader(entry, undefined);
        wakeReqPump(entry);
        const ctrl = entry.resCtrl;
        entry.resCtrl = null;
        if (ctrl !== null) {
          try { _rsCtrlError(ctrl, new _TypeError("fetch response body error")); } catch (_e) {}
        }
      } else if (isEnd) {
        entry.resDone = true;
        const ctrl = entry.resCtrl;
        entry.resCtrl = null;
        if (ctrl !== null) {
          try { _rsCtrlClose(ctrl); } catch (_e) {}
        }
        maybeCleanupEntry(entry);
      }
      return;
    }
    if (kind === QJS_FETCH_EV_WINDOW) {
      if (entry.aborted || entry.reqDone) return;
      if (flags === FETCH_WINDOW_DIR_REQ && code > 0) {
        entry.reqCredit += code;
        wakeReqPump(entry);
      }
      return;
    }
    if (kind === QJS_FETCH_EV_ABORT) {
      const err =
        entry.signal !== null && isSignalAborted(entry.signal)
          ? getSignalReason(entry.signal)
          : code === FETCH_ABORT_REASON_USER
            ? new _DOMException("The operation was aborted.", "AbortError")
            : new _TypeError("fetch failed");
      failEntry(entry, err, false, 0);
    }
  }
  if (typeof _opsSetFetchDeliver === "function") {
    _opsSetFetchDeliver(onFetchEvent);
  }

  function fetch(input: any, init?: any): any {
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'fetch': 1 argument required, but only 0 present."));
    }
    let req: any;
    try {
      req = new Request(input, init);
    } catch (e) {
      return pReject(e);
    }
    const reqSt = _wmGet(_reqState, req);
    if (reqSt === undefined) {
      return pReject(new _TypeError("Invalid Request."));
    }
    if (reqSt.signal !== null && isSignalAborted(reqSt.signal)) {
      return pReject(getSignalReason(reqSt.signal));
    }
    let protocol = "";
    try {
      const parsed = new _URL(reqSt.url);
      protocol = _urlProtocolGet ? _urlProtocolGet(parsed) : parsed.protocol;
    } catch (e) {
      return pReject(e);
    }
    if (protocol === "data:") {
      return handleDataUrl(reqSt.url, reqSt.method);
    }
    if (protocol !== "http:" && protocol !== "https:") {
      return pReject(new _TypeError("Fetch API cannot load unsupported scheme: " + protocol));
    }
    if (typeof _opsFetchStart !== "function") {
      return pReject(new _TypeError("fetch is unavailable."));
    }
    let startFlags = 0;
    if (reqSt.bodyObj === null) {
      startFlags |= FETCH_START_FLAG_NO_BODY;
    } else if (reqSt.bodyObj.stream !== null) {
      startFlags |= FETCH_START_FLAG_DUPLEX_HALF;
    }
    const payload = encodeFetchStart(reqSt, startFlags);
    if (payload === null) {
      return pReject(new _TypeError("Invalid fetch request parameters."));
    }
    return new _Promise((resolve: any, reject: any): void => {
      const id = _opsFetchStart(payload, 0);
      if (!id) {
        reject(new _TypeError("fetch failed"));
        return;
      }
      const entry = _objectCreate(null);
      entry.id = id;
      entry.method = reqSt.method;
      entry.url = reqSt.url;
      entry.redirect = reqSt.redirect;
      entry.signal = reqSt.signal;
      entry.abortStep = null;
      entry.resolve = resolve;
      entry.reject = reject;
      entry.settled = false;
      entry.aborted = false;
      entry.reqDone = reqSt.bodyObj === null;
      entry.resDone = false;
      entry.reqCredit = FETCH_DEFAULT_WINDOW;
      entry.reqWake = null;
      entry.reqReader = null;
      entry.resCtrl = null;
      entry.unackedResBytes = 0;
      _mapSet(_activeFetches, id, entry);
      if (reqSt.signal !== null) {
        const abortStep = (): void => {
          entry.abortStep = null;
          failEntry(entry, getSignalReason(reqSt.signal), true, FETCH_ABORT_REASON_USER);
        };
        entry.abortStep = abortStep;
        _addAbortStep(reqSt.signal, abortStep);
      }
      if (reqSt.bodyObj !== null) {
        try {
          startRequestBodySend(entry, reqSt.bodyObj);
        } catch (e) {
          failEntry(entry, e, true, FETCH_ABORT_REASON_USER);
        }
      }
    });
  }
  _setFnMeta(fetch, "fetch", 1);
  _defineGlobal("fetch", fetch);

  W.registerNonSerializable(function (v: any): boolean {
    return _wmGet(_hdrState, v) !== undefined || _wmGet(_reqState, v) !== undefined || _wmGet(_resState, v) !== undefined;
  });

  // Private inbound `(req, env, ctx)` dispatch & response extraction bridge (never exposed on globalThis).
  const _opsSetInboundDispatch = ops.setInboundDispatch;
  if (typeof _opsSetInboundDispatch === "function") {
    let _nextWaitUntilToken = 0;
    const _ctxBrand = new _WeakSet();
    const defData = (obj: any, key: string, val: any): void => {
      _defineProperty(obj, key, { value: val, writable: true, enumerable: true, configurable: true });
    };
    const waitUntil = function (this: any, p: any): void {
      if (!_wsHas(_ctxBrand, this) && !(typeof _opsIsCtx === "function" && _opsIsCtx(this))) {
        throw new _TypeError("Illegal invocation");
      }
      if (arguments.length < 1) {
        throw new _TypeError("Failed to execute 'waitUntil': 1 argument required, but only 0 present.");
      }
      _nextWaitUntilToken = (_nextWaitUntilToken + 1) >>> 0;
      if (_nextWaitUntilToken === 0) _nextWaitUntilToken = 1;
      const token = _nextWaitUntilToken;
      if (typeof _opsWaitUntilTrack === "function" && !_opsWaitUntilTrack(true, token)) {
        return;
      }
      let settled = false;
      const settle = (): void => {
        if (settled) return;
        settled = true;
        if (typeof _opsWaitUntilTrack === "function") {
          _opsWaitUntilTrack(false, token);
        }
      };
      try {
        _promiseThen(p, settle, settle);
      } catch (_notNative) {
        _promiseThen(pResolve(p), settle, settle);
      }
    };
    _setFnMeta(waitUntil, "waitUntil", 1);
    const encodeWireHeadersAndCt = (hSt: any, out: any, requireNonEmptyCt: boolean): Uint8Array | undefined => {
      if (!hSt) return undefined;
      if (hSt.wireBuf !== undefined) ensureHdrItems(hSt);
      if (hSt.len === 0) return undefined;
      const items = hSt.items;
      const len = hSt.len;
      if (len === 1 && items[0].name === "content-type") {
        const cv = items[0].value;
        if (!requireNonEmptyCt || cv.length > 0) out.ct = cv;
        return undefined;
      }
      let ct: string | null = null;
      let allAscii = true;
      let asciiTotal = 2;
      let asciiCount = 0;
      let hitLimit = false;
      for (let i = 0; i < len; i++) {
        const it = items[i];
        const nm = it.name;
        const vl = it.value;
        if (nm === "content-type") {
          ct = ct === null ? vl : ct + ", " + vl;
        }
        if (allAscii && !hitLimit) {
          const vlen = vl.length;
          for (let j = 0; j < vlen; j++) {
            if (_strCharCodeAt(vl, j) >= 0x80) { allAscii = false; break; }
          }
          if (allAscii) {
            const nl = nm.length;
            if (nl > 0xffff || vlen > 0xffff || asciiTotal + 4 + nl + vlen > 16384 || asciiCount >= 256) {
              hitLimit = true;
            } else {
              asciiTotal += 4 + nl + vlen;
              asciiCount++;
            }
          }
        }
      }
      if (ct !== null && (!requireNonEmptyCt || ct.length > 0)) {
        out.ct = ct;
      }
      if (allAscii) {
        if (asciiCount === 0) return undefined;
        const buf = new _Uint8Array(asciiTotal);
        buf[0] = asciiCount & 0xff;
        buf[1] = (asciiCount >>> 8) & 0xff;
        let off = 2;
        for (let i = 0; i < asciiCount; i++) {
          const it = items[i];
          const nm = it.name;
          const vl = it.value;
          const nl = nm.length;
          const vlen = vl.length;
          buf[off++] = nl & 0xff;
          buf[off++] = (nl >>> 8) & 0xff;
          buf[off++] = vlen & 0xff;
          buf[off++] = (vlen >>> 8) & 0xff;
          for (let j = 0; j < nl; j++) buf[off++] = _strCharCodeAt(nm, j);
          for (let j = 0; j < vlen; j++) buf[off++] = _strCharCodeAt(vl, j);
        }
        return buf;
      }
      let total = 2;
      const encs = _arrNew();
      let count = 0;
      for (let i = 0; i < len; i++) {
        const it = items[i];
        const nm = it.name;
        const vb = utf8Encode(it.value);
        const nl = nm.length;
        const vl = _taByteLength(vb);
        if (nl > 0xffff || vl > 0xffff || total + 4 + nl + vl > 16384 || count >= 256) break;
        _arrSet(encs, count, { nm, vb, nl, vl });
        total += 4 + nl + vl;
        count++;
      }
      if (count === 0) return undefined;
      const buf = new _Uint8Array(total);
      buf[0] = count & 0xff;
      buf[1] = (count >>> 8) & 0xff;
      let off = 2;
      for (let i = 0; i < count; i++) {
        const e = encs[i];
        buf[off++] = e.nl & 0xff;
        buf[off++] = (e.nl >>> 8) & 0xff;
        buf[off++] = e.vl & 0xff;
        buf[off++] = (e.vl >>> 8) & 0xff;
        for (let j = 0; j < e.nl; j++) buf[off++] = _strCharCodeAt(e.nm, j);
        if (e.vl > 0) { _taSet(buf, e.vb, off); off += e.vl; }
      }
      return buf;
    };
    const decodeWireStr = (bytes: Uint8Array, start: number, end: number): string => {
      for (let i = start; i < end; i++) {
        if (bytes[i] >= 0x80) return utf8Decode(_taSubarray(bytes, start, end));
      }
      return _opsUtf8DecodeSlice(bytes, start, end);
    };
    const decodeWireHeadersInto = (hSt: any, rawBuf: any): void => {
      if (!_isArrayBuffer(rawBuf)) return;
      const bytes = new _Uint8Array(rawBuf);
      const blen = _taByteLength(bytes);
      if (blen < 2) return;
      const count = bytes[0] | (bytes[1] << 8);
      let off = 2;
      const prevLen = hSt.len;
      for (let i = 0; i < count; i++) {
        if (off + 4 > blen) break;
        const nlen = bytes[off] | (bytes[off + 1] << 8);
        const vlen = bytes[off + 2] | (bytes[off + 3] << 8);
        off += 4;
        if (off + nlen + vlen > blen) break;
        const name = decodeWireStr(bytes, off, off + nlen);
        off += nlen;
        const value = decodeWireStr(bytes, off, off + vlen);
        off += vlen;
        if (isValidHeaderName(name) && isValidHeaderValue(value)) {
          _arrSet(hSt.items, hSt.len++, { name: asciiLower(name), value: normalizeHeaderValue(value) });
        }
      }
      if (hSt.len > prevLen) hSt._ver++;
    };
    _decodeWireInto = decodeWireHeadersInto;
    const _kBodyUsed = _Symbol("jam.bodyUsed");
    const _kHdrBuf = _Symbol("jam.hdrBuf");
    const _kHdrs = _Symbol("jam.hdrs");
    const _InboundReqProto = _objectCreate(_ObjectProto);
    _defineProperty(_InboundReqProto, "bodyUsed", {
      get(this: any): boolean { return this[_kBodyUsed] === true; },
      enumerable: true,
      configurable: true,
    });
    _defineProperty(_InboundReqProto, "headers", {
      get(this: any): any {
        let h = this[_kHdrs];
        if (h === undefined) {
          const buf = this[_kHdrBuf];
          h = new Headers(_tok);
          _wmSet(_hdrState, h, { items: null, len: 0, guard: "none", _ver: 0, _sortedVer: -1, _sortedCache: null, wireBuf: buf, wireBytes: null });
          this[_kHdrBuf] = undefined;
          this[_kHdrs] = h;
        }
        return h;
      },
      enumerable: true,
      configurable: true,
    });
    defData(_InboundReqProto, "text", function (this: any): any {
      if (this[_kBodyUsed]) return pReject(new _TypeError("Body has already been consumed."));
      this[_kBodyUsed] = true;
      return pResolve(this.body);
    });
    defData(_InboundReqProto, "json", function (this: any): any {
      if (this[_kBodyUsed]) return pReject(new _TypeError("Body has already been consumed."));
      this[_kBodyUsed] = true;
      try {
        return pResolve(_parseJSON(this.body));
      } catch (e) {
        return pReject(e);
      }
    });
    defData(_InboundReqProto, "arrayBuffer", function (this: any): any {
      if (this[_kBodyUsed]) return pReject(new _TypeError("Body has already been consumed."));
      this[_kBodyUsed] = true;
      const bytes = utf8Encode(this.body);
      return pResolve(cloneU8(bytes).buffer);
    });
    const _InboundCtxProto = _objectCreate(_ObjectProto);
    defData(_InboundCtxProto, "waitUntil", waitUntil);
    const _extractOut = _objectCreate(null);
    _extractOut.status = 200;
    _extractOut.ct = "text/plain;charset=UTF-8";
    _extractOut.headersWire = undefined;
    _extractOut.isStream = false;
    _extractOut.streamObj = undefined;
    _extractOut.pullFn = undefined;
    _extractOut.body = "";
    const InboundRequest = function (this: any, method: string, url: string, bodyStr: string, reqHeadersBuf: any): void {
      this.url = url;
      this.method = method;
      this.body = bodyStr;
      this[_kBodyUsed] = false;
      this[_kHdrBuf] = reqHeadersBuf;
      this[_kHdrs] = undefined;
    };
    InboundRequest.prototype = _InboundReqProto;
    _Object.freeze(_InboundReqProto);
    _Object.freeze(_InboundCtxProto);
    const inboundDispatch = (entry: any, fetchFn: any, method: string, url: string, bodyStr: string, reqHeadersBuf: any): any => {
      const req = new (InboundRequest as any)(method, url, bodyStr, reqHeadersBuf);
      const env = _objectCreate(null);
      const ctx = _objectCreate(_InboundCtxProto);
      _wsAdd(_ctxBrand, ctx);
      return _safeCall(fetchFn, entry, req, env, ctx);
    };
    const inboundExtract = (res: any): any => {
      const out = _extractOut;
      let status = 200;
      let ct = "text/plain;charset=UTF-8";
      out.ct = ct;
      out.headersWire = undefined;
      out.isStream = false;
      out.streamObj = undefined;
      out.pullFn = undefined;
      out.body = "";
      const isObj = res !== null && (typeof res === "object" || typeof res === "function");
      const rSt = isObj ? _wmGet(_resState, res) : undefined;
      if (rSt !== undefined) {
        out.status = rSt.status > 0 ? rSt.status : 200;
        if (rSt.headersState === null) {
          if (rSt.lazyPairs !== null) {
            const lp = rSt.lazyPairs;
            let total = 2;
            const count = lp.length >> 1;
            for (let i = 0; i < lp.length; i += 2) {
              total += 4 + lp[i].length + lp[i + 1].length;
            }
            if (count > 0 && total <= 16384) {
              const buf = new _Uint8Array(total);
              buf[0] = count & 0xff;
              buf[1] = (count >>> 8) & 0xff;
              let off = 2;
              for (let i = 0; i < lp.length; i += 2) {
                const nm = lp[i];
                const vl = lp[i + 1];
                const nl = nm.length;
                const vlen = vl.length;
                buf[off++] = nl & 0xff;
                buf[off++] = (nl >>> 8) & 0xff;
                buf[off++] = vlen & 0xff;
                buf[off++] = (vlen >>> 8) & 0xff;
                for (let j = 0; j < nl; j++) buf[off++] = _strCharCodeAt(nm, j);
                for (let j = 0; j < vlen; j++) buf[off++] = _strCharCodeAt(vl, j);
              }
              out.headersWire = buf;
            }
          }
          if (rSt.defaultCt !== null) out.ct = rSt.defaultCt;
        } else {
          const hw = encodeWireHeadersAndCt(rSt.headersState, out, false);
          if (hw !== undefined) out.headersWire = hw;
        }
        const bo = rSt.bodyObj;
        if (!bo) {
          out.body = "";
        } else if (bo.stream === null) {
          out.body = bo.rawHint !== undefined ? bo.rawHint : "";
        } else if (typeof bo.stream === "object") {
          const isPristine = !_isReadableStreamDisturbed(bo.stream) && !_isReadableStreamLocked(bo.stream);
          if (isPristine) {
            if (bo.rawHint !== undefined) {
              out.body = bo.rawHint;
              return out;
            }
            const sr = _wmGet(_staticStreamRaw, bo.stream);
            if (sr !== undefined) {
              out.body = sr;
              return out;
            }
          }
          if (_hasOwn(bo.stream, "__jamStreamPull")) {
            const pullFn = bo.stream.__jamStreamPull;
            if (typeof pullFn === "function") {
              out.isStream = true;
              out.streamObj = bo.stream;
              out.pullFn = pullFn;
            } else {
              out.body = "";
            }
          } else {
            out.body = "";
          }
        } else {
          out.body = "";
        }
        return out;
      }
      if (isObj) {
        const stVal = res.status;
        if (typeof stVal === "number" && stVal > 0) status = stVal | 0;
        const hdrs = res.headers;
        if (hdrs !== null && (typeof hdrs === "object" || typeof hdrs === "function")) {
          const hSt = _wmGet(_hdrState, hdrs);
          if (hSt !== undefined) {
            const hw = encodeWireHeadersAndCt(hSt, out, true);
            if (hw !== undefined) out.headersWire = hw;
          } else {
            const getFn = hdrs.get;
            if (typeof getFn === "function") {
              const hv = _safeCall(getFn, hdrs, "content-type");
              if (typeof hv === "string" && hv.length > 0) out.ct = hv;
            }
          }
        }
        let bodyVal: any = _hasOwn(res, "__jamRawBody") ? res.__jamRawBody : undefined;
        let staticChecked = false;
        if (bodyVal === undefined) {
          bodyVal = res.body;
          if (bodyVal !== null && (typeof bodyVal === "object" || typeof bodyVal === "function")) {
            const sr0 = _wmGet(_staticStreamRaw, bodyVal);
            if (sr0 !== undefined) {
              staticChecked = true;
              if (!_isReadableStreamDisturbed(bodyVal) && !_isReadableStreamLocked(bodyVal)) {
                out.status = status;
                out.body = sr0;
                return out;
              }
            } else if (_hasOwn(bodyVal, "__jamRawBody")) {
              const raw2 = bodyVal.__jamRawBody;
              if (raw2 !== undefined) bodyVal = raw2;
            }
          }
        }
        out.status = status;
        if (bodyVal !== null && (typeof bodyVal === "object" || typeof bodyVal === "function")) {
          if (!staticChecked) {
            const sr = _wmGet(_staticStreamRaw, bodyVal);
            if (sr !== undefined && !_isReadableStreamDisturbed(bodyVal) && !_isReadableStreamLocked(bodyVal)) {
              out.body = sr;
              return out;
            }
          }
          if (_hasOwn(bodyVal, "__jamStreamPull")) {
            const pullFn = bodyVal.__jamStreamPull;
            if (typeof pullFn === "function") {
              out.isStream = true;
              out.streamObj = bodyVal;
              out.pullFn = pullFn;
            } else {
              out.body = bodyVal;
            }
          } else {
            out.body = bodyVal;
          }
        } else {
          out.body = bodyVal === undefined ? res : (bodyVal === null ? "" : bodyVal);
        }
        return out;
      }
      out.status = 200;
      out.body = res;
      return out;
    };
    _opsSetInboundDispatch(inboundDispatch, inboundExtract, {
      reqProto: _InboundReqProto,
      ctxProto: _InboundCtxProto,
      kHdrBuf: _kHdrBuf,
      fastRes: _fastRes,
    });
  }

  // Expose on private `ops._` for host integration.
  W.Headers = Headers;
  W.Request = Request;
  W.Response = Response;

  void _Object;
  void _Array;
  void _strToLowerCase;
  void _strToUpperCase;
});
