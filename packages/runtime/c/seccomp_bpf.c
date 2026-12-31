#include "sandbox.h"

#include <stddef.h>
#include <string.h>

/* Classic BPF opcode constants (Linux <linux/bpf_common.h> / <linux/filter.h>). */
#define JAM_BPF_LD   0x00u
#define JAM_BPF_JMP  0x05u
#define JAM_BPF_RET  0x06u
#define JAM_BPF_W    0x00u
#define JAM_BPF_ABS  0x20u
#define JAM_BPF_JEQ  0x10u
#define JAM_BPF_JGE  0x30u
#define JAM_BPF_JSET 0x40u
#define JAM_BPF_K    0x00u

#define JAM_BPF_LD_W_ABS  (JAM_BPF_LD  | JAM_BPF_W   | JAM_BPF_ABS)
#define JAM_BPF_JMP_JEQ_K (JAM_BPF_JMP | JAM_BPF_JEQ | JAM_BPF_K)
#define JAM_BPF_JMP_JGE_K (JAM_BPF_JMP | JAM_BPF_JGE | JAM_BPF_K)
#define JAM_BPF_JMP_JSET_K (JAM_BPF_JMP | JAM_BPF_JSET | JAM_BPF_K)
#define JAM_BPF_RET_K     (JAM_BPF_RET | JAM_BPF_K)

/* Byte offsets into JamSeccompData / struct seccomp_data. */
#define OFF_NR      0u
#define OFF_ARCH    4u
#define OFF_ARG0_LO 16u
#define OFF_ARG0_HI 20u
#define OFF_ARG2_LO 32u
#define OFF_ARG2_HI 36u

#define X32_SYSCALL_BIT 0x40000000u
#define JAM_PROT_EXEC   0x4u

/* Unconditionally allowed syscalls for sandboxed Jam workers (post-mmap).
 * Strictly excludes filesystem open/openat, network socket/connect/bind/listen,
 * process creation fork/vfork/clone/execve, ptrace, and executable memory. */
static const uint32_t ALLOWED_X86_64[] = {
    0,   /* read */
    1,   /* write */
    3,   /* close */
    5,   /* fstat */
    7,   /* poll */
    8,   /* lseek */
    11,  /* munmap */
    12,  /* brk */
    14,  /* rt_sigprocmask */
    15,  /* rt_sigreturn */
    19,  /* readv */
    20,  /* writev */
    24,  /* sched_yield */
    25,  /* mremap */
    28,  /* madvise */
    35,  /* nanosleep */
    38,  /* setitimer (preemption deadline timer) */
    39,  /* getpid */
    60,  /* exit */
    186, /* gettid */
    202, /* futex */
    228, /* clock_gettime */
    230, /* clock_nanosleep */
    231, /* exit_group */
    232, /* epoll_wait */
    233, /* epoll_ctl */
    271, /* ppoll */
    281, /* epoll_pwait */
    291, /* epoll_create1 */
    318, /* getrandom */
};

static const uint32_t ALLOWED_AARCH64[] = {
    20,  /* epoll_create1 */
    21,  /* epoll_ctl */
    22,  /* epoll_pwait */
    57,  /* close */
    62,  /* lseek */
    63,  /* read */
    64,  /* write */
    65,  /* readv */
    66,  /* writev */
    73,  /* ppoll */
    80,  /* fstat */
    93,  /* exit */
    94,  /* exit_group */
    98,  /* futex */
    101, /* nanosleep */
    103, /* setitimer (preemption deadline timer) */
    113, /* clock_gettime */
    115, /* clock_nanosleep */
    124, /* sched_yield */
    135, /* rt_sigprocmask */
    139, /* rt_sigreturn */
    172, /* getpid */
    178, /* gettid */
    214, /* brk */
    215, /* munmap */
    216, /* mremap */
    233, /* madvise */
    278, /* getrandom */
};

