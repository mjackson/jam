# 4. Security & Isolation

`jam` treats worker code as untrusted. Rather than relying solely on a JavaScript sandbox or heavyweight container runtime, `jam` combines strict build/load verification, OS process isolation, and resource limits and timeouts.

## Threat Model

| Attack or failure mode | What stops it | Observed outcome |
| --- | --- | --- |
| Tampered or malformed `.jam` binary | Pure-Blood `JAM1` verifier + SHA-256 integrity check before load; zero `dlopen` or relocations | Worker spawn refused at startup |
| Malicious `package.json` install/build scripts | Automatic `package.json` security check (blocks risky install/build scripts) when compiling sources (`jam serve` / `jam build`) | Build fails before emitting `.jam` |
| Bundler path traversal via symlinks | Safe module resolution (blocks symlinks from escaping the project directory) when compiling sources (`jam serve` / `jam build`) | Build fails |
| Direct host filesystem or network access | No OS/FS/net APIs exposed to workers; Linux `seccomp-bpf` allowlist and namespaces; outbound `fetch()` denied by default unless allowed by `outbound` policy | Denied by runtime / kernel |
| SSRF / DNS rebinding via outbound `fetch()` | Pure-Blood IPv4/IPv6 classifier, pinned-IP TCP connects, and per-hop redirect re-validation in the host proxy (`allow_private_ips: false` by default) | Request rejected (`TypeError: fetch failed`) |
| Credential leakage via outbound auth headers | `outbound.inject_headers` applies in the host process on HTTPS origins only; `Authorization`, `Proxy-Authorization`, `Cookie`, and injected headers are stripped on cross-origin redirects | Secrets never enter worker memory |
| Process spawning (`fork`, `execve`, `clone`) | Blocked by worker isolation and Linux `seccomp-bpf` allowlist | Denied by kernel |
| Infinite loop or stalled handler | CPU and wall-clock timeouts plus hard host watchdog | HTTP `408` (`JamTimeoutError`) |
| Runaway per-request allocation | Bounded per-request memory arena (default `8 MB`) + QuickJS heap limits | HTTP `507` (`JamMemoryLimitError`) |
| Oversized HTTP response body | Hard `4 MB` IPC response body cap | HTTP `507` (`JamMemoryLimitError`) |
| Host environment variable leakage | Clean worker launcher process started with an empty environment | Host env never enters worker |

## Artifact & Load-Time Verification

1. **No dynamic linker:** Workers are compiled into self-contained, relocation-free `JAM1` images with zero writable globals and zero undefined external symbols—the runtime never invokes the dynamic linker (`dlopen`) on worker artifacts.
2. **Integrity checked before spawn:** The host reads the artifact, verifies the `JAM1` header, bounds, and SHA-256 digest in pure Blood, and rejects any invalid image before forking a worker.
3. **In-memory artifact loading (no worker filesystem access):** Verified bytes are placed into an in-memory file descriptor (`memfd` on Linux; unlinked temporary file descriptor on macOS) and sent to the worker over a Unix socket (`SCM_RIGHTS`). Workers never open filesystem paths directly.

## OS Isolation Layers

Every worker runs inside a dedicated OS process forked from a clean, pre-warmed template process:

| Platform | Isolation guarantees |
| --- | --- |
| **Linux (`x86_64`, `aarch64`)** | Dedicated OS process, cleared environment, `setrlimit` caps, Linux namespaces (`USER`/`NET`/`IPC`/`UTS` where available), capability drop, `NO_NEW_PRIVS`, write-or-execute memory protection (`MDWE`), and a `seccomp-bpf` syscall allowlist installed before executing worker code. |
| **macOS (`arm64`)** | Dedicated OS process, cleared environment, `setrlimit` caps, `MAP_JIT` parity for loading verified `JAM1` code pages, and hard timeout/watchdog enforcement. Does not have Linux `seccomp-bpf` or namespaces—use Linux for multi-tenant production deployments. |

## Memory-Safety Boundary

`jam`'s compiler, bundler, `JAM1` linker/verifier, HTTP/1.1 proxy, outbound egress policy/codec, IPC framing, scheduler, and core Web Standards implementations are all written in **Blood**. First-party C code under `packages/runtime/c/` is restricted to a small, explicitly allowlisted set of OS/sandbox, OpenSSL 3 (`crypto`/`ssl`), QuickJS-NG, and AOT ABI adapters enforced on every build by `scripts/check_c.py` (`clang -Werror`, unsafe-libc symbol audit via `nm -u`, and `clang --analyze` with zero findings).

---

[← 3. Serving Workers](./03-serving-workers.md) · [Table of Contents](./README.md) · [5. Building & Packaging for Production →](./05-building-and-packaging.md)
