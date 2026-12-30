// Baseline precompiled Web API bootstrap for Jam's clean 3-tier architecture.
// All Web APIs (WebIDL, Encoding, URL, Events, Abort, Timers, Console, structuredClone,
// WebCrypto, Streams, FileAPI, FormData, Fetch) are registered by dedicated modules in
// `packages/web/builtins/manifest.json` using captured primordials and a private `ops` closure.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _defineLazyGlobal = W.defineLazyGlobal;

  _defineLazyGlobal("structuredClone", "web/clone");

  _defineLazyGlobal("CryptoKey", "web/crypto");
  _defineLazyGlobal("SubtleCrypto", "web/crypto");
  _defineLazyGlobal("Crypto", "web/crypto");
  W.defineLazyCrypto("web/crypto");

  _defineLazyGlobal("ByteLengthQueuingStrategy", "web/streams");
  _defineLazyGlobal("CountQueuingStrategy", "web/streams");
  _defineLazyGlobal("ReadableStreamDefaultController", "web/streams");
  _defineLazyGlobal("ReadableStreamBYOBRequest", "web/streams");
  _defineLazyGlobal("ReadableByteStreamController", "web/streams");
  _defineLazyGlobal("ReadableStreamDefaultReader", "web/streams");
  _defineLazyGlobal("ReadableStreamBYOBReader", "web/streams");
  _defineLazyGlobal("ReadableStream", "web/streams");
  _defineLazyGlobal("WritableStreamDefaultController", "web/streams");
  _defineLazyGlobal("WritableStreamDefaultWriter", "web/streams");
  _defineLazyGlobal("WritableStream", "web/streams");
  _defineLazyGlobal("TransformStreamDefaultController", "web/streams");
  _defineLazyGlobal("TransformStream", "web/streams");

  _defineLazyGlobal("TextEncoderStream", "web/encoding_streams");
  _defineLazyGlobal("TextDecoderStream", "web/encoding_streams");

  _defineLazyGlobal("Blob", "web/fileapi");
  _defineLazyGlobal("File", "web/fileapi");

  _defineLazyGlobal("FormData", "web/formdata");

  _defineLazyGlobal("CompressionStream", "web/compression");
  _defineLazyGlobal("DecompressionStream", "web/compression");

  _defineLazyGlobal("URLPattern", "web/urlpattern");
});
