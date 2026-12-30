// WHATWG XHR Standard: `FormData`.
// Pure precompiled TypeScript built on captured primordials (`ops._`) and `Blob`/`File`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _objectCreate = W.objectCreate;
  const _safeCall = W.call;
  const _symIterator = W.symIterator;
  const _symToStringTag = W.symToStringTag;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;

  function _isBlob(v: any): boolean {
    return W.isBlob ? W.isBlob(v) : false;
  }
  function _isFile(v: any): boolean {
    return W.isFile ? W.isFile(v) : false;
  }
  const _dateNow = W.dateNow;

  const _defineWebInterface = W.defineWebInterface;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;

  const _fdState = new _WeakMap();
  const _fdIterState = new _WeakMap();

  function makeEntry(name: string, value: any, filename?: any): { name: string; value: any } {
    if (_isBlob(value)) {
      if (filename !== undefined) {
        const fname = _toWebIDLString(filename);
        const lm = _isFile(value) ? W.fileLastModified(value) : _dateNow();
        return {
          name,
          value: W.createFileRaw(W.blobBytes(value), W.blobType(value), fname, lm),
        };
      }
      if (_isFile(value)) {
        return { name, value };
      }
      return {
        name,
        value: W.createFileRaw(W.blobBytes(value), W.blobType(value), "blob", _dateNow()),
      };
    }
    return { name, value: _toWebIDLString(value) };
  }

  function makeEntryValue(entry: { name: string; value: any }, kind: string): any {
    if (kind === "key") return entry.name;
    if (kind === "value") return entry.value;
    return [entry.name, entry.value];
  }

  const _IteratorProto = W.IteratorPrototype;
  const _fdIterProto = _objectCreate(_IteratorProto);
  _defineWebMethod(_fdIterProto, "next", function (this: any): any {
    const st = _wmGet(_fdIterState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    const fdSt = st.fdState;
    if (st.index >= fdSt.len) {
      return { value: undefined, done: true };
    }
    const entry = fdSt.items[st.index++];
    return { value: makeEntryValue(entry, st.kind), done: false };
  }, 0);
  _defineProperty(_fdIterProto, _symToStringTag, {
    value: "FormData Iterator",
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function createIterator(fd: any, kind: string): any {
    const st = _wmGet(_fdState, fd);
    if (!st) throw new _TypeError("Illegal invocation");
    const iter = _objectCreate(_fdIterProto);
    _wmSet(_fdIterState, iter, { fdState: st, index: 0, kind });
    return iter;
  }

  function FormData(this: any, form?: any, _submitter?: any): void {
    if (!new.target) {
      throw new _TypeError("Failed to construct 'FormData': Please use the 'new' operator.");
    }
    if (arguments.length > 0 && form !== undefined) {
      throw new _TypeError(
        "Failed to construct 'FormData': parameter 1 is not of type 'HTMLFormElement'."
      );
    }
    _wmSet(_fdState, this, { items: _arrNew(), len: 0 });
  }
  _defineWebInterface(FormData, "FormData", _ObjectProto);
  _defineProperty(FormData, "length", { value: 0, writable: false, enumerable: false, configurable: true });

  _defineWebMethod(FormData.prototype, "append", function (this: any, name: any, value: any, filename?: any): void {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 2) {
      throw new _TypeError(
        "Failed to execute 'append' on 'FormData': 2 arguments required, but only " + arguments.length + " present."
      );
    }
    const n = _toWebIDLString(name);
    if (arguments.length >= 3 && !_isBlob(value)) {
      throw new _TypeError(
        "Failed to execute 'append' on 'FormData': parameter 2 is not of type 'Blob'."
      );
    }
    const entry = makeEntry(n, value, arguments.length >= 3 ? filename : undefined);
    _arrSet(st.items, st.len++, entry);
  }, 2);

  _defineWebMethod(FormData.prototype, "delete", function (this: any, name: any): void {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'delete' on 'FormData': 1 argument required.");
    }
    const n = _toWebIDLString(name);
    const out = _arrNew();
    let k = 0;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name !== n) {
        _arrSet(out, k++, st.items[i]);
      }
    }
    st.items = out;
    st.len = k;
  }, 1);

  _defineWebMethod(FormData.prototype, "get", function (this: any, name: any): any {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'get' on 'FormData': 1 argument required.");
    }
    const n = _toWebIDLString(name);
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === n) return st.items[i].value;
    }
    return null;
  }, 1);

  _defineWebMethod(FormData.prototype, "getAll", function (this: any, name: any): any[] {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'getAll' on 'FormData': 1 argument required.");
    }
    const n = _toWebIDLString(name);
    const out: any[] = [];
    let k = 0;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === n) {
        _arrSet(out, k++, st.items[i].value);
      }
    }
    out.length = k;
    return out;
  }, 1);

  _defineWebMethod(FormData.prototype, "has", function (this: any, name: any): boolean {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 1) {
      throw new _TypeError("Failed to execute 'has' on 'FormData': 1 argument required.");
    }
    const n = _toWebIDLString(name);
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === n) return true;
    }
    return false;
  }, 1);

  _defineWebMethod(FormData.prototype, "set", function (this: any, name: any, value: any, filename?: any): void {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (arguments.length < 2) {
      throw new _TypeError(
        "Failed to execute 'set' on 'FormData': 2 arguments required, but only " + arguments.length + " present."
      );
    }
    const n = _toWebIDLString(name);
    if (arguments.length >= 3 && !_isBlob(value)) {
      throw new _TypeError(
        "Failed to execute 'set' on 'FormData': parameter 2 is not of type 'Blob'."
      );
    }
    const entry = makeEntry(n, value, arguments.length >= 3 ? filename : undefined);
    const out = _arrNew();
    let k = 0;
    let replaced = false;
    for (let i = 0; i < st.len; i++) {
      if (st.items[i].name === n) {
        if (!replaced) {
          _arrSet(out, k++, entry);
          replaced = true;
        }
      } else {
        _arrSet(out, k++, st.items[i]);
      }
    }
    if (!replaced) {
      _arrSet(out, k++, entry);
    }
    st.items = out;
    st.len = k;
  }, 2);

  const entriesFn = function (this: any): any {
    return createIterator(this, "key+value");
  };
  _defineWebMethod(FormData.prototype, "entries", entriesFn, 0);
  _defineWebMethod(FormData.prototype, "keys", function (this: any): any {
    return createIterator(this, "key");
  }, 0);
  _defineWebMethod(FormData.prototype, "values", function (this: any): any {
    return createIterator(this, "value");
  }, 0);
  _defineWebMethod(FormData.prototype, "forEach", function (this: any, callback: any, thisArg?: any): void {
    const st = _wmGet(_fdState, this);
    if (!st) throw new _TypeError("Illegal invocation");
    if (typeof callback !== "function") {
      throw new _TypeError("Failed to execute 'forEach' on 'FormData': parameter 1 is not of type 'Function'.");
    }
    let i = 0;
    while (i < st.len) {
      const entry = st.items[i];
      _safeCall(callback, thisArg, entry.value, entry.name, this);
      i++;
    }
  }, 1);
  _defineProperty(FormData.prototype, _symIterator, {
    value: FormData.prototype.entries,
    writable: true,
    enumerable: false,
    configurable: true,
  });

  W.registerNonSerializable(function (v: any): boolean {
    return _wmGet(_fdState, v) !== undefined;
  });

  W.FormData = FormData;
  W.formDataAppend = function (fd: any, name: string, value: any): void {
    const st = _wmGet(_fdState, fd);
    if (!st) return;
    _arrSet(st.items, st.len++, makeEntry(name, value));
  };
  W.isFormData = (v: any): boolean => _wmGet(_fdState, v) !== undefined;
  W.formDataEntries = (v: any): any[] => {
    const st = _wmGet(_fdState, v);
    if (!st) return [];
    const copy: any[] = [];
    for (let i = 0; i < st.len; i++) {
      _arrSet(copy, i, { name: st.items[i].name, value: st.items[i].value });
    }
    copy.length = st.len;
    return copy;
  };
});
