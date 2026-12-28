  // ---- Unpack captured tamper-proof intrinsics & native C bridge ----
  const {
    _bind, _fnCall, _hasOwn, _dataDesc, _Uint8Array, _ArrayBufferIsView,
    _u8Set, _taLength, _taBuffer, _taByteOffset, _taByteLength, _taTag,
    _abByteLength, _abDetached, _sabByteLength, _dvBuffer, _dvByteOffset, _dvByteLength,
    _isAB, _isSAB, _u8View, _u8Copy, _arrPush,
    _ObjectCreate, _ObjectAssign, _ObjectDefineProperty,
    _ObjectGetOwnPropertyDescriptor, _ObjectGetOwnPropertyNames,
    _WeakMap, _wmGet, _wmSet, _Error, _TypeError, _RangeError,
    _SymbolIterator, _SymbolToStringTag, _String, _Boolean,
  } = I;
  const { webCall, strToUtf8, utf8ToStr, bufSrcFast } = bridge;

  // ---- Tamper-proof internal slot / brand-check helper ----
  function makeBrand() {
    const wm = new _WeakMap();
    const rawGet = _fnCall(_bind, _wmGet, wm);
    const rawSet = _fnCall(_bind, _wmSet, wm);
    function getSlot(self) {
      const slot = (self && typeof self === 'object') ? rawGet(self) : undefined;
      if (slot === undefined) {
        throw new _TypeError('Illegal invocation');
      }
      return slot;
    }
    return [getSlot, rawSet];
  }

  // ---- WebIDL interface descriptor & pair-iterable helpers ----
  function configureInterface(Ctor, name) {
    const proto = Ctor.prototype;
    const names = _ObjectGetOwnPropertyNames(proto);
    for (let i = 0; i < names.length; i++) {
      const key = names[i];
      if (key === 'constructor') continue;
      const desc = _ObjectGetOwnPropertyDescriptor(proto, key);
      if (desc && desc.configurable && !desc.enumerable) {
        const clean = _ObjectCreate(null);
        if (_hasOwn(desc, 'get') || _hasOwn(desc, 'set')) {
          clean.get = _hasOwn(desc, 'get') ? desc.get : undefined;
          clean.set = _hasOwn(desc, 'set') ? desc.set : undefined;
        } else {
          clean.value = desc.value;
          clean.writable = desc.writable;
        }
        clean.enumerable = true;
        clean.configurable = true;
        _ObjectDefineProperty(proto, key, clean);
      }
    }
    _ObjectDefineProperty(proto, _SymbolToStringTag, _dataDesc(name, false, false, true));
  }

  function installPairIterable(Ctor, getList) {
    const proto = Ctor.prototype;
    function* entries() {
      getList(this);
      for (let i = 0; ; i++) {
        const list = getList(this);
        if (i >= list.length) break;
        yield [list[i][0], list[i][1]];
      }
    }
    function* keys() {
      getList(this);
      for (let i = 0; ; i++) {
        const list = getList(this);
        if (i >= list.length) break;
        yield list[i][0];
      }
    }
    function* values() {
      getList(this);
      for (let i = 0; ; i++) {
        const list = getList(this);
        if (i >= list.length) break;
        yield list[i][1];
      }
    }
    function forEach(callback, thisArg = undefined) {
      getList(this);
      if (typeof callback !== 'function') {
        throw new _TypeError('callback must be a function');
      }
      for (let i = 0; ; i++) {
        const list = getList(this);
        if (i >= list.length) break;
        _fnCall(callback, thisArg, list[i][1], list[i][0], this);
      }
    }
    _ObjectDefineProperty(proto, 'entries', _dataDesc(entries, true, true, true));
    _ObjectDefineProperty(proto, 'keys', _dataDesc(keys, true, true, true));
    _ObjectDefineProperty(proto, 'values', _dataDesc(values, true, true, true));
    _ObjectDefineProperty(proto, 'forEach', _dataDesc(forEach, true, true, true));
    _ObjectDefineProperty(proto, _SymbolIterator, _dataDesc(entries, true, false, true));
  }

  // ---- Cursor-based binary wire framing (matches Blood std.bytes.Reader/Writer) ----
  function makeWireWriter(initialCap = 64) {
    let cap = initialCap > 0 ? initialCap : 64;
    let buf = new _Uint8Array(cap);
    let pos = 0;
    function ensure(extra) {
      const need = pos + extra;
      if (need <= cap) return;
      while (cap < need) cap *= 2;
      const next = new _Uint8Array(cap);
      _u8Set(next, _u8View(buf, 0, pos), 0);
      buf = next;
    }
    return {
      u8(v) {
        ensure(1);
        buf[pos++] = v & 0xff;
      },
      u32(v) {
        ensure(4);
        buf[pos++] = v & 0xff;
        buf[pos++] = (v >>> 8) & 0xff;
        buf[pos++] = (v >>> 16) & 0xff;
        buf[pos++] = (v >>> 24) & 0xff;
      },
      bytes(arr) {
        const len = _taLength(arr);
        if (len === 0) return;
        ensure(len);
        _u8Set(buf, arr, pos);
        pos += len;
      },
      str(s) {
        const b = strToUtf8(_String(s));
        this.u32(_taLength(b));
        this.bytes(b);
      },
      pairs(list) {
        this.u32(list.length);
        for (let i = 0; i < list.length; i++) {
          this.str(list[i][0]);
          this.str(list[i][1]);
        }
      },
      finish() {
        return _u8View(buf, 0, pos);
      },
    };
  }

  function makeWireReader(buf) {
    const totalLen = _taLength(buf);
    let pos = 0;
    return {
      u8() {
        return buf[pos++];
      },
      u32() {
        const v = (buf[pos] | (buf[pos + 1] << 8) | (buf[pos + 2] << 16) | (buf[pos + 3] << 24)) >>> 0;
        pos += 4;
        return v;
      },
      bytes(n) {
        const sub = _u8View(buf, pos, pos + n);
        pos += n;
        return sub;
      },
      bytesCopy(n) {
        const out = _u8Copy(buf, pos, pos + n);
        pos += n;
        return out;
      },
      rest() {
        const sub = _u8View(buf, pos, totalLen);
        pos = totalLen;
        return sub;
      },
      str() {
        const len = this.u32();
        return utf8ToStr(this.bytes(len));
      },
      pairs() {
        const count = this.u32();
        const out = [];
        for (let i = 0; i < count; i++) {
          const k = this.str();
          const v = this.str();
          _arrPush(out, [k, v]);
        }
        return out;
      },
    };
  }

  // ---- DOMException (WebIDL §2.8) ----
  const DOM_CODES = _ObjectAssign(_ObjectCreate(null), {
    IndexSizeError: 1, HierarchyRequestError: 3, WrongDocumentError: 4,
    InvalidCharacterError: 5, NoModificationAllowedError: 7, NotFoundError: 8,
    NotSupportedError: 9, InUseAttributeError: 10, InvalidStateError: 11,
    SyntaxError: 12, InvalidModificationError: 13, NamespaceError: 14,
    InvalidAccessError: 15, TypeMismatchError: 17, SecurityError: 18,
    NetworkError: 19, AbortError: 20, URLMismatchError: 21, QuotaExceededError: 22,
    TimeoutError: 23, InvalidNodeTypeError: 24, DataCloneError: 25,
    EncodingError: 0, DataError: 0, OperationError: 0, UnknownError: 0,
  });

  const domBrand = makeBrand();
  const getDom = domBrand[0];
  const setDom = domBrand[1];
  class DOMException extends _Error {
    constructor(message = '', name = 'Error') {
      super();
      const msg = _String(message);
      const nm = _String(name);
      setDom(this, { message: msg, name: nm, code: DOM_CODES[nm] || 0 });
    }
    get name() { return getDom(this).name; }
    get message() { return getDom(this).message; }
    get code() { return getDom(this).code; }
  }
  configureInterface(DOMException, 'DOMException');

  const DOM_LEGACY = [
    ['INDEX_SIZE_ERR', 1], ['DOMSTRING_SIZE_ERR', 2], ['HIERARCHY_REQUEST_ERR', 3],
    ['WRONG_DOCUMENT_ERR', 4], ['INVALID_CHARACTER_ERR', 5], ['NO_DATA_ALLOWED_ERR', 6],
    ['NO_MODIFICATION_ALLOWED_ERR', 7], ['NOT_FOUND_ERR', 8], ['NOT_SUPPORTED_ERR', 9],
    ['INUSE_ATTRIBUTE_ERR', 10], ['INVALID_STATE_ERR', 11], ['SYNTAX_ERR', 12],
    ['INVALID_MODIFICATION_ERR', 13], ['NAMESPACE_ERR', 14], ['INVALID_ACCESS_ERR', 15],
    ['VALIDATION_ERR', 16], ['TYPE_MISMATCH_ERR', 17], ['SECURITY_ERR', 18],
    ['NETWORK_ERR', 19], ['ABORT_ERR', 20], ['URL_MISMATCH_ERR', 21],
    ['QUOTA_EXCEEDED_ERR', 22], ['TIMEOUT_ERR', 23], ['INVALID_NODE_TYPE_ERR', 24],
    ['DATA_CLONE_ERR', 25],
  ];
  for (let i = 0; i < DOM_LEGACY.length; i++) {
    const k = DOM_LEGACY[i][0];
    const v = DOM_LEGACY[i][1];
    const desc = _dataDesc(v, false, true, false);
    _ObjectDefineProperty(DOMException, k, desc);
    _ObjectDefineProperty(DOMException.prototype, k, desc);
  }

  // ---- Shared WebIDL converters & native-error mapping ----
  const webidl = {
    requiredArgs(argc, min, prefix) {
      if (argc < min) {
        const msg = prefix
          ? prefix + ': ' + min + ' argument' + (min === 1 ? '' : 's') + ' required, but only ' + argc + ' present.'
          : min + ' argument' + (min === 1 ? '' : 's') + ' required, but only ' + argc + ' present.';
        throw new _TypeError(msg);
      }
    },
    DOMString(v) {
      return _String(v);
    },
    USVString(v) {
      return utf8ToStr(strToUtf8(_String(v)));
    },
    boolean(v) {
      return _Boolean(v);
    },
    dictionary(v, label) {
      if (v === undefined || v === null) return null;
      if (typeof v !== 'object' && typeof v !== 'function') {
        throw new _TypeError((label || 'options') + ' must be an object');
      }
      return v;
    },
    enumValue(v, allowed, label) {
      const s = _String(v);
      for (let i = 0; i < allowed.length; i++) {
        if (allowed[i] === s) return s;
      }
      throw new _TypeError('Invalid ' + (label || 'enum') + ' value: ' + s);
    },
    validateBufferSource(input, opName) {
      if (input === undefined) return;
      if (input === null || typeof input !== 'object') {
        throw new _TypeError('Failed to execute ' + (opName || 'operation') + ': parameter 1 is not of type BufferSource');
      }
      if (_isAB(input) || _isSAB(input) || _ArrayBufferIsView(input)) {
        return;
      }
      throw new _TypeError('Failed to execute ' + (opName || 'operation') + ': parameter 1 is not of type BufferSource');
    },
    BufferSource(input, opName) {
      if (input === undefined) return new _Uint8Array(0);
      webidl.validateBufferSource(input, opName);
      const fast = bufSrcFast(input);
      if (fast !== undefined) return fast;
      if (_isAB(input)) {
        if (_abDetached(input) || _abByteLength(input) === 0) return new _Uint8Array(0);
        try { return _u8Copy(new _Uint8Array(input)); } catch (_) { return new _Uint8Array(0); }
      }
      if (_isSAB(input)) {
        if (_sabByteLength(input) === 0) return new _Uint8Array(0);
        try { return _u8Copy(new _Uint8Array(input)); } catch (_) { return new _Uint8Array(0); }
      }
      if (_ArrayBufferIsView(input)) {
        try {
          const isTa = _taTag(input) !== undefined;
          const b = isTa ? _taBuffer(input) : _dvBuffer(input);
          if (_isAB(b) && _abDetached(b)) return new _Uint8Array(0);
          const off = isTa ? _taByteOffset(input) : _dvByteOffset(input);
          const len = isTa ? _taByteLength(input) : _dvByteLength(input);
          return _u8Copy(new _Uint8Array(b, off, len));
        } catch (_) {
          return new _Uint8Array(0);
        }
      }
      return new _Uint8Array(0);
    },
  };

  function throwWebError(rc, opName, customMsg) {
    if (rc === RC_BUF_TOO_SMALL) {
      throw new _RangeError((opName || 'Web API') + ' output size limit exceeded');
    }
    if (rc === RC_RANGE_ERROR) {
      throw new _RangeError(customMsg || ((opName || 'Web API') + ' range error'));
    }
    if (rc === RC_INVALID_CHAR) {
      throw new DOMException(customMsg || 'Invalid character', 'InvalidCharacterError');
    }
    if (rc === RC_SYNTAX_ERROR) {
      throw new DOMException(customMsg || 'Syntax error', 'SyntaxError');
    }
    if (rc === RC_NOT_SUPPORTED) {
      throw new DOMException(customMsg || 'Not supported', 'NotSupportedError');
    }
    if (rc === RC_DATA_ERROR) {
      throw new DOMException(customMsg || 'Data error', 'DataError');
    }
    if (rc === RC_OPERATION) {
      throw new DOMException(customMsg || 'Operation failed', 'OperationError');
    }
    throw new _TypeError(customMsg || ((opName || 'Web API') + ' failed'));
  }

  function callWeb(op, payload, opName, customMsg) {
    const r = webCall(op, payload);
    if (r.rc !== RC_OK) {
      throwWebError(r.rc, opName, customMsg);
    }
    return r.data;
  }

  const exports = _ObjectCreate(null);
  exports.DOMException = DOMException;

  const rt = _ObjectCreate(null);
  rt.I = I;
  rt.bridge = bridge;
  rt.makeBrand = makeBrand;
  rt.configureInterface = configureInterface;
  rt.installPairIterable = installPairIterable;
  rt.makeWireWriter = makeWireWriter;
  rt.makeWireReader = makeWireReader;
  rt.DOMException = DOMException;
  rt.webidl = webidl;
  rt.throwWebError = throwWebError;
  rt.callWeb = callWeb;
  rt._exports = exports;
  return rt;