static int emit_insn(JamSeccompProgram *p, uint16_t code, uint8_t jt, uint8_t jf, uint32_t k) {
    if (p->len >= JAM_SECCOMP_MAX_INSNS) {
        return -1;
    }
    p->insns[p->len].code = code;
    p->insns[p->len].jt = jt;
    p->insns[p->len].jf = jf;
    p->insns[p->len].k = k;
    p->len++;
    return 0;
}

int32_t jam_sandbox_build_seccomp(int32_t arch, int32_t self_pid, JamSeccompProgram *out_prog) {
    if (!out_prog) {
        return -1;
    }
    memset(out_prog, 0, sizeof(*out_prog));

    uint32_t expected_arch = 0;
    const uint32_t *allowed = NULL;
    size_t allowed_len = 0;
    uint32_t nr_mmap = 0;
    uint32_t nr_mprotect = 0;
    uint32_t nr_tgkill = 0;
    int check_x32 = 0;

    if (arch == JAM_ARCH_X86_64) {
        expected_arch = JAM_AUDIT_ARCH_X86_64;
        allowed = ALLOWED_X86_64;
        allowed_len = sizeof(ALLOWED_X86_64) / sizeof(ALLOWED_X86_64[0]);
        nr_mmap = 9u;
        nr_mprotect = 10u;
        nr_tgkill = 234u;
        check_x32 = 1;
    } else if (arch == JAM_ARCH_AARCH64) {
        expected_arch = JAM_AUDIT_ARCH_AARCH64;
        allowed = ALLOWED_AARCH64;
        allowed_len = sizeof(ALLOWED_AARCH64) / sizeof(ALLOWED_AARCH64[0]);
        nr_mmap = 222u;
        nr_mprotect = 226u;
        nr_tgkill = 131u;
        check_x32 = 0;
    } else {
        return -2;
    }

    /* 1. Verify AUDIT_ARCH; immediately kill process on foreign ABI (e.g. 32-bit int 0x80). */
    if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARCH) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 1, 0, expected_arch) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_KILL_PROCESS) != 0) return -3;

    /* 2. Load syscall number. On x86_64, reject x32 ABI (bit 30 set). */
    if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_NR) != 0) return -3;
    if (check_x32) {
        if (emit_insn(out_prog, JAM_BPF_JMP_JGE_K, 0, 1, X32_SYSCALL_BIT) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_KILL_PROCESS) != 0) return -3;
    }

    /* 3. Conditional W^X syscalls: mmap & mprotect allowed ONLY if arg2_hi == 0 && (arg2_lo & PROT_EXEC) == 0.
     *    Layout for each conditional block (7 instructions):
     *      JEQ nr_mmap, jt=0, jf=6
     *      LD_W_ABS OFF_ARG2_HI
     *      JEQ 0, jt=0, jf=2
     *      LD_W_ABS OFF_ARG2_LO
     *      JSET PROT_EXEC, jt=0, jf=1
     *      RET KILL_PROCESS
     *      RET ALLOW
     */
    if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 0, 6, nr_mmap) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARG2_HI) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 0, 2, 0u) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARG2_LO) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_JMP_JSET_K, 0, 1, JAM_PROT_EXEC) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_KILL_PROCESS) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_ALLOW) != 0) return -3;

    if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 0, 6, nr_mprotect) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARG2_HI) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 0, 2, 0u) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARG2_LO) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_JMP_JSET_K, 0, 1, JAM_PROT_EXEC) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_KILL_PROCESS) != 0) return -3;
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_ALLOW) != 0) return -3;

    /* 4. Self-only tgkill: allowed ONLY when arg0 == (uint64_t)self_pid (both lo and hi words).
     *    Layout (7 instructions):
     *      JEQ nr_tgkill, jt=0, jf=6
     *      LD_W_ABS OFF_ARG0_HI
     *      JEQ 0, jt=0, jf=2
     *      LD_W_ABS OFF_ARG0_LO
     *      JEQ self_pid, jt=1, jf=0
     *      RET KILL_PROCESS
     *      RET ALLOW
     */
    if (self_pid > 0) {
        if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 0, 6, nr_tgkill) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARG0_HI) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 0, 2, 0u) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_LD_W_ABS, 0, 0, OFF_ARG0_LO) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, 1, 0, (uint32_t)self_pid) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_KILL_PROCESS) != 0) return -3;
        if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_ALLOW) != 0) return -3;
    }

    /* 5. Unconditional allowlist (compact jump-to-ALLOW table; <= 35 instructions,
     *    well under classic-BPF 255-jump limit and tiny kernel verification cost). */
    for (size_t i = 0; i < allowed_len; i++) {
        size_t remaining = allowed_len - 1 - i;
        /* If match: skip remaining JEQs + the default KILL_PROCESS to reach RET_ALLOW. */
        uint8_t jt = (uint8_t)(remaining + 1u);
        if (emit_insn(out_prog, JAM_BPF_JMP_JEQ_K, jt, 0, allowed[i]) != 0) return -3;
    }

    /* 6. Default deny: fatal SIGSYS (SECCOMP_RET_KILL_PROCESS). */
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_KILL_PROCESS) != 0) return -3;
    /* 7. Shared allow target. */
    if (emit_insn(out_prog, JAM_BPF_RET_K, 0, 0, JAM_SECCOMP_RET_ALLOW) != 0) return -3;

    return 0;
}

