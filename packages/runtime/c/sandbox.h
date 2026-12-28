#ifndef JAM_SANDBOX_H
#define JAM_SANDBOX_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Honest sandbox posture reported by the host platform. */
#define JAM_SANDBOX_PROCESS_ONLY 0
#define JAM_SANDBOX_LINUX_FULL   1

/* Target architecture IDs for portable classic-BPF seccomp generation & verification. */
#define JAM_ARCH_X86_64  0
#define JAM_ARCH_AARCH64 1

/* Linux AUDIT_ARCH constants (portable values for cross-platform BPF generation/testing). */
#define JAM_AUDIT_ARCH_X86_64  0xC000003Eu
#define JAM_AUDIT_ARCH_AARCH64 0xC00000B7u

/* Linux SECCOMP_RET_* action values. */
#define JAM_SECCOMP_RET_KILL_PROCESS 0x80000000u
#define JAM_SECCOMP_RET_TRAP         0x00030000u
#define JAM_SECCOMP_RET_ERRNO_EPERM  0x00050001u
#define JAM_SECCOMP_RET_ALLOW        0x7FFF0000u

/* Portable 8-byte classic BPF instruction (layout identical to Linux `struct sock_filter`). */
typedef struct JamSeccompInsn {
    uint16_t code;
    uint8_t jt;
    uint8_t jf;
    uint32_t k;
} JamSeccompInsn;

/* Portable 64-byte seccomp input (layout identical to Linux `struct seccomp_data`). */
typedef struct JamSeccompData {
    uint32_t nr;
    uint32_t arch;
    uint64_t instruction_pointer;
    uint64_t args[6];
} JamSeccompData;

#define JAM_SECCOMP_MAX_INSNS 256u

typedef struct JamSeccompProgram {
    JamSeccompInsn insns[JAM_SECCOMP_MAX_INSNS];
    uint16_t len;
} JamSeccompProgram;

typedef struct JamSandboxConfig {
    uint64_t max_memory_bytes;
    uint32_t max_open_files;
    int32_t require_namespaces;
    int32_t enable_seccomp;
    int32_t enable_mdwe;
    const char *cgroup_dir;
} JamSandboxConfig;

/* Platform posture query (JAM_SANDBOX_LINUX_FULL on Linux, JAM_SANDBOX_PROCESS_ONLY on macOS). */
int32_t jam_sandbox_posture(void);

/* Apply baseline hardening inside the clean zygote process before accepting spawns. */
int32_t jam_sandbox_apply_zygote(int32_t *out_has_namespaces);

/* Prepare worker isolation (rlimits, dumpable=0, namespaces, caps drop, NO_NEW_PRIVS)
 * strictly BEFORE mapping the verified flat JAM1 image. */
int32_t jam_sandbox_prepare_worker(
    const JamSandboxConfig *cfg,
    int32_t zygote_has_namespaces,
    int32_t *out_posture
);

/* Seal worker (MDWE + seccomp-bpf) strictly AFTER mapping JAM1 & closing artifact_fd,
 * and strictly BEFORE executing any worker code or QuickJS. */
int32_t jam_sandbox_seal_worker(const JamSandboxConfig *cfg);

/* Apply full worker lockdown (prepare + seal). */
int32_t jam_sandbox_apply_worker(
    const JamSandboxConfig *cfg,
    int32_t zygote_has_namespaces,
    int32_t *out_posture
);

/* Attach a worker PID to a cgroups v2 directory with memory/cpu/pids caps (Linux only). */
int32_t jam_sandbox_attach_cgroup(
    int32_t pid,
    const char *cgroup_dir,
    uint64_t memory_max_bytes,
    uint64_t cpu_quota_us,
    uint64_t cpu_period_us,
    uint32_t pids_max
);

/* Create an anonymous, read-only/sealed FD holding verified JAM1 bytes (sealed memfd on Linux;
 * unlinked temporary file FD on macOS) so workers never open filesystem paths. */
int32_t jam_sandbox_create_sealed_memfd(const uint8_t *data, size_t len);

/* Portable classic-BPF seccomp allowlist builder & VM verifier (compiled on all OSes). */
int32_t jam_sandbox_build_seccomp(int32_t arch, int32_t self_pid, JamSeccompProgram *out_prog);
uint32_t jam_sandbox_eval_seccomp(const JamSeccompProgram *prog, const JamSeccompData *data);

/* Blood-friendly FFI probe for unit testing seccomp policies on both x86_64 and aarch64. */
uint32_t jam_sandbox_probe_seccomp(
    int32_t arch,
    uint32_t nr,
    uint32_t audit_arch,
    uint64_t arg0,
    uint64_t arg2,
    int32_t self_pid
);
int32_t jam_sandbox_self_test_seccomp(void);

#ifdef __cplusplus
}
#endif

#endif /* JAM_SANDBOX_H */
