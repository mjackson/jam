#include "sandbox.h"

#if !defined(__linux__)

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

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

int32_t jam_sandbox_prepare_worker(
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

int32_t jam_sandbox_seal_worker(const JamSandboxConfig *cfg) {
    (void)cfg;
    return 0;
}

int32_t jam_sandbox_apply_worker(
    const JamSandboxConfig *cfg,
    int32_t zygote_has_namespaces,
    int32_t *out_posture
) {
    int32_t rc = jam_sandbox_prepare_worker(cfg, zygote_has_namespaces, out_posture);
    if (rc != 0) {
        return rc;
    }
    return jam_sandbox_seal_worker(cfg);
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
    if (!data || len == 0) {
        return -1;
    }
    char tmpdir[256];
    tmpdir[0] = '\0';
#if defined(__APPLE__) && defined(_CS_DARWIN_USER_TEMP_DIR)
    size_t cn = confstr(_CS_DARWIN_USER_TEMP_DIR, tmpdir, sizeof(tmpdir));
    if (cn == 0 || cn >= sizeof(tmpdir)) {
        tmpdir[0] = '\0';
    } else {
        size_t tlen = strlen(tmpdir);
        while (tlen > 1 && tmpdir[tlen - 1] == '/') {
            tmpdir[--tlen] = '\0';
        }
    }
#endif
    if (tmpdir[0] == '\0') {
        memcpy(tmpdir, "/tmp", 5);
    }

    static const char kHex[] = "0123456789abcdef";
    uint8_t rnd[12];
    int rw_fd = -1;
    char path[320];
    for (int attempt = 0; attempt < 8; attempt++) {
        arc4random_buf(rnd, sizeof(rnd));
        char hex[25];
        for (size_t i = 0; i < sizeof(rnd); i++) {
            hex[i * 2] = kHex[(rnd[i] >> 4) & 0x0Fu];
            hex[i * 2 + 1] = kHex[rnd[i] & 0x0Fu];
        }
        hex[24] = '\0';
        int pn = snprintf(path, sizeof(path), "%s/jam_img_%s", tmpdir, hex);
        if (pn <= 0 || (size_t)pn >= sizeof(path)) {
            return -1;
        }
        rw_fd = open(path, O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
        if (rw_fd >= 0) {
            break;
        }
        if (errno != EEXIST) {
            return -1;
        }
    }
    if (rw_fd < 0) {
        return -1;
    }
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(rw_fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            (void)unlink(path);
            close(rw_fd);
            return -2;
        }
        if (n == 0) {
            (void)unlink(path);
            close(rw_fd);
            return -2;
        }
        off += (size_t)n;
    }
    int ro_fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (ro_fd < 0) {
        (void)unlink(path);
        close(rw_fd);
        return -3;
    }
    struct stat st_rw;
    struct stat st_ro;
    int stat_ok = (fstat(rw_fd, &st_rw) == 0 && fstat(ro_fd, &st_ro) == 0 &&
                   st_rw.st_dev == st_ro.st_dev && st_rw.st_ino == st_ro.st_ino &&
                   st_ro.st_nlink == 1 && S_ISREG(st_ro.st_mode) &&
                   (uint64_t)st_ro.st_size == (uint64_t)len);
    int ul_rc = unlink(path);
    close(rw_fd);
    if (!stat_ok || ul_rc != 0) {
        close(ro_fd);
        return -4;
    }
    if (lseek(ro_fd, 0, SEEK_SET) != 0) {
        close(ro_fd);
        return -3;
    }
    return ro_fd;
}

#else
typedef int jam_sandbox_macos_unused_t;
#endif
