// Node.js compatible `node:path` built-in (`posix` and `win32`).
// Precompiled to QuickJS-NG ES module bytecode by `make gen-builtins`.

const CHAR_UPPERCASE_A = 65;
const CHAR_LOWERCASE_A = 97;
const CHAR_UPPERCASE_Z = 90;
const CHAR_LOWERCASE_Z = 122;
const CHAR_DOT = 46;
const CHAR_FORWARD_SLASH = 47;
const CHAR_BACKWARD_SLASH = 92;
const CHAR_COLON = 58;
const CHAR_QUESTION_MARK = 63;

interface PathObject {
  root?: string;
  dir?: string;
  base?: string;
  ext?: string;
  name?: string;
}

interface ParsedPath {
  root: string;
  dir: string;
  base: string;
  ext: string;
  name: string;
}

interface PlatformPath {
  resolve(...args: string[]): string;
  normalize(path: string): string;
  isAbsolute(path: string): boolean;
  join(...args: string[]): string;
  relative(from: string, to: string): string;
  toNamespacedPath(path: string): string;
  dirname(path: string): string;
  basename(path: string, suffix?: string): string;
  extname(path: string): string;
  format(pathObject: PathObject): string;
  parse(path: string): ParsedPath;
  matchesGlob(path: string, pattern: string): boolean;
  sep: string;
  delimiter: string;
  win32: PlatformPath;
  posix: PlatformPath;
  _makeLong(path: string): string;
}

function receivedType(value: unknown): string {
  if (value === undefined) return "Received undefined";
  if (value === null) return "Received null";
  const t = typeof value;
  if (t === "string") {
    const s = value as string;
    const shown = s.length > 25 ? s.slice(0, 25) + "..." : s;
    return `Received type string ('${shown}')`;
  }
  if (t === "number") return `Received type number (${String(value)})`;
  if (t === "boolean") return `Received type boolean (${String(value)})`;
  if (t === "bigint") return `Received type bigint (${String(value)}n)`;
  if (t === "symbol") return "Received type symbol";
  if (t === "function") {
    const fn = value as { name?: string };
    return `Received function ${fn.name || "anonymous"}`;
  }
  const obj = value as { constructor?: { name?: string } };
  const ctorName = obj.constructor && obj.constructor.name ? obj.constructor.name : "Object";
  return `Received an instance of ${ctorName}`;
}

function makeInvalidArgType(name: string, expected: string, actual: unknown): TypeError {
  const err = new TypeError(
    `The "${name}" argument must be of type ${expected}. ${receivedType(actual)}`,
  ) as TypeError & { code: string };
  err.code = "ERR_INVALID_ARG_TYPE";
  return err;
}

function validateString(value: unknown, name: string): void {
  if (typeof value !== "string") {
    throw makeInvalidArgType(name, "string", value);
  }
}

function validateObject(value: unknown, name: string): void {
  if (value === null || typeof value !== "object" || Array.isArray(value)) {
    throw makeInvalidArgType(name, "object", value);
  }
}

function isPathSeparator(code: number): boolean {
  return code === CHAR_FORWARD_SLASH || code === CHAR_BACKWARD_SLASH;
}

function isPosixPathSeparator(code: number): boolean {
  return code === CHAR_FORWARD_SLASH;
}

function isWindowsDeviceRoot(code: number): boolean {
  return (
    (code >= CHAR_UPPERCASE_A && code <= CHAR_UPPERCASE_Z) ||
    (code >= CHAR_LOWERCASE_A && code <= CHAR_LOWERCASE_Z)
  );
}

function getProcessCwd(): string {
  const g = globalThis as { process?: { cwd?: () => string } };
  if (g.process && typeof g.process.cwd === "function") {
    return g.process.cwd();
  }
  return "/";
}

function getProcessEnv(key: string): string | undefined {
  const g = globalThis as { process?: { env?: Record<string, string | undefined> } };
  if (g.process && g.process.env) {
    return g.process.env[key];
  }
  return undefined;
}

