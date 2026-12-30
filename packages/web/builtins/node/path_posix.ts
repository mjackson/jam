import { posix } from "node:path";

const resolve = posix.resolve;
const normalize = posix.normalize;
const isAbsolute = posix.isAbsolute;
const join = posix.join;
const relative = posix.relative;
const toNamespacedPath = posix.toNamespacedPath;
const dirname = posix.dirname;
const basename = posix.basename;
const extname = posix.extname;
const format = posix.format;
const parse = posix.parse;
const matchesGlob = posix.matchesGlob;
const sep = posix.sep;
const delimiter = posix.delimiter;
const win32 = posix.win32;
const _makeLong = posix._makeLong;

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
export default posix;
