# 4. Security & Isolation

`jam` treats worker code as untrusted. Rather than relying solely on a JavaScript sandbox or heavyweight container runtime, `jam` combines strict build/load verification, OS process isolation, and resource limits and timeouts.

## Threat Model

| Attack or failure mode | What stops it | Observed outcome |
| --- | --- | --- |
| Tampered or malformed `.jam` binary | Pure-Blood `JAM1` verifier + SHA-256 integrity check before load; zero `dlopen` or relocations | Worker spawn refused at startup |
| Malicious `package.json` install/build scripts | Automatic `package.json` security check (blocks risky install/build scripts) when compiling sources (`jam serve` / `jam build`) | Build fails before emitting `.jam` |
| Bundler path traversal via symlinks | Safe module resolution (blocks symlinks from escaping the project directory) when compiling sources (`jam serve` / `jam build`) | Build fails |
| Direct host filesystem or network access | No OS/FS/net APIs exposed to workers; on Linux, an empty read-only root filesystem (`CLONE_NEWNS` + `pivot_root` into a read-only `tmpfs`), `USER`/`NET`/`IPC`/`UTS` namespaces, and a `seccomp-bpf` allowlist; outbound `fetch()` goes only through the host proxy (public hosts allowed by default; opt out with `"outbound": false`, `"outbound": { "allow": [] }`, or restrict with `allow`/`deny`) | Direct OS access denied by kernel; blocked targets rejected |
| SSRF / DNS rebinding via outbound `fetch()` | Pure-Blood IPv4/IPv6 classifier, pinned-IP TCP connects, and per-hop redirect re-validation in the host proxy (`allow_private_ips: false` by default) | Request rejected (`TypeError: fetch failed`) |
| Credential leakage via outbound auth headers | `outbound.inject_headers` applies in the host process on HTTPS origins only; `Authorization`, `Proxy-Authorization`, `Cookie`, and injected headers are stripped on cross-origin redirects | Secrets never enter worker memory |
| Process spawning (`fork`, `execve`, `clone`) | Blocked by worker isolation and Linux `seccomp-bpf` allowlist | Denied by kernel |
| Dynamic code injection (`eval`, `new Function`, `with`) | Strict closed-world ESM dialect enforcement in the compiler | Build fails before emitting `.jam` |
| Prototype pollution of built-in intrinsics | Standard built-in prototypes and `Math`/`JSON` frozen at startup (`Object.setPrototypeOf` on built-ins rejected) | Throws `TypeError` at runtime |
| Cross-request mutable global state leakage | Mutable module slots and dirty startup fields (e.g. `RegExp.lastIndex`) reset to post-init snapshot between requests alongside `O(1)` `JamArena` teardown | Requests always observe clean post-init state |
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
| **Linux (`x86_64`, `aarch64`)** | Dedicated OS process, cleared environment, `setrlimit` caps, Linux namespaces (`USER`/`NET`/`IPC`/`UTS`/`MOUNT`), zero-filesystem lockdown (`pivot_root` into an empty read-only `tmpfs`), capability drop, `NO_NEW_PRIVS`, non-dumpable locking, write-or-execute memory protection (`MDWE`), and a `seccomp-bpf` syscall allowlist installed before executing worker code. |
| **macOS (`arm64`)** | Dedicated OS process, cleared environment, `setrlimit` caps, `MAP_JIT` parity for loading verified `JAM1` code pages, and hard timeout/watchdog enforcement. Does not have Linux `seccomp-bpf` or namespaces—use Linux for multi-tenant production deployments. |

On Linux, the pre-warmed template process applies namespaces, `CLONE_NEWNS` + `pivot_root` into an empty read-only `tmpfs` (`nosuid,nodev,noexec`), capability drop, `NO_NEW_PRIVS`, and non-dumpable locking once at startup (after timezone initialization). Every forked worker inherits that empty read-only root, zero capabilities, and namespace isolation at zero per-worker setup overhead, avoiding per-fork nested namespace creation and `max_user_namespaces` exhaustion at high worker density.

Resource isolation pairs shared host cgroup v2 controls (`memory.high`/`memory.max`, `cpu.max`, `pids.max` — monitored by the host server as described in [3. Serving Workers](./03-serving-workers.md)) with per-worker `setrlimit` caps, bounded per-request arenas, QuickJS heap limits, CPU/wall-clock timeouts, `MDWE`, and the `seccomp-bpf` syscall allowlist.

If the host kernel or container policy (for example, AppArmor or restricted Docker profiles) blocks unprivileged user or mount namespaces, the template process emits a single warning to `stderr` at startup and continues with capability drop, `NO_NEW_PRIVS`, non-dumpable locking, `MDWE`, and `seccomp-bpf` enforced—while honestly reporting degraded namespace posture instead of claiming full namespace isolation. If `pivot_root` succeeds but a subsequent unmount or read-only remount step fails, the template process exits immediately rather than continuing in a partially locked-down root.

## Memory-Safety Boundary

`jam`'s compiler, bundler, `JAM1` linker/verifier, HTTP/1.1 proxy, outbound egress policy/codec, IPC framing, scheduler, and core Web Standards implementations are all written in **Blood**. First-party C code is kept minimal, confined to `packages/runtime/c/`, and verified by `scripts/check_c.py` (structural boundary checks, `clang -Werror`, unsafe-libc symbol audit via `nm -u`, and `clang --analyze` with zero findings).

---

[← 3. Serving Workers](./03-serving-workers.md) · [Table of Contents](./README.md) · [5. Building & Packaging for Production →](./05-building-and-packaging.md)