/* Exact classic-BPF seccomp VM evaluator (little-endian host). */
uint32_t jam_sandbox_eval_seccomp(const JamSeccompProgram *prog, const JamSeccompData *data) {
    if (!prog || !data || prog->len == 0) {
        return JAM_SECCOMP_RET_KILL_PROCESS;
    }
    const uint8_t *raw = (const uint8_t *)data;
    uint32_t acc = 0;
    uint32_t pc = 0;
    uint32_t steps = 0;

    while (pc < prog->len && steps < 1024u) {
        steps++;
        const JamSeccompInsn *in = &prog->insns[pc];
        switch (in->code) {
            case JAM_BPF_LD_W_ABS: {
                if (in->k > sizeof(JamSeccompData) - 4u) {
                    return JAM_SECCOMP_RET_KILL_PROCESS;
                }
                uint32_t v = 0;
                memcpy(&v, raw + in->k, sizeof(v));
                acc = v;
                pc++;
                break;
            }
            case JAM_BPF_JMP_JEQ_K:
                pc += 1u + ((acc == in->k) ? in->jt : in->jf);
                break;
            case JAM_BPF_JMP_JGE_K:
                pc += 1u + ((acc >= in->k) ? in->jt : in->jf);
                break;
            case JAM_BPF_JMP_JSET_K:
                pc += 1u + (((acc & in->k) != 0u) ? in->jt : in->jf);
                break;
            case JAM_BPF_RET_K:
                return in->k;
            default:
                return JAM_SECCOMP_RET_KILL_PROCESS;
        }
    }
    return JAM_SECCOMP_RET_KILL_PROCESS;
}

uint32_t jam_sandbox_probe_seccomp(
    int32_t arch,
    uint32_t nr,
    uint32_t audit_arch,
    uint64_t arg0,
    uint64_t arg2,
    int32_t self_pid
) {
    JamSeccompProgram prog;
    if (jam_sandbox_build_seccomp(arch, self_pid, &prog) != 0) {
        return 0;
    }
    JamSeccompData data;
    memset(&data, 0, sizeof(data));
    data.nr = nr;
    data.arch = audit_arch;
    data.args[0] = arg0;
    data.args[2] = arg2;
    return jam_sandbox_eval_seccomp(&prog, &data);
}

