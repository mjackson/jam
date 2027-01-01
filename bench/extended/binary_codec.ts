export interface MicroResult {
  micro: string;
  iters: number;
  checksum: number;
  elapsedMs: number;
}

const DEFAULT_ITERS = 400;

interface WireField {
  tag: number;
  name: string;
  intVal: number;
  floatVal: number;
  textVal: string;
}

interface WireFrame {
  version: number;
  flags: number;
  seq: number;
  timestamp: number;
  fields: WireField[];
}

function makeCrcTable(): Uint32Array {
  const table = new Uint32Array(256);
  for (let i = 0; i < 256; i += 1) {
    let c = i >>> 0;
    for (let k = 0; k < 8; k += 1) {
      c = (c & 1) !== 0 ? ((0xedb88320 ^ (c >>> 1)) >>> 0) : (c >>> 1);
    }
    table[i] = c >>> 0;
  }
  return table;
}

const CRC_TABLE = makeCrcTable();
const ENCODER = new TextEncoder();
const DECODER = new TextDecoder();

function crc32(bytes: Uint8Array, start: number, end: number): number {
  let c = 0xffffffff;
  for (let i = start; i < end; i += 1) {
    c = (CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8)) >>> 0;
  }
  return (c ^ 0xffffffff) >>> 0;
}

function writeVarint(buf: Uint8Array, pos: number, value: number): number {
  let v = value >>> 0;
  while (v >= 0x80) {
    buf[pos] = (v & 0x7f) | 0x80;
    pos += 1;
    v >>>= 7;
  }
  buf[pos] = v & 0x7f;
  return pos + 1;
}

function readVarint(buf: Uint8Array, pos: number): [number, number] {
  let result = 0;
  let shift = 0;
  while (true) {
    const b = buf[pos];
    pos += 1;
    result = (result | ((b & 0x7f) << shift)) >>> 0;
    if ((b & 0x80) === 0) {
      return [result, pos];
    }
    shift += 7;
  }
}

function encodeFrame(frame: WireFrame, scratch: Uint8Array): number {
  const view = new DataView(scratch.buffer, scratch.byteOffset, scratch.byteLength);
  view.setUint16(0, 0x4a4d, false);
  scratch[2] = frame.version & 0xff;
  scratch[3] = frame.flags & 0xff;
  view.setUint32(4, frame.seq >>> 0, false);
  view.setFloat64(8, frame.timestamp, true);

  let pos = 16;
  pos = writeVarint(scratch, pos, frame.fields.length);
  for (let i = 0; i < frame.fields.length; i += 1) {
    const f = frame.fields[i];
    scratch[pos] = f.tag & 0xff;
    pos += 1;
    const nameBytes = ENCODER.encode(f.name);
    pos = writeVarint(scratch, pos, nameBytes.length);
    scratch.set(nameBytes, pos);
    pos += nameBytes.length;

    view.setInt32(pos, f.intVal | 0, false);
    pos += 4;
    view.setFloat64(pos, f.floatVal, true);
    pos += 8;

    const textBytes = ENCODER.encode(f.textVal);
    pos = writeVarint(scratch, pos, textBytes.length);
    scratch.set(textBytes, pos);
    pos += textBytes.length;
  }

  const digest = crc32(scratch, 0, pos);
  view.setUint32(pos, digest, false);
  return pos + 4;
}

function decodeAndHash(buf: Uint8Array, length: number): number {
  const view = new DataView(buf.buffer, buf.byteOffset, length);
  const magic = view.getUint16(0, false);
  const version = buf[2];
  const flags = buf[3];
  const seq = view.getUint32(4, false);
  const ts = view.getFloat64(8, true);

  const payloadEnd = length - 4;
  const expectedCrc = view.getUint32(payloadEnd, false);
  const actualCrc = crc32(buf, 0, payloadEnd);
  if (magic !== 0x4a4d || expectedCrc !== actualCrc) {
    return 0;
  }

  let hash = (expectedCrc ^ seq ^ (version << 8) ^ flags) >>> 0;
  hash = Math.imul(hash ^ (Math.floor(ts * 4.0) | 0), 16777619) >>> 0;

  let [fieldCount, pos] = readVarint(buf, 16);
  for (let i = 0; i < fieldCount; i += 1) {
    const tag = buf[pos];
    pos += 1;
    let nameLen: number;
    [nameLen, pos] = readVarint(buf, pos);
    const name = DECODER.decode(buf.subarray(pos, pos + nameLen));
    pos += nameLen;

    const intVal = view.getInt32(pos, false);
    pos += 4;
    const floatVal = view.getFloat64(pos, true);
    pos += 8;

    let textLen: number;
    [textLen, pos] = readVarint(buf, pos);
    const textVal = DECODER.decode(buf.subarray(pos, pos + textLen));
    pos += textLen;

    hash = Math.imul(hash ^ tag ^ intVal ^ (Math.floor(floatVal * 8.0) | 0), 16777619) >>> 0;
    hash = Math.imul(hash ^ name.length ^ textVal.length, 16777619) >>> 0;
    for (let j = 0; j < textVal.length; j += 1) {
      hash = Math.imul(hash ^ textVal.charCodeAt(j), 16777619) >>> 0;
    }
  }
  return hash >>> 0;
}

const REGIONS = ["us-east", "eu-central", "ap-northeast", "sa-east"];
const LABELS = ["edge-ok", "café-route", "λ-worker", "fast-path"];

function runBinaryCodec(iters: number): number {
  const scratch = new Uint8Array(2048);
  let checksum = 2166136261;

  for (let i = 0; i < iters; i += 1) {
    const frame: WireFrame = {
      version: 2,
      flags: i & 0x3f,
      seq: (i * 13 + 7) >>> 0,
      timestamp: 1000.0 + i * 0.25,
      fields: [
        {
          tag: 1,
          name: "region",
          intVal: (i * 17) | 0,
          floatVal: (i & 31) * 0.125 + 1.5,
          textVal: REGIONS[i & 3],
        },
        {
          tag: 2,
          name: "route",
          intVal: (i * 251 + 3) | 0,
          floatVal: ((i * 3) & 63) * 0.25,
          textVal: `${LABELS[i & 3]}/v${(i & 7) + 1}/${i}`,
        },
        {
          tag: 3,
          name: "trace",
          intVal: ((i ^ 0x55aa) * 5) | 0,
          floatVal: (i & 15) * 0.5 - 2.0,
          textVal: `req-${i}-${REGIONS[(i + 1) & 3]}`,
        },
      ],
    };

    const written = encodeFrame(frame, scratch);
    const frameHash = decodeAndHash(scratch, written);
    checksum = Math.imul(checksum ^ frameHash ^ written, 16777619) >>> 0;
  }

  return checksum >>> 0;
}

function parseIters(urlStr: string): number {
  const u = new URL(urlStr, "http://127.0.0.1");
  const raw = u.searchParams.get("iters");
  if (raw === null) return DEFAULT_ITERS;
  const n = Number(raw);
  if (!Number.isFinite(n) || n < 1) return DEFAULT_ITERS;
  return Math.min(Math.floor(n), 100_000);
}

export function runMicro(iters: number): MicroResult {
  const t0 = performance.now();
  const checksum = runBinaryCodec(iters);
  const elapsedMs = performance.now() - t0;
  return { micro: "binary_codec", iters, checksum, elapsedMs };
}

export default {
  async fetch(req: Request): Promise<Response> {
    const res = runMicro(parseIters(req.url));
    return new Response(JSON.stringify(res), {
      status: 200,
      headers: { "content-type": "application/json; charset=utf-8" },
    });
  },
};
