  // ---- Minimal Response shim (replaced by full Fetch Headers/Request/Response in 4F) ----
  if (typeof globalThis.Response === 'undefined') {
    globalThis.Response = class Response {
      constructor(body, init) {
        this.body = body == null ? '' : webidl.DOMString(body);
        let st = 200;
        if (init && init.status !== undefined) {
          st = Number(init.status);
          if (!_NumberIsFinite(st) || _MathTrunc(st) !== st || st < 200 || st > 599) {
            throw new _RangeError('Response status must be an integer between 200 and 599');
          }
        }
        this.status = st;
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
        this.contentType = ct;
      }
    };
  }
