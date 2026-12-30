// WHATWG URLPattern Standard (`URLPattern`).
// Pure precompiled TypeScript built on captured primordials (`ops._`) and `URL`.

(function (ops: any): void {
  "use strict";
  const W = ops._;
  const _ObjectProto = W.ObjectProto;
  const _TypeError = W.TypeError;
  const _RegExp = W.RegExp;
  const _WeakMap = W.WeakMap;
  const _wmGet = W.wmGet;
  const _wmSet = W.wmSet;
  const _defineProperty = W.defineProperty;
  const _defineWebInterface = W.defineWebInterface;
  const _defineWebGetter = W.defineWebGetter;
  const _defineWebMethod = W.defineWebMethod;
  const _toWebIDLString = W.toWebIDLString;
  const _strCharCodeAt = W.strCharCodeAt;
  const _strFromCharCode = W.strFromCharCode;
  const _strSlice = W.strSlice;
  const _strIndexOf = W.strIndexOf;
  const _encodeURIComponent = W.encodeURIComponent;
  const _Number = W.Number;
  const _String = W.String;
  const _reExec: any = W.reExec;
  const _objectCreate = W.objectCreate;
  const _URL = W.URL;

  const _state = new _WeakMap();

  const REGEXP_SPECIAL = ".+*?^${}()|[]\\/";

  function escapeRegExp(s: string): string {
    let out = "";
    for (let i = 0; i < s.length; i++) {
      const ch = s[i];
      if (_strIndexOf(REGEXP_SPECIAL, ch) >= 0) out += "\\";
      out += ch;
    }
    return out;
  }

  function escapePatternStr(s: string): string {
    let out = "";
    for (let i = 0; i < s.length; i++) {
      const ch = s[i];
      if (ch === "+" || ch === "*" || ch === "?" || ch === ":" || ch === "{" || ch === "}" || ch === "(" || ch === ")" || ch === "\\") {
        out += "\\";
      }
      out += ch;
    }
    return out;
  }

  const _reIDStart = new _RegExp("^[\\p{ID_Start}_$]$", "u");
  const _reIDCont = new _RegExp("^[\\p{ID_Continue}_$\\u200C\\u200D]$", "u");
  const _reDigits = new _RegExp("^\\d+$");
  const _strCodePointAt: any = W.strCodePointAt;
  function readCodePoint(str: string, i: number): { ch: string; len: number } {
    const cp = _strCodePointAt(str, i);
    if (cp > 0xffff) return { ch: _strSlice(str, i, i + 2), len: 2 };
    return { ch: str[i], len: 1 };
  }
  function isNameStartCh(ch: string): boolean {
    return _reExec(_reIDStart, ch) !== null;
  }
  function isNameCharCh(ch: string): boolean {
    return _reExec(_reIDCont, ch) !== null;
  }
  function asciiLower(s: string): string {
    let out = "";
    for (let i = 0; i < s.length; i++) {
      const c = _strCharCodeAt(s, i);
      out += c >= 0x41 && c <= 0x5a ? _strFromCharCode(c + 32) : s[i];
    }
    return out;
  }
  function isSpecialProtocol(p: string): boolean {
    const l = asciiLower(p);
    return l === "http" || l === "https" || l === "ws" || l === "wss" || l === "ftp" || l === "file";
  }

  // ---- Component encoding helpers ----
  function encodeProtocol(v: string): string {
    if (v === "") return v;
    const stripped = v[v.length - 1] === ":" ? _strSlice(v, 0, v.length - 1) : v;
    if (stripped === "") return "";
    const u = new _URL(stripped + "://x");
    return _strSlice(u.protocol, 0, u.protocol.length - 1);
  }
  function encodeSimple(v: string, kind: string, isSpecial: boolean = true): string {
    if (v === "") return v;
    if (kind === "protocol") return encodeProtocol(v);
    if (kind === "username") {
      const u = new _URL("https://example.com");
      u.username = v;
      return u.username;
    }
    if (kind === "password") {
      const u = new _URL("https://u@example.com");
      u.password = v;
      return u.password;
    }
    if (kind === "hostname") {
      // Truncate at /, ?, # for URLPatternInit hostname canonicalization
      let clean = v;
      for (let i = 0; i < clean.length; i++) {
        const ch = clean[i];
        if (ch === "/" || ch === "?" || ch === "#") { clean = _strSlice(clean, 0, i); break; }
      }
      if (clean === "") return "";
      if (clean[0] === "[") {
        const u = new _URL("https://" + clean);
        return u.hostname;
      }
      // Reject forbidden host code points and lone surrogates
      for (let i = 0; i < clean.length; i++) {
        const c = _strCharCodeAt(clean, i);
        if (c === 0x00 || c === 0x09 || c === 0x0a || c === 0x0d || c === 0x20 ||
            c === 0x25 || c === 0x3a || c === 0x3c || c === 0x3e || c === 0x40 ||
            c === 0x5b || c === 0x5c || c === 0x5d || c === 0x5e || c === 0x7c) {
          throw new _TypeError("Invalid hostname: " + clean);
        }
        if (c >= 0xd800 && c <= 0xdbff) {
          if (i + 1 >= clean.length) throw new _TypeError("Invalid hostname surrogate");
          const nc = _strCharCodeAt(clean, i + 1);
          if (nc < 0xdc00 || nc > 0xdfff) throw new _TypeError("Invalid hostname surrogate");
          i++;
        } else if (c >= 0xdc00 && c <= 0xdfff) {
          throw new _TypeError("Invalid hostname surrogate");
        }
      }
      const u = new _URL("https://example.com");
      const prev = u.hostname;
      u.hostname = clean;
      if (u.hostname === prev && clean !== prev) throw new _TypeError("Invalid hostname: " + clean);
      return u.hostname;
    }
    if (kind === "port") {
      const trimmed = W.strTrim(v);
      if (trimmed === "") return "";
      let digits = true;
      for (let i = 0; i < trimmed.length; i++) {
        const c = _strCharCodeAt(trimmed, i);
        if (c < 0x30 || c > 0x39) { digits = false; break; }
      }
      if (digits && _Number(trimmed) > 65535) throw new _TypeError("Invalid port: " + trimmed);
      return trimmed;
    }
    if (kind === "pathname") {
      if (!isSpecial) return v;
      const u = new _URL("https://example.com");
      u.pathname = v[0] === "/" ? v : "/" + v;
      return v[0] === "/" ? u.pathname : _strSlice(u.pathname, 1);
    }
    if (kind === "search") {
      const s = v[0] === "?" ? _strSlice(v, 1) : v;
      if (s === "") return "";
      const u = new _URL("https://example.com");
      u.search = s;
      return u.search ? _strSlice(u.search, 1) : "";
    }
    if (kind === "hash") {
      const h = v[0] === "#" ? _strSlice(v, 1) : v;
      if (h === "") return "";
      const u = new _URL("https://example.com");
      u.hash = h;
      return u.hash ? _strSlice(u.hash, 1) : "";
    }
    return v;
  }
  function tryEncode(v: string, kind: string): string {
    if (v === "") return v;
    if (kind === "hostname") {
      // Strip ASCII tab, newline, and backslash escaped from hostname literal
      let stripped = "";
      for (let i = 0; i < v.length; i++) {
        const c = _strCharCodeAt(v, i);
        if (c === 0x09 || c === 0x0a || c === 0x0d) continue;
        stripped += c >= 0x41 && c <= 0x5a ? _strFromCharCode(c + 32) : v[i];
      }
      if (stripped === "") return "";
      if (stripped[0] === "[") return stripped;
      if (_strIndexOf(stripped, "\\") >= 0) {
        const bs = _strIndexOf(stripped, "\\");
        return encodeSimple(_strSlice(stripped, 0, bs), kind);
      }
      return encodeSimple(stripped, kind);
    }
    if (kind === "protocol") {
      let out = v;
      if (out.length > 0 && out[out.length - 1] === ":") out = _strSlice(out, 0, out.length - 1);
      return asciiLower(out);
    }
    if (kind === "port") {
      try { return encodeSimple(v, kind); } catch { return v; }
    }
    if (kind === "pathname") {
      try {
        if (v[0] === "/") {
          if (v === "/." || v === "/..") return new _URL(v, "https://example.com/").pathname;
          const u = new _URL("https://example.com");
          u.pathname = v;
          return u.pathname;
        }
        // Keep relative dot segments (./foo, ../foo, ., ..) intact!
        let out = "";
        for (let i = 0; i < v.length; i++) {
          const ch = v[i];
          if (ch === ".") out += ch;
          else if (ch === "/") out += ch;
          else out += _strSlice(encodeSimple("/" + ch, "pathname", true), 1);
        }
        return out;
      } catch {
        return v;
      }
    }
    if (kind === "search") {
      const s = v[0] === "?" ? _strSlice(v, 1) : v;
      try { return encodeSimple(s, kind); } catch { return s; }
    }
    if (kind === "hash") {
      const h = v[0] === "#" ? _strSlice(v, 1) : v;
      try { return encodeSimple(h, kind); } catch { return h; }
    }
    try { return encodeSimple(v, kind); } catch { return v; }
  }
  function isAsciiString(s: string): boolean {
    for (let i = 0; i < s.length; i++) {
      if (_strCharCodeAt(s, i) > 0x7f) return false;
    }
    return true;
  }

  // ---- Pattern tokenizer ----
  interface Tok {
    type: string;
    index: number;
    value: string;
  }
  function tokenize(str: string): Tok[] {
    const out: Tok[] = [];
    let i = 0;
    const len = str.length;
    while (i < len) {
      const ch = str[i];
      if (ch === "*") {
        out[out.length] = { type: "ASTERISK", index: i, value: ch };
        i++;
      } else if (ch === "+" || ch === "?") {
        out[out.length] = { type: "OTHER_MODIFIER", index: i, value: ch };
        i++;
      } else if (ch === "\\") {
        if (i === len - 1) throw new _TypeError("Invalid trailing backslash in URLPattern.");
        out[out.length] = { type: "ESCAPED_CHAR", index: i, value: str[i + 1] };
        i += 2;
      } else if (ch === "{") {
        out[out.length] = { type: "OPEN", index: i, value: ch };
        i++;
      } else if (ch === "}") {
        out[out.length] = { type: "CLOSE", index: i, value: ch };
        i++;
      } else if (ch === ":") {
        let name = "";
        let j = i + 1;
        while (j < len) {
          const cp = readCodePoint(str, j);
          if (j === i + 1 ? isNameStartCh(cp.ch) : isNameCharCh(cp.ch)) {
            name += cp.ch;
            j += cp.len;
          } else {
            break;
          }
        }
        if (name === "") throw new _TypeError("Missing parameter name at " + i);
        out[out.length] = { type: "NAME", index: i, value: name };
        i = j;
      } else if (ch === "(") {
        let depth = 1;
        let pat = "";
        let j = i + 1;
        let failed = false;
        if (j < len && str[j] === "?") throw new _TypeError("Invalid group syntax at " + j);
        while (j < len) {
          const c = str[j];
          if (!isAsciiString(c)) throw new _TypeError("Non-ASCII char in regexp group.");
          if (c === "\\") {
            if (j === len - 1) { failed = true; break; }
            pat += c + str[j + 1];
            j += 2;
            continue;
          }
          if (c === ")") {
            depth--;
            if (depth === 0) { j++; break; }
          } else if (c === "(") {
            depth++;
            if (j + 1 >= len || str[j + 1] !== "?") {
              throw new _TypeError("Capturing groups not allowed inside regexp at " + j);
            }
          }
          pat += c;
          j++;
        }
        if (failed || depth !== 0) throw new _TypeError("Unbalanced parentheses in URLPattern.");
        if (pat === "") throw new _TypeError("Empty regexp group.");
        out[out.length] = { type: "REGEXP", index: i, value: pat };
        i = j;
      } else {
        out[out.length] = { type: "CHAR", index: i, value: ch };
        i++;
      }
    }
    out[out.length] = { type: "END", index: len, value: "" };
    return out;
  }

  interface Part {
    type: string; // "fixed-text" | "regexp" | "segment-wildcard" | "full-wildcard"
    value: string;
    modifier: string; // "none" | "optional" | "zero-or-more" | "one-or-more"
    name: string;
    prefix: string;
    suffix: string;
  }

  function compileComponent(rawPattern: string, kind: string, delim: string, prefixDefault: string, ignoreCase: boolean, isSpecial: boolean = true): any {
    const tokens = tokenize(rawPattern);
    const isIpv6Host = kind === "hostname" && _strIndexOf(rawPattern, "[") >= 0;
    if (isIpv6Host && _strIndexOf(rawPattern, "]") < 0) {
      throw new _TypeError("Unclosed IPv6 hostname: " + rawPattern);
    }
    const parts: Part[] = [];
    let pendingFixed = "";
    let idx = 0;
    let anonName = 0;
    const seenNames = _objectCreate(null);

    function tryConsume(t: string): Tok | null {
      if (idx < tokens.length && tokens[idx].type === t) return tokens[idx++];
      return null;
    }
    function consumeText(): string {
      let res = "";
      while (true) {
        const tok = tryConsume("CHAR") || tryConsume("ESCAPED_CHAR");
        if (!tok) break;
        res += tok.value;
      }
      return res;
    }
    function consumeMod(): string {
      const m = tryConsume("OTHER_MODIFIER") || tryConsume("ASTERISK");
      if (!m) return "none";
      return m.value === "?" ? "optional" : m.value === "+" ? "one-or-more" : "zero-or-more";
    }
    function checkIpv6(s: string): string {
      for (let k = 0; k < s.length; k++) {
        const c = _strCharCodeAt(s, k);
        if (!((c >= 0x30 && c <= 0x39) || (c >= 0x41 && c <= 0x46) || (c >= 0x61 && c <= 0x66) || c === 0x3a || c === 0x5b || c === 0x5d || c === 0x2e)) {
          throw new _TypeError("Invalid IPv6 hostname: " + s);
        }
      }
      return asciiLower(s);
    }
    function maybeFlushFixed(): void {
      if (pendingFixed !== "") {
        const encoded = isIpv6Host
          ? checkIpv6(pendingFixed)
          : (isSpecial ? tryEncode(pendingFixed, kind) : pendingFixed);
        if (kind === "port") {
          let digits = true;
          for (let k = 0; k < encoded.length; k++) {
            const c = _strCharCodeAt(encoded, k);
            if (c < 0x30 || c > 0x39) { digits = false; break; }
          }
          if (digits && encoded.length > 0 && _Number(encoded) > 65535) {
            throw new _TypeError("Invalid port: " + encoded);
          }
        }
        parts[parts.length] = {
          type: "fixed-text",
          value: encoded,
          modifier: "none",
          name: "",
          prefix: "",
          suffix: "",
        };
        pendingFixed = "";
      }
    }
    function addPart(prefix: string, nameTok: Tok | null, reTok: Tok | null, suffix: string, mod: string): void {
      let name = nameTok ? nameTok.value : "";
      let type = "fixed-text";
      let val = "";
      if (reTok) {
        if (reTok.value === "*" || reTok.value === ".*") {
          type = "full-wildcard";
        } else {
          type = "regexp";
          val = reTok.value;
        }
      } else if (nameTok) {
        type = "segment-wildcard";
      }
      if (type === "fixed-text") {
        if (mod === "none") {
          pendingFixed += prefix;
          return;
        }
        maybeFlushFixed();
        parts[parts.length] = {
          type: "fixed-text",
          value: tryEncode(prefix, kind),
          modifier: mod,
          name: "",
          prefix: "",
          suffix: "",
        };
        return;
      }
      if (name === "") name = _String(anonName++);
      if (seenNames[name]) throw new _TypeError("Duplicate group name: " + name);
      seenNames[name] = true;
      maybeFlushFixed();
      parts[parts.length] = {
        type,
        value: val,
        modifier: mod,
        name,
        prefix: isIpv6Host ? checkIpv6(prefix) : tryEncode(prefix, kind),
        suffix: isIpv6Host ? checkIpv6(suffix) : tryEncode(suffix, kind),
      };
    }

    while (idx < tokens.length && tokens[idx].type !== "END") {
      const charTok = tryConsume("CHAR");
      const nameTok = tryConsume("NAME");
      let reTok = tryConsume("REGEXP");
      if (!nameTok && !reTok) reTok = tryConsume("ASTERISK");
      if (nameTok || reTok) {
        let prefix = charTok ? charTok.value : "";
        if (prefix !== "" && (delim === "" || _strIndexOf(delim, prefix) < 0)) {
          pendingFixed += prefix;
          prefix = "";
        }
        maybeFlushFixed();
        addPart(prefix, nameTok, reTok, "", consumeMod());
        continue;
      }
      const fixedTok = charTok || tryConsume("ESCAPED_CHAR");
      if (fixedTok) {
        pendingFixed += fixedTok.value;
        continue;
      }
      const openTok = tryConsume("OPEN");
      if (openTok) {
        const prefix = consumeText();
        const nm = tryConsume("NAME");
        let re = tryConsume("REGEXP");
        if (!nm && !re) re = tryConsume("ASTERISK");
        const suffix = consumeText();
        if (!tryConsume("CLOSE")) throw new _TypeError("Missing closing '}' in URLPattern.");
        const mod = consumeMod();
        if (prefix === "" && !nm && !re && suffix === "") continue;
        addPart(prefix, nm, re, suffix, mod);
        continue;
      }
      throw new _TypeError("Unexpected token '" + tokens[idx].value + "' at " + tokens[idx].index);
    }
    maybeFlushFixed();

    // Generate regexp + pattern string + group names
    const segRe = delim ? "[^" + (delim === "/" ? "\\/" : escapeRegExp(delim)) + "]+?" : ".+?";
    const fullRe = ".*";
    let reStr = "^";
    let patStr = "";
    const groupNames: string[] = [];
    let hasRegExpGroups = false;
    const flags = ignoreCase ? "i" : "";

    function modStr(m: string): string {
      return m === "optional" ? "?" : m === "zero-or-more" ? "*" : m === "one-or-more" ? "+" : "";
    }
    function partRe(p: Part): string {
      if (p.type === "segment-wildcard") return segRe;
      if (p.type === "full-wildcard") return fullRe;
      return p.value;
    }

    for (let i = 0; i < parts.length; i++) {
      const p = parts[i];
      if (p.type === "regexp") hasRegExpGroups = true;
      if (p.type === "fixed-text") {
        const esc = escapeRegExp(p.value);
        if (p.modifier === "none") reStr += esc;
        else reStr += "(?:" + esc + ")" + modStr(p.modifier);
        const ep = escapePatternStr(p.value);
        if (p.modifier === "none") patStr += ep;
        else patStr += "{" + ep + "}" + modStr(p.modifier);
        continue;
      }
      const rx = partRe(p);
      // Validate custom regexp standalone (use /v only for UnicodeSets syntax `--`/`&&`/`[[`)
      if (p.type === "regexp") {
        const useV = _strIndexOf(rx, "--") >= 0 || _strIndexOf(rx, "&&") >= 0;
        try {
          new _RegExp("^(?:" + rx + ")$", flags + (useV ? "v" : "u"));
        } catch {
          throw new _TypeError("Invalid regexp group: " + rx);
        }
      }
      const pre = escapeRegExp(p.prefix);
      const suf = escapeRegExp(p.suffix);
      groupNames[groupNames.length] = p.name;
      if (p.modifier === "none") {
        reStr += pre + "(" + rx + ")" + suf;
      } else if (p.modifier === "optional") {
        reStr += "(?:" + pre + "(" + rx + ")" + suf + ")?";
      } else if (p.modifier === "one-or-more") {
        reStr += pre + "(" + rx + "(?:" + suf + pre + rx + ")*)" + suf;
      } else {
        // zero-or-more
        reStr += "(?:" + pre + "(" + rx + "(?:" + suf + pre + rx + ")*)" + suf + ")?";
      }
      const isCustomName = _reExec(_reDigits, p.name) === null;
      const isDefaultPrefix = p.prefix === prefixDefault && p.suffix === "";
      const prevPart = i > 0 ? parts[i - 1] : null;
      const nextPart = i + 1 < parts.length ? parts[i + 1] : null;
      const nextNeedsSep =
        nextPart !== null &&
        p.modifier === "none" &&
        p.type === "segment-wildcard" &&
        (((nextPart.type === "regexp" || nextPart.type === "full-wildcard") &&
            nextPart.prefix === "" &&
            nextPart.suffix === "" &&
            _reExec(_reDigits, nextPart.name) !== null) ||
          (nextPart.type === "fixed-text" &&
            nextPart.value.length > 0 &&
            isNameCharCh(readCodePoint(nextPart.value, 0).ch)));
      const needBrace = (!isDefaultPrefix && (p.prefix !== "" || p.suffix !== "")) || nextNeedsSep ||
        (p.type === "full-wildcard" && !isCustomName && p.prefix === "" && p.suffix === "" && p.modifier === "none" && prevPart !== null && prevPart.type === "fixed-text" && prevPart.value.length > 0 && prevPart.value[prevPart.value.length - 1] === "/" && prefixDefault === "/");
      if (needBrace) patStr += "{";
      patStr += escapePatternStr(p.prefix);
      if (p.type === "segment-wildcard") patStr += ":" + p.name;
      else if (p.type === "regexp") patStr += (isCustomName ? ":" + p.name : "") + "(" + p.value + ")";
      else if (p.type === "full-wildcard") {
        if (isCustomName) patStr += ":" + p.name + "(.*)";
        else if (prevPart !== null && prevPart.type !== "fixed-text" && prevPart.modifier === "none" && p.prefix === "" && p.suffix === "") patStr += "(.*)";
        else patStr += "*";
      }
      if (p.suffix !== "") {
        const sc0 = readCodePoint(p.suffix, 0).ch;
        if (p.type === "segment-wildcard" && isNameCharCh(sc0)) {
          patStr += "\\" + p.suffix[0] + escapePatternStr(_strSlice(p.suffix, 1));
        } else {
          patStr += escapePatternStr(p.suffix);
        }
      }
      if (needBrace) patStr += "}";
      patStr += modStr(p.modifier);
    }
    reStr += "$";
    void prefixDefault;
    let reFlags = flags;
    if (hasRegExpGroups) {
      // Only enable /v when pattern uses UnicodeSets syntax (`--`, `&&`, or nested `[`), otherwise keep standard flags
      reFlags = flags + "v";
    }
    let regexp: any;
    try {
      regexp = new _RegExp(reStr, reFlags);
    } catch {
      regexp = new _RegExp(reStr, flags);
    }
    return { pattern: patStr, regexp, groupNames, hasRegExpGroups };
  }

  // ---- Constructor string parser ----
  function parseConstructorString(input: string, hasBase: boolean = false): any {
    const out: any = _objectCreate(null);
    let i = 0;
    const n = input.length;
    let state = "init";
    let compStart = 0;
    let braceDepth = 0;
    let parenDepth = 0;
    let bracketDepth = 0;
    let protocolVal = "";

    function finish(key: string, end: number): void {
      out[key] = _strSlice(input, compStart, end);
    }

    while (i <= n) {
      const ch = i < n ? input[i] : "";
      if (ch === "\\" && i < n - 1 && !(state === "init" && input[i + 1] === ":") && !(state === "pathname" && input[i + 1] === "?")) {
        i += 2;
        continue;
      }
      if (state === "init") {
        if (ch === "{") {
          braceDepth++;
          i++;
          continue;
        }
        if (ch === "}" && braceDepth > 0) {
          braceDepth--;
          i++;
          continue;
        }
        if (braceDepth === 0) {
          if (ch === ":") {
            const isEsc = i > 0 && input[i - 1] === "\\";
            const isAfterSlash = i + 1 < n && input[i + 1] === "/";
            if (!isEsc && !isAfterSlash && i + 1 < n && isNameStartCh(readCodePoint(input, i + 1).ch)) {
              state = "pathname";
              compStart = 0;
              continue;
            }
            protocolVal = _strSlice(input, 0, i);
            if (protocolVal.length > 0 && protocolVal[protocolVal.length - 1] === "\\") {
              protocolVal = _strSlice(protocolVal, 0, protocolVal.length - 1);
            }
            out.protocol = protocolVal;
            state = "protocol_end";
            compStart = i + 1;
            i++;
            continue;
          }
          if (ch === "/" || ch === "#" || i === n) {
            state = "pathname";
            compStart = 0;
            continue;
          }
          if (ch === "?" && !(i + 1 < n && input[i + 1] === ":")) {
            state = "pathname";
            compStart = 0;
            continue;
          }
        }
        i++;
        continue;
      }
      if (state === "protocol_end") {
        if (ch === "/" && i + 1 < n && input[i + 1] === "/") {
          i += 2;
          compStart = i;
          state = "authority";
          continue;
        }
        if (out.protocol && isSpecialProtocol(out.protocol)) {
          compStart = i;
          state = "authority";
          continue;
        }
        out.hostname = "";
        out.port = "";
        if (i === n) {
          out.pathname = "";
          break;
        }
        compStart = i;
        state = "pathname";
        continue;
      }
      if (ch === "{" && parenDepth === 0) braceDepth++;
      else if (ch === "}" && parenDepth === 0 && braceDepth > 0) braceDepth--;
      else if (ch === "(") parenDepth++;
      else if (ch === ")" && parenDepth > 0) parenDepth--;
      else if (ch === "[") bracketDepth++;
      else if (ch === "]" && bracketDepth > 0) bracketDepth--;

      if (braceDepth === 0 && parenDepth === 0 && bracketDepth === 0) {
        if (state === "authority") {
          if (ch === "/" || ch === "?" || ch === "#" || i === n) {
            const auth = _strSlice(input, compStart, i);
            const at = _strIndexOf(auth, "@");
            let hostPart = auth;
            if (at >= 0) {
              const userInfo = _strSlice(auth, 0, at);
              hostPart = _strSlice(auth, at + 1);
              let uc = -1;
              let uBrace = 0;
              for (let k = 0; k < userInfo.length; k++) {
                if (userInfo[k] === "{") { uBrace++; continue; }
                if (userInfo[k] === "}" && uBrace > 0) { uBrace--; continue; }
                if (uBrace > 0) continue;
                if (userInfo[k] === ":") {
                  // Skip leading `:name` parameter syntax (e.g. `:user::pass`)
                  if (k === 0 && userInfo.length > 1 && isNameStartCh(readCodePoint(userInfo, 1).ch)) {
                    let j = 1;
                    while (j < userInfo.length) {
                      const cp = readCodePoint(userInfo, j);
                      if (isNameCharCh(cp.ch)) j += cp.len;
                      else break;
                    }
                    k = j - 1;
                    continue;
                  }
                  uc = k;
                  break;
                }
              }
              if (uc >= 0) {
                let uStr = _strSlice(userInfo, 0, uc);
                if (uStr.length > 0 && uStr[uStr.length - 1] === "\\") uStr = _strSlice(uStr, 0, uStr.length - 1);
                out.username = uStr;
                out.password = _strSlice(userInfo, uc + 1);
              } else {
                out.username = userInfo;
              }
            }
            // Split hostname and port (handle IPv6 [..]:port)
            let pCol = -1;
            if (hostPart.length > 0 && hostPart[0] === "[") {
              const rb = _strIndexOf(hostPart, "]");
              if (rb >= 0 && rb + 1 < hostPart.length && hostPart[rb + 1] === ":") pCol = rb + 1;
            } else {
              let pd = 0, bd = 0;
              let k = hostPart.length - 1;
              while (k >= 0) {
                const hc = hostPart[k];
                if (hc === ")") pd++;
                else if (hc === "(" && pd > 0) pd--;
                else if (hc === "}" && pd === 0) bd++;
                else if (hc === "{" && pd === 0 && bd > 0) bd--;
                else if (hc === ":" && pd === 0 && bd === 0) { pCol = k; break; }
                k--;
              }
            }
            if (pCol >= 0) {
              out.hostname = _strSlice(hostPart, 0, pCol);
              out.port = _strSlice(hostPart, pCol + 1);
            } else {
              out.hostname = hostPart;
              out.port = "";
            }
            if (ch === "/") { state = "pathname"; compStart = i; }
            else if (ch === "?" && !(i > 0 && (input[i - 1] === "}" || input[i - 1] === ")" || input[i - 1] === "*"))) {
              if (out.protocol && isSpecialProtocol(out.protocol)) out.pathname = "/";
              state = "search"; compStart = i + 1;
            } else if (ch === "?") {
              i++;
              continue;
            } else if (ch === "#") {
              if (out.protocol && isSpecialProtocol(out.protocol)) { out.pathname = "/"; out.search = ""; }
              state = "hash"; compStart = i + 1;
            } else {
              break;
            }
          }
          i++;
          continue;
        }
        if (state === "pathname") {
          const prevCh = i > 0 ? input[i - 1] : "";
          const isModQ = ch === "?" && (prevCh === "*" || prevCh === ")" || prevCh === "}" || (prevCh !== "\\" && prevCh !== "" && _reExec(_reIDCont, prevCh) !== null && _strIndexOf(_strSlice(input, compStart, i), ":") >= 0));
          if (ch === "#" && hasBase) {
            if (i > compStart) finish("pathname", i);
            state = "hash"; compStart = i + 1;
          } else if (ch === "#") {
            if (i > compStart) finish("pathname", i);
            out.search = "";
            state = "hash"; compStart = i + 1;
          } else if ((ch === "?" && !isModQ) || i === n) {
            let endPos = i;
            if (ch === "?" && prevCh === "\\") endPos = i - 1;
            if (endPos > compStart) finish("pathname", endPos);
            if (ch === "?") { state = "search"; compStart = i + 1; }
            else break;
          }
          i++;
          continue;
        }
        if (state === "search") {
          if (ch === "#" || i === n) {
            finish("search", i);
            if (ch === "#") { state = "hash"; compStart = i + 1; }
            else break;
          }
          i++;
          continue;
        }
        if (state === "hash") {
          if (i === n) {
            finish("hash", i);
            break;
          }
          i++;
          continue;
        }
      }
      i++;
    }
    if (braceDepth !== 0 || parenDepth !== 0) {
      throw new _TypeError("Unclosed group in URLPattern.");
    }
    return out;
  }

  function applyBaseUrl(init: any, baseURL: string): any {
    const base = new _URL(baseURL);
    const out: any = _objectCreate(null);
    const hasProto = init.protocol !== undefined;
    const hasHost = init.hostname !== undefined;
    const hasPort = init.port !== undefined;
    const hasPath = init.pathname !== undefined;
    const hasSearch = init.search !== undefined;
    const hasHash = init.hash !== undefined;
    const isRawInit = baseURL === undefined;
    out.protocol = hasProto ? init.protocol : escapePatternStr(_strSlice(base.protocol, 0, base.protocol.length - 1));
    if (init.username !== undefined) out.username = init.username;
    if (init.password !== undefined) out.password = init.password;
    out.hostname = hasHost ? init.hostname : (hasProto ? undefined : escapePatternStr(base.hostname));
    out.port = hasPort ? init.port : (hasProto || hasHost ? undefined : escapePatternStr(base.port));
    if (hasPath) {
      const p0 = init.pathname;
      const isAbs = p0.length > 0 && (p0[0] === "/" || (p0.length > 1 && (p0[0] === "{" || p0[0] === "\\") && p0[1] === "/"));
      if (isAbs) {
        out.pathname = p0;
      } else {
        const bp = base.pathname;
        let slash = bp.length - 1;
        while (slash >= 0 && bp[slash] !== "/") slash--;
        out.pathname = escapePatternStr(_strSlice(bp, 0, slash + 1)) + p0;
      }
    } else if (!hasProto && !hasHost && !hasPort) {
      out.pathname = escapePatternStr(base.pathname);
    }
    if (hasSearch) out.search = init.search;
    else if (!hasProto && !hasHost && !hasPort && !hasPath) out.search = base.search ? escapePatternStr(_strSlice(base.search, 1)) : "";
    if (hasHash) out.hash = init.hash;
    else if (!hasProto && !hasHost && !hasPort && !hasPath && !hasSearch) out.hash = base.hash ? escapePatternStr(_strSlice(base.hash, 1)) : "";
    void isRawInit;
    return out;
  }

  function stripLead(s: string, ch: string): string {
    return s.length > 0 && s[0] === ch ? _strSlice(s, 1) : s;
  }
  function stripTrailingColon(s: string): string {
    return s.length > 0 && s[s.length - 1] === ":" ? _strSlice(s, 0, s.length - 1) : s;
  }
  function defaultPortFor(proto: string): string {
    const l = asciiLower(proto);
    if (l === "http" || l === "ws") return "80";
    if (l === "https" || l === "wss") return "443";
    if (l === "ftp") return "21";
    return "";
  }

  function URLPattern(this: any, input?: any, baseURLOrOpts?: any, maybeOpts?: any): void {
    if (!new.target) throw new _TypeError("Please use the 'new' operator.");
    let baseURL: string | undefined;
    let opts: any = _objectCreate(null);
    if (baseURLOrOpts !== undefined) {
      if (typeof baseURLOrOpts === "string") {
        baseURL = baseURLOrOpts;
        if (maybeOpts !== undefined && maybeOpts !== null) {
          if (typeof maybeOpts !== "object") throw new _TypeError("URLPatternOptions must be an object.");
          opts = maybeOpts;
        }
      } else if (typeof baseURLOrOpts === "object" && baseURLOrOpts !== null) {
        opts = baseURLOrOpts;
      } else {
        baseURL = _toWebIDLString(baseURLOrOpts);
      }
    }
    let init: any = _objectCreate(null);
    if (input === undefined) {
      // empty pattern
    } else if (typeof input === "object" && input !== null) {
      if (baseURL !== undefined) throw new _TypeError("Cannot specify baseURL with URLPatternInit object.");
      const ks = ["protocol", "username", "password", "hostname", "port", "pathname", "search", "hash"];
      for (let i = 0; i < ks.length; i++) {
        if (input[ks[i]] !== undefined) init[ks[i]] = _toWebIDLString(input[ks[i]]);
      }
      if (input.baseURL !== undefined) {
        init = applyBaseUrl(init, _toWebIDLString(input.baseURL));
      }
    } else {
      const str = _toWebIDLString(input);
      init = parseConstructorString(str, baseURL !== undefined);
      if (baseURL !== undefined) {
        init = applyBaseUrl(init, baseURL);
      } else if (init.protocol === undefined) {
        throw new _TypeError("Relative URLPattern requires a baseURL.");
      }
    }

    const ignoreCase = !!opts.ignoreCase;
    const protoRaw = init.protocol !== undefined ? stripTrailingColon(init.protocol) : "*";
    const userRaw = init.username !== undefined ? init.username : "*";
    const passRaw = init.password !== undefined ? init.password : "*";
    const hostRaw = init.hostname !== undefined ? init.hostname : "*";
    let portRaw = init.port !== undefined ? init.port : "*";
    if (portRaw !== "*" && protoRaw !== "*" && isSpecialProtocol(protoRaw) && portRaw === defaultPortFor(protoRaw)) {
      portRaw = "";
    }
    const pathRaw = init.pathname !== undefined ? init.pathname : "*";
    const searchRaw = init.search !== undefined ? stripLead(init.search, "?") : "*";
    const hashRaw = init.hash !== undefined ? stripLead(init.hash, "#") : "*";

    const protocol = compileComponent(protoRaw, "protocol", "", "", true, true);
    const isSpecial =
      protoRaw === "*" ||
      isSpecialProtocol(protoRaw) ||
      _reExec(protocol.regexp, "http") !== null ||
      _reExec(protocol.regexp, "https") !== null ||
      _reExec(protocol.regexp, "ws") !== null ||
      _reExec(protocol.regexp, "wss") !== null ||
      _reExec(protocol.regexp, "ftp") !== null ||
      _reExec(protocol.regexp, "file") !== null;
    const username = compileComponent(userRaw, "username", "", "", false, true);
    const password = compileComponent(passRaw, "password", "", "", false, true);
    const hostname = compileComponent(hostRaw, "hostname", ".", "", true, true);
    const port = compileComponent(portRaw, "port", "", "", false, true);
    const pathname = compileComponent(pathRaw, "pathname", isSpecial ? "/" : "", isSpecial ? "/" : "", ignoreCase, isSpecial);
    const search = compileComponent(searchRaw, "search", "", "", ignoreCase, true);
    const hash = compileComponent(hashRaw, "hash", "", "", ignoreCase, true);

    _wmSet(_state, this, {
      protocol,
      username,
      password,
      hostname,
      port,
      pathname,
      search,
      hash,
      hasRegExpGroups:
        protocol.hasRegExpGroups || username.hasRegExpGroups || password.hasRegExpGroups ||
        hostname.hasRegExpGroups || port.hasRegExpGroups || pathname.hasRegExpGroups ||
        search.hasRegExpGroups || hash.hasRegExpGroups,
    });
  }
  _defineWebInterface(URLPattern, "URLPattern", _ObjectProto);
  _defineProperty(URLPattern, "length", { value: 0, writable: false, enumerable: false, configurable: true });

  const _compNames = ["protocol", "username", "password", "hostname", "port", "pathname", "search", "hash"];
  for (let i = 0; i < _compNames.length; i++) {
    const k = _compNames[i];
    _defineWebGetter(URLPattern.prototype, k, function (this: any): string {
      const st = _wmGet(_state, this);
      if (!st) throw new _TypeError("Illegal invocation");
      return st[k].pattern;
    });
  }
  _defineWebGetter(URLPattern.prototype, "hasRegExpGroups", function (this: any): boolean {
    const st = _wmGet(_state, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return st.hasRegExpGroups;
  });

  function execInternal(st: any, input: any, baseURL: any): any {
    let vals: any = _objectCreate(null);
    let inputs: any[];
    if (typeof input === "object" && input !== null) {
      if (baseURL !== undefined) throw new _TypeError("Cannot pass baseURL with URLPatternInit.");
      const base = input.baseURL !== undefined ? new _URL(_toWebIDLString(input.baseURL)) : null;
      const ihP = input.protocol !== undefined;
      const ihH = input.hostname !== undefined;
      const ihPo = input.port !== undefined;
      const ihPa = input.pathname !== undefined;
      const ihS = input.search !== undefined;
      try {
        vals.protocol = ihP ? encodeProtocol(_toWebIDLString(input.protocol)) : (base ? _strSlice(base.protocol, 0, base.protocol.length - 1) : "");
        vals.username = input.username !== undefined ? encodeSimple(_toWebIDLString(input.username), "username") : "";
        vals.password = input.password !== undefined ? encodeSimple(_toWebIDLString(input.password), "password") : "";
        vals.hostname = ihH ? encodeSimple(_toWebIDLString(input.hostname), "hostname") : (!ihP && base ? base.hostname : "");
        let rawPort = ihPo ? _toWebIDLString(input.port) : (!ihP && !ihH && base ? base.port : "");
        if (rawPort !== "") {
          let cleaned = "";
          for (let k = 0; k < rawPort.length; k++) {
            const c = _strCharCodeAt(rawPort, k);
            if (c === 0x09 || c === 0x0a || c === 0x0d) continue;
            cleaned += rawPort[k];
          }
          rawPort = W.strTrim(cleaned);
        }
        if (rawPort !== "") {
          let leadDigits = "";
          for (let k = 0; k < rawPort.length; k++) {
            const c = _strCharCodeAt(rawPort, k);
            if (c >= 0x30 && c <= 0x39) leadDigits += rawPort[k];
            else break;
          }
          if (leadDigits === "") return null;
          if (_Number(leadDigits) > 65535) return null;
          const pProto = vals.protocol !== "" ? vals.protocol : "https";
          const pu = new _URL(pProto + "://example.com:" + leadDigits);
          vals.port = pu.port;
        } else {
          vals.port = "";
        }
        if (ihPa) {
          const rp = _toWebIDLString(input.pathname);
          const inputIsSpecial = vals.protocol === "" || isSpecialProtocol(vals.protocol);
          if (inputIsSpecial && base && rp.length > 0 && rp[0] !== "/") {
            vals.pathname = new _URL(rp, base.href).pathname;
          } else if (rp.length > 0 && rp[0] !== "/" && (rp[0] === ".")) {
            vals.pathname = rp;
          } else {
            vals.pathname = encodeSimple(rp, "pathname", inputIsSpecial);
          }
        } else {
          vals.pathname = !ihP && !ihH && !ihPo && base ? base.pathname : "";
        }
        vals.search = ihS ? stripLead(encodeSimple(_toWebIDLString(input.search), "search"), "?") : (!ihP && !ihH && !ihPo && !ihPa && base && base.search ? _strSlice(base.search, 1) : "");
        vals.hash = input.hash !== undefined ? stripLead(encodeSimple(_toWebIDLString(input.hash), "hash"), "#") : (!ihP && !ihH && !ihPo && !ihPa && !ihS && base && base.hash ? _strSlice(base.hash, 1) : "");
      } catch {
        return null;
      }
      inputs = [input];
    } else {
      const s = _toWebIDLString(input);
      let u: any;
      try {
        u = baseURL !== undefined ? new _URL(s, _toWebIDLString(baseURL)) : new _URL(s);
      } catch {
        return null;
      }
      vals.protocol = _strSlice(u.protocol, 0, u.protocol.length - 1);
      vals.username = u.username;
      vals.password = u.password;
      vals.hostname = u.hostname;
      vals.port = u.port;
      vals.pathname = u.pathname;
      vals.search = u.search ? _strSlice(u.search, 1) : "";
      vals.hash = u.hash ? _strSlice(u.hash, 1) : "";
      inputs = baseURL !== undefined ? [s, _toWebIDLString(baseURL)] : [s];
    }
    const result: any = { inputs };
    for (let i = 0; i < _compNames.length; i++) {
      const k = _compNames[i];
      const comp = st[k];
      const m = _reExec(comp.regexp, vals[k]);
      if (!m) return null;
      const groups: any = {};
      for (let g = 0; g < comp.groupNames.length; g++) {
        _defineProperty(groups, comp.groupNames[g], {
          value: m[g + 1],
          writable: true,
          enumerable: true,
          configurable: true,
        });
      }
      result[k] = { input: vals[k], groups };
    }
    return result;
  }

  _defineWebMethod(URLPattern.prototype, "exec", function (this: any, input?: any, baseURL?: any): any {
    const st = _wmGet(_state, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return execInternal(st, input === undefined ? {} : input, baseURL);
  }, 0);
  _defineWebMethod(URLPattern.prototype, "test", function (this: any, input?: any, baseURL?: any): boolean {
    const st = _wmGet(_state, this);
    if (!st) throw new _TypeError("Illegal invocation");
    return execInternal(st, input === undefined ? {} : input, baseURL) !== null;
  }, 0);

  W.defineGlobal("URLPattern", URLPattern);
});
