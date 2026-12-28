  const { _ObjectCreate, _TypeError, _u8Set, _isU8, _isAB, _taLength, _taBuffer, _taByteLength, _abDetached } = rt.I;
  const { webCall, strToUtf16, strToUtf8, utf8ToStr, latin1ToStr } = rt.bridge;
  const { makeBrand, configureInterface, makeWireWriter, makeWireReader, webidl, throwWebError, callWeb } = rt;

  // ---- atob / btoa (WHATWG HTML forgiving-base64, native Blood) ----
  function btoa(data) {
    webidl.requiredArgs(arguments.length, 1);
    const out = callWeb(
      OP_BTOA,
      strToUtf16(webidl.DOMString(data)),
      'btoa',
      'The string to be encoded contains characters outside of the Latin1 range.'
    );
    return utf8ToStr(out);
  }

  function atob(data) {
    webidl.requiredArgs(arguments.length, 1);
    const out = callWeb(
      OP_ATOB,
      strToUtf16(webidl.DOMString(data)),
      'atob',
      'The string to be decoded is not correctly encoded.'
    );
    return latin1ToStr(out);
  }

  // ---- TextEncoder (WHATWG Encoding §7.2, native Blood) ----
  const teBrand = makeBrand();
  const getTe = teBrand[0];
  const setTe = teBrand[1];
  class TextEncoder {
    constructor() {
      setTe(this, true);
    }
    get encoding() {
      getTe(this);
      return 'utf-8';
    }
    encode(input = '') {
      getTe(this);
      const s = input === undefined ? '' : webidl.DOMString(input);
      return callWeb(OP_TEXT_ENCODE, strToUtf16(s), 'TextEncoder.encode');
    }
    encodeInto(source, destination) {
      getTe(this);
      webidl.requiredArgs(arguments.length, 2);
      if (!_isU8(destination)) {
        throw new _TypeError('destination must be a Uint8Array');
      }
      const s = webidl.DOMString(source);
      const dbuf = _taBuffer(destination);
      if (_isAB(dbuf) && _abDetached(dbuf)) {
        return { read: 0, written: 0 };
      }
      const u16 = strToUtf16(s);
      let maxOut = 0;
      try { maxOut = _taByteLength(destination); } catch (_) { return { read: 0, written: 0 }; }
      if (maxOut === 0) return { read: 0, written: 0 };
      const w = makeWireWriter(4 + _taLength(u16));
      w.u32(maxOut);
      w.bytes(u16);
      const data = callWeb(OP_TEXT_ENCODE_INTO, w.finish(), 'TextEncoder.encodeInto');
      const r = makeWireReader(data);
      const read = r.u32();
      const written = r.u32();
      if (written > 0) {
        _u8Set(destination, r.bytes(written), 0);
      }
      return { read, written };
    }
  }
  configureInterface(TextEncoder, 'TextEncoder');

  // ---- TextDecoder (WHATWG Encoding §7.1, native Blood streaming state machine) ----
  const tdBrand = makeBrand();
  const getTd = tdBrand[0];
  const setTd = tdBrand[1];
  function initTdState(label, fatal, ignoreBOM) {
    const lblBytes = strToUtf8(label);
    const w = makeWireWriter(2 + _taLength(lblBytes));
    w.u8(fatal ? 1 : 0);
    w.u8(ignoreBOM ? 1 : 0);
    w.bytes(lblBytes);
    const data = callWeb(
      OP_TEXT_DECODER_INIT,
      w.finish(),
      'TextDecoder',
      'The encoding label provided ("' + label + '") is invalid.'
    );
    const r = makeWireReader(data);
    r.u8(); // enc_id
    const encoding = r.str();
    const state = r.bytesCopy(16);
    return { encoding, state };
  }

  class TextDecoder {
    constructor(label = 'utf-8', options = undefined) {
      const lbl = label === undefined ? 'utf-8' : webidl.DOMString(label);
      const opts = webidl.dictionary(options, 'options');
      const fatal = webidl.boolean(opts && opts.fatal);
      const ignoreBOM = webidl.boolean(opts && opts.ignoreBOM);
      const init = initTdState(lbl, fatal, ignoreBOM);
      setTd(this, {
        encoding: init.encoding,
        fatal,
        ignoreBOM,
        state: init.state,
      });
    }
    get encoding() { return getTd(this).encoding; }
    get fatal() { return getTd(this).fatal; }
    get ignoreBOM() { return getTd(this).ignoreBOM; }
    decode(input = undefined, options = undefined) {
      const slot = getTd(this);
      webidl.validateBufferSource(input, 'decode');
      const opts = webidl.dictionary(options, 'options');
      const stream = webidl.boolean(opts && opts.stream);
      const bytes = webidl.BufferSource(input, 'decode');
      const w = makeWireWriter(17 + _taLength(bytes));
      w.bytes(slot.state);
      w.u8(stream ? 1 : 0);
      w.bytes(bytes);
      const r = webCall(OP_TEXT_DECODE, w.finish());
      if (r.rc === RC_BUF_TOO_SMALL) {
        throwWebError(r.rc, 'TextDecoder.decode');
      }
      if (r.rc !== RC_OK) {
        // Reset streaming state on fatal error per WHATWG §7.1.1.
        try {
          slot.state = initTdState(slot.encoding, slot.fatal, slot.ignoreBOM).state;
        } catch (_) {}
        throw new _TypeError('The encoded data was not valid for encoding ' + slot.encoding);
      }
      const rd = makeWireReader(r.data);
      slot.state = rd.bytesCopy(16);
      return utf8ToStr(rd.rest());
    }
  }
  configureInterface(TextDecoder, 'TextDecoder');

  const exp = _ObjectCreate(null);
  exp.atob = atob;
  exp.btoa = btoa;
  exp.TextEncoder = TextEncoder;
  exp.TextDecoder = TextDecoder;
  return exp;
