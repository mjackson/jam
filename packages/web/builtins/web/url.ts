// WHATWG URL Standard (`URL` and `URLSearchParams`).
// Backed by pure-Blood `@c_fn` primitives in `packages/web/src/web_url.blood`
// exposed via `ops` and shared primordials captured in `webidl.ts` (`ops._`).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _Uint8Array = W.Uint8Array;
  const _taSet: any = W.taSet;
  const _taSubarray: any = W.taSubarray;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _objectCreate = W.objectCreate;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _reflectOwnKeys = W.reflectOwnKeys;
  const _safeCall = W.call;
  const _symIterator = W.Symbol.iterator;
  const _strCharCodeAt = W.strCharCodeAt;
  const _taLength = W.taLength;
  const _arrPush = W.arrPush;

  const _arrSet = W.arrSet;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebAccessor = W.defineWebAccessor;
  const _defineWebMethod = W.defineWebMethod;
  const _toUSVString = W.toUSVString;
  const _createWebIteratorPrototype = W.createWebIteratorPrototype;
  const _readU32Le = W.readU32Le;

  const _opsUrlParse = ops.urlParse;
  const _opsUrlCanParse = ops.urlCanParse;
  const _opsUrlSet = ops.urlSet;
  const _opsUrlspParse = ops.urlspParse;
  const _opsUrlspSerialize = ops.urlspSerialize;
  const _opsUrlspSort = ops.urlspSort;
  const _opsUtf8DecodeSlice = ops.utf8DecodeSlice;

  const FIELD_HREF = 0;
  const FIELD_PROTOCOL = 1;
  const FIELD_USERNAME = 2;
  const FIELD_PASSWORD = 3;
  const FIELD_HOST = 4;
  const FIELD_HOSTNAME = 5;
  const FIELD_PORT = 6;
  const FIELD_PATHNAME = 7;
  const FIELD_SEARCH = 8;
  const FIELD_HASH = 9;

  function writeU32Le(out: Uint8Array, off: number, val: number): void {
    out[off] = val & 0xff;
    out[off + 1] = (val >>> 8) & 0xff;
    out[off + 2] = (val >>> 16) & 0xff;
    out[off + 3] = (val >>> 24) & 0xff;
  }

  function encodeUsvUtf8(s: string): Uint8Array {
    const n = s.length;
    const tmp = new _Uint8Array(n * 3);
    let o = 0;
    for (let i = 0; i < n; i++) {
      const cu = _strCharCodeAt(s, i);
      if (cu < 0x80) {
        tmp[o++] = cu;
      } else if (cu < 0x800) {
        tmp[o++] = 0xc0 | (cu >> 6);
        tmp[o++] = 0x80 | (cu & 0x3f);
      } else if (cu >= 0xd800 && cu <= 0xdbff && i + 1 < n) {
        const next = _strCharCodeAt(s, i + 1);
        if (next >= 0xdc00 && next <= 0xdfff) {
          i++;
          const cp = 0x10000 + ((cu - 0xd800) << 10) + (next - 0xdc00);
          tmp[o++] = 0xf0 | (cp >> 18);
          tmp[o++] = 0x80 | ((cp >> 12) & 0x3f);
          tmp[o++] = 0x80 | ((cp >> 6) & 0x3f);
          tmp[o++] = 0x80 | (cp & 0x3f);
        } else {
          tmp[o++] = 0xef;
          tmp[o++] = 0xbf;
          tmp[o++] = 0xbd;
        }
      } else if (cu >= 0xd800 && cu <= 0xdfff) {
        tmp[o++] = 0xef;
        tmp[o++] = 0xbf;
        tmp[o++] = 0xbd;
      } else {
        tmp[o++] = 0xe0 | (cu >> 12);
        tmp[o++] = 0x80 | ((cu >> 6) & 0x3f);
        tmp[o++] = 0x80 | (cu & 0x3f);
      }
    }
    return _taSubarray(tmp, 0, o);
  }

  function decodeUrlParts(packed: Uint8Array): string[] {
    const out: string[] = [];
    const plen = _taLength(packed);
    let off = 0;
    for (let i = 0; i < 11; i++) {
      if (off + 4 > plen) {
        _arrSet(out, i, "");
        continue;
      }
      const flen = _readU32Le(packed, off);
      off += 4;
      if (off + flen > plen) {
        _arrSet(out, i, "");
        break;
      }
      _arrSet(out, i, _opsUtf8DecodeSlice(packed, off, off + flen));
      off += flen;
    }
    return out;
  }

  function decodePairs(packed: Uint8Array): any[] {
    const pairs: any[] = [];
    const plen = _taLength(packed);
    if (plen < 4) return pairs;
    const count = _readU32Le(packed, 0);
    let off = 4;
    let outIdx = 0;
    for (let i = 0; i < count; i++) {
      if (off + 4 > plen) break;
      const klen = _readU32Le(packed, off);
      off += 4;
      if (off + klen > plen) break;
      const k = _opsUtf8DecodeSlice(packed, off, off + klen);
      off += klen;
      if (off + 4 > plen) break;
      const vlen = _readU32Le(packed, off);
      off += 4;
      if (off + vlen > plen) break;
      const v = _opsUtf8DecodeSlice(packed, off, off + vlen);
      off += vlen;
      _arrSet(pairs, outIdx++, [k, v]);
    }
    return pairs;
  }

  function packPairs(pairs: any[]): Uint8Array {
    const count = pairs.length;
    const encKeys: any[] = [];
    const encVals: any[] = [];
    let total = 4;
    for (let i = 0; i < count; i++) {
      const kb = encodeUsvUtf8(pairs[i][0]);
      const vb = encodeUsvUtf8(pairs[i][1]);
      _arrSet(encKeys, i, kb);
      _arrSet(encVals, i, vb);
      total += 8 + kb.length + vb.length;
    }
    const out = new _Uint8Array(total);
    writeU32Le(out, 0, count);
    let off = 4;
    for (let i = 0; i < count; i++) {
      const kb = encKeys[i];
      const vb = encVals[i];
      writeU32Le(out, off, kb.length);
      off += 4;
      _taSet(out, kb, off);
      off += kb.length;
      writeU32Le(out, off, vb.length);
      off += 4;
      _taSet(out, vb, off);
      off += vb.length;
    }
    return out;
  }

  function replacePairsInPlace(target: any[], next: any[]): void {
    const n = next.length;
    target.length = 0;
    for (let i = 0; i < n; i++) {
      _arrSet(target, i, next[i]);
    }
  }

  // ---- URLSearchParams ----
  const _uspToken = _objectCreate(null);
  const _uspState = new _WeakMap();
  const _uspIterState = new _WeakMap();

  const _uspIterProto = _createWebIteratorPrototype(
    "URLSearchParams Iterator",
    function (this: any): { value: any; done: boolean } {
      const it = _wmGet(_uspIterState, this);
      if (it === undefined) throw new _TypeError("Illegal invocation");
      const pairs = it.st.pairs;
      if (it.index >= pairs.length) {
        return { value: undefined, done: true };
      }
      const pair = pairs[it.index++];
      const kind = it.kind;
      const val = kind === 0 ? pair[0] : kind === 1 ? pair[1] : [pair[0], pair[1]];
      return { value: val, done: false };
    }
  );

  function createUspIterator(st: any, kind: number): any {
    const iter = _objectCreate(_uspIterProto);
    _wmSet(_uspIterState, iter, { st, index: 0, kind });
    return iter;
  }

  function updateCoupledUrl(st: any): void {
    const urlSt = st.urlState;
    if (urlSt === null) return;
    const ser = _opsUrlspSerialize(packPairs(st.pairs));
    if (ser === null) return;
    const packed = _opsUrlSet(FIELD_SEARCH, urlSt.parts[0], ser);
    if (packed !== null) {
      urlSt.parts = decodeUrlParts(packed);
    }
  }

  function parseUspInit(init: any): any[] {
    const pairs: any[] = [];
    if (init === undefined || init === "") {
      return pairs;
    }
    if ((typeof init === "object" && init !== null) || typeof init === "function") {
      const iterMethod = init[_symIterator];
      if (iterMethod !== undefined && iterMethod !== null) {
        if (typeof iterMethod !== "function") {
          throw new _TypeError(
            "Failed to construct 'URLSearchParams': Iterator getter is not callable."
          );
        }
        const iter = _safeCall(iterMethod, init);
        if ((typeof iter !== "object" && typeof iter !== "function") || iter === null) {
          throw new _TypeError(
            "Failed to construct 'URLSearchParams': Iterator is not an object."
          );
        }
        const nextMethod = iter.next;
        if (typeof nextMethod !== "function") {
          throw new _TypeError(
            "Failed to construct 'URLSearchParams': Iterator next is not callable."
          );
        }
        let outIdx = 0;
        while (true) {
          const step = _safeCall(nextMethod, iter);
          if ((typeof step !== "object" && typeof step !== "function") || step === null) {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Iterator result is not an object."
            );
          }
          if (step.done) break;
          const item = step.value;
          if ((typeof item !== "object" && typeof item !== "function") || item === null) {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Each query pair must be an iterable [name, value] tuple."
            );
          }
          const innerIterMethod = item[_symIterator];
          if (typeof innerIterMethod !== "function") {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Each query pair must be an iterable [name, value] tuple."
            );
          }
          const innerIter = _safeCall(innerIterMethod, item);
          if (
            (typeof innerIter !== "object" && typeof innerIter !== "function") ||
            innerIter === null
          ) {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Query pair iterator is not an object."
            );
          }
          const innerNext = innerIter.next;
          if (typeof innerNext !== "function") {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Query pair iterator next is not callable."
            );
          }
          const s0 = _safeCall(innerNext, innerIter);
          if (s0.done) {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Sequence initializer must only contain pair elements."
            );
          }
          const v0 = s0.value;
          const s1 = _safeCall(innerNext, innerIter);
          if (s1.done) {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Sequence initializer must only contain pair elements."
            );
          }
          const v1 = s1.value;
          const s2 = _safeCall(innerNext, innerIter);
          if (!s2.done) {
            throw new _TypeError(
              "Failed to construct 'URLSearchParams': Sequence initializer must only contain pair elements."
            );
          }
          _arrSet(pairs, outIdx++, [_toUSVString(v0), _toUSVString(v1)]);
        }
        return pairs;
      }

      // WebIDL record<USVString, USVString> conversion.
      const keys = _reflectOwnKeys(init);
      for (let i = 0; i < keys.length; i++) {
        const rawKey = keys[i];
        const desc = _getOwnPropDesc(init, rawKey);
        if (!desc || !desc.enumerable) continue;
        const k = _toUSVString(rawKey);
        const v = _toUSVString(init[rawKey]);
        let found = -1;
        for (let j = 0; j < pairs.length; j++) {
          if (pairs[j][0] === k) {
            found = j;
            break;
          }
        }
        if (found >= 0) {
          pairs[found][1] = v;
        } else {
          _arrSet(pairs, pairs.length, [k, v]);
        }
      }
      return pairs;
    }

    return decodePairs(_opsUrlspParse(_toUSVString(init)));
  }

  function URLSearchParams(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'URLSearchParams': Please use the 'new' operator.");
    }
    if (arguments.length >= 3 && arguments[0] === _uspToken) {
      _wmSet(_uspState, this, { pairs: arguments[1], urlState: arguments[2] });
      return;
    }
    const init = arguments.length > 0 ? arguments[0] : "";
    _wmSet(_uspState, this, { pairs: parseUspInit(init), urlState: null });
  }
  _defineWebInterface(URLSearchParams, "URLSearchParams", _ObjectProto);
  _defineProperty(URLSearchParams, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebGetter(URLSearchParams.prototype, "size", function (this: any): number {
    const st = _wmGet(_uspState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.pairs.length;
  });

  _defineWebMethod(
    URLSearchParams.prototype,
    "append",
    function (this: any, name: any, value: any): void {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 2) {
        throw new _TypeError(
          "Failed to execute 'append' on 'URLSearchParams': 2 arguments required, but only " +
            arguments.length +
            " present."
        );
      }
      const k = _toUSVString(name);
      const v = _toUSVString(value);
      _arrSet(st.pairs, st.pairs.length, [k, v]);
      updateCoupledUrl(st);
    },
    2
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "delete",
    function (this: any, name: any, value: any): void {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'delete' on 'URLSearchParams': 1 argument required, but only 0 present."
        );
      }
      const k = _toUSVString(name);
      const hasVal = arguments.length >= 2 && value !== undefined;
      const v = hasVal ? _toUSVString(value) : "";
      const pairs = st.pairs;
      let w = 0;
      for (let i = 0; i < pairs.length; i++) {
        const p = pairs[i];
        if (p[0] === k && (!hasVal || p[1] === v)) {
          continue;
        }
        _arrSet(pairs, w++, p);
      }
      pairs.length = w;
      updateCoupledUrl(st);
    },
    1
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "get",
    function (this: any, name: any): string | null {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'get' on 'URLSearchParams': 1 argument required, but only 0 present."
        );
      }
      const k = _toUSVString(name);
      const pairs = st.pairs;
      for (let i = 0; i < pairs.length; i++) {
        if (pairs[i][0] === k) return pairs[i][1];
      }
      return null;
    },
    1
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "getAll",
    function (this: any, name: any): string[] {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'getAll' on 'URLSearchParams': 1 argument required, but only 0 present."
        );
      }
      const k = _toUSVString(name);
      const res: string[] = [];
      const pairs = st.pairs;
      for (let i = 0; i < pairs.length; i++) {
        if (pairs[i][0] === k) _arrPush(res, pairs[i][1]);
      }
      return res;
    },
    1
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "has",
    function (this: any, name: any, value: any): boolean {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'has' on 'URLSearchParams': 1 argument required, but only 0 present."
        );
      }
      const k = _toUSVString(name);
      const hasVal = arguments.length >= 2 && value !== undefined;
      const v = hasVal ? _toUSVString(value) : "";
      const pairs = st.pairs;
      for (let i = 0; i < pairs.length; i++) {
        if (pairs[i][0] === k && (!hasVal || pairs[i][1] === v)) return true;
      }
      return false;
    },
    1
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "set",
    function (this: any, name: any, value: any): void {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 2) {
        throw new _TypeError(
          "Failed to execute 'set' on 'URLSearchParams': 2 arguments required, but only " +
            arguments.length +
            " present."
        );
      }
      const k = _toUSVString(name);
      const v = _toUSVString(value);
      const pairs = st.pairs;
      let found = false;
      let w = 0;
      for (let i = 0; i < pairs.length; i++) {
        const p = pairs[i];
        if (p[0] === k) {
          if (!found) {
            p[1] = v;
            _arrSet(pairs, w++, p);
            found = true;
          }
          continue;
        }
        _arrSet(pairs, w++, p);
      }
      pairs.length = w;
      if (!found) {
        _arrSet(pairs, pairs.length, [k, v]);
      }
      updateCoupledUrl(st);
    },
    2
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "sort",
    function (this: any): void {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      const sorted = _opsUrlspSort(packPairs(st.pairs));
      if (sorted !== null) {
        replacePairsInPlace(st.pairs, decodePairs(sorted));
      }
      updateCoupledUrl(st);
    },
    0
  );

  _defineWebMethod(
    URLSearchParams.prototype,
    "toString",
    function (this: any): string {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      const ser = _opsUrlspSerialize(packPairs(st.pairs));
      return ser === null ? "" : ser;
    },
    0
  );

  const uspEntries = function (this: any): any {
    const st = _wmGet(_uspState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return createUspIterator(st, 2);
  };
  _defineWebMethod(URLSearchParams.prototype, "entries", uspEntries, 0);
  _defineWebMethod(
    URLSearchParams.prototype,
    "keys",
    function (this: any): any {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return createUspIterator(st, 0);
    },
    0
  );
  _defineWebMethod(
    URLSearchParams.prototype,
    "values",
    function (this: any): any {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return createUspIterator(st, 1);
    },
    0
  );
  _defineProperty(URLSearchParams.prototype, _symIterator, {
    value: uspEntries,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  _defineWebMethod(
    URLSearchParams.prototype,
    "forEach",
    function (this: any, callback: any, thisArg: any): void {
      const st = _wmGet(_uspState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'forEach' on 'URLSearchParams': 1 argument required, but only 0 present."
        );
      }
      if (typeof callback !== "function") {
        throw new _TypeError(
          "Failed to execute 'forEach' on 'URLSearchParams': parameter 1 is not of type 'Function'."
        );
      }
      for (let i = 0; i < st.pairs.length; i++) {
        const pair = st.pairs[i];
        _safeCall(callback, thisArg, pair[1], pair[0], this);
      }
    },
    1
  );

  // ---- URL ----
  const _urlToken = _objectCreate(null);
  const _urlState = new _WeakMap();

  function initUrlState(self: any, packed: Uint8Array): void {
    _wmSet(_urlState, self, {
      parts: decodeUrlParts(packed),
      searchParams: null,
      spState: null,
    });
  }

  function URL(this: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'URL': Please use the 'new' operator.");
    }
    if (arguments.length >= 2 && arguments[0] === _urlToken) {
      initUrlState(this, arguments[1]);
      return;
    }
    if (arguments.length < 1) {
      throw new _TypeError(
        "Failed to construct 'URL': 1 argument required, but only 0 present."
      );
    }
    const urlStr = _toUSVString(arguments[0]);
    const hasBase = arguments.length >= 2 && arguments[1] !== undefined;
    const baseStr = hasBase ? _toUSVString(arguments[1]) : "";
    const packed = _opsUrlParse(urlStr, hasBase, baseStr);
    if (packed === null) {
      throw new _TypeError("Invalid URL");
    }
    initUrlState(this, packed);
  }
  _defineWebInterface(URL, "URL", _ObjectProto);
  _defineProperty(URL, "length", {
    value: 1,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  _defineWebMethod(
    URL,
    "parse",
    function (url: any, base: any): any {
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'parse' on 'URL': 1 argument required, but only 0 present."
        );
      }
      const urlStr = _toUSVString(url);
      const hasBase = arguments.length >= 2 && base !== undefined;
      const baseStr = hasBase ? _toUSVString(base) : "";
      const packed = _opsUrlParse(urlStr, hasBase, baseStr);
      if (packed === null) return null;
      return new URL(_urlToken, packed);
    },
    1
  );

  _defineWebMethod(
    URL,
    "canParse",
    function (url: any, base: any): boolean {
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'canParse' on 'URL': 1 argument required, but only 0 present."
        );
      }
      const urlStr = _toUSVString(url);
      const hasBase = arguments.length >= 2 && base !== undefined;
      const baseStr = hasBase ? _toUSVString(base) : "";
      return !!_opsUrlCanParse(urlStr, hasBase, baseStr);
    },
    1
  );

  function defineUrlField(prop: string, partIdx: number, fieldId: number): void {
    _defineWebAccessor(
      URL.prototype,
      prop,
      function (this: any): string {
        const st = _wmGet(_urlState, this);
        if (st === undefined) throw new _TypeError("Illegal invocation");
        return st.parts[partIdx];
      },
      function (this: any, val: any): void {
        const st = _wmGet(_urlState, this);
        if (st === undefined) throw new _TypeError("Illegal invocation");
        const v = _toUSVString(val);
        const packed = _opsUrlSet(fieldId, st.parts[0], v);
        if (packed === null) {
          if (fieldId === FIELD_HREF) {
            throw new _TypeError("Invalid URL");
          }
          return;
        }
        st.parts = decodeUrlParts(packed);
        if (st.spState !== null && (fieldId === FIELD_HREF || fieldId === FIELD_SEARCH)) {
          replacePairsInPlace(st.spState.pairs, decodePairs(_opsUrlspParse(st.parts[9])));
        }
      }
    );
  }

  defineUrlField("href", 0, FIELD_HREF);
  _defineWebGetter(URL.prototype, "origin", function (this: any): string {
    const st = _wmGet(_urlState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st.parts[1];
  });
  defineUrlField("protocol", 2, FIELD_PROTOCOL);
  defineUrlField("username", 3, FIELD_USERNAME);
  defineUrlField("password", 4, FIELD_PASSWORD);
  defineUrlField("host", 5, FIELD_HOST);
  defineUrlField("hostname", 6, FIELD_HOSTNAME);
  defineUrlField("port", 7, FIELD_PORT);
  defineUrlField("pathname", 8, FIELD_PATHNAME);
  defineUrlField("search", 9, FIELD_SEARCH);
  _defineWebGetter(URL.prototype, "searchParams", function (this: any): any {
    const st = _wmGet(_urlState, this);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    if (st.searchParams === null) {
      const q = st.parts[9];
      const pairs = q.length > 0 ? decodePairs(_opsUrlspParse(q)) : [];
      const sp = new URLSearchParams(_uspToken, pairs, st);
      st.searchParams = sp;
      st.spState = _wmGet(_uspState, sp);
    }
    return st.searchParams;
  });
  defineUrlField("hash", 10, FIELD_HASH);

  _defineWebMethod(
    URL.prototype,
    "toString",
    function (this: any): string {
      const st = _wmGet(_urlState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return st.parts[0];
    },
    0
  );

  _defineWebMethod(
    URL.prototype,
    "toJSON",
    function (this: any): string {
      const st = _wmGet(_urlState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return st.parts[0];
    },
    0
  );

  W.URL = URL;
  W.URLSearchParams = URLSearchParams;
  W.uspForEachPair = function (sp: any, fn: any): void {
    const st = _wmGet(_uspState, sp);
    if (!st) return;
    for (let i = 0; i < st.pairs.length; i++) {
      _safeCall(fn, undefined, st.pairs[i][0], st.pairs[i][1]);
    }
  };
  W.registerNonSerializable(function (v: any): boolean {
    return _wmGet(_urlState, v) !== undefined || _wmGet(_uspState, v) !== undefined;
  });
});