function normalizeString(
  path: string,
  allowAboveRoot: boolean,
  separator: string,
  isSep: (code: number) => boolean,
): string {
  let res = "";
  let lastSegmentLength = 0;
  let lastSlash = -1;
  let dots = 0;
  let code = 0;
  for (let i = 0; i <= path.length; ++i) {
    if (i < path.length) {
      code = path.charCodeAt(i);
    } else if (isSep(code)) {
      break;
    } else {
      code = CHAR_FORWARD_SLASH;
    }

    if (isSep(code)) {
      if (lastSlash === i - 1 || dots === 1) {
        // NOOP
      } else if (dots === 2) {
        if (
          res.length < 2 ||
          lastSegmentLength !== 2 ||
          res.charCodeAt(res.length - 1) !== CHAR_DOT ||
          res.charCodeAt(res.length - 2) !== CHAR_DOT
        ) {
          if (res.length > 2) {
            const lastSlashIndex = res.lastIndexOf(separator);
            if (lastSlashIndex === -1) {
              res = "";
              lastSegmentLength = 0;
            } else {
              res = res.slice(0, lastSlashIndex);
              lastSegmentLength = res.length - 1 - res.lastIndexOf(separator);
            }
            lastSlash = i;
            dots = 0;
            continue;
          } else if (res.length !== 0) {
            res = "";
            lastSegmentLength = 0;
            lastSlash = i;
            dots = 0;
            continue;
          }
        }
        if (allowAboveRoot) {
          res += res.length > 0 ? `${separator}..` : "..";
          lastSegmentLength = 2;
        }
      } else {
        if (res.length > 0) {
          res += `${separator}${path.slice(lastSlash + 1, i)}`;
        } else {
          res = path.slice(lastSlash + 1, i);
        }
        lastSegmentLength = i - lastSlash - 1;
      }
      lastSlash = i;
      dots = 0;
    } else if (code === CHAR_DOT && dots !== -1) {
      ++dots;
    } else {
      dots = -1;
    }
  }
  return res;
}

function formatExt(ext: string | undefined): string {
  return ext ? `${ext[0] === "." ? "" : "."}${ext}` : "";
}

function _format(sep: string, pathObject: PathObject): string {
  const dir = pathObject.dir || pathObject.root;
  const base = pathObject.base || `${pathObject.name || ""}${formatExt(pathObject.ext)}`;
  if (!dir) {
    return base;
  }
  return dir === pathObject.root ? `${dir}${base}` : `${dir}${sep}${base}`;
}

function escapeRegExpChar(ch: string): string {
  if (
    ch === "." || ch === "+" || ch === "^" || ch === "$" ||
    ch === "(" || ch === ")" || ch === "|" || ch === "{" ||
    ch === "}" || ch === "[" || ch === "]" || ch === "\\"
  ) {
    return "\\" + ch;
  }
  return ch;
}

function expandBraces(pattern: string): string[] {
  let depth = 0;
  let start = -1;
  let end = -1;
  for (let i = 0; i < pattern.length; i++) {
    const ch = pattern[i];
    if (ch === "\\") {
      i++;
      continue;
    }
    if (ch === "{") {
      if (depth === 0) start = i;
      depth++;
    } else if (ch === "}" && depth > 0) {
      depth--;
      if (depth === 0) {
        end = i;
        break;
      }
    }
  }
  if (start === -1 || end === -1) return [pattern];
  const inner = pattern.slice(start + 1, end);
  const parts: string[] = [];
  let partStart = 0;
  let innerDepth = 0;
  let hasComma = false;
  for (let i = 0; i < inner.length; i++) {
    const ch = inner[i];
    if (ch === "\\") {
      i++;
      continue;
    }
    if (ch === "{") innerDepth++;
    else if (ch === "}" && innerDepth > 0) innerDepth--;
    else if (ch === "," && innerDepth === 0) {
      hasComma = true;
      parts.push(inner.slice(partStart, i));
      partStart = i + 1;
    }
  }
  if (!hasComma) return [pattern];
  parts.push(inner.slice(partStart));
  const prefix = pattern.slice(0, start);
  const suffix = pattern.slice(end + 1);
  const out: string[] = [];
  for (let i = 0; i < parts.length; i++) {
    const expanded = expandBraces(prefix + parts[i] + suffix);
    for (let j = 0; j < expanded.length; j++) out.push(expanded[j]);
  }
  return out;
}

function globToRegExpSource(pattern: string, isWin32: boolean): string {
  const sepClass = isWin32 ? "[\\\\/]" : "/";
  const nonSep = isWin32 ? "[^\\\\/]" : "[^/]";
  let re = "";
  let i = 0;
  while (i < pattern.length) {
    const ch = pattern[i];
    if (ch === "\\" && !isWin32 && i + 1 < pattern.length) {
      re += escapeRegExpChar(pattern[i + 1]);
      i += 2;
      continue;
    }
    if (isWin32 && (ch === "/" || ch === "\\")) {
      re += sepClass;
      i++;
      continue;
    }
    if (ch === "*") {
      if (pattern[i + 1] === "*") {
        let j = i + 2;
        while (pattern[j] === "*") j++;
        const prevIsSepOrStart = i === 0 || pattern[i - 1] === "/" || (isWin32 && pattern[i - 1] === "\\");
        const nextIsSep = pattern[j] === "/" || (isWin32 && pattern[j] === "\\");
        const nextIsEnd = j >= pattern.length;
        if (prevIsSepOrStart && nextIsSep) {
          re += `(?:.*${sepClass})?`;
          i = j + 1;
        } else if (prevIsSepOrStart && nextIsEnd) {
          re += ".*";
          i = j;
        } else {
          re += ".*";
          i = j;
        }
        continue;
      }
      re += `${nonSep}*`;
      i++;
      continue;
    }
    if (ch === "?") {
      re += nonSep;
      i++;
      continue;
    }
    if (ch === "[") {
      let j = i + 1;
      let cls = "[";
      if (j < pattern.length && (pattern[j] === "!" || pattern[j] === "^")) {
        cls += "^";
        j++;
      }
      if (j < pattern.length && pattern[j] === "]") {
        cls += "\\]";
        j++;
      }
      while (j < pattern.length && pattern[j] !== "]") {
        if (pattern[j] === "\\" && !isWin32 && j + 1 < pattern.length) {
          cls += "\\" + pattern[j + 1];
          j += 2;
        } else {
          cls += pattern[j];
          j++;
        }
      }
      if (j < pattern.length && pattern[j] === "]") {
        re += cls + "]";
        i = j + 1;
        continue;
      }
    }
    re += escapeRegExpChar(ch);
    i++;
  }
  return re;
}

