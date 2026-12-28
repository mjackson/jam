  const {
    _ObjectCreate, _ObjectDefineProperty, _dataDesc, _Number, _NumberIsFinite,
    _MathTrunc, _RangeError, _strCharCodeAt, _TypeError,
  } = rt.I;
  const { webidl } = rt;

  // ---- Minimal Response shim (replaced by full Fetch Headers/Request/Response in 4F) ----
  class Response {
    constructor(body, init) {
      const b = body == null ? '' : webidl.DOMString(body);
      let st = 200;
      if (init && init.status !== undefined) {
        st = _Number(init.status);
        if (!_NumberIsFinite(st) || _MathTrunc(st) !== st || st < 200 || st > 599) {
          throw new _RangeError('Response status must be an integer between 200 and 599');
        }
      }
      let ct = 'application/json; charset=utf-8';
      if (init && init.headers && init.headers['content-type'] !== undefined) {
        ct = webidl.DOMString(init.headers['content-type']);
        for (let i = 0; i < ct.length; i++) {
          const c = _strCharCodeAt(ct, i);
          if (c === 0 || c === 10 || c === 13) {
            throw new _TypeError('Invalid header value');
          }
        }
      }
      _ObjectDefineProperty(this, 'body', _dataDesc(b, true, true, true));
      _ObjectDefineProperty(this, 'status', _dataDesc(st, true, true, true));
      _ObjectDefineProperty(this, 'contentType', _dataDesc(ct, true, true, true));
    }
  }

  const exp = _ObjectCreate(null);
  exp.Response = Response;
  return exp;
