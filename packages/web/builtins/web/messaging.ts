// HTML §9.3 Channel Messaging (`MessageChannel`, `MessagePort`).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and `ops.queueTask`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _DOMException = W.DOMException;
  const _Array = W.Array;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _objectCreate = W.objectCreate;
  const _freeze = W.freeze;
  const _defineProperty = W.defineProperty;
  const _getOwnPropDesc = W.getOwnPropDesc;
  const _setProtoOf = W.setProtoOf;
  const _reflectConstruct = W.reflectConstruct;
  const _safeCall = W.call;
  const _symIterator = W.symIterator;
  const _arrNew = W.arrNew;
  const _arrSet = W.arrSet;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebAccessor = W.defineWebAccessor;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLSequence = W.toWebIDLSequence;
  const _registerNonSerializable = W.registerNonSerializable;
  const _registerTransferHandler = W.registerTransferHandler;

  const _EventTarget = W.EventTarget;
  const _dispatchEvent = _EventTarget.prototype.dispatchEvent;
  const _defineEventHandler = W.defineEventHandler;
  const _createTrustedMessageEvent = W.createTrustedMessageEvent;
  const _structuredSerializeWithTransfer = W.structuredSerializeWithTransfer;
  const _structuredDeserializeWithTransfer = W.structuredDeserializeWithTransfer;
  const _opsQueueTask = ops.queueTask;

  // ---- Internal Brand & State ----
  const _portState = new _WeakMap();
  const _channelState = new _WeakMap();

  function isMessagePort(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    return _wmGet(_portState, v) !== undefined;
  }

  function isMessageChannel(v: any): boolean {
    if (typeof v !== "object" || v === null) return false;
    return _wmGet(_channelState, v) !== undefined;
  }

  function getPortState(receiver: any): any {
    if (typeof receiver !== "object" || receiver === null) {
      throw new _TypeError("Illegal invocation");
    }
    const st = _wmGet(_portState, receiver);
    if (st === undefined) {
      throw new _TypeError("Illegal invocation");
    }
    return st;
  }

  function dataCloneError(msg: string): any {
    return new _DOMException(msg, "DataCloneError");
  }

  function resetPortQueue(st: any): void {
    const fresh = _arrNew();
    fresh.length = 0;
    st.queue = fresh;
    st.queueHead = 0;
  }

  function dropSerializedRecord(record: any): void {
    if (record === null || typeof record !== "object") return;
    const list = record.transferList;
    if (!list) return;
    const len = list.length;
    for (let i = 0; i < len; i++) {
      const tv = list[i];
      if (isMessagePort(tv)) {
        const tvSt = _wmGet(_portState, tv);
        if (tvSt !== undefined) {
          const tvPeer = tvSt.entangled;
          if (tvPeer !== null) {
            tvSt.entangled = null;
            const tvPeerSt = _wmGet(_portState, tvPeer);
            if (tvPeerSt !== undefined && tvPeerSt.entangled === tv) {
              tvPeerSt.entangled = null;
            }
          }
          clearPortQueue(tvSt);
        }
      }
    }
  }

  function clearPortQueue(st: any): void {
    const q = st.queue;
    const head = st.queueHead;
    const len = q.length;
    resetPortQueue(st);
    for (let i = head; i < len; i++) {
      const item = q[i];
      if (item && item.record) {
        dropSerializedRecord(item.record);
      }
    }
  }

  function deliverMessageItem(port: any, item: any): void {
    let deserialized: any;
    let ports: any[];
    try {
      if (item.isError) {
        throw dataCloneError("Failed to deserialize message.");
      }
      const res = _structuredDeserializeWithTransfer(item.record);
      deserialized = res.deserialized;
      const transferred = res.transferredValues;
      ports = new _Array();
      let pIdx = 0;
      if (transferred) {
        const len = transferred.length;
        for (let i = 0; i < len; i++) {
          const tv = transferred[i];
          if (isMessagePort(tv)) {
            _arrSet(ports, pIdx++, tv);
          }
        }
      }
      _freeze(ports);
    } catch (_err) {
      const errEv = _createTrustedMessageEvent(
        "messageerror",
        null,
        "",
        "",
        null,
        _freeze(new _Array())
      );
      _safeCall(_dispatchEvent, port, errEv);
      return;
    }
    const ev = _createTrustedMessageEvent("message", deserialized, "", "", null, ports);
    _safeCall(_dispatchEvent, port, ev);
  }

  function schedulePump(port: any, st: any): void {
    if (st.pumpScheduled || st.closed || st.neutered || !st.enabled) return;
    if (st.queueHead >= st.queue.length) return;
    st.pumpScheduled = true;
    try {
      _opsQueueTask(function (): void {
        st.pumpScheduled = false;
        if (st.closed || st.neutered || !st.enabled || st.queueHead >= st.queue.length) {
          return;
        }
        const q = st.queue;
        const item = q[st.queueHead];
        q[st.queueHead] = undefined;
        st.queueHead++;
        if (st.queueHead >= q.length) {
          resetPortQueue(st);
        } else if (st.queueHead >= 64 && st.queueHead * 2 >= q.length) {
          const rem = q.length - st.queueHead;
          const fresh = _arrNew();
          for (let i = 0; i < rem; i++) {
            fresh[i] = q[st.queueHead + i];
          }
          fresh.length = rem;
          st.queue = fresh;
          st.queueHead = 0;
        }
        // Schedule next message as a separate task before dispatching so already-queued
        // messages preserve task order while microtasks run strictly between messages.
        if (st.queueHead < st.queue.length) {
          schedulePump(port, st);
        }
        deliverMessageItem(port, item);
      });
    } catch (err) {
      st.pumpScheduled = false;
      throw err;
    }
  }

  function startPort(port: any): void {
    const st = getPortState(port);
    if (st.closed || st.neutered) return;
    if (!st.enabled) {
      st.enabled = true;
      if (st.queueHead < st.queue.length) {
        schedulePump(port, st);
      }
    }
  }

  function validateTransferEntry(item: any): any {
    if (item === null || (typeof item !== "object" && typeof item !== "function")) {
      throw new _TypeError(
        "Failed to execute 'postMessage' on 'MessagePort': Transfer list entries must be objects."
      );
    }
    return item;
  }

  function consumeSequenceWithMethod(iterable: any, iterMethod: any): any {
    const iter = _safeCall(iterMethod, iterable);
    if (iter === null || (typeof iter !== "object" && typeof iter !== "function")) {
      throw new _TypeError(
        "Failed to execute 'postMessage' on 'MessagePort': Iterator is not an object."
      );
    }
    const nextMethod = iter.next;
    if (typeof nextMethod !== "function") {
      throw new _TypeError(
        "Failed to execute 'postMessage' on 'MessagePort': Iterator next is not callable."
      );
    }
    const list: any = _arrNew();
    let len = 0;
    while (true) {
      const step = _safeCall(nextMethod, iter);
      if (step === null || (typeof step !== "object" && typeof step !== "function")) {
        throw new _TypeError(
          "Failed to execute 'postMessage' on 'MessagePort': Iterator result is not an object."
        );
      }
      if (step.done) break;
      list[len++] = validateTransferEntry(step.value);
    }
    list.length = len;
    return list;
  }

  function parsePostMessageTransfer(arg: any): any {
    if (arg === undefined || arg === null) {
      return null;
    }
    if (typeof arg !== "object" && typeof arg !== "function") {
      throw new _TypeError(
        "Failed to execute 'postMessage' on 'MessagePort': The provided value cannot be converted to a sequence or StructuredSerializeOptions."
      );
    }
    // WebIDL overload resolution (sequence<object> vs StructuredSerializeOptions):
    // GetMethod(arg, @@iterator) once — non-null/non-undefined non-callable throws TypeError.
    const iterMethod = arg[_symIterator];
    if (iterMethod !== undefined && iterMethod !== null) {
      if (typeof iterMethod !== "function") {
        throw new _TypeError(
          "Failed to execute 'postMessage' on 'MessagePort': The object must have a callable @@iterator property."
        );
      }
      return consumeSequenceWithMethod(arg, iterMethod);
    }
    // StructuredSerializeOptions dictionary: read `transfer` member once.
    const rawTransfer = arg.transfer;
    if (rawTransfer === undefined) {
      return null;
    }
    const rawSeq = _toWebIDLSequence(rawTransfer, "postMessage", validateTransferEntry);
    const list: any = _arrNew();
    const len = rawSeq.length;
    for (let i = 0; i < len; i++) {
      list[i] = rawSeq[i];
    }
    list.length = len;
    return list;
  }

  function makeTransferIterable(items: any): any {
    const len = items.length;
    const iterable: any = _objectCreate(null);
    iterable[_symIterator] = function (): any {
      let idx = 0;
      const iter: any = _objectCreate(null);
      iter.next = function (): any {
        const res: any = _objectCreate(null);
        if (idx < len) {
          res.value = items[idx++];
          res.done = false;
        } else {
          res.value = undefined;
          res.done = true;
        }
        return res;
      };
      return iter;
    };
    return iterable;
  }

  // ---- MessagePort (HTML §9.3) ----
  function MessagePort(this: any): void {
    throw new _TypeError("Illegal constructor");
  }
  _setProtoOf(MessagePort, _EventTarget);
  _defineWebInterface(MessagePort, "MessagePort", _EventTarget.prototype);
  _defineProperty(MessagePort, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  function createMessagePort(): any {
    const port = _reflectConstruct(_EventTarget, [], MessagePort);
    const queue = _arrNew();
    queue.length = 0;
    const st: any = _objectCreate(null);
    st.entangled = null;
    st.enabled = false;
    st.closed = false;
    st.neutered = false;
    st.queue = queue;
    st.queueHead = 0;
    st.pumpScheduled = false;
    _wmSet(_portState, port, st);
    return port;
  }

  const _portMethods = {
    postMessage(this: any, message: any, transferOrOptions?: any): void {
      const st = getPortState(this);
      if (arguments.length < 1) {
        throw new _TypeError(
          "Failed to execute 'postMessage' on 'MessagePort': 1 argument required, but only 0 present."
        );
      }
      const transferList =
        arguments.length >= 2 ? parsePostMessageTransfer(transferOrOptions) : null;

      // HTML §9.3.2 steps 2-4: transferring source port throws DataCloneError;
      // transferring the entangled target port marks delivery doomed (still runs transfer,
      // then drops delivery cleanly without throwing).
      let doomed = false;
      const entangledBefore = st.entangled;
      if (transferList !== null) {
        const len = transferList.length;
        for (let i = 0; i < len; i++) {
          const item = transferList[i];
          if (item === this) {
            throw dataCloneError("MessagePort cannot be transferred to itself.");
          }
          if (entangledBefore !== null && item === entangledBefore) {
            doomed = true;
          }
        }
      }

      // Always serialize & execute transfers even when doomed/disentangled/closed/neutered.
      const record = _structuredSerializeWithTransfer(
        message,
        transferList !== null && transferList.length > 0
          ? makeTransferIterable(transferList)
          : undefined
      );

      // Re-read entangled peer after serialization in case a getter closed the port.
      const peer = st.entangled;
      if (doomed || peer === null || st.closed || st.neutered) {
        dropSerializedRecord(record);
        return;
      }
      const peerSt = _wmGet(_portState, peer);
      if (peerSt === undefined || peerSt.closed || peerSt.neutered) {
        dropSerializedRecord(record);
        return;
      }

      const item: any = _objectCreate(null);
      item.record = record;
      item.isError = false;
      peerSt.queue[peerSt.queue.length++] = item;

      if (peerSt.enabled) {
        schedulePump(peer, peerSt);
      }
    },

    start(this: any): void {
      startPort(this);
    },

    close(this: any): void {
      const st = getPortState(this);
      st.closed = true;
      st.enabled = false;
      clearPortQueue(st);
      const peer = st.entangled;
      if (peer !== null) {
        st.entangled = null;
        const peerSt = _wmGet(_portState, peer);
        if (peerSt !== undefined && peerSt.entangled === this) {
          peerSt.entangled = null;
        }
      }
    },
  };

  _defineWebMethod(MessagePort.prototype, "postMessage", _portMethods.postMessage, 1);
  _defineWebMethod(MessagePort.prototype, "start", _portMethods.start, 0);
  _defineWebMethod(MessagePort.prototype, "close", _portMethods.close, 0);

  _defineEventHandler(MessagePort.prototype, "message", {
    brandCheck: isMessagePort,
  });
  _defineEventHandler(MessagePort.prototype, "messageerror", {
    brandCheck: isMessagePort,
  });

  // HTML §9.3.3: assigning `onmessage` implicitly enables the port's message queue (`start()`).
  const _onmessageDesc = _getOwnPropDesc(MessagePort.prototype, "onmessage");
  if (_onmessageDesc && typeof _onmessageDesc.set === "function") {
    const _origOnMessageGet = _onmessageDesc.get;
    const _origOnMessageSet = _onmessageDesc.set;
    const _onMessageHolder = {
      onmessage(this: any, val: any): void {
        if (!isMessagePort(this)) {
          throw new _TypeError("Illegal invocation");
        }
        if (arguments.length < 1) {
          throw new _TypeError(
            "Failed to set the 'onmessage' property: 1 argument required, but only 0 present."
          );
        }
        _safeCall(_origOnMessageSet, this, val);
        startPort(this);
      },
    };
    _defineWebAccessor(
      MessagePort.prototype,
      "onmessage",
      _origOnMessageGet,
      _onMessageHolder.onmessage
    );
  }

  // ---- MessageChannel (HTML §9.3) ----
  function MessageChannel(this: any): void {
    if (!new.target) {
      throw new _TypeError(
        "Failed to construct 'MessageChannel': Please use the 'new' operator."
      );
    }
    const port1 = createMessagePort();
    const port2 = createMessagePort();
    const st1 = _wmGet(_portState, port1);
    const st2 = _wmGet(_portState, port2);
    st1.entangled = port2;
    st2.entangled = port1;
    const chSt: any = _objectCreate(null);
    chSt.port1 = port1;
    chSt.port2 = port2;
    _wmSet(_channelState, this, chSt);
  }
  _defineWebInterface(MessageChannel, "MessageChannel", _ObjectProto);
  _defineProperty(MessageChannel, "length", {
    value: 0,
    writable: false,
    enumerable: false,
    configurable: true,
  });

  const _channelGetters = {
    port1(this: any): any {
      if (typeof this !== "object" || this === null) {
        throw new _TypeError("Illegal invocation");
      }
      const st = _wmGet(_channelState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return st.port1;
    },
    port2(this: any): any {
      if (typeof this !== "object" || this === null) {
        throw new _TypeError("Illegal invocation");
      }
      const st = _wmGet(_channelState, this);
      if (st === undefined) throw new _TypeError("Illegal invocation");
      return st.port2;
    },
  };
  _defineWebGetter(MessageChannel.prototype, "port1", _channelGetters.port1);
  _defineWebGetter(MessageChannel.prototype, "port2", _channelGetters.port2);

  // ---- Transfer & Serialization Hooks ----
  const _portTransferHandler: any = _objectCreate(null);
  _portTransferHandler.test = isMessagePort;
  _portTransferHandler.isDetached = function (port: any): boolean {
    const st = _wmGet(_portState, port);
    return st === undefined || st.neutered || st.closed;
  };
  _portTransferHandler.transfer = function (port: any): any {
    const st = _wmGet(_portState, port);
    const newPort = createMessagePort();
    const newSt = _wmGet(_portState, newPort);

    // Migrate undelivered messages; newPort starts disabled until start()/onmessage.
    const q = st.queue;
    const rem = q.length - st.queueHead;
    for (let i = 0; i < rem; i++) {
      newSt.queue[i] = q[st.queueHead + i];
    }
    newSt.queue.length = rem;
    newSt.queueHead = 0;
    resetPortQueue(st);

    // Re-entangle peer <-> newPort (if not disentangled/closed).
    const peer = st.entangled;
    if (peer !== null) {
      const peerSt = _wmGet(_portState, peer);
      if (peerSt !== undefined) {
        newSt.entangled = peer;
        peerSt.entangled = newPort;
      }
    }

    // Neuter original port.
    st.neutered = true;
    st.entangled = null;
    st.enabled = false;

    return newPort;
  };
  _registerTransferHandler(_portTransferHandler);

  _registerNonSerializable(function (v: any): boolean {
    return isMessagePort(v) || isMessageChannel(v);
  });

  // ---- Publish private hooks onto `ops._` ----
  W.isMessagePort = isMessagePort;
  W.MessageChannel = MessageChannel;
  W.MessagePort = MessagePort;
});
