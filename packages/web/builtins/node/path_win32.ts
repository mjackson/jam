import { win32 } from "node:path";

const resolve = win32.resolve;
const normalize = win32.normalize;
const isAbsolute = win32.isAbsolute;
const join = win32.join;
const relative = win32.relative;
const toNamespacedPath = win32.toNamespacedPath;
const dirname = win32.dirname;
const basename = win32.basename;
const extname = win32.extname;
const format = win32.format;
const parse = win32.parse;
const matchesGlob = win32.matchesGlob;
const sep = win32.sep;
const delimiter = win32.delimiter;
const posix = win32.posix;
const _makeLong = win32._makeLong;

export {
  resolve,
  normalize,
  isAbsolute,
  join,
  relative,
  toNamespacedPath,
  dirname,
  basename,
  extname,
  format,
  parse,
  matchesGlob,
  sep,
  delimiter,
  win32,
  posix,
  _makeLong,
};
export default win32;