function matchGlobImpl(path: string, pattern: string, isWin32: boolean): boolean {
  validateString(path, "path");
  validateString(pattern, "pattern");
  if (isWin32) {
    path = path.replace(/\//g, "\\");
    pattern = pattern.replace(/\//g, "\\");
  }
  if (pattern === "") return path === "";
  const alts = expandBraces(pattern);
  const flags = isWin32 ? "i" : "";
  for (let i = 0; i < alts.length; i++) {
    const src = "^" + globToRegExpSource(alts[i], isWin32) + "$";
    if (new RegExp(src, flags).test(path)) return true;
  }
  return false;
}

function win32Resolve(...args: string[]): string {
  let resolvedDevice = "";
  let resolvedTail = "";
  let resolvedAbsolute = false;

  for (let i = args.length - 1; i >= -1; i--) {
    let path: string;
    if (i >= 0) {
      path = args[i];
      validateString(path, `paths[${i}]`);
      if (path.length === 0) continue;
    } else if (resolvedDevice.length === 0) {
      path = getProcessCwd();
    } else {
      path = getProcessEnv(`=${resolvedDevice}`) || getProcessCwd();
      if (
        path === undefined ||
        (path.slice(0, 2).toLowerCase() !== resolvedDevice.toLowerCase() &&
          path.charCodeAt(2) === CHAR_BACKWARD_SLASH)
      ) {
        path = `${resolvedDevice}\\`;
      }
    }

    const len = path.length;
    let rootEnd = 0;
    let device = "";
    let isAbsolute = false;
    const code = path.charCodeAt(0);

    if (len === 1) {
      if (isPathSeparator(code)) {
        rootEnd = 1;
        isAbsolute = true;
      }
    } else if (isPathSeparator(code)) {
      isAbsolute = true;
      if (isPathSeparator(path.charCodeAt(1))) {
        let j = 2;
        let last = j;
        while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
        if (j < len && j !== last) {
          const firstPart = path.slice(last, j);
          last = j;
          while (j < len && isPathSeparator(path.charCodeAt(j))) j++;
          if (j < len && j !== last) {
            last = j;
            while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
            if (j === len || j !== last) {
              device = `\\\\${firstPart}\\${path.slice(last, j)}`;
              rootEnd = j;
            }
          }
        }
      } else {
        rootEnd = 1;
      }
    } else if (isWindowsDeviceRoot(code) && path.charCodeAt(1) === CHAR_COLON) {
      device = path.slice(0, 2);
      rootEnd = 2;
      if (len > 2 && isPathSeparator(path.charCodeAt(2))) {
        isAbsolute = true;
        rootEnd = 3;
      }
    }

    if (device.length > 0) {
      if (resolvedDevice.length > 0) {
        if (device.toLowerCase() !== resolvedDevice.toLowerCase()) continue;
      } else {
        resolvedDevice = device;
      }
    }

    if (resolvedAbsolute) {
      if (resolvedDevice.length > 0) break;
    } else {
      resolvedTail = `${path.slice(rootEnd)}\\${resolvedTail}`;
      resolvedAbsolute = isAbsolute;
      if (isAbsolute && resolvedDevice.length > 0) break;
    }
  }

  resolvedTail = normalizeString(resolvedTail, !resolvedAbsolute, "\\", isPathSeparator);
  return resolvedAbsolute
    ? `${resolvedDevice}\\${resolvedTail}`
    : `${resolvedDevice}${resolvedTail}` || ".";
}

function win32Normalize(path: string): string {
  validateString(path, "path");
  const len = path.length;
  if (len === 0) return ".";
  let rootEnd = 0;
  let device: string | undefined;
  let isAbsolute = false;
  const code = path.charCodeAt(0);

  if (len === 1) {
    return isPosixPathSeparator(code) ? "\\" : path;
  }
  if (isPathSeparator(code)) {
    isAbsolute = true;
    if (isPathSeparator(path.charCodeAt(1))) {
      let j = 2;
      let last = j;
      while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
      if (j < len && j !== last) {
        const firstPart = path.slice(last, j);
        if (firstPart === "." || firstPart === "?") {
          device = `\\\\${firstPart}`;
          rootEnd = j;
        } else {
          last = j;
          while (j < len && isPathSeparator(path.charCodeAt(j))) j++;
          if (j < len && j !== last) {
            last = j;
            while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
            if (j === len) {
              return `\\\\${firstPart}\\${path.slice(last)}\\`;
            }
            if (j !== last) {
              device = `\\\\${firstPart}\\${path.slice(last, j)}`;
              rootEnd = j;
            }
          }
        }
      }
    } else {
      rootEnd = 1;
    }
  } else if (isWindowsDeviceRoot(code) && path.charCodeAt(1) === CHAR_COLON) {
    device = path.slice(0, 2);
    rootEnd = 2;
    if (len > 2 && isPathSeparator(path.charCodeAt(2))) {
      isAbsolute = true;
      rootEnd = 3;
    }
  }

  let tail =
    rootEnd < len
      ? normalizeString(path.slice(rootEnd), !isAbsolute, "\\", isPathSeparator)
      : "";
  if (tail.length === 0 && !isAbsolute) tail = ".";
  if (tail.length > 0 && isPathSeparator(path.charCodeAt(len - 1))) tail += "\\";
  if (device === undefined) {
    if (
      !isAbsolute &&
      tail.length >= 2 &&
      ((isWindowsDeviceRoot(tail.charCodeAt(0)) && tail.charCodeAt(1) === CHAR_COLON) ||
        (tail.charCodeAt(0) === CHAR_QUESTION_MARK &&
          tail.charCodeAt(1) === CHAR_QUESTION_MARK &&
          (tail.length === 2 || tail.charCodeAt(2) === CHAR_BACKWARD_SLASH)))
    ) {
      return `.\\${tail}`;
    }
    return isAbsolute ? `\\${tail}` : tail;
  }
  return isAbsolute ? `${device}\\${tail}` : `${device}${tail}`;
}

function win32IsAbsolute(path: string): boolean {
  validateString(path, "path");
  const len = path.length;
  if (len === 0) return false;
  const code = path.charCodeAt(0);
  return (
    isPathSeparator(code) ||
    (len > 2 &&
      isWindowsDeviceRoot(code) &&
      path.charCodeAt(1) === CHAR_COLON &&
      isPathSeparator(path.charCodeAt(2)))
  );
}

function win32Join(...args: string[]): string {
  if (args.length === 0) return ".";
  let joined: string | undefined;
  let firstPart: string | undefined;
  for (let i = 0; i < args.length; ++i) {
    const arg = args[i];
    validateString(arg, "path");
    if (arg.length > 0) {
      if (joined === undefined) {
        joined = firstPart = arg;
      } else {
        joined += `\\${arg}`;
      }
    }
  }
  if (joined === undefined) return ".";

  let needsReplace = true;
  let slashCount = 0;
  if (firstPart !== undefined && isPathSeparator(firstPart.charCodeAt(0))) {
    ++slashCount;
    const firstLen = firstPart.length;
    if (firstLen > 1 && isPathSeparator(firstPart.charCodeAt(1))) {
      ++slashCount;
      if (firstLen > 2) {
        if (isPathSeparator(firstPart.charCodeAt(2))) {
          ++slashCount;
        } else {
          needsReplace = false;
        }
      }
    }
  }
  if (needsReplace) {
    while (slashCount < joined.length && isPathSeparator(joined.charCodeAt(slashCount))) {
      slashCount++;
    }
    if (slashCount >= 2) {
      joined = `\\${joined.slice(slashCount)}`;
    }
  }
  // Preserve Windows device-colon traversal tails (e.g. CON:..\..\..\private\db.conf).
  const segs = joined.split(/[\\/]+/);
  for (let i = 1; i < segs.length; i++) {
    const seg = segs[i];
    if (seg.length > 3 && seg.includes(":") && seg.slice(seg.indexOf(":") + 1) === "..") {
      const normalized = segs.slice(0, i).join("\\");
      const tail = segs.slice(i).join("\\");
      return `${win32Normalize(normalized)}\\${tail}`;
    }
  }
  return win32Normalize(joined);
}

function splitWin32Segments(p: string): string[] {
  let start = 0;
  while (start < p.length && p.charCodeAt(start) === CHAR_BACKWARD_SLASH) start++;
  let end = p.length;
  while (end > start && p.charCodeAt(end - 1) === CHAR_BACKWARD_SLASH) end--;
  if (start >= end) return [];
  return p.slice(start, end).split("\\");
}

function win32Relative(from: string, to: string): string {
  validateString(from, "from");
  validateString(to, "to");
  if (from === to) return "";

  const fromOrig = win32Resolve(from);
  const toOrig = win32Resolve(to);
  if (fromOrig === toOrig) return "";
  if (fromOrig.toLowerCase() === toOrig.toLowerCase()) return "";

  const fromSegs = splitWin32Segments(fromOrig);
  const toSegs = splitWin32Segments(toOrig);

  const isUnc =
    fromOrig.length >= 2 &&
    fromOrig.charCodeAt(0) === CHAR_BACKWARD_SLASH &&
    fromOrig.charCodeAt(1) === CHAR_BACKWARD_SLASH;
  const toIsUnc =
    toOrig.length >= 2 &&
    toOrig.charCodeAt(0) === CHAR_BACKWARD_SLASH &&
    toOrig.charCodeAt(1) === CHAR_BACKWARD_SLASH;
  if (isUnc !== toIsUnc) return toOrig;

  const minLen = fromSegs.length < toSegs.length ? fromSegs.length : toSegs.length;
  let common = 0;
  while (common < minLen && fromSegs[common].toLowerCase() === toSegs[common].toLowerCase()) {
    common++;
  }
  if (common === 0) return toOrig;
  if (isUnc && common < 1) return toOrig;

  const out: string[] = [];
  for (let i = common; i < fromSegs.length; i++) {
    out.push("..");
  }
  for (let i = common; i < toSegs.length; i++) {
    out.push(toSegs[i]);
  }
  return out.join("\\");
}

function win32ToNamespacedPath(path: string): string {
  if (typeof path !== "string" || path.length === 0) return path;
  const resolvedPath = win32Resolve(path);
  if (resolvedPath.length <= 2) return path;
  if (resolvedPath.charCodeAt(0) === CHAR_BACKWARD_SLASH) {
    if (resolvedPath.charCodeAt(1) === CHAR_BACKWARD_SLASH) {
      const code = resolvedPath.charCodeAt(2);
      if (code !== CHAR_QUESTION_MARK && code !== CHAR_DOT) {
        return `\\\\?\\UNC\\${resolvedPath.slice(2)}`;
      }
    }
  } else if (
    isWindowsDeviceRoot(resolvedPath.charCodeAt(0)) &&
    resolvedPath.charCodeAt(1) === CHAR_COLON &&
    resolvedPath.charCodeAt(2) === CHAR_BACKWARD_SLASH
  ) {
    return `\\\\?\\${resolvedPath}`;
  }
  return resolvedPath;
}

function win32Dirname(path: string): string {
  validateString(path, "path");
  const len = path.length;
  if (len === 0) return ".";
  let rootEnd = -1;
  let offset = 0;
  const code = path.charCodeAt(0);

  if (len === 1) {
    return isPathSeparator(code) ? path : ".";
  }
  if (isPathSeparator(code)) {
    rootEnd = offset = 1;
    if (isPathSeparator(path.charCodeAt(1))) {
      let j = 2;
      let last = j;
      while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
      if (j < len && j !== last) {
        last = j;
        while (j < len && isPathSeparator(path.charCodeAt(j))) j++;
        if (j < len && j !== last) {
          last = j;
          while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
          if (j === len) return path;
          if (j !== last) {
            rootEnd = offset = j + 1;
          }
        }
      }
    }
  } else if (isWindowsDeviceRoot(code) && path.charCodeAt(1) === CHAR_COLON) {
    rootEnd = len > 2 && isPathSeparator(path.charCodeAt(2)) ? 3 : 2;
    offset = rootEnd;
  }

  let end = -1;
  let matchedSlash = true;
  for (let i = len - 1; i >= offset; --i) {
    if (isPathSeparator(path.charCodeAt(i))) {
      if (!matchedSlash) {
        end = i;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }

  if (end === -1) {
    if (rootEnd === -1) return ".";
    end = rootEnd;
  }
  return path.slice(0, end);
}

function win32Basename(path: string, suffix?: string): string {
  if (suffix !== undefined) validateString(suffix, "ext");
  validateString(path, "path");
  let start = 0;
  let end = -1;
  let matchedSlash = true;

  if (path.length >= 2 && isWindowsDeviceRoot(path.charCodeAt(0)) && path.charCodeAt(1) === CHAR_COLON) {
    start = 2;
  }

  if (suffix !== undefined && suffix.length > 0 && suffix.length <= path.length) {
    if (suffix === path) return "";
    let extIdx = suffix.length - 1;
    let firstNonSlashEnd = -1;
    for (let i = path.length - 1; i >= start; --i) {
      const code = path.charCodeAt(i);
      if (isPathSeparator(code)) {
        if (!matchedSlash) {
          start = i + 1;
          break;
        }
      } else {
        if (firstNonSlashEnd === -1) {
          matchedSlash = false;
          firstNonSlashEnd = i + 1;
        }
        if (extIdx >= 0) {
          if (code === suffix.charCodeAt(extIdx)) {
            if (--extIdx === -1) end = i;
          } else {
            extIdx = -1;
            end = firstNonSlashEnd;
          }
        }
      }
    }
    if (start === end) end = firstNonSlashEnd;
    else if (end === -1) end = path.length;
    return path.slice(start, end);
  }

  for (let i = path.length - 1; i >= start; --i) {
    if (isPathSeparator(path.charCodeAt(i))) {
      if (!matchedSlash) {
        start = i + 1;
        break;
      }
    } else if (end === -1) {
      matchedSlash = false;
      end = i + 1;
    }
  }
  if (end === -1) return "";
  return path.slice(start, end);
}

function win32Extname(path: string): string {
  validateString(path, "path");
  let start = 0;
  let startDot = -1;
  let startPart = 0;
  let end = -1;
  let matchedSlash = true;
  let preDotState = 0;

  if (path.length >= 2 && path.charCodeAt(1) === CHAR_COLON && isWindowsDeviceRoot(path.charCodeAt(0))) {
    start = startPart = 2;
  }

  for (let i = path.length - 1; i >= start; --i) {
    const code = path.charCodeAt(i);
    if (isPathSeparator(code)) {
      if (!matchedSlash) {
        startPart = i + 1;
        break;
      }
      continue;
    }
    if (end === -1) {
      matchedSlash = false;
      end = i + 1;
    }
    if (code === CHAR_DOT) {
      if (startDot === -1) startDot = i;
      else if (preDotState !== 1) preDotState = 1;
    } else if (startDot !== -1) {
      preDotState = -1;
    }
  }

  if (
    startDot === -1 ||
    end === -1 ||
    preDotState === 0 ||
    (preDotState === 1 && startDot === end - 1 && startDot === startPart + 1)
  ) {
    return "";
  }
  return path.slice(startDot, end);
}

function win32Format(pathObject: PathObject): string {
  validateObject(pathObject, "pathObject");
  return _format("\\", pathObject);
}

function win32Parse(path: string): ParsedPath {
  validateString(path, "path");
  const ret: ParsedPath = { root: "", dir: "", base: "", ext: "", name: "" };
  if (path.length === 0) return ret;

  const len = path.length;
  let rootEnd = 0;
  let code = path.charCodeAt(0);

  if (len === 1) {
    if (isPathSeparator(code)) {
      ret.root = ret.dir = path;
      return ret;
    }
    ret.base = ret.name = path;
    return ret;
  }
  if (isPathSeparator(code)) {
    rootEnd = 1;
    if (isPathSeparator(path.charCodeAt(1))) {
      let j = 2;
      let last = j;
      while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
      if (j < len && j !== last) {
        last = j;
        while (j < len && isPathSeparator(path.charCodeAt(j))) j++;
        if (j < len && j !== last) {
          last = j;
          while (j < len && !isPathSeparator(path.charCodeAt(j))) j++;
          if (j === len) rootEnd = j;
          else if (j !== last) rootEnd = j + 1;
        }
      }
    }
  } else if (isWindowsDeviceRoot(code) && path.charCodeAt(1) === CHAR_COLON) {
    if (len <= 2) {
      ret.root = ret.dir = path;
      return ret;
    }
    rootEnd = 2;
    if (isPathSeparator(path.charCodeAt(2))) {
      if (len === 3) {
        ret.root = ret.dir = path;
        return ret;
      }
      rootEnd = 3;
    }
  }
  if (rootEnd > 0) ret.root = path.slice(0, rootEnd);

  let startDot = -1;
  let startPart = rootEnd;
  let end = -1;
  let matchedSlash = true;
  let i = path.length - 1;
  let preDotState = 0;

  for (; i >= rootEnd; --i) {
    code = path.charCodeAt(i);
    if (isPathSeparator(code)) {
      if (!matchedSlash) {
        startPart = i + 1;
        break;
      }
      continue;
    }
    if (end === -1) {
      matchedSlash = false;
      end = i + 1;
    }
    if (code === CHAR_DOT) {
      if (startDot === -1) startDot = i;
      else if (preDotState !== 1) preDotState = 1;
    } else if (startDot !== -1) {
      preDotState = -1;
    }
  }

  if (end !== -1) {
    if (
      startDot === -1 ||
      preDotState === 0 ||
      (preDotState === 1 && startDot === end - 1 && startDot === startPart + 1)
    ) {
      ret.base = ret.name = path.slice(startPart, end);
    } else {
      ret.name = path.slice(startPart, startDot);
      ret.base = path.slice(startPart, end);
      ret.ext = path.slice(startDot, end);
    }
  }

  if (startPart > 0 && startPart !== rootEnd) {
    ret.dir = path.slice(0, startPart - 1);
  } else {
    ret.dir = ret.root;
  }
  return ret;
}

function posixResolve(...args: string[]): string {
  let resolvedPath = "";
  let resolvedAbsolute = false;

  for (let i = args.length - 1; i >= -1 && !resolvedAbsolute; i--) {
    const path = i >= 0 ? args[i] : getProcessCwd();
    validateString(path, `paths[${i}]`);
    if (path.length === 0) continue;
    resolvedPath = `${path}/${resolvedPath}`;
    resolvedAbsolute = path.charCodeAt(0) === CHAR_FORWARD_SLASH;
  }

  resolvedPath = normalizeString(resolvedPath, !resolvedAbsolute, "/", isPosixPathSeparator);
  if (resolvedAbsolute) return `/${resolvedPath}`;
  return resolvedPath.length > 0 ? resolvedPath : ".";
}

function posixNormalize(path: string): string {
  validateString(path, "path");
  if (path.length === 0) return ".";
  const isAbsolute = path.charCodeAt(0) === CHAR_FORWARD_SLASH;
  const trailingSeparator = path.charCodeAt(path.length - 1) === CHAR_FORWARD_SLASH;
  path = normalizeString(path, !isAbsolute, "/", isPosixPathSeparator);
  if (path.length === 0) {
    if (isAbsolute) return "/";
    return trailingSeparator ? "./" : ".";
  }
  if (trailingSeparator) path += "/";
  return isAbsolute ? `/${path}` : path;
}

function posixIsAbsolute(path: string): boolean {
  validateString(path, "path");
  return path.length > 0 && path.charCodeAt(0) === CHAR_FORWARD_SLASH;
}

function posixJoin(...args: string[]): string {
  if (args.length === 0) return ".";
  let joined: string | undefined;
  for (let i = 0; i < args.length; ++i) {
    const arg = args[i];
    validateString(arg, "path");
    if (arg.length > 0) {
      if (joined === undefined) joined = arg;
      else joined += `/${arg}`;
    }
  }
  if (joined === undefined) return ".";
  return posixNormalize(joined);
}

function posixRelative(from: string, to: string): string {
  validateString(from, "from");
  validateString(to, "to");
  if (from === to) return "";

  from = posixResolve(from);
  to = posixResolve(to);
  if (from === to) return "";

  const fromStart = 1;
  const fromEnd = from.length;
  const fromLen = fromEnd - fromStart;
  const toStart = 1;
  const toLen = to.length - toStart;
  const length = fromLen < toLen ? fromLen : toLen;

  let lastCommonSep = -1;
  let i = 0;
  for (; i < length; i++) {
    const fromCode = from.charCodeAt(fromStart + i);
    if (fromCode !== to.charCodeAt(toStart + i)) break;
    if (fromCode === CHAR_FORWARD_SLASH) lastCommonSep = i;
  }

  if (i === length) {
    if (toLen > length) {
      if (to.charCodeAt(toStart + i) === CHAR_FORWARD_SLASH) {
        return to.slice(toStart + i + 1);
      }
      if (i === 0) return to.slice(toStart + i);
    } else if (fromLen > length) {
      if (from.charCodeAt(fromStart + i) === CHAR_FORWARD_SLASH) {
        lastCommonSep = i;
      } else if (i === 0) {
        lastCommonSep = 0;
      }
    }
  }

  let out = "";
  for (i = fromStart + lastCommonSep + 1; i <= fromEnd; ++i) {
    if (i === fromEnd || from.charCodeAt(i) === CHAR_FORWARD_SLASH) {
      out += out.length === 0 ? ".." : "/..";
    }
  }
  return `${out}${to.slice(toStart + lastCommonSep)}`;
}

function posixToNamespacedPath(path: string): string {
  return path;
}

function posixDirname(path: string): string {
  validateString(path, "path");
  if (path.length === 0) return ".";
  const hasRoot = path.charCodeAt(0) === CHAR_FORWARD_SLASH;
  let end = -1;
  let matchedSlash = true;
  for (let i = path.length - 1; i >= 1; --i) {
    if (path.charCodeAt(i) === CHAR_FORWARD_SLASH) {
      if (!matchedSlash) {
        end = i;
        break;
      }
    } else {
      matchedSlash = false;
    }
  }
  if (end === -1) return hasRoot ? "/" : ".";
  if (hasRoot && end === 1) return "//";
  return path.slice(0, end);
}

function posixBasename(path: string, suffix?: string): string {
  if (suffix !== undefined) validateString(suffix, "ext");
  validateString(path, "path");
  let start = 0;
  let end = -1;
  let matchedSlash = true;

  if (suffix !== undefined && suffix.length > 0 && suffix.length <= path.length) {
    if (suffix === path) return "";
    let extIdx = suffix.length - 1;
    let firstNonSlashEnd = -1;
    for (let i = path.length - 1; i >= 0; --i) {
      const code = path.charCodeAt(i);
      if (code === CHAR_FORWARD_SLASH) {
        if (!matchedSlash) {
          start = i + 1;
          break;
        }
      } else {
        if (firstNonSlashEnd === -1) {
          matchedSlash = false;
          firstNonSlashEnd = i + 1;
        }
        if (extIdx >= 0) {
          if (code === suffix.charCodeAt(extIdx)) {
            if (--extIdx === -1) end = i;
          } else {
            extIdx = -1;
            end = firstNonSlashEnd;
          }
        }
      }
    }
    if (start === end) end = firstNonSlashEnd;
    else if (end === -1) end = path.length;
    return path.slice(start, end);
  }

  for (let i = path.length - 1; i >= 0; --i) {
    if (path.charCodeAt(i) === CHAR_FORWARD_SLASH) {
      if (!matchedSlash) {
        start = i + 1;
        break;
      }
    } else if (end === -1) {
      matchedSlash = false;
      end = i + 1;
    }
  }
  if (end === -1) return "";
  return path.slice(start, end);
}

function posixExtname(path: string): string {
  validateString(path, "path");
  let startDot = -1;
  let startPart = 0;
  let end = -1;
  let matchedSlash = true;
  let preDotState = 0;

  for (let i = path.length - 1; i >= 0; --i) {
    const code = path.charCodeAt(i);
    if (code === CHAR_FORWARD_SLASH) {
      if (!matchedSlash) {
        startPart = i + 1;
        break;
      }
      continue;
    }
    if (end === -1) {
      matchedSlash = false;
      end = i + 1;
    }
    if (code === CHAR_DOT) {
      if (startDot === -1) startDot = i;
      else if (preDotState !== 1) preDotState = 1;
    } else if (startDot !== -1) {
      preDotState = -1;
    }
  }

  if (
    startDot === -1 ||
    end === -1 ||
    preDotState === 0 ||
    (preDotState === 1 && startDot === end - 1 && startDot === startPart + 1)
  ) {
    return "";
  }
  return path.slice(startDot, end);
}

function posixFormat(pathObject: PathObject): string {
  validateObject(pathObject, "pathObject");
  return _format("/", pathObject);
}

function posixParse(path: string): ParsedPath {
  validateString(path, "path");
  const ret: ParsedPath = { root: "", dir: "", base: "", ext: "", name: "" };
  if (path.length === 0) return ret;
  const isAbsolute = path.charCodeAt(0) === CHAR_FORWARD_SLASH;
  let start = 0;
  if (isAbsolute) {
    ret.root = "/";
    start = 1;
  }

  let startDot = -1;
  let startPart = 0;
  let end = -1;
  let matchedSlash = true;
  let i = path.length - 1;
  let preDotState = 0;

  for (; i >= start; --i) {
    const code = path.charCodeAt(i);
    if (code === CHAR_FORWARD_SLASH) {
      if (!matchedSlash) {
        startPart = i + 1;
        break;
      }
      continue;
    }
    if (end === -1) {
      matchedSlash = false;
      end = i + 1;
    }
    if (code === CHAR_DOT) {
      if (startDot === -1) startDot = i;
      else if (preDotState !== 1) preDotState = 1;
    } else if (startDot !== -1) {
      preDotState = -1;
    }
  }

  if (end !== -1) {
    const startIdx = startPart === 0 && isAbsolute ? 1 : startPart;
    if (
      startDot === -1 ||
      preDotState === 0 ||
      (preDotState === 1 && startDot === end - 1 && startDot === startPart + 1)
    ) {
      ret.base = ret.name = path.slice(startIdx, end);
    } else {
      ret.name = path.slice(startIdx, startDot);
      ret.base = path.slice(startIdx, end);
      ret.ext = path.slice(startDot, end);
    }
  }

  if (startPart > 0) ret.dir = path.slice(0, startPart - 1);
  else if (isAbsolute) ret.dir = "/";
  return ret;
}

const win32 = {
  resolve: win32Resolve,
  normalize: win32Normalize,
  isAbsolute: win32IsAbsolute,
  join: win32Join,
  relative: win32Relative,
  toNamespacedPath: win32ToNamespacedPath,
  dirname: win32Dirname,
  basename: win32Basename,
  extname: win32Extname,
  format: win32Format,
  parse: win32Parse,
  matchesGlob(path: string, pattern: string): boolean {
    return matchGlobImpl(path, pattern, true);
  },
  sep: "\\",
  delimiter: ";",
  win32: null as unknown as PlatformPath,
  posix: null as unknown as PlatformPath,
  _makeLong: win32ToNamespacedPath,
} as PlatformPath;

const posix = {
  resolve: posixResolve,
  normalize: posixNormalize,
  isAbsolute: posixIsAbsolute,
  join: posixJoin,
  relative: posixRelative,
  toNamespacedPath: posixToNamespacedPath,
  dirname: posixDirname,
  basename: posixBasename,
  extname: posixExtname,
  format: posixFormat,
  parse: posixParse,
  matchesGlob(path: string, pattern: string): boolean {
    return matchGlobImpl(path, pattern, false);
  },
  sep: "/",
  delimiter: ":",
  win32: null as unknown as PlatformPath,
  posix: null as unknown as PlatformPath,
  _makeLong: posixToNamespacedPath,
} as PlatformPath;

posix.win32 = win32;
posix.posix = posix;
win32.win32 = win32;
win32.posix = posix;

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
