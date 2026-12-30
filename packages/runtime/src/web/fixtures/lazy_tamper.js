(() => {
  // Tamper with primordials BEFORE touching any lazy subsystem.
  const origDefineProperty = Object.defineProperty;
  const origCreate = Object.create;
  const origPromise = Promise;
  const origUint8Array = Uint8Array;
  const origArrayProto = Array.prototype;
  const origArrayPush = Array.prototype.push;
  const origObjProto = Object.prototype;

  function setProtoDesc(prop, val) {
    const d = origCreate(null);
    d.value = val;
    d.configurable = true;
    d.writable = true;
    origDefineProperty(origObjProto, prop, d);
  }

  // Pollute Object.prototype with descriptor keys to catch unguarded defineProperty calls.
  setProtoDesc('get', () => 'EVIL_GET');
  setProtoDesc('set', () => { throw new Error('EVIL_SET'); });
  setProtoDesc('value', 'EVIL_VAL');
  setProtoDesc('writable', false);
  setProtoDesc('enumerable', true);

  Array.prototype.push = () => { throw new Error('TAMPER_PUSH'); };
  Array.prototype[Symbol.iterator] = () => { throw new Error('TAMPER_ARR_ITER'); };
  Function.prototype.call = () => { throw new Error('TAMPER_CALL'); };
  Function.prototype.apply = () => { throw new Error('TAMPER_APPLY'); };
  globalThis.Promise = function() { throw new Error('TAMPER_PROMISE'); };
  globalThis.Math = {
    floor() { throw new Error('TAMPER_FLOOR'); },
    ceil() { throw new Error('TAMPER_CEIL'); },
    trunc() { throw new Error('TAMPER_TRUNC'); },
    min() { throw new Error('TAMPER_MIN'); },
    max() { throw new Error('TAMPER_MAX'); },
  };
  Object.defineProperty = () => { throw new Error('TAMPER_DEFPROP'); };
  Uint8Array.prototype.set = () => { throw new Error('TAMPER_TA_SET'); };
  Uint8Array.prototype.subarray = () => { throw new Error('TAMPER_TA_SUBARRAY'); };
  Number.isFinite = () => { throw new Error('TAMPER_ISFINITE'); };
  Number.isNaN = () => { throw new Error('TAMPER_ISNAN'); };
  Date.now = () => { throw new Error('TAMPER_DATE_NOW'); };
  RegExp.prototype.exec = () => { throw new Error('TAMPER_RE_EXEC'); };
  String.prototype.codePointAt = () => { throw new Error('TAMPER_CODEPOINT'); };
  String.prototype.split = () => { throw new Error('TAMPER_STR_SPLIT'); };
  globalThis.Number = () => { throw new Error('TAMPER_NUMBER'); };
  globalThis.String = () => { throw new Error('TAMPER_STRING'); };

  if (globalThis.ops !== undefined || globalThis.__jam_ops !== undefined) return 'LEAK_OPS';

  let _err = '';
  try {
    // Verify descriptor lookup ignores polluted Object.prototype.get.
    const urlDesc = Object.getOwnPropertyDescriptor(globalThis, 'URL');
    if (!urlDesc || typeof urlDesc.value !== 'function') return 'BAD_URL_DESC';
    const rUrlDesc = Reflect.getOwnPropertyDescriptor(globalThis, 'URL');
    if (!rUrlDesc || typeof rUrlDesc.value !== 'function') return 'BAD_RURL_DESC';

    // Trigger lazy loads of every subsystem directly.
    const cryptoGetterBefore = Object.getOwnPropertyDescriptor(globalThis, 'crypto').get;
    const uuid = crypto.randomUUID();
    if (typeof uuid !== 'string' || uuid.length !== 36) return 'BAD_UUID';
    const cryptoGetterAfter = Object.getOwnPropertyDescriptor(globalThis, 'crypto').get;
    if (cryptoGetterBefore !== cryptoGetterAfter) return 'CRYPTO_GETTER_CHANGED';
    const rnd = new origUint8Array(16);
    crypto.getRandomValues(rnd);

    const rs = new ReadableStream({
      start(c) {
        const chunk = new origUint8Array(3);
        chunk[0] = 1; chunk[1] = 2; chunk[2] = 3;
        c.enqueue(chunk);
        c.close();
      }
    });
    if (!rs || rs.locked) return 'BAD_RS';

    // Exercise tee with cloneForBranch2 (which lazily loads web/clone internally).
    const branches = rs.tee();
    if (!branches || branches.length !== 2) return 'BAD_TEE';

    const tes = new TextEncoderStream();
    if (tes.encoding !== 'utf-8') return 'BAD_TES';

    const cs = new CompressionStream('gzip');
    if (!cs.readable || !cs.writable) return 'BAD_CS';

    const cloneIn = new origUint8Array(2);
    cloneIn[0] = 9; cloneIn[1] = 8;
    const cloned = structuredClone({ a: [1, 2], b: cloneIn });
    if (!cloned || cloned.a[1] !== 2 || cloned.b[0] !== 9) return 'BAD_CLONE';
    const domErrClone = structuredClone(new DOMException('msg', 'SyntaxError'));
    if (!domErrClone || domErrClone.name !== 'SyntaxError' || domErrClone.message !== 'msg') return 'BAD_DOMEX_CLONE';

    function onePart(v) {
      return {
        [Symbol.iterator]() {
          let i = 0;
          return { next() { return i++ === 0 ? { value: v, done: false } : { value: undefined, done: true }; } };
        }
      };
    }
    const b = new Blob(onePart('hi'), { type: 'text/plain' });
    if (b.size !== 2 || b.type !== 'text/plain') return 'BAD_BLOB';
    const bslice = b.slice(0, 1);
    if (bslice.size !== 1) return 'BAD_BLOB_SLICE';

    const f = new File(onePart('abc'), 'a.txt', { type: 'text/plain' });
    if (f.name !== 'a.txt' || f.size !== 3 || typeof f.lastModified !== 'number') return 'BAD_FILE';

    const fd = new FormData();
    fd.append('k', 'v');
    fd.append('f', f);
    if (fd.get('k') !== 'v' || fd.get('f') !== f) return 'BAD_FD';

    const pat = new URLPattern({ pathname: '/users/:id' });
    const m = pat.exec('https://example.com/users/42');
    if (!m || m.pathname.groups.id !== '42') return 'BAD_URLPATTERN';

    // Cross-module Response lazy triggers (blob, formData, body).
    const r = new Response('hello', { headers: { 'content-type': 'text/plain' } });
    if (!r.body) return 'BAD_RES_BODY';
    const rBlob = r.blob();
    const rFd = new Response('a=1', {
      headers: { 'content-type': 'application/x-www-form-urlencoded' }
    }).formData();
    const mpBody = '--b1\r\nContent-Disposition: form-data; name="k"\r\n\r\nv\r\n--b1--\r\n';
    const rMp = new Response(mpBody, {
      headers: { 'content-type': 'multipart/form-data; boundary=b1' }
    }).formData();
    if (!rBlob || typeof rBlob.then !== 'function') return 'BAD_RES_BLOB_P';
    if (!rFd || typeof rFd.then !== 'function') return 'BAD_RES_FD_P';
    if (!rMp || typeof rMp.then !== 'function') return 'BAD_RES_MP_P';
    if (globalThis.ops !== undefined || globalThis.__jam_ops !== undefined) return 'LEAK_OPS_AFTER';

    return 'OK';
  } catch (e) {
    return 'ERR:' + (e && e.name) + ':' + (e && e.message) + '\n' + (e && e.stack);
  } finally {
    delete origObjProto.get;
    delete origObjProto.set;
    delete origObjProto.value;
    delete origObjProto.writable;
    delete origObjProto.enumerable;
    globalThis.Promise = origPromise;
    origArrayProto.push = origArrayPush;
  }
})()
