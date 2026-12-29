Added WHATWG Streams (`ReadableStream`, `WritableStream`, `TransformStream`, `ByteLengthQueuingStrategy`, `CountQueuingStrategy`, default and BYOB readers, `tee()`, `pipeTo()`, `pipeThrough()`, async iteration, and `ReadableStream.from()`), `TextEncoderStream`, `TextDecoderStream`, and streaming `new Response(readableStream)` support for chunked HTTP/1.1 responses.

```ts
export default {
  async fetch(): Promise<Response> {
    const stream = new ReadableStream({
      start(controller) {
        controller.enqueue("data: hello\n\n");
        controller.close();
      },
    });
    return new Response(stream.pipeThrough(new TextEncoderStream()), {
      headers: { "content-type": "text/event-stream" },
    });
  },
};
```

`TextEncoderStream` preserves UTF-16 surrogate pairs split across chunks, and `TextDecoderStream` supports streaming UTF-8, UTF-16LE/BE, Windows-1252, and replacement decoding. Passing a locked `ReadableStream` to `new Response()` fails cleanly with HTTP 500 without affecting subsequent requests.
