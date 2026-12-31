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
  const _Array = W.Array;
  const _ArrayBuffer = W.ArrayBuffer;
  const _Uint8Array = W.Uint8Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _objectCreate = W.objectCreate;
  const _getProtoOf = W.getProtoOf;
  const _keys = W.keys;
  const _hasOwn = W.hasOwn;
  const _safeCall = W.call;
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
  const _AbortController = W.AbortController;
  const _isAbortSignal = W.isAbortSignal;

  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;
  const _encodeUtf16Le = W.encodeUtf16Le;

  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsTextDecoderInit = ops.textDecoderInit;
  const _opsTextDecode = ops.textDecode;

  function pResolve(v: any): any {
    return new _Promise((res: any) => res(v));
  }
  function pReject(r: any): any {
    return new _Promise((_res: any, rej: any) => rej(r));
  }
  function utf8Encode(s: string): Uint8Array {
    return _opsTextEncodeUtf16(_encodeUtf16Le(s));
  }
  function utf8Decode(bytes: Uint8Array, ignoreBom: boolean = false): string {
    const stateBuf = new _Uint8Array(16);
    _opsTextDecoderInit("utf-8", false, ignoreBom, stateBuf);
    const out = _opsTextDecode(stateBuf, bytes, false);
    return out === null ? "" : out;
  }
  function cloneU8(src: Uint8Array): Uint8Array {
    const copy = new _Uint8Array(src.byteLength);
    if (src.byteLength > 0) _taSet(copy, src);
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
  function asciiLower(s: string): string {
    let out = "";
    let changed = false;
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      if (c >= 0x41 && c <= 0x5a) {
        out += _strFromCharCode(c + 32);
        changed = true;
      } else {
        out += _strFromCharCode(c);
      }
    }
    return changed ? out : s;
  }
  function asciiUpper(s: string): string {
    let out = "";
    let changed = false;
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      if (c >= 0x61 && c <= 0x7a) {
        out += _strFromCharCode(c - 32);
        changed = true;
      } else {
        out += _strFromCharCode(c);
      }
    }
    return changed ? out : s;
  }
  function isTokenChar(c: number): boolean {
    if (c >= 0x30 && c <= 0x39) return true;
    if (c >= 0x41 && c <= 0x5a) return true;
    if (c >= 0x61 && c <= 0x7a) return true;
    return (
      c === 0x21 || c === 0x23 || c === 0x24 || c === 0x25 || c === 0x26 ||
      c === 0x27 || c === 0x2a || c === 0x2b || c === 0x2d || c === 0x2e ||
      c === 0x5e || c === 0x5f || c === 0x60 || c === 0x7c || c === 0x7e
    );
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
    _arrSet(st.items, st.len++, { name: lower, value: val });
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
    const out = _arrNew();
    let k = 0;
    let replaced = false;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === lower) {
        if (!replaced) {
          _arrSet(out, k++, { name: lower, value: val });
          replaced = true;
        }
      } else {
        _arrSet(out, k++, st.items[i]);
      }
    }
    if (!replaced) _arrSet(out, k++, { name: lower, value: val });
    st.items = out;
    st.len = k;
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
    const out = _arrNew();
    let k = 0;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name !== lower) {
        _arrSet(out, k++, st.items[i]);
      }
    }
    st.items = out;
    st.len = k;
  }

  function hdrGetInternal(st: any, rawName: string): string | null {
    if (!isValidHeaderName(rawName)) {
      throw new _TypeError("Invalid header name: " + rawName);
    }
    const lower = asciiLower(rawName);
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
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === lower) return true;
    }
    return false;
  }

  function hdrSortedPairs(st: any): { items: any; len: number } {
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
    return { items: out, len: k };
  }

  function hdrFill(st: any, init: any): void {
    if (init === undefined) return;
    if (init === null || (typeof init !== "object" && typeof init !== "function")) {
      throw new _TypeError("HeadersInit must be a sequence or record.");
    }
    const iterMethod = init[_symIterator];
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
    const srcSt = _wmGet(_hdrState, init);
    if (srcSt) {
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
    const st = { items: _arrNew(), len: 0, guard };
    _wmSet(_hdrState, obj, st);
    if (init !== undefined) hdrFill(st, init);
    return obj;
  }

  function hdrCopyRaw(dstSt: any, srcSt: any): void {
    dstSt.items = _arrNew();
    dstSt.len = srcSt.len;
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
    const st = { items: _arrNew(), len: 0, guard: "none" };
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
  _defineProperty(Headers.prototype, _symIterator, {
    value: Headers.prototype.entries,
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

  function extractBody(object: any): { stream: any; source: any; contentType: string | null; lazyKind?: string; lazyVal?: any; rawHint?: any } {
    if (_isReadableStream(object)) {
      W.attachResponseStreamPull(object);
      return { stream: object, source: null, contentType: null };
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
        return { stream: null, source: bodyObj.source, disturbed: false, rawHint: c, lazyKind: "bytes", lazyVal: c };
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
      _defineProperty(branches[0], "__jamRawBody", { value: bodyObj.rawHint, writable: false, enumerable: false, configurable: true });
      _defineProperty(branches[1], "__jamRawBody", { value: bodyObj.rawHint, writable: false, enumerable: false, configurable: true });
    }
    return { stream: branches[1], source: bodyObj.source, disturbed: false, rawHint: bodyObj.rawHint };
  }

  function attachBodyMethods(proto: any, stateMap: any): void {
    _defineWebGetter(proto, "body", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) throw new _TypeError("Illegal invocation");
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
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => {
        const ab = new _ArrayBuffer(b.byteLength);
        if (b.byteLength > 0) _taSet(new _Uint8Array(ab), b);
        return ab;
      });
    }, 0);
    _defineWebMethod(proto, "bytes", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      return consumeBodyBytes(st.bodyObj);
    }, 0);
    _defineWebMethod(proto, "blob", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => {
        const mime = asciiLower(getMimeType(st.headersState));
        return W.createBlobRaw(b, mime);
      });
    }, 0);
    _defineWebMethod(proto, "text", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => utf8Decode(b));
    }, 0);
    _defineWebMethod(proto, "json", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => _parseJSON(utf8Decode(b)));
    }, 0);
    _defineWebMethod(proto, "formData", function (this: any): any {
      const st = _wmGet(stateMap, this);
      if (!st) return pReject(new _TypeError("Illegal invocation"));
      const ct = getMimeType(st.headersState);
      return _promiseThen(consumeBodyBytes(st.bodyObj), (b: Uint8Array) => {
        const semi = _strIndexOf(ct, ";");
        const essence = normalizeHeaderValue(asciiLower(semi >= 0 ? _strSlice(ct, 0, semi) : ct));
        if (essence === "multipart/form-data") {
          const boundary = extractBoundary(ct);
          if (!boundary) throw new _TypeError("Missing multipart/form-data boundary.");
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
    return new _URL(raw, base).href;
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
      if (parsed.username !== "" || parsed.password !== "") {
        throw new _TypeError("Request URL cannot contain credentials.");
      }
      url = parsed.href;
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

  function Response(this: any, body?: any, init?: any): void {
    if (!new.target) throw new _TypeError("Failed to construct 'Response': Please use the 'new' operator.");
    if (arguments.length === 1 && arguments[0] === _tok) return;
    if (init !== undefined && init !== null && typeof init !== "object" && typeof init !== "function") {
      throw new _TypeError("ResponseInit must be an object.");
    }
    const opts = init !== undefined && init !== null ? init : _objectCreate(null);
    let status = 200;
    if (opts.status !== undefined) {
      const n = _Number(opts.status) >>> 0;
      if (n < 200 || n > 599) {
        throw new _RangeError("Response status (" + n + ") is outside [200, 599].");
      }
      status = n;
    }
    let statusText = "";
    if (opts.statusText !== undefined) {
      statusText = toByteString(opts.statusText, "statusText");
      if (!isValidStatusText(statusText)) {
        throw new _TypeError("Invalid statusText.");
      }
    }
    const headers = createHeaders("response");
    const headersSt = _wmGet(_hdrState, headers);
    if (opts.headers !== undefined) {
      hdrFill(headersSt, opts.headers);
    }
    let bodyObj: any = null;
    if (body !== undefined && body !== null) {
      if (isNullBodyStatus(status)) {
        throw new _TypeError("Response with null body status cannot have body.");
      }
      const extracted = extractBody(body);
      bodyObj = makeBodyObj(extracted);
      if (extracted.contentType !== null && !hdrHasInternal(headersSt, "content-type")) {
        hdrAppendInternal(headersSt, "content-type", extracted.contentType);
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
      bodyObj,
    });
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
    return st.headers;
  });
  _defineProperty(Response.prototype, "__jamRawBody", {
    get(this: any): any {
      const st = _wmGet(_resState, this);
      if (!st || !st.bodyObj) return undefined;
      return st.bodyObj.rawHint;
    },
    enumerable: false,
    configurable: true,
  });
  _defineWebMethod(Response.prototype, "clone", function (this: any): any {
    const st = _wmGet(_resState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (isBodyUnusable(st.bodyObj)) throw new _TypeError("Response body is unusable.");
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
    _wmSet(_resState, r, {
      type: "default",
      url: "",
      redirected: false,
      status: stCode,
      statusText: "",
      headers,
      headersState: hs,
      bodyObj: null,
    });
    return r;
  }, 1);

  _defineWebMethod(Response, "json", function (data: any, init?: any): any {
    if (arguments.length < 1) throw new _TypeError("1 argument required.");
    const encoded = _stringifyJSON(data);
    if (encoded === undefined) throw new _TypeError("Value is not JSON serializable.");
    if (init !== undefined && init !== null && typeof init !== "object" && typeof init !== "function") {
      throw new _TypeError("ResponseInit must be an object.");
    }
    const opts = init !== undefined && init !== null ? init : _objectCreate(null);
    let status = 200;
    if (opts.status !== undefined) {
      const n = _Number(opts.status) >>> 0;
      if (n < 200 || n > 599) throw new _RangeError("Invalid status: " + n);
      status = n;
    }
    if (isNullBodyStatus(status)) throw new _TypeError("Response.json cannot use null body status.");
    let statusText = "";
    if (opts.statusText !== undefined) {
      statusText = toByteString(opts.statusText, "statusText");
      if (!isValidStatusText(statusText)) throw new _TypeError("Invalid statusText.");
    }
    const headers = createHeaders("response");
    const hs = _wmGet(_hdrState, headers);
    if (opts.headers !== undefined) hdrFill(hs, opts.headers);
    if (!hdrHasInternal(hs, "content-type")) {
      hdrAppendInternal(hs, "content-type", "application/json");
    }
    const bytes = utf8Encode(encoded);
    const r = new Response(_tok);
    _wmSet(_resState, r, {
      type: "default",
      url: "",
      redirected: false,
      status,
      statusText,
      headers,
      headersState: hs,
      bodyObj: { stream: null, source: bytes, disturbed: false, rawHint: encoded, lazyKind: "bytes", lazyVal: bytes },
    });
    return r;
  }, 1);

  W.registerNonSerializable(function (v: any): boolean {
    return _wmGet(_hdrState, v) !== undefined || _wmGet(_reqState, v) !== undefined || _wmGet(_resState, v) !== undefined;
  });

  // Private inbound `(req, env, ctx)` dispatch & response extraction bridge (never exposed on globalThis).
  const _opsSetInboundDispatch = ops.setInboundDispatch;
  if (typeof _opsSetInboundDispatch === "function") {
    const defData = (obj: any, key: string, val: any): void => {
      _defineProperty(obj, key, { value: val, writable: true, enumerable: true, configurable: true });
    };
    const noopWaitUntil = (_p: any): void => {};
    const inboundDispatch = (entry: any, fetchFn: any, method: string, url: string, bodyStr: string): any => {
      const req = _objectCreate(_ObjectProto);
      defData(req, "url", url);
      defData(req, "method", method);
      defData(req, "body", bodyStr);
      defData(req, "headers", createHeaders("none"));
      const env = _objectCreate(null);
      const ctx = _objectCreate(_ObjectProto);
      defData(ctx, "waitUntil", noopWaitUntil);
      return _safeCall(fetchFn, entry, req, env, ctx);
    };
    const inboundExtract = (res: any): any => {
      const out = _objectCreate(null);
      let status = 200;
      let ct = "text/plain;charset=UTF-8";
      const isObj = res !== null && (typeof res === "object" || typeof res === "function");
      const rSt = isObj ? _wmGet(_resState, res) : undefined;
      if (rSt !== undefined) {
        status = rSt.status > 0 ? rSt.status : 200;
        const hct = hdrGetInternal(rSt.headersState, "content-type");
        if (hct !== null && hct.length > 0) ct = hct;
        const bo = rSt.bodyObj;
        out.status = status;
        out.ct = ct;
        if (!bo) {
          out.body = "";
        } else if (bo.rawHint !== undefined) {
          out.body = bo.rawHint;
        } else if (bo.stream && typeof bo.stream === "object" && _hasOwn(bo.stream, "__jamStreamPull")) {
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
        return out;
      }
      if (isObj) {
        const stVal = res.status;
        if (typeof stVal === "number" && stVal > 0) status = stVal | 0;
        const hdrs = res.headers;
        if (hdrs !== null && (typeof hdrs === "object" || typeof hdrs === "function")) {
          const hSt = _wmGet(_hdrState, hdrs);
          if (hSt !== undefined) {
            const hct = hdrGetInternal(hSt, "content-type");
            if (hct !== null && hct.length > 0) ct = hct;
          } else {
            const getFn = hdrs.get;
            if (typeof getFn === "function") {
              const hv = _safeCall(getFn, hdrs, "content-type");
              if (typeof hv === "string" && hv.length > 0) ct = hv;
            }
          }
        }
        let bodyVal: any = _hasOwn(res, "__jamRawBody") ? res.__jamRawBody : undefined;
        if (bodyVal === undefined) {
          bodyVal = res.body;
          if (bodyVal !== null && (typeof bodyVal === "object" || typeof bodyVal === "function") && _hasOwn(bodyVal, "__jamRawBody")) {
            const raw2 = bodyVal.__jamRawBody;
            if (raw2 !== undefined) bodyVal = raw2;
          }
        }
        out.status = status;
        out.ct = ct;
        if (bodyVal !== null && (typeof bodyVal === "object" || typeof bodyVal === "function") && _hasOwn(bodyVal, "__jamStreamPull")) {
          const pullFn = bodyVal.__jamStreamPull;
          if (typeof pullFn === "function") {
            out.isStream = true;
            out.streamObj = bodyVal;
            out.pullFn = pullFn;
          } else {
            out.body = bodyVal;
          }
        } else {
          out.body = bodyVal === undefined ? res : (bodyVal === null ? "" : bodyVal);
        }
        return out;
      }
      out.status = 200;
      out.ct = ct;
      out.body = res;
      return out;
    };
    _opsSetInboundDispatch(inboundDispatch, inboundExtract);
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
