// W3C Web Cryptography API (`Crypto`, `SubtleCrypto`, `CryptoKey`).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and the single
// Blood-dispatched flat op `ops.cryptoDispatch` (backed by `packages/web/src/web_crypto.blood`
// + stateless OpenSSL 3 `CryptoShim`).

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _g = W.g;
  const _Object = W.Object;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _QuotaExceededError = W.QuotaExceededError;
  const _Error = W.Error;
  const _String = W.String;
  const _Number = W.Number;
  const _Array = W.Array;
  const _isArray = W.isArray;
  const _Promise = W.Promise;
  const _promiseResolve = W.promiseResolve;
  const _promiseReject = W.promiseReject;
  const _promiseThen = W.promiseThen;
  const _Uint8Array = W.Uint8Array;
  const _taSubarray: any = W.taSubarray;
  const _taSet: any = W.taSet;
  const _isFinite = W.isFinite;
  const _mathTrunc = W.mathTrunc;
  const _mathCeil = W.mathCeil;
  const _ArrayBuffer = W.ArrayBuffer;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _mapSet = W.mapSet;
  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _setProtoOf = W.setProtoOf;
  const _keys = W.keys;
  const _hasOwn = W.hasOwn;
  const _safeCall = W.call;
  const _parseJSON = W.parseJSON;
  const _stringifyJSON = W.stringifyJSON;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strFromCharCode = W.strFromCharCode;
  const _arrPush = W.arrPush;
  const _arrSet = W.arrSet;

  const _isArrayBuffer = W.isArrayBuffer;
  const _isSharedArrayBuffer = W.isSharedArrayBuffer;
  const _isDetachedArrayBuffer = W.isDetachedArrayBuffer;
  const _isTypedArray = W.isTypedArray;
  const _isDataView = W.isDataView;
  const _taBuffer = W.taBuffer;
  const _taByteOffset = W.taByteOffset;
  const _taByteLength = W.taByteLength;
  const _taLength = W.taLength;
  const _typedArrayTag = W.typedArrayTag;
  const _dvBuffer = W.dvBuffer;
  const _dvByteOffset = W.dvByteOffset;
  const _dvByteLength = W.dvByteLength;
  const _abByteLength = W.abByteLength;
  const _encodeUtf16Le = W.encodeUtf16Le;
  const _decodeUtf8Bytes = W.decodeUtf8Bytes;
  const _readU32Le = W.readU32Le;
  const _symIterator = W.symIterator;

  const _defineGlobalGetter = W.defineGlobalGetter;
  const _defineWorkerGlobalGetter = W.defineWorkerGlobalGetter;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;

  const _opsRandomUuid = ops.randomUuid;
  const _opsFillRandom = ops.fillRandom;
  const _opsCryptoDispatch = ops.cryptoDispatch;

  // Dispatch opcodes (must match packages/runtime/src/web/crypto_dispatch.blood).
  const OP_DIGEST = 1;
  const OP_HMAC_SIGN = 2;
  const OP_HMAC_VERIFY = 3;
  const OP_HKDF_DERIVE = 4;
  const OP_JWK_PARSE = 5;
  const OP_JWK_FORMAT = 6;
  const OP_OKP_PARSE_SPKI = 7;
  const OP_OKP_ENCODE_SPKI = 8;
  const OP_OKP_PARSE_PKCS8 = 9;
  const OP_OKP_ENCODE_PKCS8 = 10;
  const OP_RAND_BYTES = 11;

  const OP_PBKDF2_DERIVE = 20;
  const OP_AES_GCM_ENC = 21;
  const OP_AES_GCM_DEC = 22;
  const OP_AES_CBC_ENC = 23;
  const OP_AES_CBC_DEC = 24;
  const OP_AES_CTR_CRYPT = 25;
  const OP_AES_KW_WRAP = 26;
  const OP_AES_KW_UNWRAP = 27;

  const OP_RSA_GEN = 30;
  const OP_RSA_SIGN = 31;
  const OP_RSA_VERIFY = 32;
  const OP_RSA_OAEP_ENC = 33;
  const OP_RSA_OAEP_DEC = 34;
  const OP_RSA_SPKI_INFO = 35;
  const OP_RSA_PKCS8_TO_SPKI = 36;
  const OP_RSA_EXPORT_JWK = 37;
  const OP_RSA_IMPORT_JWK = 38;

  const OP_EC_GEN = 40;
  const OP_EC_SIGN = 41;
  const OP_EC_VERIFY = 42;
  const OP_EC_DERIVE_BITS = 43;
  const OP_EC_IMPORT_RAW = 44;
  const OP_EC_EXPORT_RAW = 45;
  const OP_EC_SPKI_VALIDATE = 46;
  const OP_EC_PKCS8_TO_SPKI = 47;
  const OP_EC_EXPORT_JWK = 48;
  const OP_EC_IMPORT_JWK = 49;

  const OP_OKP_GEN = 50;
  const OP_OKP_PUB_FROM_PRIV = 51;
  const OP_ED25519_SIGN = 52;
  const OP_ED25519_VERIFY = 53;
  const OP_X25519_DERIVE = 54;

  const OP_ARGON2_DERIVE = 60;
  const OP_CHACHA20_POLY1305_ENC = 61;
  const OP_CHACHA20_POLY1305_DEC = 62;
  const OP_CSHAKE = 63;
  const OP_KMAC_SIGN = 64;
  const OP_KMAC_VERIFY = 65;
  const OP_OKP448_GEN = 66;
  const OP_OKP448_PUB_FROM_PRIV = 67;
  const OP_ED448_SIGN = 68;
  const OP_ED448_VERIFY = 69;
  const OP_X448_DERIVE = 70;

  // Status codes (must match packages/web/src/web_crypto.blood & crypto_shim.h).
  const RC_TYPE = -3;
  const RC_NOT_SUPPORTED = -4;
  const RC_DATA = -5;
  const RC_INVALID_ACCESS = -6;
  const RC_OPERATION = -7;
  const RC_SYNTAX = -8;
  const RC_QUOTA = -9;
  const RC_TYPE_MISMATCH = -10;

  // Hash / curve / JWK constants.
  const HASH_SHA1 = 1;
  const HASH_SHA256 = 2;
  const HASH_SHA384 = 3;
  const HASH_SHA512 = 4;
  const HASH_SHA3_256 = 5;
  const HASH_SHA3_384 = 6;
  const HASH_SHA3_512 = 7;

  const CRV_P256 = 1;
  const CRV_P384 = 2;
  const CRV_P521 = 3;
  const CRV_ED25519 = 4;
  const CRV_X25519 = 5;
  const CRV_ED448 = 6;
  const CRV_X448 = 7;

  const KTY_OCT = 0;
  const KTY_RSA = 1;
  const KTY_EC = 2;
  const KTY_OKP = 3;

  const JWK_F_ALG = 1;
  const JWK_F_USE = 2;
  const JWK_F_K = 10;
  const JWK_F_N = 20;
  const JWK_F_E = 21;
  const JWK_F_D = 22;
  const JWK_F_P = 23;
  const JWK_F_Q = 24;
  const JWK_F_DP = 25;
  const JWK_F_DQ = 26;
  const JWK_F_QI = 27;
  const JWK_F_X = 30;
  const JWK_F_Y = 31;
  const JWK_F_EC_D = 32;

  const ALG_ED25519_ID = 32;
  const ALG_X25519_ID = 33;
  const ALG_ED448_ID = 34;
  const ALG_X448_ID = 35;

  const ARGON2_TYPE_D = 0;
  const ARGON2_TYPE_I = 1;
  const ARGON2_TYPE_ID = 2;
  const ARGON2_VERSION_13 = 0x13;

  // KeyUsage bitmasks.
  const USE_ENCRYPT = 1;
  const USE_DECRYPT = 2;
  const USE_SIGN = 4;
  const USE_VERIFY = 8;
  const USE_DERIVE_KEY = 16;
  const USE_DERIVE_BITS = 32;
  const USE_WRAP_KEY = 64;
  const USE_UNWRAP_KEY = 128;
  const USE_ENCAPSULATE_KEY = 256;
  const USE_ENCAPSULATE_BITS = 512;
  const USE_DECAPSULATE_KEY = 1024;
  const USE_DECAPSULATE_BITS = 2048;

  const USAGE_ORDER: any[] = [
    [USE_ENCRYPT, "encrypt"],
    [USE_DECRYPT, "decrypt"],
    [USE_SIGN, "sign"],
    [USE_VERIFY, "verify"],
    [USE_DERIVE_KEY, "deriveKey"],
    [USE_DERIVE_BITS, "deriveBits"],
    [USE_WRAP_KEY, "wrapKey"],
    [USE_UNWRAP_KEY, "unwrapKey"],
  ];

  // ---- Error helpers ----
  function domErr(name: string, msg: string): any {
    return new _DOMException(msg, name);
  }

  function statusToError(rc: number, fallback: string): any {
    if (rc === RC_TYPE) return new _TypeError(fallback);
    if (rc === RC_NOT_SUPPORTED) return domErr("NotSupportedError", fallback);
    if (rc === RC_DATA) return domErr("DataError", fallback);
    if (rc === RC_INVALID_ACCESS) return domErr("InvalidAccessError", fallback);
    if (rc === RC_SYNTAX) return domErr("SyntaxError", fallback);
    if (rc === RC_QUOTA) return new _QuotaExceededError(fallback);
    if (rc === RC_TYPE_MISMATCH) return domErr("TypeMismatchError", fallback);
    return domErr("OperationError", fallback);
  }

  function dispatch(op: number, req: Uint8Array, errMsg: string): Uint8Array {
    const res = _opsCryptoDispatch(op, req);
    if (typeof res === "number") {
      throw statusToError(res, errMsg);
    }
    return res;
  }

  // ---- Binary packing helpers ----
  function writeU32Le(out: Uint8Array, off: number, val: number): void {
    out[off] = val & 0xff;
    out[off + 1] = (val >>> 8) & 0xff;
    out[off + 2] = (val >>> 16) & 0xff;
    out[off + 3] = (val >>> 24) & 0xff;
  }

  function packReq(u32s: number[], blobs: Uint8Array[]): Uint8Array {
    let total = u32s.length * 4;
    for (let i = 0; i < blobs.length; i++) {
      total += 4 + blobs[i].length;
    }
    const out = new _Uint8Array(total);
    let off = 0;
    for (let i = 0; i < u32s.length; i++) {
      writeU32Le(out, off, u32s[i]);
      off += 4;
    }
    for (let i = 0; i < blobs.length; i++) {
      const b = blobs[i];
      writeU32Le(out, off, b.length);
      off += 4;
      if (b.length > 0) {
        _taSet(out, b, off);
        off += b.length;
      }
    }
    return out;
  }

  function readLp(buf: Uint8Array, off: number): { bytes: Uint8Array; next: number } {
    const len = _readU32Le(buf, off);
    const start = off + 4;
    const end = start + len;
    return { bytes: copySlice(buf, start, end), next: end };
  }

  function copyBytes(src: Uint8Array): Uint8Array {
    const n = _taLength(src);
    const out = new _Uint8Array(n);
    if (n > 0) _taSet(out, src);
    return out;
  }

  function copySlice(src: Uint8Array, start: number, end: number): Uint8Array {
    const len = end - start;
    const out = new _Uint8Array(len);
    if (len > 0) _taSet(out, _taSubarray(src, start, end));
    return out;
  }

  function toArrayBuffer(bytes: Uint8Array): ArrayBuffer {
    const out = new _ArrayBuffer(_taLength(bytes));
    if (bytes.length > 0) {
      _taSet(new _Uint8Array(out), bytes);
    }
    return out;
  }

  function encodeUtf8(str: string): Uint8Array {
    const n = str.length;
    const tmp = new _Uint8Array(n * 3);
    let o = 0;
    for (let i = 0; i < n; i++) {
      const cu = _strCharCodeAt(str, i);
      if (cu < 0x80) {
        tmp[o++] = cu;
      } else if (cu < 0x800) {
        tmp[o++] = 0xc0 | (cu >> 6);
        tmp[o++] = 0x80 | (cu & 0x3f);
      } else if (cu >= 0xd800 && cu <= 0xdbff && i + 1 < n) {
        const next = _strCharCodeAt(str, i + 1);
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
    return copySlice(tmp, 0, o);
  }

  // Strictly ASCII lowercase (so U+212A Kelvin Sign does NOT match 'k').
  function asciiLower(s: string): string {
    let out = "";
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      out += c >= 65 && c <= 90 ? _strFromCharCode(c + 32) : _strFromCharCode(c);
    }
    return out;
  }

  // ---- Strict BufferSource coercion (rejects SharedArrayBuffer and SAB views) ----
  function readBufferSource(v: any, label: string): Uint8Array {
    if (typeof v !== "object" || v === null) {
      throw new _TypeError(label + " must be a BufferSource.");
    }
    if (_isSharedArrayBuffer(v)) {
      throw new _TypeError(label + " cannot be a SharedArrayBuffer.");
    }
    if (_isArrayBuffer(v)) {
      if (_isDetachedArrayBuffer(v)) {
        return new _Uint8Array(0);
      }
      const len = _abByteLength(v);
      const out = new _Uint8Array(len);
      if (len > 0) _taSet(out, new _Uint8Array(v));
      return out;
    }
    if (_isTypedArray(v)) {
      const buf = _taBuffer(v);
      if (_isSharedArrayBuffer(buf)) {
        throw new _TypeError(label + " cannot be a view over a SharedArrayBuffer.");
      }
      if (_isDetachedArrayBuffer(buf)) {
        return new _Uint8Array(0);
      }
      const off = _taByteOffset(v);
      const len = _taByteLength(v);
      const out = new _Uint8Array(len);
      if (len > 0) _taSet(out, new _Uint8Array(buf, off, len));
      return out;
    }
    if (_isDataView(v)) {
      const buf = _dvBuffer(v);
      if (_isSharedArrayBuffer(buf)) {
        throw new _TypeError(label + " cannot be a view over a SharedArrayBuffer.");
      }
      if (_isDetachedArrayBuffer(buf)) {
        return new _Uint8Array(0);
      }
      const off = _dvByteOffset(v);
      const len = _dvByteLength(v);
      const out = new _Uint8Array(len);
      if (len > 0) _taSet(out, new _Uint8Array(buf, off, len));
      return out;
    }
    throw new _TypeError(label + " must be a BufferSource.");
  }

  function readUint8ArrayStrict(v: any, label: string): Uint8Array {
    if (typeof v !== "object" || v === null || _typedArrayTag(v) !== "Uint8Array") {
      throw new _TypeError(label + " must be a Uint8Array.");
    }
    const buf = _taBuffer(v);
    if (_isSharedArrayBuffer(buf)) {
      throw new _TypeError(label + " cannot be a view over a SharedArrayBuffer.");
    }
    if (_isDetachedArrayBuffer(buf)) {
      return new _Uint8Array(0);
    }
    const off = _taByteOffset(v);
    const len = _taByteLength(v);
    const out = new _Uint8Array(len);
    if (len > 0) _taSet(out, new _Uint8Array(buf, off, len));
    return out;
  }

  function toWebIDLUint(v: any, bits: number, enforceRange: boolean): number {
    if (typeof v === "bigint") {
      throw new _TypeError("Cannot convert a BigInt value to a number");
    }
    let n = _Number(v);
    const max = bits === 8 ? 255 : 4294967295;
    if (enforceRange) {
      if (!_isFinite(n)) {
        throw new _TypeError("Value is outside the unsigned integer range.");
      }
      n = _mathTrunc(n);
      if (n < 0 || n > max) {
        throw new _TypeError("Value is outside the unsigned integer range.");
      }
      return n;
    }
    if (!_isFinite(n) || n === 0) return 0;
    const mod = max + 1;
    n = _mathTrunc(n) % mod;
    return n < 0 ? n + mod : n;
  }

  function toWebIDLBool(v: any): boolean {
    return !!v;
  }

  function parseAlgName(alg: any): { name: string; lower: string; obj: any } {
    if (typeof alg === "string") {
      const s = _toWebIDLString(alg);
      return { name: s, lower: asciiLower(s), obj: null };
    }
    if ((typeof alg === "object" && alg !== null) || typeof alg === "function") {
      const rawName = alg.name;
      if (rawName === undefined) {
        throw new _TypeError("Algorithm dictionary requires a 'name' property.");
      }
      const s = _toWebIDLString(rawName);
      return { name: s, lower: asciiLower(s), obj: alg };
    }
    throw new _TypeError("Algorithm must be a string or object.");
  }

  function normHash(hashAlg: any, allowSha3: boolean = false): { id: number; name: string; blockBits: number; byteLen: number } {
    const a = parseAlgName(hashAlg);
    if (a.lower === "sha-1") return { id: HASH_SHA1, name: "SHA-1", blockBits: 512, byteLen: 20 };
    if (a.lower === "sha-256") return { id: HASH_SHA256, name: "SHA-256", blockBits: 512, byteLen: 32 };
    if (a.lower === "sha-384") return { id: HASH_SHA384, name: "SHA-384", blockBits: 1024, byteLen: 48 };
    if (a.lower === "sha-512") return { id: HASH_SHA512, name: "SHA-512", blockBits: 1024, byteLen: 64 };
    if (allowSha3) {
      if (a.lower === "sha3-256") return { id: HASH_SHA3_256, name: "SHA3-256", blockBits: 1088, byteLen: 32 };
      if (a.lower === "sha3-384") return { id: HASH_SHA3_384, name: "SHA3-384", blockBits: 832, byteLen: 48 };
      if (a.lower === "sha3-512") return { id: HASH_SHA3_512, name: "SHA3-512", blockBits: 576, byteLen: 64 };
    }
    throw domErr("NotSupportedError", "Unrecognized hash algorithm: " + a.name);
  }

  function hashInfoById(id: number): { id: number; name: string; blockBits: number; byteLen: number } {
    if (id === HASH_SHA1) return { id: HASH_SHA1, name: "SHA-1", blockBits: 512, byteLen: 20 };
    if (id === HASH_SHA256) return { id: HASH_SHA256, name: "SHA-256", blockBits: 512, byteLen: 32 };
    if (id === HASH_SHA384) return { id: HASH_SHA384, name: "SHA-384", blockBits: 1024, byteLen: 48 };
    if (id === HASH_SHA512) return { id: HASH_SHA512, name: "SHA-512", blockBits: 1024, byteLen: 64 };
    if (id === HASH_SHA3_256) return { id: HASH_SHA3_256, name: "SHA3-256", blockBits: 1088, byteLen: 32 };
    if (id === HASH_SHA3_384) return { id: HASH_SHA3_384, name: "SHA3-384", blockBits: 832, byteLen: 48 };
    if (id === HASH_SHA3_512) return { id: HASH_SHA3_512, name: "SHA3-512", blockBits: 576, byteLen: 64 };
    throw domErr("NotSupportedError", "Unrecognized hash id");
  }

  function normCurve(curve: any): { id: number; name: string; coordBytes: number; fieldBits: number } {
    const s = _toWebIDLString(curve);
    if (s === "P-256") return { id: CRV_P256, name: "P-256", coordBytes: 32, fieldBits: 256 };
    if (s === "P-384") return { id: CRV_P384, name: "P-384", coordBytes: 48, fieldBits: 384 };
    if (s === "P-521") return { id: CRV_P521, name: "P-521", coordBytes: 66, fieldBits: 521 };
    throw domErr("NotSupportedError", "Unrecognized namedCurve: " + s);
  }

  function curveInfoById(id: number): { id: number; name: string; coordBytes: number; fieldBits: number } {
    if (id === CRV_P256) return { id: CRV_P256, name: "P-256", coordBytes: 32, fieldBits: 256 };
    if (id === CRV_P384) return { id: CRV_P384, name: "P-384", coordBytes: 48, fieldBits: 384 };
    if (id === CRV_P521) return { id: CRV_P521, name: "P-521", coordBytes: 66, fieldBits: 521 };
    throw domErr("NotSupportedError", "Unrecognized curve id");
  }

  function normCanonicalAlgName(lower: string): string {
    if (lower === "hmac") return "HMAC";
    if (lower === "aes-cbc") return "AES-CBC";
    if (lower === "aes-ctr") return "AES-CTR";
    if (lower === "aes-gcm") return "AES-GCM";
    if (lower === "aes-kw") return "AES-KW";
    if (lower === "chacha20-poly1305") return "ChaCha20-Poly1305";
    if (lower === "kmac128") return "KMAC128";
    if (lower === "kmac256") return "KMAC256";
    if (lower === "rsassa-pkcs1-v1_5") return "RSASSA-PKCS1-v1_5";
    if (lower === "rsa-pss") return "RSA-PSS";
    if (lower === "rsa-oaep") return "RSA-OAEP";
    if (lower === "ecdsa") return "ECDSA";
    if (lower === "ecdh") return "ECDH";
    if (lower === "ed25519") return "Ed25519";
    if (lower === "x25519") return "X25519";
    if (lower === "ed448") return "Ed448";
    if (lower === "x448") return "X448";
    if (lower === "hkdf") return "HKDF";
    if (lower === "pbkdf2") return "PBKDF2";
    if (lower === "argon2d") return "Argon2d";
    if (lower === "argon2i") return "Argon2i";
    if (lower === "argon2id") return "Argon2id";
    if (lower === "cshake128") return "cSHAKE128";
    if (lower === "cshake256") return "cSHAKE256";
    return "";
  }

  function isAesAlg(name: string): boolean {
    return name === "AES-CBC" || name === "AES-CTR" || name === "AES-GCM" || name === "AES-KW";
  }

  function isKmacAlg(name: string): boolean {
    return name === "KMAC128" || name === "KMAC256";
  }

  function isArgon2Alg(name: string): boolean {
    return name === "Argon2d" || name === "Argon2i" || name === "Argon2id";
  }

  function argon2TypeId(name: string): number {
    if (name === "Argon2d") return ARGON2_TYPE_D;
    if (name === "Argon2i") return ARGON2_TYPE_I;
    return ARGON2_TYPE_ID;
  }

  function isRsaAlg(name: string): boolean {
    return name === "RSASSA-PKCS1-v1_5" || name === "RSA-PSS" || name === "RSA-OAEP";
  }

  function isEcAlg(name: string): boolean {
    return name === "ECDSA" || name === "ECDH";
  }

  function isOkpAlg(name: string): boolean {
    return name === "Ed25519" || name === "X25519" || name === "Ed448" || name === "X448";
  }

  function isOkp448Alg(name: string): boolean {
    return name === "Ed448" || name === "X448";
  }

  function okpAlgId(name: string): number {
    if (name === "Ed25519") return ALG_ED25519_ID;
    if (name === "X25519") return ALG_X25519_ID;
    if (name === "Ed448") return ALG_ED448_ID;
    return ALG_X448_ID;
  }

  function okpCrvId(name: string): number {
    if (name === "Ed25519") return CRV_ED25519;
    if (name === "X25519") return CRV_X25519;
    if (name === "Ed448") return CRV_ED448;
    return CRV_X448;
  }

  function okpKeyBytes(name: string): number {
    if (name === "Ed448") return 57;
    if (name === "X448") return 56;
    return 32;
  }

  function isValidKeyFormat(fmt: string): boolean {
    return (
      fmt === "raw" ||
      fmt === "spki" ||
      fmt === "pkcs8" ||
      fmt === "jwk" ||
      fmt === "raw-public" ||
      fmt === "raw-secret" ||
      fmt === "raw-seed"
    );
  }

  function isLegacyRawOrSecret(fmt: string): boolean {
    return fmt === "raw" || fmt === "raw-secret";
  }

  function isRawOrPublic(fmt: string): boolean {
    return fmt === "raw" || fmt === "raw-public";
  }

  function parseUsageName(s: string): number {
    if (s === "encrypt") return USE_ENCRYPT;
    if (s === "decrypt") return USE_DECRYPT;
    if (s === "sign") return USE_SIGN;
    if (s === "verify") return USE_VERIFY;
    if (s === "deriveKey") return USE_DERIVE_KEY;
    if (s === "deriveBits") return USE_DERIVE_BITS;
    if (s === "wrapKey") return USE_WRAP_KEY;
    if (s === "unwrapKey") return USE_UNWRAP_KEY;
    if (s === "encapsulateKey") return USE_ENCAPSULATE_KEY;
    if (s === "encapsulateBits") return USE_ENCAPSULATE_BITS;
    if (s === "decapsulateKey") return USE_DECAPSULATE_KEY;
    if (s === "decapsulateBits") return USE_DECAPSULATE_BITS;
    throw new _TypeError("Invalid key usage: " + s);
  }

  function parseUsagesSeq(usages: any): number {
    if ((typeof usages !== "object" && typeof usages !== "function") || usages === null) {
      throw new _TypeError("keyUsages must be a sequence.");
    }
    const iterMethod = usages[_symIterator];
    if (typeof iterMethod !== "function") {
      throw new _TypeError("keyUsages must be iterable.");
    }
    const iter = _safeCall(iterMethod, usages);
    let mask = 0;
    while (true) {
      const step = _safeCall(iter.next, iter);
      if (step.done) break;
      mask |= parseUsageName(_toWebIDLString(step.value));
    }
    return mask;
  }

  function allowedUsagesFor(algName: string, keyType: string): number {
    if (algName === "HMAC" || isKmacAlg(algName)) return keyType === "secret" ? USE_SIGN | USE_VERIFY : 0;
    if (algName === "AES-CBC" || algName === "AES-CTR" || algName === "AES-GCM" || algName === "ChaCha20-Poly1305") {
      return keyType === "secret" ? USE_ENCRYPT | USE_DECRYPT | USE_WRAP_KEY | USE_UNWRAP_KEY : 0;
    }
    if (algName === "AES-KW") {
      return keyType === "secret" ? USE_WRAP_KEY | USE_UNWRAP_KEY : 0;
    }
    if (algName === "RSASSA-PKCS1-v1_5" || algName === "RSA-PSS" || algName === "ECDSA") {
      return keyType === "private" ? USE_SIGN : keyType === "public" ? USE_VERIFY : 0;
    }
    if (algName === "RSA-OAEP") {
      return keyType === "public"
        ? USE_ENCRYPT | USE_WRAP_KEY
        : keyType === "private"
          ? USE_DECRYPT | USE_UNWRAP_KEY
          : 0;
    }
    if (algName === "ECDH" || algName === "X25519" || algName === "X448") {
      return keyType === "private" ? USE_DERIVE_KEY | USE_DERIVE_BITS : 0;
    }
    if (algName === "Ed25519" || algName === "Ed448") {
      return keyType === "private" ? USE_SIGN : keyType === "public" ? USE_VERIFY : 0;
    }
    if (algName === "HKDF" || algName === "PBKDF2" || isArgon2Alg(algName)) {
      return keyType === "secret" ? USE_DERIVE_KEY | USE_DERIVE_BITS : 0;
    }
    return 0;
  }

  function validateUsages(algName: string, keyType: string, mask: number, allowEmpty: boolean): void {
    if (!allowEmpty && mask === 0) {
      throw domErr("SyntaxError", "Usages cannot be empty when creating a key.");
    }
    const allowed = allowedUsagesFor(algName, keyType);
    if ((mask & ~allowed) !== 0) {
      throw domErr("SyntaxError", "Cannot create a key using the specified key usages.");
    }
  }

  function maskToUsagesArray(mask: number): string[] {
    const out: string[] = [];
    for (let i = 0; i < USAGE_ORDER.length; i++) {
      const entry = USAGE_ORDER[i];
      if ((mask & entry[0]) !== 0) {
        _arrSet(out, out.length, entry[1]);
      }
    }
    return out;
  }

  function requireUsage(st: any, bit: number, opName: string): void {
    if ((st.usagesMask & bit) === 0) {
      throw domErr("InvalidAccessError", "key does not match " + opName + " usage.");
    }
  }

  function requireKeyAlg(st: any, algName: string): void {
    if (st.algName !== algName) {
      throw domErr("InvalidAccessError", "Key algorithm does not match operation.");
    }
  }

  // ---- Key algorithm object builder (fresh copy per CryptoKey, cached on the key) ----
  function buildKeyAlgObj(spec: any): any {
    const name = spec.name;
    if (name === "HMAC") {
      return {
        name: "HMAC",
        hash: { name: hashInfoById(spec.hashId).name },
        length: spec.length,
      };
    }
    if (isAesAlg(name) || isKmacAlg(name)) {
      return { name, length: spec.length };
    }
    if (isRsaAlg(name)) {
      return {
        name,
        modulusLength: spec.modulusLength,
        publicExponent: copyBytes(spec.publicExponent),
        hash: { name: hashInfoById(spec.hashId).name },
      };
    }
    if (isEcAlg(name)) {
      return { name, namedCurve: curveInfoById(spec.curveId).name };
    }
    return { name };
  }

  function cloneAlgSpec(spec: any): any {
    const out: any = { name: spec.name };
    if (spec.hashId !== undefined) out.hashId = spec.hashId;
    if (spec.length !== undefined) out.length = spec.length;
    if (spec.modulusLength !== undefined) out.modulusLength = spec.modulusLength;
    if (spec.publicExponent !== undefined) out.publicExponent = copyBytes(spec.publicExponent);
    if (spec.curveId !== undefined) out.curveId = spec.curveId;
    return out;
  }

  function expectedJwkAlg(spec: any): string {
    const n = spec.name;
    if (n === "HMAC") {
      if (spec.hashId === HASH_SHA1) return "HS1";
      if (spec.hashId === HASH_SHA256) return "HS256";
      if (spec.hashId === HASH_SHA384) return "HS384";
      if (spec.hashId === HASH_SHA512) return "HS512";
      if (spec.hashId === HASH_SHA3_256) return "HS3-256";
      if (spec.hashId === HASH_SHA3_384) return "HS3-384";
      if (spec.hashId === HASH_SHA3_512) return "HS3-512";
    }
    if (n === "AES-CBC") return "A" + spec.length + "CBC";
    if (n === "AES-CTR") return "A" + spec.length + "CTR";
    if (n === "AES-GCM") return "A" + spec.length + "GCM";
    if (n === "AES-KW") return "A" + spec.length + "KW";
    if (n === "ChaCha20-Poly1305") return "C20P";
    if (n === "KMAC128") return "K128";
    if (n === "KMAC256") return "K256";
    if (n === "RSASSA-PKCS1-v1_5") {
      if (spec.hashId === HASH_SHA1) return "RS1";
      if (spec.hashId === HASH_SHA256) return "RS256";
      if (spec.hashId === HASH_SHA384) return "RS384";
      if (spec.hashId === HASH_SHA512) return "RS512";
    }
    if (n === "RSA-PSS") {
      if (spec.hashId === HASH_SHA1) return "PS1";
      if (spec.hashId === HASH_SHA256) return "PS256";
      if (spec.hashId === HASH_SHA384) return "PS384";
      if (spec.hashId === HASH_SHA512) return "PS512";
    }
    if (n === "RSA-OAEP") {
      if (spec.hashId === HASH_SHA1) return "RSA-OAEP";
      if (spec.hashId === HASH_SHA256) return "RSA-OAEP-256";
      if (spec.hashId === HASH_SHA384) return "RSA-OAEP-384";
      if (spec.hashId === HASH_SHA512) return "RSA-OAEP-512";
    }
    if (n === "ECDSA") {
      if (spec.curveId === CRV_P256) return "ES256";
      if (spec.curveId === CRV_P384) return "ES384";
      if (spec.curveId === CRV_P521) return "ES512";
    }
    if (n === "Ed25519") return "Ed25519";
    if (n === "Ed448") return "Ed448";
    return "";
  }

  function isValidJwkUsageMatch(algName: string, keyType: string, useStr: string): boolean {
    if (useStr === "sig") {
      return (
        algName === "HMAC" ||
        isKmacAlg(algName) ||
        algName === "RSASSA-PKCS1-v1_5" ||
        algName === "RSA-PSS" ||
        algName === "ECDSA" ||
        algName === "Ed25519" ||
        algName === "Ed448"
      );
    }
    if (useStr === "enc") {
      return (
        isAesAlg(algName) ||
        algName === "ChaCha20-Poly1305" ||
        algName === "RSA-OAEP" ||
        algName === "ECDH" ||
        algName === "X25519" ||
        algName === "X448"
      );
    }
    void keyType;
    return false;
  }

  function parsePackedJwk(packed: Uint8Array): any {
    const kty = _readU32Le(packed, 0);
    const crv = _readU32Le(packed, 4);
    const isPrivate = _readU32Le(packed, 8) !== 0;
    const hasExt = _readU32Le(packed, 12) !== 0;
    const extVal = _readU32Le(packed, 16) !== 0;
    const hasUsages = _readU32Le(packed, 20) !== 0;
    const usagesMask = _readU32Le(packed, 24);
    const fcount = _readU32Le(packed, 28);
    let off = 32;
    let algStr: string | null = null;
    let useStr: string | null = null;
    const fields: any[] = [];
    for (let i = 0; i < fcount; i++) {
      const tag = _readU32Le(packed, off);
      const flen = _readU32Le(packed, off + 4);
      off += 8;
      const val = copySlice(packed, off, off + flen);
      off += flen;
      if (tag === JWK_F_ALG) {
        algStr = _decodeUtf8Bytes(val);
      } else if (tag === JWK_F_USE) {
        useStr = _decodeUtf8Bytes(val);
      } else {
        _arrPush(fields, [tag, val]);
      }
    }
    return { kty, crv, isPrivate, hasExt, extVal, hasUsages, usagesMask, algStr, useStr, fields };
  }

  function buildPackedJwk(
    kty: number,
    crv: number,
    isPrivate: boolean,
    extVal: boolean,
    usagesMask: number,
    algStr: string,
    rawFields: any[]
  ): Uint8Array {
    const items: any[] = [];
    if (algStr !== "") {
      _arrPush(items, [JWK_F_ALG, encodeUtf8(algStr)]);
    }
    for (let i = 0; i < rawFields.length; i++) {
      _arrPush(items, rawFields[i]);
    }
    let total = 32;
    for (let i = 0; i < items.length; i++) {
      total += 8 + items[i][1].length;
    }
    const out = new _Uint8Array(total);
    writeU32Le(out, 0, kty);
    writeU32Le(out, 4, crv);
    writeU32Le(out, 8, isPrivate ? 1 : 0);
    writeU32Le(out, 12, 1);
    writeU32Le(out, 16, extVal ? 1 : 0);
    writeU32Le(out, 20, 1);
    writeU32Le(out, 24, usagesMask);
    writeU32Le(out, 28, items.length);
    let off = 32;
    for (let i = 0; i < items.length; i++) {
      const tag = items[i][0];
      const bytes = items[i][1];
      writeU32Le(out, off, tag);
      writeU32Le(out, off + 4, bytes.length);
      off += 8;
      if (bytes.length > 0) {
        _taSet(out, bytes, off);
        off += bytes.length;
      }
    }
    return out;
  }

  function findJwkField(fields: any[], tag: number): Uint8Array | null {
    for (let i = 0; i < fields.length; i++) {
      if (fields[i][0] === tag) return fields[i][1];
    }
    return null;
  }

  function packFieldList(fields: any[]): { buf: Uint8Array; count: number } {
    let total = 0;
    for (let i = 0; i < fields.length; i++) {
      total += 8 + fields[i][1].length;
    }
    const buf = new _Uint8Array(total);
    let off = 0;
    for (let i = 0; i < fields.length; i++) {
      writeU32Le(buf, off, fields[i][0]);
      writeU32Le(buf, off + 4, fields[i][1].length);
      off += 8;
      if (fields[i][1].length > 0) {
        _taSet(buf, fields[i][1], off);
        off += fields[i][1].length;
      }
    }
    return { buf, count: fields.length };
  }

  function unpackFieldList(buf: Uint8Array, count: number): any[] {
    const out: any[] = [];
    let off = 0;
    for (let i = 0; i < count; i++) {
      const tag = _readU32Le(buf, off);
      const len = _readU32Le(buf, off + 4);
      off += 8;
      _arrPush(out, [tag, copySlice(buf, off, off + len)]);
      off += len;
    }
    return out;
  }

  function validateJwkMeta(
    parsed: any,
    spec: any,
    expectedKeyType: string,
    reqExtractable: boolean,
    reqUsages: number
  ): void {
    const expAlg = expectedJwkAlg(spec);
    if (parsed.algStr !== null && expAlg !== "" && parsed.algStr !== expAlg) {
      const okAlias =
        ((spec.name === "Ed25519" || spec.name === "Ed448") && parsed.algStr === "EdDSA") ||
        (spec.name === "KMAC128" && parsed.algStr === "KMAC128") ||
        (spec.name === "KMAC256" && parsed.algStr === "KMAC256");
      if (!okAlias) {
        throw domErr("DataError", "JWK 'alg' member does not match algorithm.");
      }
    }
    if (parsed.useStr !== null && !isValidJwkUsageMatch(spec.name, expectedKeyType, parsed.useStr)) {
      throw domErr("DataError", "JWK 'use' member is incompatible with algorithm.");
    }
    if (parsed.hasExt && !parsed.extVal && reqExtractable) {
      throw domErr("DataError", "JWK 'ext' is false, cannot import as extractable.");
    }
    if (parsed.hasUsages && (reqUsages & ~parsed.usagesMask) !== 0) {
      throw domErr("DataError", "Requested usages are not a subset of JWK 'key_ops'.");
    }
  }

  // ---- WebIDL CryptoKey ----
  const _cryptoKeyState = new _WeakMap();
  const _cryptoKeyToken = W.objectCreate(null);

  function CryptoKey(this: any): void {
    if (arguments.length >= 2 && arguments[0] === _cryptoKeyToken) {
      _wmSet(_cryptoKeyState, this, arguments[1]);
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(CryptoKey, "CryptoKey", _ObjectProto);
  _defineProperty(CryptoKey, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function createCryptoKey(
    type: string,
    extractable: boolean,
    algSpec: any,
    usagesMask: number,
    material: Uint8Array,
    extra: any = null
  ): any {
    const st: any = {
      type,
      extractable: !!extractable,
      algName: algSpec.name,
      algSpec: cloneAlgSpec(algSpec),
      algObj: buildKeyAlgObj(algSpec),
      usagesMask,
      usagesObj: maskToUsagesArray(usagesMask),
      material,
      extra,
    };
    return new CryptoKey(_cryptoKeyToken, st);
  }

  function requireCryptoKey(v: any, label: string): any {
    const st = _wmGet(_cryptoKeyState, v);
    if (st === undefined) {
      throw new _TypeError(label + " is not of type 'CryptoKey'.");
    }
    return st;
  }

  _defineWebGetter(CryptoKey.prototype, "type", function (this: any): string {
    return requireCryptoKey(this, "this").type;
  });
  _defineWebGetter(CryptoKey.prototype, "extractable", function (this: any): boolean {
    return requireCryptoKey(this, "this").extractable;
  });
  _defineWebGetter(CryptoKey.prototype, "algorithm", function (this: any): any {
    return requireCryptoKey(this, "this").algObj;
  });
  _defineWebGetter(CryptoKey.prototype, "usages", function (this: any): string[] {
    return requireCryptoKey(this, "this").usagesObj;
  });

  // ---- Derive length validation helpers ----
  function checkAesLength(len: number): void {
    if (len !== 128 && len !== 192 && len !== 256) {
      throw domErr("OperationError", "AES key length must be 128, 192, or 256 bits.");
    }
  }

  function checkRsaModExp(algObj: any): { modBits: number; pubExp: Uint8Array } {
    const modBits = toWebIDLUint(algObj.modulusLength, 32, true);
    if (modBits < 256 || modBits > 16384 || (modBits & 7) !== 0) {
      throw domErr("OperationError", "Invalid RSA modulusLength.");
    }
    const pubExp = readUint8ArrayStrict(algObj.publicExponent, "publicExponent");
    let firstNz = 0;
    while (firstNz < pubExp.length && pubExp[firstNz] === 0) firstNz++;
    if (
      firstNz >= pubExp.length ||
      (pubExp[pubExp.length - 1] & 1) === 0 ||
      (pubExp.length - firstNz === 1 && pubExp[firstNz] < 3)
    ) {
      throw domErr("OperationError", "Invalid RSA publicExponent.");
    }
    return { modBits, pubExp };
  }

  function readAesParams(a: any): { tagBits: number; iv: Uint8Array; aad: Uint8Array; ctrBits: number } {
    if (!a.obj) {
      throw new _TypeError("AES params must be an object.");
    }
    if (a.lower === "aes-gcm") {
      const iv = readBufferSource(a.obj.iv, "AesGcmParams.iv");
      if (iv.length === 0) throw domErr("OperationError", "AES-GCM iv must not be empty.");
      const aad =
        a.obj.additionalData !== undefined
          ? readBufferSource(a.obj.additionalData, "AesGcmParams.additionalData")
          : new _Uint8Array(0);
      const tagBits = a.obj.tagLength !== undefined ? toWebIDLUint(a.obj.tagLength, 8, true) : 128;
      if (
        tagBits !== 32 &&
        tagBits !== 64 &&
        tagBits !== 96 &&
        tagBits !== 104 &&
        tagBits !== 112 &&
        tagBits !== 120 &&
        tagBits !== 128
      ) {
        throw domErr("OperationError", "Invalid AES-GCM tagLength.");
      }
      return { tagBits, iv, aad, ctrBits: 0 };
    }
    if (a.lower === "aes-cbc") {
      const iv = readBufferSource(a.obj.iv, "AesCbcParams.iv");
      if (iv.length !== 16) throw domErr("OperationError", "AES-CBC iv must be 16 bytes.");
      return { tagBits: 0, iv, aad: new _Uint8Array(0), ctrBits: 0 };
    }
    if (a.lower === "aes-ctr") {
      const iv = readBufferSource(a.obj.counter, "AesCtrParams.counter");
      if (iv.length !== 16) throw domErr("OperationError", "AES-CTR counter must be 16 bytes.");
      const ctrBits = toWebIDLUint(a.obj.length, 8, true);
      if (ctrBits === 0 || ctrBits > 128) {
        throw domErr("OperationError", "AES-CTR length must be between 1 and 128.");
      }
      return { tagBits: 0, iv, aad: new _Uint8Array(0), ctrBits };
    }
    throw domErr("NotSupportedError", "Unsupported AES algorithm.");
  }

  function readChachaParams(a: any): { iv: Uint8Array; aad: Uint8Array } {
    if (!a.obj) {
      throw new _TypeError("ChaCha20Poly1305Params must be an object.");
    }
    const iv = readBufferSource(a.obj.iv, "ChaCha20Poly1305Params.iv");
    if (iv.length !== 12) {
      throw domErr("OperationError", "ChaCha20-Poly1305 iv must be 12 bytes.");
    }
    const aad =
      a.obj.additionalData !== undefined
        ? readBufferSource(a.obj.additionalData, "ChaCha20Poly1305Params.additionalData")
        : new _Uint8Array(0);
    if (a.obj.tagLength !== undefined) {
      const tagBits = toWebIDLUint(a.obj.tagLength, 8, true);
      if (tagBits !== 128) {
        throw domErr("OperationError", "ChaCha20-Poly1305 tagLength must be 128.");
      }
    }
    return { iv, aad };
  }

  function readKmacParams(a: any): { outBytes: number; custom: Uint8Array } {
    if (!a.obj || a.obj.length === undefined) {
      // Fall through to check outputLength (WebCrypto modern-algos uses `outputLength` or `length`).
    }
    if (!a.obj) {
      throw new _TypeError("KmacParams must be an object.");
    }
    const rawLen = a.obj.outputLength !== undefined ? a.obj.outputLength : a.obj.length;
    if (rawLen === undefined) {
      throw new _TypeError("KmacParams requires outputLength.");
    }
    const outBits = toWebIDLUint(rawLen, 32, true);
    if ((outBits & 7) !== 0) {
      throw domErr("OperationError", "KMAC outputLength must be a multiple of 8 bits.");
    }
    const custom =
      a.obj.customization !== undefined
        ? readBufferSource(a.obj.customization, "KmacParams.customization")
        : new _Uint8Array(0);
    return { outBytes: outBits / 8, custom };
  }

  function readEd448Context(a: any): Uint8Array {
    if (!a.obj || a.obj.context === undefined) {
      return new _Uint8Array(0);
    }
    const ctx = readBufferSource(a.obj.context, "Ed448Params.context");
    if (ctx.length > 255) {
      throw domErr("OperationError", "Ed448 context length must not exceed 255 bytes.");
    }
    return ctx;
  }

  function normDerivedKeyAlg(derivedAlg: any): { algName: string; spec: any } {
    const a = parseAlgName(derivedAlg);
    const canon = normCanonicalAlgName(a.lower);
    if (isAesAlg(canon)) {
      if (!a.obj) throw new _TypeError("Derived key algorithm requires length.");
      const len = toWebIDLUint(a.obj.length, 16, true);
      checkAesLength(len);
      return { algName: canon, spec: { name: canon, length: len } };
    }
    if (canon === "ChaCha20-Poly1305") {
      return { algName: canon, spec: { name: canon, length: 256 } };
    }
    if (canon === "HMAC") {
      if (!a.obj) throw new _TypeError("HMAC derived key algorithm requires hash.");
      const h = normHash(a.obj.hash, true);
      const len = a.obj.length !== undefined ? toWebIDLUint(a.obj.length, 32, true) : h.blockBits;
      if (len === 0) throw domErr("OperationError", "HMAC key length must be > 0.");
      return { algName: "HMAC", spec: { name: "HMAC", hashId: h.id, length: len } };
    }
    if (isKmacAlg(canon)) {
      const defLen = canon === "KMAC128" ? 128 : 256;
      const len = a.obj && a.obj.length !== undefined ? toWebIDLUint(a.obj.length, 32, true) : defLen;
      if (len === 0) throw domErr("OperationError", canon + " key length must be > 0.");
      return { algName: canon, spec: { name: canon, length: len } };
    }
    throw domErr("NotSupportedError", "Unsupported derivedKeyAlgorithm: " + a.name);
  }

  // ---- SubtleCrypto core operations ----
  function subtleDigest(algorithm: any, data: any): ArrayBuffer {
    const a = parseAlgName(algorithm);
    if (a.lower === "cshake128" || a.lower === "cshake256") {
      if (!a.obj) throw new _TypeError("CShakeParams must be an object.");
      const rawOutLen = a.obj.outputLength !== undefined ? a.obj.outputLength : a.obj.length;
      if (rawOutLen === undefined) {
        throw new _TypeError("CShakeParams requires outputLength.");
      }
      const outBits = toWebIDLUint(rawOutLen, 32, true);
      if ((outBits & 7) !== 0) {
        throw domErr("OperationError", "cSHAKE outputLength must be a multiple of 8 bits.");
      }
      const fnName =
        a.obj.functionName !== undefined
          ? readBufferSource(a.obj.functionName, "CShakeParams.functionName")
          : new _Uint8Array(0);
      const custom =
        a.obj.customization !== undefined
          ? readBufferSource(a.obj.customization, "CShakeParams.customization")
          : new _Uint8Array(0);
      const buf = readBufferSource(data, "data");
      const outBytes = outBits / 8;
      if (outBytes === 0) return new _ArrayBuffer(0);
      const is256 = a.lower === "cshake256" ? 1 : 0;
      return toArrayBuffer(
        dispatch(OP_CSHAKE, packReq([is256, outBytes], [fnName, custom, buf]), "cSHAKE digest failed")
      );
    }
    const h = normHash(a.obj || a.name, true);
    const buf = readBufferSource(data, "data");
    const out = dispatch(OP_DIGEST, packReq([h.id], [buf]), "digest failed");
    return toArrayBuffer(out);
  }

  function subtleEncrypt(algorithm: any, key: any, data: any): ArrayBuffer {
    const a = parseAlgName(algorithm);
    const kst = requireCryptoKey(key, "key");
    const canon = normCanonicalAlgName(a.lower);
    if (
      canon !== "AES-GCM" &&
      canon !== "AES-CBC" &&
      canon !== "AES-CTR" &&
      canon !== "ChaCha20-Poly1305" &&
      canon !== "RSA-OAEP"
    ) {
      throw domErr("NotSupportedError", "Algorithm does not support encrypt: " + a.name);
    }
    requireKeyAlg(kst, canon);
    requireUsage(kst, USE_ENCRYPT, "encrypt");
    const pt = readBufferSource(data, "data");

    if (canon === "AES-GCM") {
      const p = readAesParams(a);
      return toArrayBuffer(
        dispatch(OP_AES_GCM_ENC, packReq([p.tagBits], [kst.material, p.iv, p.aad, pt]), "AES-GCM encrypt failed")
      );
    }
    if (canon === "AES-CBC") {
      const p = readAesParams(a);
      return toArrayBuffer(
        dispatch(OP_AES_CBC_ENC, packReq([], [kst.material, p.iv, pt]), "AES-CBC encrypt failed")
      );
    }
    if (canon === "AES-CTR") {
      const p = readAesParams(a);
      return toArrayBuffer(
        dispatch(OP_AES_CTR_CRYPT, packReq([p.ctrBits], [kst.material, p.iv, pt]), "AES-CTR encrypt failed")
      );
    }
    if (canon === "ChaCha20-Poly1305") {
      const p = readChachaParams(a);
      return toArrayBuffer(
        dispatch(OP_CHACHA20_POLY1305_ENC, packReq([], [kst.material, p.iv, p.aad, pt]), "ChaCha20-Poly1305 encrypt failed")
      );
    }
    const label =
      a.obj && a.obj.label !== undefined ? readBufferSource(a.obj.label, "RsaOaepParams.label") : new _Uint8Array(0);
    return toArrayBuffer(
      dispatch(
        OP_RSA_OAEP_ENC,
        packReq([kst.algSpec.hashId], [label, kst.material, pt]),
        "RSA-OAEP encrypt failed"
      )
    );
  }

  function subtleDecrypt(algorithm: any, key: any, data: any): ArrayBuffer {
    const a = parseAlgName(algorithm);
    const kst = requireCryptoKey(key, "key");
    const canon = normCanonicalAlgName(a.lower);
    if (
      canon !== "AES-GCM" &&
      canon !== "AES-CBC" &&
      canon !== "AES-CTR" &&
      canon !== "ChaCha20-Poly1305" &&
      canon !== "RSA-OAEP"
    ) {
      throw domErr("NotSupportedError", "Algorithm does not support decrypt: " + a.name);
    }
    requireKeyAlg(kst, canon);
    requireUsage(kst, USE_DECRYPT, "decrypt");
    const ct = readBufferSource(data, "data");

    if (canon === "AES-GCM") {
      const p = readAesParams(a);
      return toArrayBuffer(
        dispatch(OP_AES_GCM_DEC, packReq([p.tagBits], [kst.material, p.iv, p.aad, ct]), "AES-GCM decrypt failed")
      );
    }
    if (canon === "AES-CBC") {
      const p = readAesParams(a);
      return toArrayBuffer(
        dispatch(OP_AES_CBC_DEC, packReq([], [kst.material, p.iv, ct]), "AES-CBC decrypt failed")
      );
    }
    if (canon === "AES-CTR") {
      const p = readAesParams(a);
      return toArrayBuffer(
        dispatch(OP_AES_CTR_CRYPT, packReq([p.ctrBits], [kst.material, p.iv, ct]), "AES-CTR decrypt failed")
      );
    }
    if (canon === "ChaCha20-Poly1305") {
      const p = readChachaParams(a);
      return toArrayBuffer(
        dispatch(OP_CHACHA20_POLY1305_DEC, packReq([], [kst.material, p.iv, p.aad, ct]), "ChaCha20-Poly1305 decrypt failed")
      );
    }
    const label =
      a.obj && a.obj.label !== undefined ? readBufferSource(a.obj.label, "RsaOaepParams.label") : new _Uint8Array(0);
    return toArrayBuffer(
      dispatch(
        OP_RSA_OAEP_DEC,
        packReq([kst.algSpec.hashId], [label, kst.material, ct]),
        "RSA-OAEP decrypt failed"
      )
    );
  }

  function subtleSign(algorithm: any, key: any, data: any): ArrayBuffer {
    const a = parseAlgName(algorithm);
    const kst = requireCryptoKey(key, "key");
    const canon = normCanonicalAlgName(a.lower);
    if (
      canon !== "HMAC" &&
      !isKmacAlg(canon) &&
      canon !== "RSASSA-PKCS1-v1_5" &&
      canon !== "RSA-PSS" &&
      canon !== "ECDSA" &&
      canon !== "Ed25519" &&
      canon !== "Ed448"
    ) {
      throw domErr("NotSupportedError", "Algorithm does not support sign: " + a.name);
    }
    requireKeyAlg(kst, canon);
    requireUsage(kst, USE_SIGN, "sign");
    const msg = readBufferSource(data, "data");

    if (canon === "HMAC") {
      return toArrayBuffer(
        dispatch(OP_HMAC_SIGN, packReq([kst.algSpec.hashId], [kst.material, msg]), "HMAC sign failed")
      );
    }
    if (isKmacAlg(canon)) {
      const p = readKmacParams(a);
      const is256 = canon === "KMAC256" ? 1 : 0;
      if (p.outBytes === 0) return new _ArrayBuffer(0);
      return toArrayBuffer(
        dispatch(OP_KMAC_SIGN, packReq([is256, p.outBytes], [kst.material, p.custom, msg]), canon + " sign failed")
      );
    }
    if (canon === "RSASSA-PKCS1-v1_5") {
      return toArrayBuffer(
        dispatch(
          OP_RSA_SIGN,
          packReq([0, kst.algSpec.hashId, 0], [kst.material, msg]),
          "RSASSA-PKCS1-v1_5 sign failed"
        )
      );
    }
    if (canon === "RSA-PSS") {
      if (!a.obj || a.obj.saltLength === undefined) {
        throw new _TypeError("RsaPssParams requires saltLength.");
      }
      const saltLen = toWebIDLUint(a.obj.saltLength, 32, false);
      return toArrayBuffer(
        dispatch(
          OP_RSA_SIGN,
          packReq([1, kst.algSpec.hashId, saltLen], [kst.material, msg]),
          "RSA-PSS sign failed"
        )
      );
    }
    if (canon === "ECDSA") {
      if (!a.obj) throw new _TypeError("EcdsaParams requires hash.");
      const h = normHash(a.obj.hash, false);
      return toArrayBuffer(
        dispatch(OP_EC_SIGN, packReq([kst.algSpec.curveId, h.id], [kst.material, msg]), "ECDSA sign failed")
      );
    }
    if (canon === "Ed448") {
      const ctx = readEd448Context(a);
      return toArrayBuffer(dispatch(OP_ED448_SIGN, packReq([], [kst.material, ctx, msg]), "Ed448 sign failed"));
    }
    return toArrayBuffer(dispatch(OP_ED25519_SIGN, packReq([], [kst.material, msg]), "Ed25519 sign failed"));
  }

  function subtleVerify(algorithm: any, key: any, signature: any, data: any): boolean {
    const a = parseAlgName(algorithm);
    const kst = requireCryptoKey(key, "key");
    const canon = normCanonicalAlgName(a.lower);
    if (
      canon !== "HMAC" &&
      !isKmacAlg(canon) &&
      canon !== "RSASSA-PKCS1-v1_5" &&
      canon !== "RSA-PSS" &&
      canon !== "ECDSA" &&
      canon !== "Ed25519" &&
      canon !== "Ed448"
    ) {
      throw domErr("NotSupportedError", "Algorithm does not support verify: " + a.name);
    }
    requireKeyAlg(kst, canon);
    requireUsage(kst, USE_VERIFY, "verify");
    const sig = readBufferSource(signature, "signature");
    const msg = readBufferSource(data, "data");

    let res: Uint8Array;
    if (canon === "HMAC") {
      res = dispatch(OP_HMAC_VERIFY, packReq([kst.algSpec.hashId], [kst.material, sig, msg]), "HMAC verify failed");
    } else if (isKmacAlg(canon)) {
      const p = readKmacParams(a);
      const is256 = canon === "KMAC256" ? 1 : 0;
      res = dispatch(OP_KMAC_VERIFY, packReq([is256, p.outBytes], [kst.material, p.custom, sig, msg]), canon + " verify failed");
    } else if (canon === "RSASSA-PKCS1-v1_5") {
      res = dispatch(
        OP_RSA_VERIFY,
        packReq([0, kst.algSpec.hashId, 0], [kst.material, sig, msg]),
        "RSASSA-PKCS1-v1_5 verify failed"
      );
    } else if (canon === "RSA-PSS") {
      if (!a.obj || a.obj.saltLength === undefined) {
        throw new _TypeError("RsaPssParams requires saltLength.");
      }
      const saltLen = toWebIDLUint(a.obj.saltLength, 32, false);
      res = dispatch(
        OP_RSA_VERIFY,
        packReq([1, kst.algSpec.hashId, saltLen], [kst.material, sig, msg]),
        "RSA-PSS verify failed"
      );
    } else if (canon === "ECDSA") {
      if (!a.obj) throw new _TypeError("EcdsaParams requires hash.");
      const h = normHash(a.obj.hash, false);
      res = dispatch(
        OP_EC_VERIFY,
        packReq([kst.algSpec.curveId, h.id], [kst.material, sig, msg]),
        "ECDSA verify failed"
      );
    } else if (canon === "Ed448") {
      const ctx = readEd448Context(a);
      res = dispatch(OP_ED448_VERIFY, packReq([], [kst.material, ctx, sig, msg]), "Ed448 verify failed");
    } else {
      res = dispatch(OP_ED25519_VERIFY, packReq([], [kst.material, sig, msg]), "Ed25519 verify failed");
    }
    return res.length > 0 && res[0] === 1;
  }

  function subtleDeriveBytes(algorithm: any, baseKey: any, length: any, forDeriveKey: boolean): Uint8Array {
    const a = parseAlgName(algorithm);
    const kst = requireCryptoKey(baseKey, "baseKey");
    const canon = normCanonicalAlgName(a.lower);
    if (canon !== "ECDH" && canon !== "X25519" && canon !== "X448" && canon !== "HKDF" && canon !== "PBKDF2" && !isArgon2Alg(canon)) {
      throw domErr("NotSupportedError", "Algorithm does not support deriveBits: " + a.name);
    }
    requireKeyAlg(kst, canon);
    requireUsage(kst, forDeriveKey ? USE_DERIVE_KEY : USE_DERIVE_BITS, forDeriveKey ? "deriveKey" : "deriveBits");

    const hasLen = length !== undefined && length !== null;
    const reqBits = hasLen ? toWebIDLUint(length, 32, true) : 0;

    if (canon === "ECDH") {
      if (!a.obj) throw new _TypeError("EcdhKeyDeriveParams requires public key.");
      const pubSt = requireCryptoKey(a.obj.public, "public");
      if (pubSt.type !== "public") {
        throw domErr("InvalidAccessError", "ECDH public key must be of type 'public'.");
      }
      requireKeyAlg(pubSt, "ECDH");
      if (pubSt.algSpec.curveId !== kst.algSpec.curveId) {
        throw domErr("InvalidAccessError", "ECDH namedCurve mismatch.");
      }
      const cInfo = curveInfoById(kst.algSpec.curveId);
      if (hasLen && reqBits === 0) return new _Uint8Array(0);
      if (hasLen && reqBits > cInfo.coordBytes * 8) {
        throw domErr("OperationError", "Requested ECDH bits exceed curve field size.");
      }
      const full = dispatch(
        OP_EC_DERIVE_BITS,
        packReq([kst.algSpec.curveId], [kst.material, pubSt.material]),
        "ECDH deriveBits failed"
      );
      if (!hasLen) return full;
      const outBytes = _mathCeil(reqBits / 8);
      const sliced = copySlice(full, 0, outBytes);
      const remBits = reqBits & 7;
      if (remBits !== 0 && sliced.length > 0) {
        sliced[sliced.length - 1] &= (0xff << (8 - remBits)) & 0xff;
      }
      return sliced;
    }

    if (canon === "X25519" || canon === "X448") {
      if (!a.obj) throw new _TypeError("EcdhKeyDeriveParams requires public key.");
      const pubSt = requireCryptoKey(a.obj.public, "public");
      if (pubSt.type !== "public") {
        throw domErr("InvalidAccessError", canon + " public key must be of type 'public'.");
      }
      requireKeyAlg(pubSt, canon);
      const maxBits = canon === "X448" ? 448 : 256;
      if (hasLen && reqBits === 0) return new _Uint8Array(0);
      if (hasLen && reqBits > maxBits) {
        throw domErr("OperationError", "Requested " + canon + " bits exceed " + maxBits + ".");
      }
      const op = canon === "X448" ? OP_X448_DERIVE : OP_X25519_DERIVE;
      const full = dispatch(op, packReq([], [kst.material, pubSt.material]), canon + " deriveBits failed");
      if (!hasLen) return full;
      const outBytes = _mathCeil(reqBits / 8);
      const sliced = copySlice(full, 0, outBytes);
      const remBits = reqBits & 7;
      if (remBits !== 0 && sliced.length > 0) {
        sliced[sliced.length - 1] &= (0xff << (8 - remBits)) & 0xff;
      }
      return sliced;
    }

    if (canon === "HKDF") {
      if (!hasLen) throw domErr("OperationError", "HKDF deriveBits requires non-null length.");
      if ((reqBits & 7) !== 0) throw domErr("OperationError", "HKDF length must be a multiple of 8.");
      if (!a.obj) throw new _TypeError("HkdfParams must be an object.");
      const h = normHash(a.obj.hash, true);
      const salt = readBufferSource(a.obj.salt, "HkdfParams.salt");
      const info = readBufferSource(a.obj.info, "HkdfParams.info");
      if (reqBits === 0) return new _Uint8Array(0);
      return dispatch(
        OP_HKDF_DERIVE,
        packReq([h.id, reqBits / 8], [kst.material, salt, info]),
        "HKDF deriveBits failed"
      );
    }

    if (isArgon2Alg(canon)) {
      if (!hasLen) throw domErr("OperationError", canon + " deriveBits requires non-null length.");
      if ((reqBits & 7) !== 0) throw domErr("OperationError", canon + " length must be a multiple of 8.");
      if (reqBits < 32) throw domErr("OperationError", canon + " length must be at least 32 bits.");
      if (!a.obj) throw new _TypeError("Argon2Params must be an object.");
      const nonce = readBufferSource(a.obj.nonce, "Argon2Params.nonce");
      const parallelism = toWebIDLUint(a.obj.parallelism, 32, true);
      const memory = toWebIDLUint(a.obj.memory, 32, true);
      const passes = toWebIDLUint(a.obj.passes, 32, true);
      const version = a.obj.version !== undefined ? toWebIDLUint(a.obj.version, 8, true) : ARGON2_VERSION_13;
      const secret =
        a.obj.secretValue !== undefined
          ? readBufferSource(a.obj.secretValue, "Argon2Params.secretValue")
          : new _Uint8Array(0);
      const aad =
        a.obj.associatedData !== undefined
          ? readBufferSource(a.obj.associatedData, "Argon2Params.associatedData")
          : new _Uint8Array(0);
      return dispatch(
        OP_ARGON2_DERIVE,
        packReq([argon2TypeId(canon), version, parallelism, memory, passes, reqBits / 8], [kst.material, nonce, secret, aad]),
        canon + " deriveBits failed"
      );
    }

    // PBKDF2
    if (!hasLen) throw domErr("OperationError", "PBKDF2 deriveBits requires non-null length.");
    if ((reqBits & 7) !== 0) throw domErr("OperationError", "PBKDF2 length must be a multiple of 8.");
    if (!a.obj) throw new _TypeError("Pbkdf2Params must be an object.");
    const h = normHash(a.obj.hash, false);
    const salt = readBufferSource(a.obj.salt, "Pbkdf2Params.salt");
    const iterations = toWebIDLUint(a.obj.iterations, 32, false);
    if (iterations === 0) throw domErr("OperationError", "PBKDF2 iterations must be > 0.");
    if (reqBits === 0) return new _Uint8Array(0);
    return dispatch(
      OP_PBKDF2_DERIVE,
      packReq([h.id, iterations, reqBits / 8], [kst.material, salt]),
      "PBKDF2 deriveBits failed"
    );
  }

  function subtleGenerateKey(algorithm: any, extractable: any, keyUsages: any): any {
    const a = parseAlgName(algorithm);
    const canon = normCanonicalAlgName(a.lower);
    const ext = toWebIDLBool(extractable);
    const mask = parseUsagesSeq(keyUsages);

    if (canon === "HMAC") {
      if (!a.obj) throw new _TypeError("HmacKeyGenParams requires hash.");
      const h = normHash(a.obj.hash, true);
      const lenBits = a.obj.length !== undefined ? toWebIDLUint(a.obj.length, 32, true) : h.blockBits;
      if (lenBits === 0) throw domErr("OperationError", "HMAC key length must be > 0.");
      validateUsages("HMAC", "secret", mask, false);
      const byteLen = _mathCeil(lenBits / 8);
      const raw = dispatch(OP_RAND_BYTES, packReq([byteLen], []), "CSPRNG failure");
      return createCryptoKey("secret", ext, { name: "HMAC", hashId: h.id, length: lenBits }, mask, raw);
    }

    if (isKmacAlg(canon)) {
      const defLen = canon === "KMAC128" ? 128 : 256;
      const lenBits = a.obj && a.obj.length !== undefined ? toWebIDLUint(a.obj.length, 32, true) : defLen;
      if (lenBits === 0) throw domErr("OperationError", canon + " key length must be > 0.");
      validateUsages(canon, "secret", mask, false);
      const byteLen = _mathCeil(lenBits / 8);
      const raw = dispatch(OP_RAND_BYTES, packReq([byteLen], []), "CSPRNG failure");
      return createCryptoKey("secret", ext, { name: canon, length: lenBits }, mask, raw);
    }

    if (canon === "ChaCha20-Poly1305") {
      validateUsages(canon, "secret", mask, false);
      const raw = dispatch(OP_RAND_BYTES, packReq([32], []), "CSPRNG failure");
      return createCryptoKey("secret", ext, { name: canon }, mask, raw);
    }

    if (isAesAlg(canon)) {
      if (!a.obj) throw new _TypeError("AesKeyGenParams requires length.");
      const len = toWebIDLUint(a.obj.length, 16, true);
      checkAesLength(len);
      validateUsages(canon, "secret", mask, false);
      const raw = dispatch(OP_RAND_BYTES, packReq([len / 8], []), "CSPRNG failure");
      return createCryptoKey("secret", ext, { name: canon, length: len }, mask, raw);
    }

    if (isRsaAlg(canon)) {
      if (!a.obj) throw new _TypeError("RsaHashedKeyGenParams must be an object.");
      const h = normHash(a.obj.hash, false);
      const me = checkRsaModExp(a.obj);
      const privAllowed = canon === "RSA-OAEP" ? USE_DECRYPT | USE_UNWRAP_KEY : USE_SIGN;
      const pubAllowed = canon === "RSA-OAEP" ? USE_ENCRYPT | USE_WRAP_KEY : USE_VERIFY;
      if ((mask & ~(privAllowed | pubAllowed)) !== 0) {
        throw domErr("SyntaxError", "Invalid key usages for RSA key generation.");
      }
      if ((mask & privAllowed) === 0) {
        throw domErr("SyntaxError", "Usages cannot be empty for RSA private key.");
      }
      const packed = dispatch(OP_RSA_GEN, packReq([me.modBits], [me.pubExp]), "RSA key generation failed");
      const p1 = readLp(packed, 0);
      const p2 = readLp(packed, p1.next);
      const spec = { name: canon, modulusLength: me.modBits, publicExponent: me.pubExp, hashId: h.id };
      return {
        publicKey: createCryptoKey("public", true, spec, mask & pubAllowed, p1.bytes),
        privateKey: createCryptoKey("private", ext, spec, mask & privAllowed, p2.bytes),
      };
    }

    if (isEcAlg(canon)) {
      if (!a.obj) throw new _TypeError("EcKeyGenParams requires namedCurve.");
      const c = normCurve(a.obj.namedCurve);
      const privAllowed = canon === "ECDSA" ? USE_SIGN : USE_DERIVE_KEY | USE_DERIVE_BITS;
      const pubAllowed = canon === "ECDSA" ? USE_VERIFY : 0;
      if ((mask & ~(privAllowed | pubAllowed)) !== 0) {
        throw domErr("SyntaxError", "Invalid key usages for EC key generation.");
      }
      if ((mask & privAllowed) === 0) {
        throw domErr("SyntaxError", "Usages cannot be empty for EC private key.");
      }
      const packed = dispatch(OP_EC_GEN, packReq([c.id], []), "EC key generation failed");
      const p1 = readLp(packed, 0);
      const p2 = readLp(packed, p1.next);
      const spec = { name: canon, curveId: c.id };
      return {
        publicKey: createCryptoKey("public", true, spec, mask & pubAllowed, p1.bytes),
        privateKey: createCryptoKey("private", ext, spec, mask & privAllowed, p2.bytes),
      };
    }

    if (isOkpAlg(canon)) {
      const isSign = canon === "Ed25519" || canon === "Ed448";
      const privAllowed = isSign ? USE_SIGN : USE_DERIVE_KEY | USE_DERIVE_BITS;
      const pubAllowed = isSign ? USE_VERIFY : 0;
      if ((mask & ~(privAllowed | pubAllowed)) !== 0) {
        throw domErr("SyntaxError", "Invalid key usages for " + canon + " key generation.");
      }
      if ((mask & privAllowed) === 0) {
        throw domErr("SyntaxError", "Usages cannot be empty for " + canon + " private key.");
      }
      const klen = okpKeyBytes(canon);
      const isX = canon === "X25519" || canon === "X448" ? 1 : 0;
      const genOp = isOkp448Alg(canon) ? OP_OKP448_GEN : OP_OKP_GEN;
      const pair = dispatch(genOp, packReq([isX], []), canon + " key generation failed");
      const pubBytes = copySlice(pair, 0, klen);
      const privBytes = copySlice(pair, klen, klen * 2);
      const spec = { name: canon };
      return {
        publicKey: createCryptoKey("public", true, spec, mask & pubAllowed, pubBytes),
        privateKey: createCryptoKey("private", ext, spec, mask & privAllowed, privBytes),
      };
    }

    throw domErr("NotSupportedError", "Unrecognized algorithm for generateKey: " + a.name);
  }

  function subtleImportKey(format: any, keyData: any, algorithm: any, extractable: any, keyUsages: any): any {
    const fmt = _toWebIDLString(format);
    if (!isValidKeyFormat(fmt)) {
      throw new _TypeError("Invalid key format: " + fmt);
    }
    // Per spec, normalize algorithm BEFORE reading keyData bytes (runs any getters first).
    const a = parseAlgName(algorithm);
    const canon = normCanonicalAlgName(a.lower);
    const ext = toWebIDLBool(extractable);
    const mask = parseUsagesSeq(keyUsages);

    // Pre-validate format-agnostic algorithm params before copying keyData.
    let preHash: any = null;
    let preHmacLen: number | undefined = undefined;
    let preKmacLen: number | undefined = undefined;
    let preCurve: any = null;
    if (canon === "HMAC") {
      if (!a.obj) throw new _TypeError("HmacImportParams requires hash.");
      preHash = normHash(a.obj.hash, true);
      if (a.obj.length !== undefined) preHmacLen = toWebIDLUint(a.obj.length, 32, true);
    } else if (isKmacAlg(canon)) {
      if (a.obj && a.obj.length !== undefined) preKmacLen = toWebIDLUint(a.obj.length, 32, true);
    } else if (isRsaAlg(canon)) {
      if (!a.obj) throw new _TypeError("RsaHashedImportParams requires hash.");
      preHash = normHash(a.obj.hash, false);
    } else if (isEcAlg(canon)) {
      if (!a.obj) throw new _TypeError("EcKeyImportParams requires namedCurve.");
      preCurve = normCurve(a.obj.namedCurve);
    }

    let rawBytes: Uint8Array | null = null;
    let jwkParsed: any = null;
    if (fmt === "jwk") {
      if (typeof keyData !== "object" || keyData === null || _isArrayBuffer(keyData) || _isTypedArray(keyData) || _isDataView(keyData)) {
        throw new _TypeError("JWK keyData must be a JsonWebKey object.");
      }
      const jwkJson = _stringifyJSON(keyData);
      if (jwkJson === undefined) throw domErr("DataError", "Invalid JWK object.");
      jwkParsed = parsePackedJwk(dispatch(OP_JWK_PARSE, encodeUtf8(jwkJson), "Invalid JWK"));
    } else {
      rawBytes = readBufferSource(keyData, "keyData");
    }

    if (canon === "HMAC") {
      validateUsages("HMAC", "secret", mask, false);
      const h = preHash;
      let kBytes: Uint8Array;
      if (isLegacyRawOrSecret(fmt)) {
        kBytes = rawBytes as Uint8Array;
      } else if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_OCT) throw domErr("DataError", "HMAC JWK must have kty 'oct'.");
        const k = findJwkField(jwkParsed.fields, JWK_F_K);
        if (!k) throw domErr("DataError", "HMAC JWK missing 'k'.");
        validateJwkMeta(jwkParsed, { name: "HMAC", hashId: h.id }, "secret", ext, mask);
        kBytes = k;
      } else {
        throw domErr("NotSupportedError", "Unsupported format for HMAC importKey.");
      }
      const lengthBits = preHmacLen !== undefined ? preHmacLen : kBytes.length * 8;
      if (lengthBits === 0) throw domErr("DataError", "HMAC key length cannot be 0.");
      if (lengthBits > kBytes.length * 8 || lengthBits <= (kBytes.length - 1) * 8) {
        throw domErr("DataError", "HMAC length parameter does not match key data length.");
      }
      return createCryptoKey("secret", ext, { name: "HMAC", hashId: h.id, length: lengthBits }, mask, kBytes);
    }

    if (isKmacAlg(canon)) {
      validateUsages(canon, "secret", mask, false);
      let kBytes: Uint8Array;
      if (isLegacyRawOrSecret(fmt)) {
        kBytes = rawBytes as Uint8Array;
      } else if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_OCT) throw domErr("DataError", canon + " JWK must have kty 'oct'.");
        const k = findJwkField(jwkParsed.fields, JWK_F_K);
        if (!k) throw domErr("DataError", canon + " JWK missing 'k'.");
        validateJwkMeta(jwkParsed, { name: canon }, "secret", ext, mask);
        kBytes = k;
      } else {
        throw domErr("NotSupportedError", "Unsupported format for " + canon + " importKey.");
      }
      const lengthBits = preKmacLen !== undefined ? preKmacLen : kBytes.length * 8;
      if (preKmacLen !== undefined && (lengthBits === 0 || lengthBits > kBytes.length * 8 || lengthBits <= (kBytes.length - 1) * 8)) {
        throw domErr("DataError", canon + " length parameter does not match key data length.");
      }
      return createCryptoKey("secret", ext, { name: canon, length: lengthBits }, mask, kBytes);
    }

    if (canon === "ChaCha20-Poly1305") {
      validateUsages(canon, "secret", mask, false);
      let kBytes: Uint8Array;
      if (isLegacyRawOrSecret(fmt)) {
        kBytes = rawBytes as Uint8Array;
      } else if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_OCT) throw domErr("DataError", "ChaCha20-Poly1305 JWK must have kty 'oct'.");
        const k = findJwkField(jwkParsed.fields, JWK_F_K);
        if (!k) throw domErr("DataError", "ChaCha20-Poly1305 JWK missing 'k'.");
        kBytes = k;
      } else {
        throw domErr("NotSupportedError", "Unsupported format for ChaCha20-Poly1305 importKey.");
      }
      if (kBytes.length !== 32) {
        throw domErr("DataError", "ChaCha20-Poly1305 key must be 32 bytes.");
      }
      const spec = { name: canon };
      if (fmt === "jwk") validateJwkMeta(jwkParsed, spec, "secret", ext, mask);
      return createCryptoKey("secret", ext, spec, mask, kBytes);
    }

    if (isAesAlg(canon)) {
      validateUsages(canon, "secret", mask, false);
      let kBytes: Uint8Array;
      if (isLegacyRawOrSecret(fmt)) {
        kBytes = rawBytes as Uint8Array;
      } else if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_OCT) throw domErr("DataError", "AES JWK must have kty 'oct'.");
        const k = findJwkField(jwkParsed.fields, JWK_F_K);
        if (!k) throw domErr("DataError", "AES JWK missing 'k'.");
        kBytes = k;
      } else {
        throw domErr("NotSupportedError", "Unsupported format for AES importKey.");
      }
      const lenBits = kBytes.length * 8;
      checkAesLength(lenBits);
      const spec = { name: canon, length: lenBits };
      if (fmt === "jwk") validateJwkMeta(jwkParsed, spec, "secret", ext, mask);
      return createCryptoKey("secret", ext, spec, mask, kBytes);
    }

    if (canon === "HKDF" || canon === "PBKDF2" || isArgon2Alg(canon)) {
      if (isArgon2Alg(canon)) {
        if (fmt !== "raw-secret" && fmt !== "raw") {
          throw domErr("NotSupportedError", canon + " only supports 'raw-secret' import.");
        }
      } else if (!isLegacyRawOrSecret(fmt)) {
        throw domErr("NotSupportedError", canon + " only supports 'raw' import.");
      }
      if (ext) throw domErr("SyntaxError", canon + " keys cannot be extractable.");
      validateUsages(canon, "secret", mask, false);
      return createCryptoKey("secret", false, { name: canon }, mask, rawBytes as Uint8Array);
    }

    if (isRsaAlg(canon)) {
      const h = preHash;
      if (fmt === "spki") {
        validateUsages(canon, "public", mask, true);
        const info = dispatch(OP_RSA_SPKI_INFO, packReq([], [rawBytes as Uint8Array]), "Invalid RSA SPKI");
        const modBits = _readU32Le(info, 0);
        const exp = readLp(info, 4).bytes;
        return createCryptoKey("public", ext, { name: canon, modulusLength: modBits, publicExponent: exp, hashId: h.id }, mask, rawBytes as Uint8Array);
      }
      if (fmt === "pkcs8") {
        validateUsages(canon, "private", mask, false);
        const info = dispatch(OP_RSA_PKCS8_TO_SPKI, packReq([], [rawBytes as Uint8Array]), "Invalid RSA PKCS#8");
        const modBits = _readU32Le(info, 0);
        const spki = readLp(info, 4);
        const exp = readLp(info, spki.next).bytes;
        return createCryptoKey("private", ext, { name: canon, modulusLength: modBits, publicExponent: exp, hashId: h.id }, mask, rawBytes as Uint8Array);
      }
      if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_RSA) throw domErr("DataError", "RSA JWK must have kty 'RSA'.");
        const kType = jwkParsed.isPrivate ? "private" : "public";
        validateUsages(canon, kType, mask, !jwkParsed.isPrivate);
        const fl = packFieldList(jwkParsed.fields);
        const info = dispatch(
          OP_RSA_IMPORT_JWK,
          packReq([fl.count, jwkParsed.isPrivate ? 1 : 0], [fl.buf]),
          "Invalid RSA JWK"
        );
        const modBits = _readU32Le(info, 0);
        const der = readLp(info, 4);
        const exp = readLp(info, der.next).bytes;
        const spec = { name: canon, modulusLength: modBits, publicExponent: exp, hashId: h.id };
        validateJwkMeta(jwkParsed, spec, kType, ext, mask);
        return createCryptoKey(kType, ext, spec, mask, der.bytes);
      }
      throw domErr("NotSupportedError", "Unsupported format for RSA importKey.");
    }

    if (isEcAlg(canon)) {
      const c = preCurve;
      const spec = { name: canon, curveId: c.id };
      if (isRawOrPublic(fmt)) {
        validateUsages(canon, "public", mask, true);
        const spki = dispatch(OP_EC_IMPORT_RAW, packReq([c.id], [rawBytes as Uint8Array]), "Invalid EC raw key");
        return createCryptoKey("public", ext, spec, mask, spki);
      }
      if (fmt === "spki") {
        validateUsages(canon, "public", mask, true);
        dispatch(OP_EC_SPKI_VALIDATE, packReq([c.id], [rawBytes as Uint8Array]), "Invalid EC SPKI");
        const rawPt = dispatch(OP_EC_EXPORT_RAW, packReq([c.id], [rawBytes as Uint8Array]), "Invalid EC SPKI");
        const canonSpki = dispatch(OP_EC_IMPORT_RAW, packReq([c.id], [rawPt]), "Invalid EC SPKI");
        return createCryptoKey("public", ext, spec, mask, canonSpki);
      }
      if (fmt === "pkcs8") {
        validateUsages(canon, "private", mask, false);
        dispatch(OP_EC_PKCS8_TO_SPKI, packReq([c.id], [rawBytes as Uint8Array]), "Invalid EC PKCS#8");
        return createCryptoKey("private", ext, spec, mask, rawBytes as Uint8Array);
      }
      if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_EC || jwkParsed.crv !== c.id) {
          throw domErr("DataError", "EC JWK kty/crv mismatch.");
        }
        const kType = jwkParsed.isPrivate ? "private" : "public";
        validateUsages(canon, kType, mask, !jwkParsed.isPrivate);
        validateJwkMeta(jwkParsed, spec, kType, ext, mask);
        const fl = packFieldList(jwkParsed.fields);
        const der = dispatch(
          OP_EC_IMPORT_JWK,
          packReq([c.id, fl.count, jwkParsed.isPrivate ? 1 : 0], [fl.buf]),
          "Invalid EC JWK"
        );
        return createCryptoKey(kType, ext, spec, mask, der);
      }
      throw domErr("NotSupportedError", "Unsupported format for EC importKey.");
    }

    if (isOkpAlg(canon)) {
      const algId = okpAlgId(canon);
      const crvId = okpCrvId(canon);
      const klen = okpKeyBytes(canon);
      const isX = canon === "X25519" || canon === "X448" ? 1 : 0;
      const pubOp = isOkp448Alg(canon) ? OP_OKP448_PUB_FROM_PRIV : OP_OKP_PUB_FROM_PRIV;
      const spec = { name: canon };
      if (isRawOrPublic(fmt)) {
        validateUsages(canon, "public", mask, true);
        const rb = rawBytes as Uint8Array;
        if (rb.length !== klen) throw domErr("DataError", canon + " raw public key must be " + klen + " bytes.");
        return createCryptoKey("public", ext, spec, mask, rb);
      }
      if (fmt === "raw-seed") {
        validateUsages(canon, "private", mask, false);
        const rb = rawBytes as Uint8Array;
        if (rb.length !== klen) throw domErr("DataError", canon + " raw-seed private key must be " + klen + " bytes.");
        return createCryptoKey("private", ext, spec, mask, rb);
      }
      if (fmt === "spki") {
        validateUsages(canon, "public", mask, true);
        const pub = dispatch(OP_OKP_PARSE_SPKI, packReq([algId], [rawBytes as Uint8Array]), "Invalid " + canon + " SPKI");
        return createCryptoKey("public", ext, spec, mask, pub);
      }
      if (fmt === "pkcs8") {
        validateUsages(canon, "private", mask, false);
        const res = dispatch(OP_OKP_PARSE_PKCS8, packReq([algId], [rawBytes as Uint8Array]), "Invalid " + canon + " PKCS#8");
        const privK = copySlice(res, 0, klen);
        return createCryptoKey("private", ext, spec, mask, privK);
      }
      if (fmt === "jwk") {
        if (jwkParsed.kty !== KTY_OKP || jwkParsed.crv !== crvId) {
          throw domErr("DataError", canon + " JWK kty/crv mismatch.");
        }
        const kType = jwkParsed.isPrivate ? "private" : "public";
        validateUsages(canon, kType, mask, !jwkParsed.isPrivate);
        validateJwkMeta(jwkParsed, spec, kType, ext, mask);
        const x = findJwkField(jwkParsed.fields, JWK_F_X);
        if (!x || x.length !== klen) throw domErr("DataError", canon + " JWK missing valid 'x'.");
        if (jwkParsed.isPrivate) {
          const d = findJwkField(jwkParsed.fields, JWK_F_EC_D);
          if (!d || d.length !== klen) throw domErr("DataError", canon + " JWK missing valid 'd'.");
          const derivedPub = dispatch(pubOp, packReq([isX], [d]), canon + " invalid private key.");
          let diff = 0;
          for (let i = 0; i < klen; i++) {
            diff |= derivedPub[i] ^ x[i];
          }
          if (diff !== 0) {
            throw domErr("DataError", canon + " JWK 'x' does not match private key 'd'.");
          }
          return createCryptoKey("private", ext, spec, mask, d);
        }
        return createCryptoKey("public", ext, spec, mask, x);
      }
      throw domErr("NotSupportedError", "Unsupported format for " + canon + " importKey.");
    }

    throw domErr("NotSupportedError", "Unrecognized algorithm for importKey: " + a.name);
  }

  function subtleExportKey(format: any, key: any): any {
    const fmt = _toWebIDLString(format);
    if (!isValidKeyFormat(fmt)) {
      throw new _TypeError("Invalid key format: " + fmt);
    }
    const kst = requireCryptoKey(key, "key");
    const name = kst.algName;

    // Step 6 (NotSupportedError) MUST precede Step 7 (extractable InvalidAccessError).
    if (name === "HKDF" || name === "PBKDF2" || isArgon2Alg(name)) {
      throw domErr("NotSupportedError", name + " keys cannot be exported.");
    }
    if (!kst.extractable) {
      throw domErr("InvalidAccessError", "key is not extractable.");
    }

    if (name === "HMAC" || isAesAlg(name) || isKmacAlg(name) || name === "ChaCha20-Poly1305") {
      if (isLegacyRawOrSecret(fmt)) return toArrayBuffer(kst.material);
      if (fmt === "jwk") {
        const packed = buildPackedJwk(
          KTY_OCT,
          0,
          false,
          true,
          kst.usagesMask,
          expectedJwkAlg(kst.algSpec),
          [[JWK_F_K, kst.material]]
        );
        return _parseJSON(_decodeUtf8Bytes(dispatch(OP_JWK_FORMAT, packed, "JWK format failed")));
      }
      throw domErr("NotSupportedError", "Unsupported export format for " + name + ".");
    }

    if (isRsaAlg(name)) {
      if (fmt === "spki") {
        if (kst.type !== "public") throw domErr("InvalidAccessError", "Cannot export private key as spki.");
        return toArrayBuffer(kst.material);
      }
      if (fmt === "pkcs8") {
        if (kst.type !== "private") throw domErr("InvalidAccessError", "Cannot export public key as pkcs8.");
        return toArrayBuffer(kst.material);
      }
      if (fmt === "jwk") {
        const isPriv = kst.type === "private";
        const res = dispatch(OP_RSA_EXPORT_JWK, packReq([isPriv ? 1 : 0], [kst.material]), "RSA JWK export failed");
        const fcnt = _readU32Le(res, 0);
        const fbytes = readLp(res, 4).bytes;
        const fields = unpackFieldList(fbytes, fcnt);
        const packed = buildPackedJwk(
          KTY_RSA,
          0,
          isPriv,
          true,
          kst.usagesMask,
          expectedJwkAlg(kst.algSpec),
          fields
        );
        return _parseJSON(_decodeUtf8Bytes(dispatch(OP_JWK_FORMAT, packed, "JWK format failed")));
      }
      throw domErr("NotSupportedError", "Unsupported export format for RSA.");
    }

    if (isEcAlg(name)) {
      const crvId = kst.algSpec.curveId;
      if (isRawOrPublic(fmt)) {
        if (kst.type !== "public") throw domErr("InvalidAccessError", "Cannot export private EC key as raw.");
        return toArrayBuffer(dispatch(OP_EC_EXPORT_RAW, packReq([crvId], [kst.material]), "EC raw export failed"));
      }
      if (fmt === "spki") {
        if (kst.type !== "public") throw domErr("InvalidAccessError", "Cannot export private key as spki.");
        return toArrayBuffer(kst.material);
      }
      if (fmt === "pkcs8") {
        if (kst.type !== "private") throw domErr("InvalidAccessError", "Cannot export public key as pkcs8.");
        return toArrayBuffer(kst.material);
      }
      if (fmt === "jwk") {
        const isPriv = kst.type === "private";
        const res = dispatch(OP_EC_EXPORT_JWK, packReq([crvId, isPriv ? 1 : 0], [kst.material]), "EC JWK export failed");
        const fcnt = _readU32Le(res, 0);
        const fbytes = readLp(res, 4).bytes;
        const fields = unpackFieldList(fbytes, fcnt);
        const packed = buildPackedJwk(
          KTY_EC,
          crvId,
          isPriv,
          true,
          kst.usagesMask,
          expectedJwkAlg(kst.algSpec),
          fields
        );
        return _parseJSON(_decodeUtf8Bytes(dispatch(OP_JWK_FORMAT, packed, "JWK format failed")));
      }
      throw domErr("NotSupportedError", "Unsupported export format for EC.");
    }

    if (isOkpAlg(name)) {
      const algId = okpAlgId(name);
      const crvId = okpCrvId(name);
      const isX = name === "X25519" || name === "X448" ? 1 : 0;
      const pubOp = isOkp448Alg(name) ? OP_OKP448_PUB_FROM_PRIV : OP_OKP_PUB_FROM_PRIV;
      if (isRawOrPublic(fmt)) {
        if (kst.type !== "public") throw domErr("InvalidAccessError", "Cannot export private " + name + " key as raw.");
        return toArrayBuffer(kst.material);
      }
      if (fmt === "raw-seed") {
        if (kst.type !== "private") throw domErr("InvalidAccessError", "Cannot export public " + name + " key as raw-seed.");
        return toArrayBuffer(kst.material);
      }
      if (fmt === "spki") {
        if (kst.type !== "public") throw domErr("InvalidAccessError", "Cannot export private key as spki.");
        return toArrayBuffer(dispatch(OP_OKP_ENCODE_SPKI, packReq([algId], [kst.material]), name + " SPKI export failed"));
      }
      if (fmt === "pkcs8") {
        if (kst.type !== "private") throw domErr("InvalidAccessError", "Cannot export public key as pkcs8.");
        return toArrayBuffer(dispatch(OP_OKP_ENCODE_PKCS8, packReq([algId], [kst.material]), name + " PKCS#8 export failed"));
      }
      if (fmt === "jwk") {
        const isPriv = kst.type === "private";
        const fields: any[] = [];
        if (isPriv) {
          const pub = dispatch(pubOp, packReq([isX], [kst.material]), name + " pub derivation failed");
          _arrPush(fields, [JWK_F_X, pub]);
          _arrPush(fields, [JWK_F_EC_D, kst.material]);
        } else {
          _arrPush(fields, [JWK_F_X, kst.material]);
        }
        const packed = buildPackedJwk(
          KTY_OKP,
          crvId,
          isPriv,
          true,
          kst.usagesMask,
          expectedJwkAlg(kst.algSpec),
          fields
        );
        return _parseJSON(_decodeUtf8Bytes(dispatch(OP_JWK_FORMAT, packed, "JWK format failed")));
      }
      throw domErr("NotSupportedError", "Unsupported export format for " + name + ".");
    }

    throw domErr("NotSupportedError", "Unsupported key algorithm for exportKey.");
  }

  function subtleGetPublicKey(key: any, keyUsages: any): any {
    const kst = requireCryptoKey(key, "key");
    const mask = parseUsagesSeq(keyUsages);
    const name = kst.algName;
    if (kst.type === "secret") {
      throw domErr("NotSupportedError", name + " does not support getPublicKey.");
    }
    if (kst.type !== "private") {
      throw domErr("InvalidAccessError", "Key must be a private key.");
    }
    validateUsages(name, "public", mask, true);
    if (isRsaAlg(name)) {
      const info = dispatch(OP_RSA_PKCS8_TO_SPKI, packReq([], [kst.material]), "Invalid RSA PKCS#8");
      const spki = readLp(info, 4).bytes;
      return createCryptoKey("public", true, kst.algSpec, mask, spki);
    }
    if (isEcAlg(name)) {
      const spki = dispatch(OP_EC_PKCS8_TO_SPKI, packReq([kst.algSpec.curveId], [kst.material]), "Invalid EC PKCS#8");
      return createCryptoKey("public", true, kst.algSpec, mask, spki);
    }
    if (isOkpAlg(name)) {
      const isX = name === "X25519" || name === "X448" ? 1 : 0;
      const pubOp = isOkp448Alg(name) ? OP_OKP448_PUB_FROM_PRIV : OP_OKP_PUB_FROM_PRIV;
      const pub = dispatch(pubOp, packReq([isX], [kst.material]), name + " pub derivation failed");
      return createCryptoKey("public", true, kst.algSpec, mask, pub);
    }
    throw domErr("NotSupportedError", name + " does not support getPublicKey.");
  }

  function subtleWrapKey(format: any, key: any, wrappingKey: any, wrapAlgorithm: any): ArrayBuffer {
    const fmt = _toWebIDLString(format);
    if (!isValidKeyFormat(fmt)) {
      throw new _TypeError("Invalid key format: " + fmt);
    }
    const wA = parseAlgName(wrapAlgorithm);
    const wCanon = normCanonicalAlgName(wA.lower);
    const wkst = requireCryptoKey(wrappingKey, "wrappingKey");
    if (
      wCanon !== "AES-KW" &&
      wCanon !== "AES-GCM" &&
      wCanon !== "AES-CBC" &&
      wCanon !== "AES-CTR" &&
      wCanon !== "ChaCha20-Poly1305" &&
      wCanon !== "RSA-OAEP"
    ) {
      throw domErr("NotSupportedError", "Algorithm does not support wrapKey: " + wA.name);
    }
    requireKeyAlg(wkst, wCanon);
    requireUsage(wkst, USE_WRAP_KEY, "wrapKey");

    const kst = requireCryptoKey(key, "key");
    if (kst.algName === "HKDF" || kst.algName === "PBKDF2" || isArgon2Alg(kst.algName)) {
      throw domErr("NotSupportedError", kst.algName + " keys cannot be exported.");
    }
    if (!kst.extractable) {
      throw domErr("InvalidAccessError", "key is not extractable.");
    }

    const exported = subtleExportKey(fmt, key);
    const plain = fmt === "jwk" ? encodeUtf8(_stringifyJSON(exported)) : new _Uint8Array(exported);

    if (wCanon === "AES-KW") {
      return toArrayBuffer(dispatch(OP_AES_KW_WRAP, packReq([], [wkst.material, plain]), "AES-KW wrap failed"));
    }
    if (wCanon === "AES-GCM") {
      const p = readAesParams(wA);
      return toArrayBuffer(dispatch(OP_AES_GCM_ENC, packReq([p.tagBits], [wkst.material, p.iv, p.aad, plain]), "AES-GCM wrap failed"));
    }
    if (wCanon === "AES-CBC") {
      const p = readAesParams(wA);
      return toArrayBuffer(dispatch(OP_AES_CBC_ENC, packReq([], [wkst.material, p.iv, plain]), "AES-CBC wrap failed"));
    }
    if (wCanon === "AES-CTR") {
      const p = readAesParams(wA);
      return toArrayBuffer(dispatch(OP_AES_CTR_CRYPT, packReq([p.ctrBits], [wkst.material, p.iv, plain]), "AES-CTR wrap failed"));
    }
    if (wCanon === "ChaCha20-Poly1305") {
      const p = readChachaParams(wA);
      return toArrayBuffer(dispatch(OP_CHACHA20_POLY1305_ENC, packReq([], [wkst.material, p.iv, p.aad, plain]), "ChaCha20-Poly1305 wrap failed"));
    }
    const label = wA.obj && wA.obj.label !== undefined ? readBufferSource(wA.obj.label, "RsaOaepParams.label") : new _Uint8Array(0);
    return toArrayBuffer(dispatch(OP_RSA_OAEP_ENC, packReq([wkst.algSpec.hashId], [label, wkst.material, plain]), "RSA-OAEP wrap failed"));
  }

  function subtleUnwrapKey(
    format: any,
    wrappedKey: any,
    unwrappingKey: any,
    unwrapAlgorithm: any,
    unwrappedKeyAlgorithm: any,
    extractable: any,
    keyUsages: any
  ): any {
    const fmt = _toWebIDLString(format);
    if (!isValidKeyFormat(fmt)) {
      throw new _TypeError("Invalid key format: " + fmt);
    }
    const uA = parseAlgName(unwrapAlgorithm);
    const uCanon = normCanonicalAlgName(uA.lower);
    const ukst = requireCryptoKey(unwrappingKey, "unwrappingKey");
    if (
      uCanon !== "AES-KW" &&
      uCanon !== "AES-GCM" &&
      uCanon !== "AES-CBC" &&
      uCanon !== "AES-CTR" &&
      uCanon !== "ChaCha20-Poly1305" &&
      uCanon !== "RSA-OAEP"
    ) {
      throw domErr("NotSupportedError", "Algorithm does not support unwrapKey: " + uA.name);
    }
    requireKeyAlg(ukst, uCanon);
    requireUsage(ukst, USE_UNWRAP_KEY, "unwrapKey");

    const ct = readBufferSource(wrappedKey, "wrappedKey");
    let plain: Uint8Array;
    if (uCanon === "AES-KW") {
      plain = dispatch(OP_AES_KW_UNWRAP, packReq([], [ukst.material, ct]), "AES-KW unwrap failed");
    } else if (uCanon === "AES-GCM") {
      const p = readAesParams(uA);
      plain = dispatch(OP_AES_GCM_DEC, packReq([p.tagBits], [ukst.material, p.iv, p.aad, ct]), "AES-GCM unwrap failed");
    } else if (uCanon === "AES-CBC") {
      const p = readAesParams(uA);
      plain = dispatch(OP_AES_CBC_DEC, packReq([], [ukst.material, p.iv, ct]), "AES-CBC unwrap failed");
    } else if (uCanon === "AES-CTR") {
      const p = readAesParams(uA);
      plain = dispatch(OP_AES_CTR_CRYPT, packReq([p.ctrBits], [ukst.material, p.iv, ct]), "AES-CTR unwrap failed");
    } else if (uCanon === "ChaCha20-Poly1305") {
      const p = readChachaParams(uA);
      plain = dispatch(OP_CHACHA20_POLY1305_DEC, packReq([], [ukst.material, p.iv, p.aad, ct]), "ChaCha20-Poly1305 unwrap failed");
    } else {
      const label = uA.obj && uA.obj.label !== undefined ? readBufferSource(uA.obj.label, "RsaOaepParams.label") : new _Uint8Array(0);
      plain = dispatch(OP_RSA_OAEP_DEC, packReq([ukst.algSpec.hashId], [label, ukst.material, ct]), "RSA-OAEP unwrap failed");
    }

    const keyData = fmt === "jwk" ? _parseJSON(_decodeUtf8Bytes(plain)) : plain;
    return subtleImportKey(fmt, keyData, unwrappedKeyAlgorithm, extractable, keyUsages);
  }

  function subtleSupports(operation: any, algorithm: any, lengthOrAdditional?: any): boolean {
    try {
      const op = _toWebIDLString(operation);
      const a = parseAlgName(algorithm);
      const canon = normCanonicalAlgName(a.lower);

      if (op === "digest") {
        if (a.lower === "cshake128" || a.lower === "cshake256") {
          if (!a.obj) return true;
          const rawOut = a.obj.outputLength !== undefined ? a.obj.outputLength : a.obj.length;
          if (rawOut !== undefined) {
            const outBits = toWebIDLUint(rawOut, 32, true);
            if ((outBits & 7) !== 0) return false;
          }
          return true;
        }
        normHash(a.obj || a.name, true);
        return true;
      }

      if (op === "generateKey") {
        if (canon === "HMAC") {
          if (!a.obj) return false;
          normHash(a.obj.hash, true);
          if (a.obj.length !== undefined && toWebIDLUint(a.obj.length, 32, true) === 0) return false;
          return true;
        }
        if (isKmacAlg(canon)) {
          if (a.obj && a.obj.length !== undefined && toWebIDLUint(a.obj.length, 32, true) === 0) return false;
          return true;
        }
        if (canon === "ChaCha20-Poly1305") return true;
        if (isAesAlg(canon)) {
          if (!a.obj) return false;
          checkAesLength(toWebIDLUint(a.obj.length, 16, true));
          return true;
        }
        if (isRsaAlg(canon)) {
          if (!a.obj) return false;
          normHash(a.obj.hash, false);
          const me = checkRsaModExp(a.obj);
          // Reject publicExponent >= 2^modulusLength - 1 (or equal to all-1s of modulus byte length).
          const modBytes = _mathCeil(me.modBits / 8);
          if (me.pubExp.length >= modBytes) {
            let firstNz = 0;
            while (firstNz < me.pubExp.length && me.pubExp[firstNz] === 0) firstNz++;
            if (me.pubExp.length - firstNz > modBytes) return false;
            if (me.pubExp.length - firstNz === modBytes) {
              let allFf = true;
              for (let i = firstNz; i < me.pubExp.length; i++) {
                if (me.pubExp[i] !== 0xff) { allFf = false; break; }
              }
              if (allFf) return false;
            }
          }
          return true;
        }
        if (isEcAlg(canon)) {
          if (!a.obj) return false;
          normCurve(a.obj.namedCurve);
          return true;
        }
        return isOkpAlg(canon);
      }

      if (op === "importKey") {
        if (canon === "HMAC") {
          if (!a.obj) return false;
          normHash(a.obj.hash, true);
          if (a.obj.length !== undefined && toWebIDLUint(a.obj.length, 32, true) === 0) return false;
          return true;
        }
        if (isKmacAlg(canon)) {
          if (a.obj && a.obj.length !== undefined && toWebIDLUint(a.obj.length, 32, true) === 0) return false;
          return true;
        }
        if (canon === "ChaCha20-Poly1305" || isAesAlg(canon) || canon === "HKDF" || canon === "PBKDF2" || isArgon2Alg(canon)) {
          return true;
        }
        if (isRsaAlg(canon)) {
          if (!a.obj) return false;
          normHash(a.obj.hash, false);
          return true;
        }
        if (isEcAlg(canon)) {
          if (!a.obj) return false;
          normCurve(a.obj.namedCurve);
          return true;
        }
        return isOkpAlg(canon);
      }

      if (op === "exportKey") {
        return (
          canon === "HMAC" ||
          isKmacAlg(canon) ||
          isAesAlg(canon) ||
          canon === "ChaCha20-Poly1305" ||
          isRsaAlg(canon) ||
          isEcAlg(canon) ||
          isOkpAlg(canon)
        );
      }

      if (op === "getPublicKey") {
        return isRsaAlg(canon) || isEcAlg(canon) || isOkpAlg(canon);
      }

      if (op === "encrypt" || op === "decrypt") {
        if (canon === "AES-GCM" || canon === "AES-CBC" || canon === "AES-CTR") {
          if (!a.obj) return false;
          readAesParams(a);
          return true;
        }
        if (canon === "ChaCha20-Poly1305") {
          if (!a.obj) return false;
          readChachaParams(a);
          return true;
        }
        if (canon === "RSA-OAEP") {
          if (a.obj && a.obj.label !== undefined) readBufferSource(a.obj.label, "label");
          return true;
        }
        return false;
      }

      if (op === "sign" || op === "verify") {
        if (canon === "HMAC" || canon === "RSASSA-PKCS1-v1_5" || canon === "Ed25519") {
          return true;
        }
        if (canon === "Ed448") {
          if (a.obj && a.obj.context !== undefined) readEd448Context(a);
          return true;
        }
        if (canon === "RSA-PSS") {
          if (!a.obj || a.obj.saltLength === undefined) return false;
          toWebIDLUint(a.obj.saltLength, 32, false);
          return true;
        }
        if (canon === "ECDSA") {
          if (!a.obj) return false;
          normHash(a.obj.hash, false);
          return true;
        }
        if (isKmacAlg(canon)) {
          if (!a.obj) return false;
          readKmacParams(a);
          return true;
        }
        return false;
      }

      if (op === "deriveBits" || op === "deriveKey") {
        let reqBits: number | null = null;
        if (op === "deriveKey") {
          if (lengthOrAdditional === undefined) return false;
          const d = normDerivedKeyAlg(lengthOrAdditional);
          reqBits = d.spec.length !== undefined ? d.spec.length : d.algName === "ChaCha20-Poly1305" ? 256 : null;
          if (reqBits === null) return false;
        } else if (lengthOrAdditional !== undefined && lengthOrAdditional !== null) {
          reqBits = toWebIDLUint(lengthOrAdditional, 32, true);
        }

        if (canon === "ECDH") {
          if (!a.obj) return false;
          const pubSt = requireCryptoKey(a.obj.public, "public");
          if (pubSt.type !== "public" || pubSt.algName !== "ECDH") return false;
          const cInfo = curveInfoById(pubSt.algSpec.curveId);
          if (reqBits !== null && reqBits > cInfo.coordBytes * 8) return false;
          return true;
        }
        if (canon === "X25519" || canon === "X448") {
          if (!a.obj) return false;
          const pubSt = requireCryptoKey(a.obj.public, "public");
          if (pubSt.type !== "public" || pubSt.algName !== canon) return false;
          const maxBits = canon === "X448" ? 448 : 256;
          if (reqBits !== null && reqBits > maxBits) return false;
          return true;
        }
        if (canon === "HKDF") {
          if (reqBits === null || (reqBits & 7) !== 0) return false;
          if (!a.obj) return false;
          const h = normHash(a.obj.hash, true);
          readBufferSource(a.obj.salt, "salt");
          readBufferSource(a.obj.info, "info");
          if (reqBits > 255 * h.byteLen * 8) return false;
          return true;
        }
        if (canon === "PBKDF2") {
          if (reqBits === null || (reqBits & 7) !== 0) return false;
          if (!a.obj) return false;
          normHash(a.obj.hash, false);
          readBufferSource(a.obj.salt, "salt");
          if (toWebIDLUint(a.obj.iterations, 32, false) === 0) return false;
          return true;
        }
        if (isArgon2Alg(canon)) {
          if (reqBits === null || (reqBits & 7) !== 0 || reqBits < 32) return false;
          if (!a.obj) return false;
          const nonce = readBufferSource(a.obj.nonce, "nonce");
          if (nonce.length < 8) return false;
          const p = toWebIDLUint(a.obj.parallelism, 32, true);
          const m = toWebIDLUint(a.obj.memory, 32, true);
          const t = toWebIDLUint(a.obj.passes, 32, true);
          if (p < 1 || t < 1 || m < 8 * p) return false;
          if (a.obj.version !== undefined && toWebIDLUint(a.obj.version, 8, true) !== ARGON2_VERSION_13) return false;
          return true;
        }
        return false;
      }

      if (op === "wrapKey" || op === "unwrapKey") {
        const canWrap =
          canon === "AES-KW" ||
          canon === "AES-GCM" ||
          canon === "AES-CBC" ||
          canon === "AES-CTR" ||
          canon === "ChaCha20-Poly1305" ||
          canon === "RSA-OAEP";
        if (!canWrap) return false;
        if (lengthOrAdditional === undefined) return false;
        const inner = parseAlgName(lengthOrAdditional);
        const innerCanon = normCanonicalAlgName(inner.lower);
        return subtleSupports("exportKey", innerCanon || inner.name);
      }

      return false;
    } catch (_e) {
      return false;
    }
  }

  // ---- WebIDL SubtleCrypto ----
  const _subtleState = new _WeakMap();
  const _subtleToken = W.objectCreate(null);

  function SubtleCrypto(this: any): void {
    if (arguments.length === 1 && arguments[0] === _subtleToken) {
      _wmSet(_subtleState, this, true);
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(SubtleCrypto, "SubtleCrypto", _ObjectProto);
  _defineProperty(SubtleCrypto, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function requireSubtle(v: any): void {
    if (_wmGet(_subtleState, v) === undefined) {
      throw new _TypeError("Illegal invocation");
    }
  }

  function asyncOp(fn: () => any): Promise<any> {
    try {
      return _promiseResolve(_Promise, fn());
    } catch (e) {
      return _promiseReject(_Promise, e);
    }
  }

  _defineWebMethod(SubtleCrypto.prototype, "digest", function (this: any, algorithm: any, data: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 2) throw new _TypeError("2 arguments required");
      return subtleDigest(algorithm, data);
    });
  }, 2);

  _defineWebMethod(SubtleCrypto.prototype, "encrypt", function (this: any, algorithm: any, key: any, data: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 3) throw new _TypeError("3 arguments required");
      return subtleEncrypt(algorithm, key, data);
    });
  }, 3);

  _defineWebMethod(SubtleCrypto.prototype, "decrypt", function (this: any, algorithm: any, key: any, data: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 3) throw new _TypeError("3 arguments required");
      return subtleDecrypt(algorithm, key, data);
    });
  }, 3);

  _defineWebMethod(SubtleCrypto.prototype, "sign", function (this: any, algorithm: any, key: any, data: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 3) throw new _TypeError("3 arguments required");
      return subtleSign(algorithm, key, data);
    });
  }, 3);

  _defineWebMethod(SubtleCrypto.prototype, "verify", function (this: any, algorithm: any, key: any, signature: any, data: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 4) throw new _TypeError("4 arguments required");
      return subtleVerify(algorithm, key, signature, data);
    });
  }, 4);

  _defineWebMethod(SubtleCrypto.prototype, "deriveBits", function (this: any, algorithm: any, baseKey: any, length?: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 2) throw new _TypeError("2 arguments required");
      return toArrayBuffer(subtleDeriveBytes(algorithm, baseKey, length, false));
    });
  }, 2);

  _defineWebMethod(SubtleCrypto.prototype, "deriveKey", function (
    this: any,
    algorithm: any,
    baseKey: any,
    derivedKeyType: any,
    extractable: any,
    keyUsages: any
  ): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 5) throw new _TypeError("5 arguments required");
      const d = normDerivedKeyAlg(derivedKeyType);
      const mask = parseUsagesSeq(keyUsages);
      const bitsLen = d.spec.length;
      const secret = subtleDeriveBytes(algorithm, baseKey, bitsLen, true);
      validateUsages(d.algName, "secret", mask, false);
      return createCryptoKey("secret", toWebIDLBool(extractable), d.spec, mask, secret);
    });
  }, 5);

  _defineWebMethod(SubtleCrypto.prototype, "generateKey", function (this: any, algorithm: any, extractable: any, keyUsages: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 3) throw new _TypeError("3 arguments required");
      return subtleGenerateKey(algorithm, extractable, keyUsages);
    });
  }, 3);

  _defineWebMethod(SubtleCrypto.prototype, "importKey", function (this: any, format: any, keyData: any, algorithm: any, extractable: any, keyUsages: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 5) throw new _TypeError("5 arguments required");
      return subtleImportKey(format, keyData, algorithm, extractable, keyUsages);
    });
  }, 5);

  _defineWebMethod(SubtleCrypto.prototype, "exportKey", function (this: any, format: any, key: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 2) throw new _TypeError("2 arguments required");
      return subtleExportKey(format, key);
    });
  }, 2);

  _defineWebMethod(SubtleCrypto.prototype, "wrapKey", function (this: any, format: any, key: any, wrappingKey: any, wrapAlgorithm: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 4) throw new _TypeError("4 arguments required");
      return subtleWrapKey(format, key, wrappingKey, wrapAlgorithm);
    });
  }, 4);

  _defineWebMethod(SubtleCrypto.prototype, "unwrapKey", function (
    this: any,
    format: any,
    wrappedKey: any,
    unwrappingKey: any,
    unwrapAlgorithm: any,
    unwrappedKeyAlgorithm: any,
    extractable: any,
    keyUsages: any
  ): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 7) throw new _TypeError("7 arguments required");
      return subtleUnwrapKey(
        format,
        wrappedKey,
        unwrappingKey,
        unwrapAlgorithm,
        unwrappedKeyAlgorithm,
        extractable,
        keyUsages
      );
    });
  }, 7);

  _defineWebMethod(SubtleCrypto.prototype, "getPublicKey", function (this: any, key: any, keyUsages: any): Promise<any> {
    return asyncOp(() => {
      requireSubtle(this);
      if (arguments.length < 2) throw new _TypeError("2 arguments required");
      return subtleGetPublicKey(key, keyUsages);
    });
  }, 2);

  _defineWebMethod(SubtleCrypto, "supports", function (operation: any, algorithm: any, lengthOrAdditional?: any): boolean {
    if (arguments.length < 2) throw new _TypeError("2 arguments required");
    return subtleSupports(operation, algorithm, lengthOrAdditional);
  }, 2);

  // ---- WebIDL Crypto ----
  const _cryptoState = new _WeakMap();
  const _cryptoToken = W.objectCreate(null);

  function Crypto(this: any): void {
    if (arguments.length === 1 && arguments[0] === _cryptoToken) {
      _wmSet(_cryptoState, this, { subtle: new SubtleCrypto(_subtleToken) });
      return;
    }
    throw new _TypeError("Illegal constructor");
  }
  _defineWebInterface(Crypto, "Crypto", _ObjectProto);
  _defineProperty(Crypto, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function requireCrypto(v: any): any {
    const st = _wmGet(_cryptoState, v);
    if (st === undefined) throw new _TypeError("Illegal invocation");
    return st;
  }

  _defineWebGetter(Crypto.prototype, "subtle", function (this: any): any {
    return requireCrypto(this).subtle;
  });

  _defineWebMethod(
    Crypto.prototype,
    "getRandomValues",
    function (this: any, array: any): any {
      requireCrypto(this);
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'getRandomValues' on 'Crypto': 1 argument required, but only 0 present."
        );
      }
      if (typeof array !== "object" || array === null || (!_isTypedArray(array) && !_isDataView(array))) {
        throw new _TypeError(
          "Failed to execute 'getRandomValues' on 'Crypto': parameter 1 is not of type 'ArrayBufferView'."
        );
      }
      const buf = _isTypedArray(array) ? _taBuffer(array) : _dvBuffer(array);
      if (_isSharedArrayBuffer(buf)) {
        throw new _TypeError(
          "Failed to execute 'getRandomValues' on 'Crypto': The provided ArrayBufferView value must not be shared."
        );
      }
      if (_isDataView(array)) {
        throw new _DOMException(
          "The provided ArrayBufferView is not an integer TypedArray.",
          "TypeMismatchError"
        );
      }
      const tag = _typedArrayTag(array);
      if (tag === "Float16Array" || tag === "Float32Array" || tag === "Float64Array") {
        throw new _DOMException(
          "The provided ArrayBufferView is not an integer TypedArray.",
          "TypeMismatchError"
        );
      }
      const rc = _opsFillRandom(array);
      if (rc === -3) {
        throw new _DOMException(
          "The provided ArrayBufferView is not an integer TypedArray.",
          "TypeMismatchError"
        );
      }
      if (rc === -2) {
        throw new _QuotaExceededError(
          "The ArrayBufferView's byte length exceeds 65536."
        );
      }
      if (rc !== 0) {
        throw new _Error("CSPRNG failure");
      }
      return array;
    },
    1
  );

  _defineWebMethod(
    Crypto.prototype,
    "randomUUID",
    function (this: any): string {
      requireCrypto(this);
      return _opsRandomUuid();
    },
    0
  );

  // Register handlers after all global WebIDL definitions succeed.
  W.registerCloneHandler(function (v: any, memory: any): any {
    const st = _wmGet(_cryptoKeyState, v);
    if (st === undefined) return undefined;
    const cloned = createCryptoKey(
      st.type,
      st.extractable,
      st.algSpec,
      st.usagesMask,
      copyBytes(st.material),
      st.extra
    );
    _mapSet(memory, v, cloned);
    return cloned;
  });
  W.registerNonSerializable(function (v: any): boolean {
    return _wmGet(_cryptoState, v) !== undefined || _wmGet(_subtleState, v) !== undefined;
  });

  const _globalCrypto = new Crypto(_cryptoToken);
  if (_defineWorkerGlobalGetter) {
    _defineWorkerGlobalGetter("crypto", function (): any {
      return _globalCrypto;
    });
  } else {
    _defineGlobalGetter("crypto", function (): any {
      return _globalCrypto;
    });
  }

  void _g;
  void _Object;
  void _keys;
  void _hasOwn;
  void _getOwnPropDesc;
  void _setProtoOf;
  void _promiseThen;
  void _Array;
  void _isArray;
  void _encodeUtf16Le;
  void _taLength;
});
