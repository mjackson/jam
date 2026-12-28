#include "sandbox.h"

#if !defined(__linux__)

#include <signal.h>
#include <sys/resource.h>

int32_t jam_sandbox_posture(void) {
    return JAM_SANDBOX_PROCESS_ONLY;
}

int32_t jam_sandbox_apply_zygote(int32_t *out_has_namespaces) {
    if (out_has_namespaces) {
        *out_has_namespaces = 0;
    }
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &zero_lim);
    signal(SIGXFSZ, SIG_IGN);
    (void)setrlimit(RLIMIT_FSIZE, &zero_lim);
    return 0;
}

int32_t jam_sandbox_apply_worker(
    const JamSandboxConfig *cfg,
    int32_t zygote_has_namespaces,
    int32_t *out_posture
) {
    (void)zygote_has_namespaces;
    if (out_posture) {
        *out_posture = JAM_SANDBOX_PROCESS_ONLY;
    }
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &zero_lim);
    signal(SIGXFSZ, SIG_IGN);
    (void)setrlimit(RLIMIT_FSIZE, &zero_lim);

    if (cfg && cfg->require_namespaces) {
        return -1;
    }
    if (cfg && cfg->max_open_files > 0) {
        struct rlimit nofile;
        nofile.rlim_cur = cfg->max_open_files;
        nofile.rlim_max = cfg->max_open_files;
        (void)setrlimit(RLIMIT_NOFILE, &nofile);
    }
    return 0;
}

int32_t jam_sandbox_attach_cgroup(
    int32_t pid,
    const char *cgroup_dir,
    uint64_t memory_max_bytes,
    uint64_t cpu_quota_us,
    uint64_t cpu_period_us,
    uint32_t pids_max
) {
    (void)pid;
    (void)cgroup_dir;
    (void)memory_max_bytes;
    (void)cpu_quota_us;
    (void)cpu_period_us;
    (void)pids_max;
    return -1; /* cgroups v2 is Linux-only */
}

int32_t jam_sandbox_create_sealed_memfd(const uint8_t *data, size_t len) {
    (void)data;
    (void)len;
    return -1; /* memfd_create is Linux-only */
}

#else
typedef int jam_sandbox_macos_unused_t;
#endif