int32_t jam_sandbox_self_test_seccomp(void) {
    /* Verify x86_64 policy */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 0, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_ALLOW) return -1;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 38, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_ALLOW) return -2;
    /* W^X on mmap (9) & mprotect (10): RW allowed, RWX killed */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 9, JAM_AUDIT_ARCH_X86_64, 0, 3u, 1234) != JAM_SECCOMP_RET_ALLOW) return -3;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 9, JAM_AUDIT_ARCH_X86_64, 0, 7u, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -4;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 10, JAM_AUDIT_ARCH_X86_64, 0, 5u, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -5;
    /* Self-only tgkill (234) */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 234, JAM_AUDIT_ARCH_X86_64, 1234, 0, 1234) != JAM_SECCOMP_RET_ALLOW) return -6;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 234, JAM_AUDIT_ARCH_X86_64, 9999, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -7;
    /* Blocked escape syscalls: open(2), openat(257), socket(41), connect(42), fork(57), clone(56), execve(59) */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 2, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -8;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 257, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -9;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 41, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -10;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 42, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -11;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 56, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -12;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 57, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -13;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 59, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -14;
    /* Foreign arch & x32 ABI killed */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 0, JAM_AUDIT_ARCH_AARCH64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -15;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, X32_SYSCALL_BIT | 0u, JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -16;
    /* High-word bypass attempts & additional dangerous syscalls killed on x86_64 */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 9, JAM_AUDIT_ARCH_X86_64, 0, (1ULL << 32), 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -17;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, 234, JAM_AUDIT_ARCH_X86_64, (1ULL << 32) | 1234ULL, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -18;
    const uint32_t deny_x86[] = { 101u, 165u, 272u, 319u, 329u, 425u }; /* ptrace, mount, unshare, memfd_create, pkey_mprotect, io_uring_setup */
    for (size_t i = 0; i < sizeof(deny_x86) / sizeof(deny_x86[0]); i++) {
        if (jam_sandbox_probe_seccomp(JAM_ARCH_X86_64, deny_x86[i], JAM_AUDIT_ARCH_X86_64, 0, 0, 1234) != JAM_SECCOMP_RET_KILL_PROCESS) return -19;
    }

    /* Verify aarch64 policy */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 63, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_ALLOW) return -21;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 103, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_ALLOW) return -22;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 222, JAM_AUDIT_ARCH_AARCH64, 0, 3u, 42) != JAM_SECCOMP_RET_ALLOW) return -23;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 222, JAM_AUDIT_ARCH_AARCH64, 0, 4u, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -24;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 226, JAM_AUDIT_ARCH_AARCH64, 0, 6u, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -25;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 131, JAM_AUDIT_ARCH_AARCH64, 42, 0, 42) != JAM_SECCOMP_RET_ALLOW) return -26;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 131, JAM_AUDIT_ARCH_AARCH64, 1, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -27;
    /* Blocked aarch64 syscalls: openat(56), socket(198), connect(203), clone(220), execve(221) */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 56, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -28;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 198, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -29;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 203, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -30;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 220, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -31;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 221, JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -32;
    /* High-word bypass attempts & additional dangerous syscalls killed on aarch64 */
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 222, JAM_AUDIT_ARCH_AARCH64, 0, (1ULL << 32), 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -33;
    if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, 131, JAM_AUDIT_ARCH_AARCH64, (1ULL << 32) | 42ULL, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -34;
    const uint32_t deny_arm[] = { 40u, 97u, 117u, 279u, 288u, 425u }; /* mount, unshare, ptrace, memfd_create, pkey_mprotect, io_uring_setup */
    for (size_t i = 0; i < sizeof(deny_arm) / sizeof(deny_arm[0]); i++) {
        if (jam_sandbox_probe_seccomp(JAM_ARCH_AARCH64, deny_arm[i], JAM_AUDIT_ARCH_AARCH64, 0, 0, 42) != JAM_SECCOMP_RET_KILL_PROCESS) return -35;
    }

    return 0;
}
