// W3C Service Workers Cache API (`Cache`, `CacheStorage`, `caches`).
// Pure precompiled TypeScript built on captured primordials (`ops._`), `Request`, `Response`,
// `Headers`, `DOMException`, `ops.setCacheDeliver`, `ops.cacheOp`, and `ops.queueTask`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _Promise = W.Promise;
  const _promiseThen = W.promiseThen;
  const _Map = W.Map;
  const _mapGet = W.mapGet;
  const _mapSet = W.mapSet;
  const _mapDelete = W.mapDelete;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _WeakSet = W.WeakSet;
  const _wsAdd = W.wsAdd;
  const _wsHas = W.wsHas;
  const _Uint8Array = W.Uint8Array;
  const _objectCreate = W.objectCreate;
  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _uncurry = W.uncurry;
  const _safeCall = W.call;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _strToLowerCase = W.strToLowerCase;
  const _taByteLength = W.taByteLength;
  const _taSet: any = W.taSet;
  const _taSubarray: any = W.taSubarray;
  const _arrPush: any = W.arrPush;

  const _defineWebInterface = W.defineWebInterface;
  const _defineWebMethod = W.defineWebMethod;
  const _defineWorkerGlobalGetter = W.defineWorkerGlobalGetter;
  const _toWebIDLString = W.toWebIDLString;
  const _toWebIDLBoolean = W.toWebIDLBoolean;
  const _toWebIDLSequence = W.toWebIDLSequence;
  const _registerNonSerializable = W.registerNonSerializable;
  const _isReadableStreamDisturbed = W.isReadableStreamDisturbed;
  const _isReadableStreamLocked = W.isReadableStreamLocked;

  const _URL = W.URL;
  const _Headers = W.Headers;
  const _Request = W.Request;
  const _Response = W.Response;
  const _AbortController = W.AbortController;
  const _fetch = _g.fetch;

  const _opsTextEncodeUtf16 = ops.textEncodeUtf16;
  const _opsTextDecode = ops.textDecode;
  const _opsSetCacheDeliver = ops.setCacheDeliver;
  const _opsCacheOp = ops.cacheOp;
  const _opsQueueTask = ops.queueTask;

  // Uncurry prototype getters/methods once at bootstrap against tampering.
  function uncurryGetter(proto: any, prop: string): any {
    const d = _getOwnPropDesc(proto, prop);
    return d && d.get ? _uncurry(d.get) : undefined;
  }
  const _urlProtocolGet = uncurryGetter(_URL.prototype, "protocol");
  const _urlHrefGet = uncurryGetter(_URL.prototype, "href");
  const _hdrAppend = _uncurry(_Headers.prototype.append);
  const _hdrForEach = _uncurry(_Headers.prototype.forEach);
  const _reqMethodGet = uncurryGetter(_Request.prototype, "method");
  const _reqUrlGet = uncurryGetter(_Request.prototype, "url");
  const _reqHeadersGet = uncurryGetter(_Request.prototype, "headers");
  const _resTypeGet = uncurryGetter(_Response.prototype, "type");
  const _resStatusGet = uncurryGetter(_Response.prototype, "status");
  const _resOkGet = uncurryGetter(_Response.prototype, "ok");
  const _resStatusTextGet = uncurryGetter(_Response.prototype, "statusText");
  const _resUrlGet = uncurryGetter(_Response.prototype, "url");
  const _resHeadersGet = uncurryGetter(_Response.prototype, "headers");
  const _resBodyGet = uncurryGetter(_Response.prototype, "body");
  const _resBodyUsedGet = uncurryGetter(_Response.prototype, "bodyUsed");
  const _resBytes = _uncurry(_Response.prototype.bytes);
  const _abortCtrlAbort = _uncurry(_AbortController.prototype.abort);
  const _abortCtrlSignalGet = uncurryGetter(_AbortController.prototype, "signal");

  // ---- Wire protocol constants (mirror packages/runtime/src/ipc/host_ipc.blood) ----
  const CACHE_OP_OPEN = 1;
  const CACHE_OP_HAS = 2;
  const CACHE_OP_DELETE_CACHE = 3;
  const CACHE_OP_KEYS_CACHE = 4;
  const CACHE_OP_MATCH = 5;
  const CACHE_OP_MATCH_ALL = 6;
  const CACHE_OP_PUT = 7;
  const CACHE_OP_DELETE_ENTRY = 8;
  const CACHE_OP_KEYS_ENTRY = 9;

  const CACHE_MATCH_FLAG_IGNORE_SEARCH = 1;
  const CACHE_MATCH_FLAG_IGNORE_METHOD = 2;
  const CACHE_MATCH_FLAG_IGNORE_VARY = 4;
  const CACHE_REQ_FLAG_HAS_REQ = 8;
  const CACHE_REQ_FLAG_HAS_RES = 16;

  const CACHE_RES_FLAG_BOOL = 1;

  const IPC_CACHE_STATUS_OK = 0;
  const IPC_CACHE_STATUS_NOT_FOUND = -1;
  const IPC_CACHE_STATUS_INVALID = -3;
  const IPC_CACHE_STATUS_QUOTA = -7;

  const IPC_MAX_PAYLOAD = 16777216;
  const IPC_CACHE_MAX_NAME_BYTES = 4096;
  const IPC_CACHE_MAX_METHOD_BYTES = 64;
  const IPC_CACHE_MAX_URL_BYTES = 16384;
  const IPC_CACHE_MAX_STATUS_TEXT_BYTES = 1024;
  const IPC_CACHE_MAX_HEADERS = 256;
  const IPC_FETCH_MAX_HEAD_BYTES = 65536;
  const IPC_FETCH_MAX_HEADER_NAME_BYTES = 4096;
  const IPC_FETCH_MAX_HEADER_VALUE_BYTES = 16384;
  const IPC_CACHE_MAX_BODY_BYTES = 16777152;
  const IPC_CACHE_MAX_ITEMS = 4096;

  // ---- Promise & UTF-8 helpers ----
  function pResolve(v: any): any {
    return new _Promise(function (res: any): void {
      res(v);
    });
  }
  function pReject(err: any): any {
    return new _Promise(function (_res: any, rej: any): void {
      rej(err);
    });
  }
  function utf8Encode(s: string): Uint8Array {
    return s.length === 0 ? new _Uint8Array(0) : _opsTextEncodeUtf16(s);
  }
  let _utf8DecScratch: Uint8Array | null = null;
  function utf8Decode(bytes: Uint8Array): string {
    const len = _taByteLength(bytes);
    if (len === 0) return "";
    let sb = _utf8DecScratch;
    if (sb === null) {
      sb = new _Uint8Array(16);
      sb[4] = 0x80;
      sb[5] = 0xbf;
      _utf8DecScratch = sb;
    }
    // bit0 = fatal, bit1 = ignoreBOM
    sb[0] = 0; sb[1] = 3; sb[2] = 0; sb[3] = 0;
    sb[6] = 0; sb[7] = 0; sb[8] = 0; sb[9] = 0; sb[10] = 0; sb[11] = 0;
    const out = _opsTextDecode(sb, bytes, false);
    if (out === null) throw new _TypeError("Invalid UTF-8 in cache response.");
    return out;
  }

  // ---- Little-endian integer & byte validation helpers ----
  function writeU16(buf: Uint8Array, off: number, v: number): void {
    buf[off] = v & 0xff;
    buf[off + 1] = (v >>> 8) & 0xff;
  }
  function writeU32(buf: Uint8Array, off: number, v: number): void {
    buf[off] = v & 0xff;
    buf[off + 1] = (v >>> 8) & 0xff;
    buf[off + 2] = (v >>> 16) & 0xff;
    buf[off + 3] = (v >>> 24) & 0xff;
  }
  function readU16(buf: Uint8Array, off: number): number {
    return buf[off] | (buf[off + 1] << 8);
  }
  function readU32(buf: Uint8Array, off: number): number {
    return (buf[off] | (buf[off + 1] << 8) | (buf[off + 2] << 16) | (buf[off + 3] << 24)) >>> 0;
  }
  function readI32(buf: Uint8Array, off: number): number {
    return buf[off] | (buf[off + 1] << 8) | (buf[off + 2] << 16) | (buf[off + 3] << 24);
  }
  function sliceCopy(src: Uint8Array, start: number, end: number): Uint8Array {
    const n = end - start;
    const out = new _Uint8Array(n);
    if (n > 0) _taSet(out, _taSubarray(src, start, end));
    return out;
  }

  const _TOKEN_LUT = new _Uint8Array(128);
  for (let i = 0x30; i <= 0x39; i++) _TOKEN_LUT[i] = 1;
  for (let i = 0x41; i <= 0x5a; i++) _TOKEN_LUT[i] = 1;
  for (let i = 0x61; i <= 0x7a; i++) _TOKEN_LUT[i] = 1;
  const _tokExtra = [0x21, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2a, 0x2b, 0x2d, 0x2e, 0x5e, 0x5f, 0x60, 0x7c, 0x7e];
  for (let i = 0; i < _tokExtra.length; i++) _TOKEN_LUT[_tokExtra[i]] = 1;

  function isValidTokenBytes(b: Uint8Array): boolean {
    const n = _taByteLength(b);
    if (n === 0) return false;
    for (let i = 0; i < n; i++) {
      const c = b[i];
      if (c >= 128 || _TOKEN_LUT[c] !== 1) return false;
    }
    return true;
  }
  function isValidHeaderValBytes(b: Uint8Array): boolean {
    const n = _taByteLength(b);
    for (let i = 0; i < n; i++) {
      const c = b[i];
      if (c !== 0x09 && (c < 0x20 || c === 0x7f)) return false;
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
  function isHttpScheme(urlStr: string): boolean {
    let parsed: any;
    try {
      parsed = new _URL(urlStr);
    } catch (_e) {
      return false;
    }
    const proto = _urlProtocolGet(parsed);
    return proto === "http:" || proto === "https:";
  }
  function normalizeUrlNoHash(urlStr: string): string {
    let href: string;
    try {
      href = _urlHrefGet(new _URL(urlStr));
    } catch (_e) {
      href = urlStr;
    }
    const h = _strIndexOf(href, "#");
    return h >= 0 ? _strSlice(href, 0, h) : href;
  }
  function stripQueryAndHash(normUrl: string): string {
    const q = _strIndexOf(normUrl, "?");
    return q >= 0 ? _strSlice(normUrl, 0, q) : normUrl;
  }
  function isNullBodyStatus(status: number): boolean {
    return status === 101 || status === 103 || status === 204 || status === 205 || status === 304;
  }
  function isHttpWs(c: number): boolean {
    return c === 0x09 || c === 0x0a || c === 0x0d || c === 0x20;
  }
  function hasVaryStar(headers: any): boolean {
    let hit = false;
    _hdrForEach(headers, function (val: string, name: string): void {
      if (hit || _strToLowerCase(name) !== "vary") return;
      let i = 0;
      const n = val.length;
      while (i < n) {
        while (i < n && (val[i] === "," || isHttpWs(_strCharCodeAt(val, i)))) i++;
        const start = i;
        while (i < n && val[i] !== ",") i++;
        let end = i;
        while (end > start && isHttpWs(_strCharCodeAt(val, end - 1))) end--;
        if (end - start === 1 && _strCharCodeAt(val, start) === 0x2a) {
          hit = true;
          return;
        }
      }
    });
    return hit;
  }

  // ---- Header/Request/Response wire encoding & decoding ----
  interface EncodedHeader {
    name: Uint8Array;
    value: Uint8Array;
  }
  interface EncodedReq {
    method: Uint8Array;
    url: Uint8Array;
    urlStr: string;
    methodStr: string;
    headers: EncodedHeader[];
    byteLen: number;
  }
  interface EncodedRes {
    status: number;
    statusText: Uint8Array;
    url: Uint8Array;
    headers: EncodedHeader[];
    body: Uint8Array;
    byteLen: number;
  }

  function encodeHeaders(headers: any): { list: EncodedHeader[]; byteLen: number } {
    const list: EncodedHeader[] = [];
    let headBytes = 0;
    _hdrForEach(headers, function (val: string, name: string): void {
      if (list.length >= IPC_CACHE_MAX_HEADERS) {
        throw new _TypeError("Too many headers for cache storage.");
      }
      const nb = utf8Encode(name);
      const vb = utf8Encode(val);
      const nl = _taByteLength(nb);
      const vl = _taByteLength(vb);
      if (nl === 0 || nl > IPC_FETCH_MAX_HEADER_NAME_BYTES || vl > IPC_FETCH_MAX_HEADER_VALUE_BYTES) {
        throw new _TypeError("Header exceeds cache storage limits.");
      }
      if (!isValidTokenBytes(nb) || !isValidHeaderValBytes(vb)) {
        throw new _TypeError("Invalid header for cache storage.");
      }
      const entryLen = 4 + nl + vl;
      if (headBytes + entryLen > IPC_FETCH_MAX_HEAD_BYTES) {
        throw new _TypeError("Headers exceed cache storage size limit.");
      }
      headBytes += entryLen;
      _arrPush(list, { name: nb, value: vb });
    });
    return { list, byteLen: headBytes };
  }

  function writeHeaders(out: Uint8Array, off: number, list: EncodedHeader[]): number {
    let pos = off;
    for (let i = 0; i < list.length; i++) {
      const h = list[i];
      const nl = _taByteLength(h.name);
      const vl = _taByteLength(h.value);
      writeU16(out, pos, nl);
      writeU16(out, pos + 2, vl);
      pos += 4;
      if (nl > 0) { _taSet(_taSubarray(out, pos, pos + nl), h.name); pos += nl; }
      if (vl > 0) { _taSet(_taSubarray(out, pos, pos + vl), h.value); pos += vl; }
    }
    return pos;
  }

  function encodeReq(req: any): EncodedReq {
    const methodStr = _reqMethodGet(req);
    const urlStr = _reqUrlGet(req);
    const method = utf8Encode(methodStr);
    const url = utf8Encode(urlStr);
    const ml = _taByteLength(method);
    const ul = _taByteLength(url);
    if (ml === 0 || ml > IPC_CACHE_MAX_METHOD_BYTES || !isValidTokenBytes(method)) {
      throw new _TypeError("Invalid request method for cache storage.");
    }
    if (ul === 0 || ul > IPC_CACHE_MAX_URL_BYTES || !isValidUrlBytes(url)) {
      throw new _TypeError("Invalid request URL for cache storage.");
    }
    const hdrs = encodeHeaders(_reqHeadersGet(req));
    return { method, url, urlStr, methodStr, headers: hdrs.list, byteLen: 6 + ml + ul + hdrs.byteLen };
  }

  function writeReq(out: Uint8Array, off: number, req: EncodedReq): number {
    const ml = _taByteLength(req.method);
    const ul = _taByteLength(req.url);
    writeU16(out, off, ml);
    writeU16(out, off + 2, ul);
    writeU16(out, off + 4, req.headers.length);
    let pos = off + 6;
    _taSet(_taSubarray(out, pos, pos + ml), req.method); pos += ml;
    _taSet(_taSubarray(out, pos, pos + ul), req.url); pos += ul;
    return writeHeaders(out, pos, req.headers);
  }

  function encodeRes(res: any, body: Uint8Array): EncodedRes {
    const status = _resStatusGet(res);
    if (status < 0 || status > 599) throw new _TypeError("Invalid response status.");
    const statusText = utf8Encode(_resStatusTextGet(res));
    const url = utf8Encode(_resUrlGet(res));
    const stl = _taByteLength(statusText);
    const ul = _taByteLength(url);
    const bl = _taByteLength(body);
    if (stl > IPC_CACHE_MAX_STATUS_TEXT_BYTES || !isValidHeaderValBytes(statusText)) {
      throw new _TypeError("Invalid response statusText.");
    }
    if (ul > IPC_CACHE_MAX_URL_BYTES || (ul > 0 && !isValidUrlBytes(url))) {
      throw new _TypeError("Invalid response URL.");
    }
    if (bl > IPC_CACHE_MAX_BODY_BYTES) {
      throw new _DOMException("Response body exceeds cache quota.", "QuotaExceededError");
    }
    const hdrs = encodeHeaders(_resHeadersGet(res));
    return { status, statusText, url, headers: hdrs.list, body, byteLen: 12 + stl + ul + hdrs.byteLen + bl };
  }

  function writeRes(out: Uint8Array, off: number, res: EncodedRes): number {
    const stl = _taByteLength(res.statusText);
    const ul = _taByteLength(res.url);
    const bl = _taByteLength(res.body);
    writeU16(out, off, res.status);
    writeU16(out, off + 2, stl);
    writeU16(out, off + 4, ul);
    writeU16(out, off + 6, res.headers.length);
    writeU32(out, off + 8, bl);
    let pos = off + 12;
    if (stl > 0) { _taSet(_taSubarray(out, pos, pos + stl), res.statusText); pos += stl; }
    if (ul > 0) { _taSet(_taSubarray(out, pos, pos + ul), res.url); pos += ul; }
    pos = writeHeaders(out, pos, res.headers);
    if (bl > 0) { _taSet(_taSubarray(out, pos, pos + bl), res.body); pos += bl; }
    return pos;
  }

  function buildReqWire(
    op: number,
    flags: number,
    cacheName: string,
    req: EncodedReq | null,
    res: EncodedRes | null
  ): Uint8Array {
    const nameBytes = utf8Encode(cacheName);
    const nl = _taByteLength(nameBytes);
    if (nl > IPC_CACHE_MAX_NAME_BYTES) {
      throw new _TypeError("Cache name exceeds maximum length.");
    }
    let f = flags & 7;
    let total = 12 + nl;
    if (req !== null) { f |= CACHE_REQ_FLAG_HAS_REQ; total += req.byteLen; }
    if (res !== null) { f |= CACHE_REQ_FLAG_HAS_RES; total += res.byteLen; }
    if (total > IPC_MAX_PAYLOAD) {
      throw new _DOMException("Cache entry exceeds payload limit.", "QuotaExceededError");
    }
    const out = new _Uint8Array(total);
    writeU32(out, 0, 0);
    out[4] = op;
    out[5] = 0;
    writeU16(out, 6, f);
    writeU32(out, 8, nl);
    let pos = 12;
    if (nl > 0) { _taSet(_taSubarray(out, pos, pos + nl), nameBytes); pos += nl; }
    if (req !== null) pos = writeReq(out, pos, req);
    if (res !== null) pos = writeRes(out, pos, res);
    return out;
  }

  function decodeHeaders(src: Uint8Array, pos: number, end: number, count: number): { headers: any; pos: number } {
    if (count > IPC_CACHE_MAX_HEADERS) throw new _TypeError("Malformed cache response.");
    const h = new _Headers();
    let headBytes = 0;
    let cur = pos;
    for (let i = 0; i < count; i++) {
      if (end - cur < 4) throw new _TypeError("Malformed cache response.");
      const nl = readU16(src, cur);
      const vl = readU16(src, cur + 2);
      cur += 4;
      if (nl === 0 || nl > IPC_FETCH_MAX_HEADER_NAME_BYTES || vl > IPC_FETCH_MAX_HEADER_VALUE_BYTES) {
        throw new _TypeError("Malformed cache response.");
      }
      const entryLen = 4 + nl + vl;
      if (headBytes + entryLen > IPC_FETCH_MAX_HEAD_BYTES) {
        throw new _TypeError("Malformed cache response.");
      }
      headBytes += entryLen;
      if (end - cur < nl + vl) throw new _TypeError("Malformed cache response.");
      const nb = _taSubarray(src, cur, cur + nl); cur += nl;
      const vb = _taSubarray(src, cur, cur + vl); cur += vl;
      if (!isValidTokenBytes(nb) || !isValidHeaderValBytes(vb)) {
        throw new _TypeError("Malformed cache response.");
      }
      const name = utf8Decode(nb);
      const val = utf8Decode(vb);
      try {
        _hdrAppend(h, name, val);
      } catch (_e) {
        // Skip headers rejected by the Headers guard when rehydrating.
      }
    }
    return { headers: h, pos: cur };
  }

  function decodeRequest(src: Uint8Array, pos: number, end: number): { req: any; method: string; url: string; pos: number } {
    if (end - pos < 6) throw new _TypeError("Malformed cache response.");
    const ml = readU16(src, pos);
    const ul = readU16(src, pos + 2);
    const hc = readU16(src, pos + 4);
    let cur = pos + 6;
    if (ml === 0 || ul === 0 || ml > IPC_CACHE_MAX_METHOD_BYTES || ul > IPC_CACHE_MAX_URL_BYTES) {
      throw new _TypeError("Malformed cache response.");
    }
    if (end - cur < ml + ul) throw new _TypeError("Malformed cache response.");
    const mb = _taSubarray(src, cur, cur + ml); cur += ml;
    const ub = _taSubarray(src, cur, cur + ul); cur += ul;
    if (!isValidTokenBytes(mb) || !isValidUrlBytes(ub)) {
      throw new _TypeError("Malformed cache response.");
    }
    const method = utf8Decode(mb);
    const url = utf8Decode(ub);
    const decH = decodeHeaders(src, cur, end, hc);
    cur = decH.pos;
    const init: any = _objectCreate(null);
    init.method = method;
    init.headers = decH.headers;
    return { req: new _Request(url, init), method, url, pos: cur };
  }

  function decodeResponse(src: Uint8Array, pos: number, end: number): { res: any; pos: number } {
    if (end - pos < 12) throw new _TypeError("Malformed cache response.");
    const status = readU16(src, pos);
    const stl = readU16(src, pos + 2);
    const ul = readU16(src, pos + 4);
    const hc = readU16(src, pos + 6);
    const bl = readU32(src, pos + 8);
    let cur = pos + 12;
    if (status > 599 || stl > IPC_CACHE_MAX_STATUS_TEXT_BYTES || ul > IPC_CACHE_MAX_URL_BYTES || bl > IPC_CACHE_MAX_BODY_BYTES) {
      throw new _TypeError("Malformed cache response.");
    }
    if (end - cur < stl + ul) throw new _TypeError("Malformed cache response.");
    const stb = _taSubarray(src, cur, cur + stl); cur += stl;
    const ub = _taSubarray(src, cur, cur + ul); cur += ul;
    if (!isValidHeaderValBytes(stb) || (ul > 0 && !isValidUrlBytes(ub))) {
      throw new _TypeError("Malformed cache response.");
    }
    const statusText = utf8Decode(stb);
    // Response URL is validated/skipped; Response constructor initializes url to "".
    const decH = decodeHeaders(src, cur, end, hc);
    cur = decH.pos;
    if (end - cur < bl) throw new _TypeError("Malformed cache response.");
    const body = bl > 0 ? sliceCopy(src, cur, cur + bl) : null;
    cur += bl;
    const init: any = _objectCreate(null);
    init.status = status >= 200 ? status : 200;
    init.statusText = statusText;
    init.headers = decH.headers;
    const bodyArg = isNullBodyStatus(init.status) ? null : body;
    return { res: new _Response(bodyArg, init), pos: cur };
  }

  interface DecodedCacheRes {
    reqId: number;
    op: number;
    status: number;
    boolVal: boolean;
    bucketIndex: number;
    cacheNames: string[];
    requests: { req: any; method: string; url: string }[];
    responses: any[];
  }

  function decodeCacheRes(buf: Uint8Array): DecodedCacheRes {
    const end = _taByteLength(buf);
    if (end < 24 || end > IPC_MAX_PAYLOAD) throw new _TypeError("Malformed cache response.");
    const reqId = readU32(buf, 0);
    const op = buf[4];
    const flags = readU16(buf, 6);
    const status = readI32(buf, 8);
    const bucketIndex = readI32(buf, 12);
    const nameCount = readU16(buf, 16);
    const reqCount = readU16(buf, 18);
    const resCount = readU32(buf, 20);
    if (reqId === 0 || op < 1 || op > 9 || buf[5] !== 0 || (flags & 0xfffc) !== 0) {
      throw new _TypeError("Malformed cache response.");
    }
    if (nameCount > IPC_CACHE_MAX_ITEMS || reqCount > IPC_CACHE_MAX_ITEMS || resCount > IPC_CACHE_MAX_ITEMS) {
      throw new _TypeError("Malformed cache response.");
    }
    let pos = 24;
    const cacheNames: string[] = [];
    for (let i = 0; i < nameCount; i++) {
      if (end - pos < 4) throw new _TypeError("Malformed cache response.");
      const nl = readU32(buf, pos); pos += 4;
      if (nl > IPC_CACHE_MAX_NAME_BYTES || end - pos < nl) throw new _TypeError("Malformed cache response.");
      _arrPush(cacheNames, utf8Decode(_taSubarray(buf, pos, pos + nl)));
      pos += nl;
    }
    const requests: { req: any; method: string; url: string }[] = [];
    for (let i = 0; i < reqCount; i++) {
      const dr = decodeRequest(buf, pos, end);
      _arrPush(requests, { req: dr.req, method: dr.method, url: dr.url });
      pos = dr.pos;
    }
    const responses: any[] = [];
    for (let i = 0; i < resCount; i++) {
      const ds = decodeResponse(buf, pos, end);
      _arrPush(responses, ds.res);
      pos = ds.pos;
    }
    if (pos !== end) throw new _TypeError("Malformed cache response.");
    const out: any = _objectCreate(null);
    out.reqId = reqId;
    out.op = op;
    out.status = status;
    out.boolVal = (flags & CACHE_RES_FLAG_BOOL) !== 0;
    out.bucketIndex = bucketIndex;
    out.cacheNames = cacheNames;
    out.requests = requests;
    out.responses = responses;
    return out;
  }

  // ---- Pending request table & delivery ----
  interface PendingEntry {
    op: number;
    resolve: (v: any) => void;
    reject: (e: any) => void;
  }
  const _pending = new _Map();

  function statusToError(status: number): any {
    if (status === IPC_CACHE_STATUS_QUOTA) {
      return new _DOMException("Quota exceeded.", "QuotaExceededError");
    }
    if (status === IPC_CACHE_STATUS_INVALID) {
      return new _TypeError("Invalid cache operation.");
    }
    return new _TypeError("Cache operation failed.");
  }

  function onCacheDeliver(
    reqId: number,
    op: number,
    status: number,
    flags: number,
    bucketIndex: number,
    payload: Uint8Array | null
  ): void {
    const entry: PendingEntry | undefined = _mapGet(_pending, reqId);
    if (!entry) return;
    _mapDelete(_pending, reqId);
    const finish = function (): void {
      if (op !== entry.op) {
        entry.reject(new _TypeError("Malformed cache response."));
        return;
      }
      if (status !== IPC_CACHE_STATUS_OK) {
        if (entry.op === CACHE_OP_MATCH && status === IPC_CACHE_STATUS_NOT_FOUND) {
          entry.resolve(null);
          return;
        }
        entry.reject(statusToError(status));
        return;
      }
      if (payload === null) {
        entry.reject(new _TypeError("Malformed cache response."));
        return;
      }
      let decoded: DecodedCacheRes;
      try {
        decoded = decodeCacheRes(payload);
      } catch (e) {
        entry.reject(e);
        return;
      }
      if (decoded.reqId !== reqId || decoded.op !== entry.op || decoded.status !== IPC_CACHE_STATUS_OK) {
        entry.reject(new _TypeError("Malformed cache response."));
        return;
      }
      void flags;
      void bucketIndex;
      entry.resolve(decoded);
    };
    if (typeof _opsQueueTask === "function") {
      try {
        _opsQueueTask(finish);
      } catch (e) {
        entry.reject(e);
      }
    } else {
      finish();
    }
  }

  if (typeof _opsSetCacheDeliver === "function") {
    _opsSetCacheDeliver(onCacheDeliver);
  }

  function sendCacheOp(op: number, wire: Uint8Array): any {
    if (typeof _opsCacheOp !== "function") {
      return pReject(new _TypeError("Cache storage is unavailable."));
    }
    return new _Promise(function (resolve: any, reject: any): void {
      const reqId = _opsCacheOp(op, wire) >>> 0;
      if (reqId === 0) {
        reject(new _TypeError("Cache operation could not be queued."));
        return;
      }
      _mapSet(_pending, reqId, { op, resolve, reject });
    });
  }

  // ---- Input normalization & validation ----
  function isRequestObj(v: any): boolean {
    if (v === null || (typeof v !== "object" && typeof v !== "function")) return false;
    try {
      _reqUrlGet(v);
      return true;
    } catch (_e) {
      return false;
    }
  }
  function isResponseObj(v: any): boolean {
    if (v === null || (typeof v !== "object" && typeof v !== "function")) return false;
    try {
      _resStatusGet(v);
      return true;
    } catch (_e) {
      return false;
    }
  }
  function toRequest(input: any): any {
    return isRequestObj(input) ? input : new _Request(input);
  }
  function parseQueryOptions(options: any): {
    cacheName: string | undefined;
    ignoreSearch: boolean;
    ignoreMethod: boolean;
    ignoreVary: boolean;
    flags: number;
  } {
    if (options === undefined || options === null) {
      return { cacheName: undefined, ignoreSearch: false, ignoreMethod: false, ignoreVary: false, flags: 0 };
    }
    if (typeof options !== "object" && typeof options !== "function") {
      throw new _TypeError("CacheQueryOptions must be an object.");
    }
    const cacheName = options.cacheName === undefined ? undefined : _toWebIDLString(options.cacheName);
    const ignoreSearch = _toWebIDLBoolean(options.ignoreSearch);
    const ignoreMethod = _toWebIDLBoolean(options.ignoreMethod);
    const ignoreVary = _toWebIDLBoolean(options.ignoreVary);
    let flags = 0;
    if (ignoreSearch) flags |= CACHE_MATCH_FLAG_IGNORE_SEARCH;
    if (ignoreMethod) flags |= CACHE_MATCH_FLAG_IGNORE_METHOD;
    if (ignoreVary) flags |= CACHE_MATCH_FLAG_IGNORE_VARY;
    return { cacheName, ignoreSearch, ignoreMethod, ignoreVary, flags };
  }
  function readResponseBodyForPut(res: any): any {
    const resStatus = _resStatusGet(res);
    if (resStatus === 206) {
      return pReject(new _TypeError("Partial response (status 206) is unsupported."));
    }
    if (hasVaryStar(_resHeadersGet(res))) {
      return pReject(new _TypeError("Vary response header must not contain '*'."));
    }
    if (_resBodyUsedGet(res)) {
      return pReject(new _TypeError("Response body is already used."));
    }
    const body = _resBodyGet(res);
    if (body === null) {
      return pResolve(new _Uint8Array(0));
    }
    if (_isReadableStreamDisturbed(body) || _isReadableStreamLocked(body)) {
      return pReject(new _TypeError("Response body is disturbed or locked."));
    }
    if (_resTypeGet(res) === "opaque") {
      return pResolve(new _Uint8Array(0));
    }
    return _promiseThen(_resBytes(res), function (b: Uint8Array): Uint8Array {
      if (_taByteLength(b) > IPC_CACHE_MAX_BODY_BYTES) {
        throw new _DOMException("Response body exceeds cache quota.", "QuotaExceededError");
      }
      return b;
    });
  }
  function validatePutRequest(req: any): void {
    const url = _reqUrlGet(req);
    if (!isHttpScheme(url)) {
      throw new _TypeError("Request scheme '" + url + "' is unsupported.");
    }
    if (_reqMethodGet(req) !== "GET") {
      throw new _TypeError("Request method '" + _reqMethodGet(req) + "' is unsupported.");
    }
  }

  // ---- Brand storage ----
  const _cacheState = new _WeakMap();
  const _storageBrand = new _WeakSet();
  const _cacheToken = _objectCreate(null);
  const _storageToken = _objectCreate(null);

  function matchInCache(cacheName: string, reqEnc: EncodedReq, flags: number): any {
    let wire: Uint8Array;
    try {
      wire = buildReqWire(CACHE_OP_MATCH, flags, cacheName, reqEnc, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_MATCH, wire), function (res: DecodedCacheRes | null): any {
      if (res === null || res.responses.length === 0) return undefined;
      return res.responses[0];
    });
  }

  function matchAllInCache(cacheName: string, reqEnc: EncodedReq, flags: number): any {
    let wire: Uint8Array;
    try {
      wire = buildReqWire(CACHE_OP_MATCH_ALL, flags, cacheName, reqEnc, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_MATCH_ALL, wire), function (res: DecodedCacheRes): any[] {
      return res.responses;
    });
  }

  function putOne(cacheName: string, reqEnc: EncodedReq, resEnc: EncodedRes): any {
    let wire: Uint8Array;
    try {
      wire = buildReqWire(CACHE_OP_PUT, 0, cacheName, reqEnc, resEnc);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_PUT, wire), function (): void {});
  }

  function safeAbort(ctrl: any): void {
    try {
      _abortCtrlAbort(ctrl);
    } catch (_e) {
      // Ignore abort errors on cleanup.
    }
  }

  function fetchAllRequests(reqs: any[], ctrl: any): any {
    const signal = _abortCtrlSignalGet(ctrl);
    return new _Promise(function (resolve: any, reject: any): void {
      const results: any = _objectCreate(null);
      const count = reqs.length;
      let remaining = count;
      let failed = false;
      for (let i = 0; i < count; i++) {
        const idx = i;
        let p: any;
        try {
          const init: any = _objectCreate(null);
          init.signal = signal;
          p = _fetch(reqs[idx], init);
        } catch (e) {
          if (!failed) { failed = true; safeAbort(ctrl); reject(e); }
          return;
        }
        _promiseThen(
          p,
          function (res: any): void {
            if (failed) return;
            results[idx] = res;
            remaining--;
            if (remaining === 0) resolve(results);
          },
          function (err: any): void {
            if (failed) return;
            failed = true;
            safeAbort(ctrl);
            reject(err);
          }
        );
      }
    });
  }

  function readAllBodies(responses: any, count: number, ctrl: any): any {
    return new _Promise(function (resolve: any, reject: any): void {
      const bodies: any = _objectCreate(null);
      let remaining = count;
      let failed = false;
      for (let i = 0; i < count; i++) {
        const idx = i;
        _promiseThen(
          readResponseBodyForPut(responses[idx]),
          function (b: Uint8Array): void {
            if (failed) return;
            bodies[idx] = b;
            remaining--;
            if (remaining === 0) resolve(bodies);
          },
          function (err: any): void {
            if (failed) return;
            failed = true;
            safeAbort(ctrl);
            reject(err);
          }
        );
      }
    });
  }

  function rollbackPuts(cacheName: string, reqEncs: EncodedReq[], count: number): any {
    let chain: any = pResolve(undefined);
    for (let j = 0; j < count; j++) {
      let delWire: Uint8Array;
      try {
        delWire = buildReqWire(CACHE_OP_DELETE_ENTRY, 0, cacheName, reqEncs[j], null);
      } catch (_e) {
        continue;
      }
      const w = delWire;
      chain = _promiseThen(chain, function (): any {
        return _promiseThen(
          sendCacheOp(CACHE_OP_DELETE_ENTRY, w),
          function (): void {},
          function (): void {}
        );
      });
    }
    return chain;
  }

  function cacheAddAll(cacheName: string, rawList: any[]): any {
    if (rawList.length === 0) return pResolve(undefined);
    const reqs: any[] = [];
    const reqEncs: EncodedReq[] = [];
    const seen = new _Map();
    try {
      for (let i = 0; i < rawList.length; i++) {
        const req = toRequest(rawList[i]);
        validatePutRequest(req);
        const enc = encodeReq(req);
        const key = enc.methodStr + "\0" + normalizeUrlNoHash(enc.urlStr);
        if (_mapGet(seen, key) !== undefined) {
          return pReject(new _DOMException("Duplicate request in cache.addAll().", "InvalidStateError"));
        }
        _mapSet(seen, key, true);
        _arrPush(reqs, req);
        _arrPush(reqEncs, enc);
      }
    } catch (e) {
      return pReject(e);
    }

    const ctrl = new _AbortController();
    const count = reqs.length;
    return _promiseThen(fetchAllRequests(reqs, ctrl), function (responses: any): any {
      for (let i = 0; i < count; i++) {
        const res = responses[i];
        if (!isResponseObj(res)) {
          safeAbort(ctrl);
          return pReject(new _TypeError("Fetch returned an invalid Response."));
        }
        if (!_resOkGet(res)) {
          safeAbort(ctrl);
          return pReject(new _TypeError("Request failed with status " + _resStatusGet(res) + "."));
        }
        if (_resStatusGet(res) === 206) {
          safeAbort(ctrl);
          return pReject(new _TypeError("Partial response (status 206) is unsupported."));
        }
        if (hasVaryStar(_resHeadersGet(res))) {
          safeAbort(ctrl);
          return pReject(new _TypeError("Vary response header must not contain '*'."));
        }
      }
      return _promiseThen(readAllBodies(responses, count, ctrl), function (bodies: any): any {
        const resEncs: EncodedRes[] = [];
        try {
          for (let i = 0; i < count; i++) {
            _arrPush(resEncs, encodeRes(responses[i], bodies[i]));
          }
        } catch (e) {
          safeAbort(ctrl);
          return pReject(e);
        }
        // Pre-validate all wire payloads before committing any entry.
        const wires: Uint8Array[] = [];
        try {
          for (let i = 0; i < count; i++) {
            _arrPush(wires, buildReqWire(CACHE_OP_PUT, 0, cacheName, reqEncs[i], resEncs[i]));
          }
        } catch (e) {
          safeAbort(ctrl);
          return pReject(e);
        }
        const commitStep = function (idx: number): any {
          if (idx >= count) return undefined;
          return _promiseThen(
            sendCacheOp(CACHE_OP_PUT, wires[idx]),
            function (): any {
              return commitStep(idx + 1);
            },
            function (err: any): any {
              return _promiseThen(rollbackPuts(cacheName, reqEncs, idx), function (): any {
                return pReject(err);
              });
            }
          );
        };
        return commitStep(0);
      });
    });
  }

  // ---- Cache interface ----
  function Cache(this: any): void {
    if (arguments.length === 2 && arguments[0] === _cacheToken) {
      _wmSet(_cacheState, this, { name: arguments[1] });
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(Cache, "Cache", _ObjectProto);
  _defineProperty(Cache, "length", { value: 0, writable: false, enumerable: false, configurable: true });

  _defineWebMethod(Cache.prototype, "match", function (this: any, request: any, options?: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'match' on 'Cache': 1 argument required."));
    }
    let reqEnc: EncodedReq;
    let opts: any;
    try {
      const req = toRequest(request);
      opts = parseQueryOptions(options);
      if (!isHttpScheme(_reqUrlGet(req)) || (_reqMethodGet(req) !== "GET" && !opts.ignoreMethod)) {
        return pResolve(undefined);
      }
      reqEnc = encodeReq(req);
    } catch (e) {
      return pReject(e);
    }
    return matchInCache(st.name, reqEnc, opts.flags);
  }, 1);

  _defineWebMethod(Cache.prototype, "matchAll", function (this: any, request?: any, options?: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    let opts: any;
    try {
      opts = parseQueryOptions(options);
    } catch (e) {
      return pReject(e);
    }
    if (request === undefined) {
      let wire: Uint8Array;
      try {
        wire = buildReqWire(CACHE_OP_KEYS_ENTRY, 0, st.name, null, null);
      } catch (e) {
        return pReject(e);
      }
      return _promiseThen(sendCacheOp(CACHE_OP_KEYS_ENTRY, wire), function (res: DecodedCacheRes): any {
        const seen = new _Map();
        const unique: any[] = [];
        for (let i = 0; i < res.requests.length; i++) {
          const item = res.requests[i];
          const key = item.method + "\0" + normalizeUrlNoHash(item.url);
          if (_mapGet(seen, key) === undefined) {
            _mapSet(seen, key, true);
            _arrPush(unique, item.req);
          }
        }
        const allRes: any[] = [];
        let chain: any = pResolve(undefined);
        for (let i = 0; i < unique.length; i++) {
          let enc: EncodedReq;
          try {
            enc = encodeReq(unique[i]);
          } catch (e) {
            return pReject(e);
          }
          chain = _promiseThen(chain, function (): any {
            return _promiseThen(
              matchAllInCache(st.name, enc, CACHE_MATCH_FLAG_IGNORE_VARY),
              function (hits: any[]): void {
                for (let j = 0; j < hits.length; j++) _arrPush(allRes, hits[j]);
              }
            );
          });
        }
        return _promiseThen(chain, function (): any[] {
          return allRes;
        });
      });
    }
    let reqEnc: EncodedReq;
    try {
      const req = toRequest(request);
      if (!isHttpScheme(_reqUrlGet(req)) || (_reqMethodGet(req) !== "GET" && !opts.ignoreMethod)) {
        return pResolve([]);
      }
      reqEnc = encodeReq(req);
    } catch (e) {
      return pReject(e);
    }
    return matchAllInCache(st.name, reqEnc, opts.flags);
  }, 0);

  _defineWebMethod(Cache.prototype, "add", function (this: any, request: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'add' on 'Cache': 1 argument required."));
    }
    return cacheAddAll(st.name, [request]);
  }, 1);

  _defineWebMethod(Cache.prototype, "addAll", function (this: any, requests: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'addAll' on 'Cache': 1 argument required."));
    }
    let list: any[];
    try {
      list = _toWebIDLSequence(requests);
    } catch (e) {
      return pReject(e);
    }
    return cacheAddAll(st.name, list);
  }, 1);

  _defineWebMethod(Cache.prototype, "put", function (this: any, request: any, response: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 2) {
      return pReject(new _TypeError("Failed to execute 'put' on 'Cache': 2 arguments required."));
    }
    let reqEnc: EncodedReq;
    try {
      const req = toRequest(request);
      validatePutRequest(req);
      if (!isResponseObj(response)) {
        return pReject(new _TypeError("Failed to execute 'put' on 'Cache': parameter 2 is not of type 'Response'."));
      }
      reqEnc = encodeReq(req);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(readResponseBodyForPut(response), function (body: Uint8Array): any {
      let resEnc: EncodedRes;
      try {
        resEnc = encodeRes(response, body);
      } catch (e) {
        return pReject(e);
      }
      return putOne(st.name, reqEnc, resEnc);
    });
  }, 2);

  _defineWebMethod(Cache.prototype, "delete", function (this: any, request: any, options?: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'delete' on 'Cache': 1 argument required."));
    }
    let wire: Uint8Array;
    try {
      const req = toRequest(request);
      const opts = parseQueryOptions(options);
      if (!isHttpScheme(_reqUrlGet(req)) || (_reqMethodGet(req) !== "GET" && !opts.ignoreMethod)) {
        return pResolve(false);
      }
      wire = buildReqWire(CACHE_OP_DELETE_ENTRY, opts.flags, st.name, encodeReq(req), null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_DELETE_ENTRY, wire), function (res: DecodedCacheRes): boolean {
      return res.boolVal;
    });
  }, 1);

  _defineWebMethod(Cache.prototype, "keys", function (this: any, request?: any, options?: any): any {
    const st = _wmGet(_cacheState, this);
    if (!st) return pReject(new _TypeError("Illegal invocation"));
    let opts: any;
    let queryReq: any = null;
    let queryEnc: EncodedReq | null = null;
    try {
      opts = parseQueryOptions(options);
      if (request !== undefined) {
        queryReq = toRequest(request);
        if (!isHttpScheme(_reqUrlGet(queryReq)) || (_reqMethodGet(queryReq) !== "GET" && !opts.ignoreMethod)) {
          return pResolve([]);
        }
        queryEnc = encodeReq(queryReq);
      }
    } catch (e) {
      return pReject(e);
    }
    let wire: Uint8Array;
    try {
      wire = buildReqWire(CACHE_OP_KEYS_ENTRY, 0, st.name, null, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_KEYS_ENTRY, wire), function (res: DecodedCacheRes): any {
      if (queryEnc === null) {
        const all: any[] = [];
        for (let i = 0; i < res.requests.length; i++) _arrPush(all, res.requests[i].req);
        return all;
      }
      const qNorm = normalizeUrlNoHash(queryEnc.urlStr);
      const qTarget = opts.ignoreSearch ? stripQueryAndHash(qNorm) : qNorm;
      const candidates: any[] = [];
      for (let i = 0; i < res.requests.length; i++) {
        const item = res.requests[i];
        if (!opts.ignoreMethod && item.method !== queryEnc.methodStr) continue;
        const eNorm = normalizeUrlNoHash(item.url);
        const eTarget = opts.ignoreSearch ? stripQueryAndHash(eNorm) : eNorm;
        if (eTarget === qTarget) _arrPush(candidates, item.req);
      }
      if (opts.ignoreVary || candidates.length === 0) return candidates;
      // Note: OP_CACHE_RES for KEYS_ENTRY omits response Vary headers, so exact
      // per-entry filtering is only possible when 0 or all candidates match.
      // Stage 5 should return paired Vary metadata (or server-filtered keys).
      return _promiseThen(matchAllInCache(st.name, queryEnc, opts.flags), function (hits: any[]): any[] {
        if (hits.length === 0) return [];
        if (hits.length === candidates.length) return candidates;
        return candidates;
      });
    });
  }, 0);

  // ---- CacheStorage interface ----
  function CacheStorage(this: any): void {
    if (arguments.length === 1 && arguments[0] === _storageToken) {
      _wsAdd(_storageBrand, this);
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(CacheStorage, "CacheStorage", _ObjectProto);
  _defineProperty(CacheStorage, "length", { value: 0, writable: false, enumerable: false, configurable: true });

  _defineWebMethod(CacheStorage.prototype, "open", function (this: any, cacheName: any): any {
    if (!_wsHas(_storageBrand, this)) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'open' on 'CacheStorage': 1 argument required."));
    }
    let name: string;
    let wire: Uint8Array;
    try {
      name = _toWebIDLString(cacheName);
      wire = buildReqWire(CACHE_OP_OPEN, 0, name, null, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_OPEN, wire), function (): any {
      return new (Cache as any)(_cacheToken, name);
    });
  }, 1);

  _defineWebMethod(CacheStorage.prototype, "has", function (this: any, cacheName: any): any {
    if (!_wsHas(_storageBrand, this)) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'has' on 'CacheStorage': 1 argument required."));
    }
    let wire: Uint8Array;
    try {
      const name = _toWebIDLString(cacheName);
      wire = buildReqWire(CACHE_OP_HAS, 0, name, null, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_HAS, wire), function (res: DecodedCacheRes): boolean {
      return res.boolVal;
    });
  }, 1);

  _defineWebMethod(CacheStorage.prototype, "delete", function (this: any, cacheName: any): any {
    if (!_wsHas(_storageBrand, this)) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'delete' on 'CacheStorage': 1 argument required."));
    }
    let wire: Uint8Array;
    try {
      const name = _toWebIDLString(cacheName);
      wire = buildReqWire(CACHE_OP_DELETE_CACHE, 0, name, null, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_DELETE_CACHE, wire), function (res: DecodedCacheRes): boolean {
      return res.boolVal;
    });
  }, 1);

  _defineWebMethod(CacheStorage.prototype, "keys", function (this: any): any {
    if (!_wsHas(_storageBrand, this)) return pReject(new _TypeError("Illegal invocation"));
    let wire: Uint8Array;
    try {
      wire = buildReqWire(CACHE_OP_KEYS_CACHE, 0, "", null, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_KEYS_CACHE, wire), function (res: DecodedCacheRes): string[] {
      return res.cacheNames;
    });
  }, 0);

  _defineWebMethod(CacheStorage.prototype, "match", function (this: any, request: any, options?: any): any {
    if (!_wsHas(_storageBrand, this)) return pReject(new _TypeError("Illegal invocation"));
    if (arguments.length < 1) {
      return pReject(new _TypeError("Failed to execute 'match' on 'CacheStorage': 1 argument required."));
    }
    let reqEnc: EncodedReq;
    let opts: any;
    try {
      const req = toRequest(request);
      opts = parseQueryOptions(options);
      if (!isHttpScheme(_reqUrlGet(req)) || (_reqMethodGet(req) !== "GET" && !opts.ignoreMethod)) {
        return pResolve(undefined);
      }
      reqEnc = encodeReq(req);
    } catch (e) {
      return pReject(e);
    }
    if (opts.cacheName !== undefined) {
      return matchInCache(opts.cacheName, reqEnc, opts.flags);
    }
    let wire: Uint8Array;
    try {
      wire = buildReqWire(CACHE_OP_KEYS_CACHE, 0, "", null, null);
    } catch (e) {
      return pReject(e);
    }
    return _promiseThen(sendCacheOp(CACHE_OP_KEYS_CACHE, wire), function (res: DecodedCacheRes): any {
      const names = res.cacheNames;
      const step = function (idx: number): any {
        if (idx >= names.length) return undefined;
        return _promiseThen(matchInCache(names[idx], reqEnc, opts.flags), function (hit: any): any {
          return hit !== undefined ? hit : step(idx + 1);
        });
      };
      return step(0);
    });
  }, 1);

  _registerNonSerializable(function (v: any): boolean {
    return _wsHas(_storageBrand, v) || _wmGet(_cacheState, v) !== undefined;
  });

  const _cachesSingleton = new (CacheStorage as any)(_storageToken);

  _defineProperty(_g, "Cache", { value: Cache, writable: true, enumerable: false, configurable: true });
  _defineProperty(_g, "CacheStorage", { value: CacheStorage, writable: true, enumerable: false, configurable: true });
  _defineWorkerGlobalGetter("caches", function (): any {
    return _cachesSingleton;
  });

  void _safeCall;
  void _taSubarray;
});
