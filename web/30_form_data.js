  // ---- Minimal FormData (pair-iterable [name, value] entries) ----
  const [getFd, setFd] = makeBrand('FormData');
  class FormData {
    constructor() {
      setFd(this, { entries: [] });
    }
    append(name, value) {
      const slot = getFd(this);
      webidl.requiredArgs(arguments.length, 2);
      _arrPush(slot.entries, [webidl.DOMString(name), webidl.DOMString(value)]);
    }
    delete(name) {
      const slot = getFd(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.DOMString(name);
      const next = [];
      for (let i = 0; i < slot.entries.length; i++) {
        if (slot.entries[i][0] !== k) _arrPush(next, slot.entries[i]);
      }
      slot.entries = next;
    }
    get(name) {
      const slot = getFd(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.DOMString(name);
      for (let i = 0; i < slot.entries.length; i++) {
        if (slot.entries[i][0] === k) return slot.entries[i][1];
      }
      return null;
    }
    getAll(name) {
      const slot = getFd(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.DOMString(name);
      const out = [];
      for (let i = 0; i < slot.entries.length; i++) {
        if (slot.entries[i][0] === k) _arrPush(out, slot.entries[i][1]);
      }
      return out;
    }
    has(name) {
      const slot = getFd(this);
      webidl.requiredArgs(arguments.length, 1);
      const k = webidl.DOMString(name);
      for (let i = 0; i < slot.entries.length; i++) {
        if (slot.entries[i][0] === k) return true;
      }
      return false;
    }
    set(name, value) {
      const slot = getFd(this);
      webidl.requiredArgs(arguments.length, 2);
      const k = webidl.DOMString(name);
      const v = webidl.DOMString(value);
      let found = false;
      const next = [];
      for (let i = 0; i < slot.entries.length; i++) {
        if (slot.entries[i][0] === k) {
          if (!found) { _arrPush(next, [k, v]); found = true; }
        } else {
          _arrPush(next, slot.entries[i]);
        }
      }
      if (!found) _arrPush(next, [k, v]);
      slot.entries = next;
    }
  }
  installPairIterable(FormData, (self) => getFd(self).entries);
  configureInterface(FormData, 'FormData');
  globalThis.FormData = FormData;
