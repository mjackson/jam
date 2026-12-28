  const {
    _ObjectCreate, _fnCall, _strStartsWith, _strSlice, _SymbolIterator, _TypeError,
    _arrPush, _Map, _ObjectKeys, _mapHas, _mapGet, _mapSet, _taLength,
  } = rt.I;
  const { webCall, strToUtf8, utf8ToStr } = rt.bridge;
  const { makeBrand, configureInterface, installPairIterable, makeWireWriter, makeWireReader, webidl, throwWebError, callWeb } = rt;

  // ---- URLSearchParams (WHATWG URL §6.1, native Blood) ----
  const uspBrand = makeBrand();
  const getUsp = uspBrand[0];
  const setUsp = uspBrand[1];

  function packPairsWire(list) {
    const w = makeWireWriter(4 + list.length * 16);
    w.pairs(list);
    return w.finish();
  }

  function parseQueryPairs(str) {
    const data = callWeb(OP_URLSP_PARSE, strToUtf8(str), 'URLSearchParams');
    return makeWireReader(data).pairs();
  }

  function serializeUsp(slot) {
    const data = callWeb(OP_URLSP_SERIALIZE, packPairsWire(slot.list), 'URLSearchParams.toString');
    return utf8ToStr(data);
  }

  function syncUspToUrl(self) {
    const slot = getUsp(self);
    if (slot.url) {
      const ser = serializeUsp(slot);
      applyUrlSetter(slot.url, 8, ser.length > 0 ? '?' + ser : '', true);
    }
  }

  class URLSearchParams {
    constructor(init = '') {
      const slot = { list: [], url: null };
      setUsp(this, slot);
      if (init === undefined || init === '') return;
      if (typeof init === 'string') {
        const s = _strStartsWith(init, '?') ? _strSlice(init, 1) : init;
        slot.list = parseQueryPairs(s);
        return;
      }
      if (init !== null && (typeof init === 'object' || typeof init === 'function')) {
        const iterMethod = init[_SymbolIterator];
        if (typeof iterMethod === 'function') {
          const iter = _fnCall(iterMethod, init);
          for (;;) {
            const step = iter.next();
            if (step.done) break;
            const item = step.value;
            if (item === null || (typeof item !== 'object' && typeof item !== 'function')) {
              throw new _TypeError('Failed to construct URLSearchParams: sequence element is not iterable');
            }
            const itemIterFn = item[_SymbolIterator];
            if (typeof itemIterFn !== 'function') {
              throw new _TypeError('Failed to construct URLSearchParams: sequence element is not iterable');
            }
            const pair = [];
            const itemIter = _fnCall(itemIterFn, item);
            for (;;) {
              const s2 = itemIter.next();
              if (s2.done) break;
              _arrPush(pair, s2.value);
            }
            if (pair.length !== 2) {
              throw new _TypeError('Failed to construct URLSearchParams: sequence tuple must have length 2');
            }
            _arrPush(slot.list, [webidl.USVString(pair[0]), webidl.USVString(pair[1])]);
          }
          return;
        }
        const seen = new _Map();
        const keys = _ObjectKeys(init);
        for (let i = 0; i < keys.length; i++) {
          const k = keys[i];
          const uk = webidl.USVString(k);
          const uv = webidl.USVString(init[k]);
          if (_mapHas(seen, uk)) {
            slot.list[_mapGet(seen, uk)][1] = uv;
          } else {
            _mapSet(seen, uk, slot.list.length);
            _arrPush(slot.list, [uk, uv]);
          }
        }
        return;
      }
      const s = webidl.DOMString(init);
      const clean = _strStartsWith(s, '?') ? _strSlice(s, 1) : s;
      slot.list = parseQueryPairs(clean);
    }
    get size() { return getUsp(this).list.length; }
    append(name, value) {
      const slot = getUsp(this);
      webidl.requiredArgs(arguments.length, 2);
      _arrPush(slot.list, [webidl.USVString(name), webidl.USVString(value)]);
      syncUspToUrl(this);
    }
    delete(name, value = undefined) {
      const slot = getUsp(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.USVString(name);
      const hasVal = value !== undefined;
      const v = hasVal ? webidl.USVString(value) : '';
      const next = [];
      for (let i = 0; i < slot.list.length; i++) {
        const item = slot.list[i];
        if (!(item[0] === k && (!hasVal || item[1] === v))) _arrPush(next, item);
      }
      slot.list = next;
      syncUspToUrl(this);
    }
    get(name) {
      const slot = getUsp(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.USVString(name);
      for (let i = 0; i < slot.list.length; i++) {
        if (slot.list[i][0] === k) return slot.list[i][1];
      }
      return null;
    }
    getAll(name) {
      const slot = getUsp(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.USVString(name);
      const out = [];
      for (let i = 0; i < slot.list.length; i++) {
        if (slot.list[i][0] === k) _arrPush(out, slot.list[i][1]);
      }
      return out;
    }
    has(name, value = undefined) {
      const slot = getUsp(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.USVString(name);
      const hasVal = value !== undefined;
      const v = hasVal ? webidl.USVString(value) : '';
      for (let i = 0; i < slot.list.length; i++) {
        if (slot.list[i][0] === k && (!hasVal || slot.list[i][1] === v)) return true;
      }
      return false;
    }
    set(name, value) {
      const slot = getUsp(this);
      webidl.requiredArgs(arguments.length, 2);
      const k = webidl.USVString(name);
      const v = webidl.USVString(value);
      let found = false;
      const next = [];
      for (let i = 0; i < slot.list.length; i++) {
        if (slot.list[i][0] === k) {
          if (!found) { _arrPush(next, [k, v]); found = true; }
        } else {
          _arrPush(next, slot.list[i]);
        }
      }
      if (!found) _arrPush(next, [k, v]);
      slot.list = next;
      syncUspToUrl(this);
    }
    sort() {
      const slot = getUsp(this);
      const data = callWeb(OP_URLSP_SORT, packPairsWire(slot.list), 'URLSearchParams.sort');
      slot.list = makeWireReader(data).pairs();
      syncUspToUrl(this);
    }
    toString() {
      return serializeUsp(getUsp(this));
    }
  }
  installPairIterable(URLSearchParams, (self) => getUsp(self).list);
  configureInterface(URLSearchParams, 'URLSearchParams');

  // ---- URL (WHATWG URL §6, native Blood) ----
  const urlBrand = makeBrand();
  const getUrl = urlBrand[0];
  const setUrl = urlBrand[1];

  function packUrlParseReq(url, base) {
    const w = makeWireWriter(64);
    const hasBase = base !== undefined;
    w.u8(hasBase ? 1 : 0);
    w.str(url);
    if (hasBase) w.str(base);
    return w.finish();
  }

  function unpackUrlParts(buf) {
    const r = makeWireReader(buf);
    return {
      href: r.str(),
      origin: r.str(),
      protocol: r.str(),
      username: r.str(),
      password: r.str(),
      host: r.str(),
      hostname: r.str(),
      port: r.str(),
      pathname: r.str(),
      search: r.str(),
      hash: r.str(),
    };
  }

  function applyUrlSetter(self, fieldId, val, fromSp) {
    const slot = getUrl(self);
    const w = makeWireWriter(64);
    w.u8(fieldId);
    w.str(slot.parts.href);
    w.str(val);
    const r = webCall(OP_URL_SET, w.finish());
    if (r.rc === RC_BUF_TOO_SMALL) {
      throwWebError(r.rc, 'URL');
    }
    if (r.rc !== RC_OK) {
      if (fieldId === 0) throw new _TypeError('Invalid URL');
      return;
    }
    slot.parts = unpackUrlParts(r.data);
    if (!fromSp && (fieldId === 0 || fieldId === 8)) {
      const s = _strStartsWith(slot.parts.search, '?') ? _strSlice(slot.parts.search, 1) : slot.parts.search;
      getUsp(slot.sp).list = parseQueryPairs(s);
    }
  }

  class URL {
    constructor(url, base = undefined) {
      webidl.requiredArgs(arguments.length, 1, 'Failed to construct URL');
      const data = callWeb(OP_URL_PARSE, packUrlParseReq(url, base), 'URL', 'Invalid URL');
      const parts = unpackUrlParts(data);
      const sp = new URLSearchParams(parts.search);
      getUsp(sp).url = this;
      setUrl(this, { parts, sp });
    }
    get href() { return getUrl(this).parts.href; }
    set href(v) { applyUrlSetter(this, 0, v, false); }
    get origin() { return getUrl(this).parts.origin; }
    get protocol() { return getUrl(this).parts.protocol; }
    set protocol(v) { applyUrlSetter(this, 1, v, false); }
    get username() { return getUrl(this).parts.username; }
    set username(v) { applyUrlSetter(this, 2, v, false); }
    get password() { return getUrl(this).parts.password; }
    set password(v) { applyUrlSetter(this, 3, v, false); }
    get host() { return getUrl(this).parts.host; }
    set host(v) { applyUrlSetter(this, 4, v, false); }
    get hostname() { return getUrl(this).parts.hostname; }
    set hostname(v) { applyUrlSetter(this, 5, v, false); }
    get port() { return getUrl(this).parts.port; }
    set port(v) { applyUrlSetter(this, 6, v, false); }
    get pathname() { return getUrl(this).parts.pathname; }
    set pathname(v) { applyUrlSetter(this, 7, v, false); }
    get search() { return getUrl(this).parts.search; }
    set search(v) { applyUrlSetter(this, 8, v, false); }
    get searchParams() { return getUrl(this).sp; }
    get hash() { return getUrl(this).parts.hash; }
    set hash(v) { applyUrlSetter(this, 9, v, false); }
    toString() { return getUrl(this).parts.href; }
    toJSON() { return getUrl(this).parts.href; }
    static canParse(url, base = undefined) {
      webidl.requiredArgs(arguments.length, 1);
      const r = webCall(OP_URL_CAN_PARSE, packUrlParseReq(url, base));
      return r.rc === RC_OK && _taLength(r.data) > 0 && r.data[0] === 1;
    }
    static parse(url, base = undefined) {
      webidl.requiredArgs(arguments.length, 1);
      const uStr = webidl.DOMString(url);
      const bStr = base !== undefined ? webidl.DOMString(base) : undefined;
      try { return new URL(uStr, bStr); } catch (_) { return null; }
    }
  }
  configureInterface(URL, 'URL');

  const exp = _ObjectCreate(null);
  exp.URL = URL;
  exp.URLSearchParams = URLSearchParams;
  return exp;
