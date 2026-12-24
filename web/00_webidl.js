  // ---- Captured JS intrinsics (tamper-resistant across userland prototype edits) ----
  const _call = Function.prototype.call;
  const _bind = Function.prototype.bind;
  const _uncurry = (fn) => _call.bind(fn);
  const _fnCall = _uncurry(_call);
  const _Uint8Array = Uint8Array;
  const _ArrayBuffer = ArrayBuffer;
  const _SharedArrayBuffer = typeof SharedArrayBuffer !== 'undefined' ? SharedArrayBuffer : null;
  const _ArrayBufferIsView = ArrayBuffer.isView;
  const _u8Set = _uncurry(Uint8Array.prototype.set);
  const _u8Subarray = _uncurry(Uint8Array.prototype.subarray);
  const _u8Slice = _uncurry(Uint8Array.prototype.slice);
  const _u8Fill = _uncurry(Uint8Array.prototype.fill);
  const _arrPush = _uncurry(Array.prototype.push);
  const _ArrayIsArray = Array.isArray;
  const _ArrayFrom = Array.from;
  const _strStartsWith = _uncurry(String.prototype.startsWith);
  const _strSlice = _uncurry(String.prototype.slice);
  const _strToLower = _uncurry(String.prototype.toLowerCase);
  const _strCharCodeAt = _uncurry(String.prototype.charCodeAt);
  const _ObjectCreate = Object.create;
  const _ObjectAssign = Object.assign;
  const _ObjectKeys = Object.keys;
  const _ObjectDefineProperty = Object.defineProperty;
  const _ObjectDefineProperties = Object.defineProperties;
  const _ObjectGetOwnPropertyDescriptor = Object.getOwnPropertyDescriptor;
  const _ObjectGetOwnPropertyNames = Object.getOwnPropertyNames;
  const _ObjectSetProto = Object.setPrototypeOf;
  const _Map = Map;
  const _mapHas = _uncurry(Map.prototype.has);
  const _mapGet = _uncurry(Map.prototype.get);
  const _mapSet = _uncurry(Map.prototype.set);
  const _WeakMap = WeakMap;
  const _wmGet = WeakMap.prototype.get;
  const _wmSet = WeakMap.prototype.set;
  const _MathMin = Math.min;
  const _MathTrunc = Math.trunc;
  const _NumberIsFinite = Number.isFinite;
  const _NumberIsNaN = Number.isNaN;
  const _Error = Error;
  const _TypeError = TypeError;
  const _RangeError = RangeError;
  const _SymbolIterator = Symbol.iterator;
  const _SymbolToStringTag = Symbol.toStringTag;

  // ---- Native Blood Web Standards opcodes & status codes ----
  const OP_URL_PARSE = 1;
  const OP_URL_SET = 2;
  const OP_URL_CAN_PARSE = 3;
  const OP_URLSP_PARSE = 4;
  const OP_URLSP_SERIALIZE = 5;
  const OP_URLSP_SORT = 6;
  const OP_TEXT_ENCODE = 10;
  const OP_TEXT_ENCODE_INTO = 11;
  const OP_TEXT_DECODER_INIT = 12;
  const OP_TEXT_DECODE = 13;
  const OP_BTOA = 14;
  const OP_ATOB = 15;
  const OP_BUF_ENCODE = 21;
  const OP_BUF_DECODE = 22;

  const RC_OK = 0;
  const RC_BUF_TOO_SMALL = -2;
  const RC_TYPE_ERROR = -3;
  const RC_RANGE_ERROR = -4;
  const RC_INVALID_CHAR = -5;
  const RC_SYNTAX_ERROR = -6;
  const RC_NOT_SUPPORTED = -7;
  const RC_OPERATION = -8;
  const RC_DATA_ERROR = -9;

  // ---- Tamper-proof internal slot / brand-check helper ----
  function makeBrand(ifaceName) {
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
    getSlot.ifaceName = ifaceName;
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
        desc.enumerable = true;
        _ObjectDefineProperty(proto, key, desc);
      }
    }
    _ObjectDefineProperty(proto, _SymbolToStringTag, {
      value: name,
      writable: false,
      enumerable: false,
      configurable: true,
    });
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
    _ObjectDefineProperties(proto, {
      entries: { value: entries, writable: true, enumerable: true, configurable: true },
      keys: { value: keys, writable: true, enumerable: true, configurable: true },
      values: { value: values, writable: true, enumerable: true, configurable: true },
      forEach: { value: forEach, writable: true, enumerable: true, configurable: true },
    });
    _ObjectDefineProperty(proto, _SymbolIterator, {
      value: entries,
      writable: true,
      enumerable: false,
      configurable: true,
    });
  }

  // ---- Cursor-based binary wire framing (matches Blood std.bytes.Reader/Writer) ----
  function makeWireWriter(initialCap = 64) {
    let buf = new _Uint8Array(initialCap > 0 ? initialCap : 64);
    let pos = 0;
    function ensure(extra) {
      const need = pos + extra;
      if (need <= buf.length) return;
      let cap = buf.length;
      while (cap < need) cap *= 2;
      const next = new _Uint8Array(cap);
      _u8Set(next, _u8Subarray(buf, 0, pos), 0);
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
        if (arr.length === 0) return;
        ensure(arr.length);
        _u8Set(buf, arr, pos);
        pos += arr.length;
      },
      str(s) {
        const b = strToUtf8(String(s));
        this.u32(b.length);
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
        return _u8Subarray(buf, 0, pos);
      },
    };
  }

  function makeWireReader(buf) {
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
        const sub = _u8Subarray(buf, pos, pos + n);
        pos += n;
        return sub;
      },
      bytesCopy(n) {
        const out = _u8Slice(_u8Subarray(buf, pos, pos + n));
        pos += n;
        return out;
      },
      rest() {
        const sub = _u8Subarray(buf, pos);
        pos = buf.length;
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

  const [getDom, setDom] = makeBrand('DOMException');
  class DOMException extends _Error {
    constructor(message = '', name = 'Error') {
      super();
      const msg = String(message);
      const nm = String(name);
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
    const desc = { value: v, enumerable: true, writable: false, configurable: false };
    _ObjectDefineProperty(DOMException, k, desc);
    _ObjectDefineProperty(DOMException.prototype, k, desc);
  }
  globalThis.DOMException = DOMException;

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
      return String(v);
    },
    USVString(v) {
      return utf8ToStr(strToUtf8(String(v)));
    },
    boolean(v) {
      return Boolean(v);
    },
    dictionary(v, label) {
      if (v === undefined || v === null) return null;
      if (typeof v !== 'object' && typeof v !== 'function') {
        throw new _TypeError((label || 'options') + ' must be an object');
      }
      return v;
    },
    enumValue(v, allowed, label) {
      const s = String(v);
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
      if (
        input instanceof _ArrayBuffer ||
        (_SharedArrayBuffer && input instanceof _SharedArrayBuffer) ||
        _ArrayBufferIsView(input)
      ) {
        return;
      }
      throw new _TypeError('Failed to execute ' + (opName || 'operation') + ': parameter 1 is not of type BufferSource');
    },
    BufferSource(input, opName) {
      if (input === undefined) return new _Uint8Array(0);
      webidl.validateBufferSource(input, opName);
      const fast = bufSrcFast(input);
      if (fast !== undefined) return fast;
      if (input instanceof _ArrayBuffer || (_SharedArrayBuffer && input instanceof _SharedArrayBuffer)) {
        if (input.detached || input.byteLength === 0) return new _Uint8Array(0);
        try { return _u8Slice(new _Uint8Array(input)); } catch (_) { return new _Uint8Array(0); }
      }
      if (_ArrayBufferIsView(input)) {
        if (input.buffer && input.buffer.detached) return new _Uint8Array(0);
        try { return _u8Slice(new _Uint8Array(input.buffer, input.byteOffset, input.byteLength)); } catch (_) { return new _Uint8Array(0); }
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
