#include "sandbox.h"

#if defined(__linux__)

#include <errno.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/memfd.h>
#include <linux/seccomp.h>
#include <sched.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef PR_SET_MDWE
#define PR_SET_MDWE 65
#endif
#ifndef PR_MDWE_REFUSE_EXEC_GAIN
#define PR_MDWE_REFUSE_EXEC_GAIN 1
#endif
#ifndef PR_CAP_AMBIENT
#define PR_CAP_AMBIENT 47
#endif
#ifndef PR_CAP_AMBIENT_CLEAR_ALL
#define PR_CAP_AMBIENT_CLEAR_ALL 4
#endif
#ifndef MFD_EXEC
#define MFD_EXEC 0x0010U
#endif
#if defined(__SANITIZE_ADDRESS__)
#define JAM_HAS_ASAN 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define JAM_HAS_ASAN 1
#else
#define JAM_HAS_ASAN 0
#endif
#else
#define JAM_HAS_ASAN 0
#endif

static void apply_base_rlimits(void) {
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_CORE, &zero_lim);
    signal(SIGXFSZ, SIG_IGN);
    /* Allow temporary memfd sizing during map_jam_image; seal_worker drops RLIMIT_FSIZE to 0. */
    struct rlimit fsize_lim;
    fsize_lim.rlim_cur = 16u * 1024u * 1024u;
    fsize_lim.rlim_max = 16u * 1024u * 1024u;
    (void)setrlimit(RLIMIT_FSIZE, &fsize_lim);
}

static int write_proc_str(const char *path, const char *content) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) {
        return -1;
    }
    size_t len = strlen(content);
    ssize_t n = write(fd, content, len);
    int err = errno;
    close(fd);
    errno = err;
    return (n == (ssize_t)len) ? 0 : -1;
}

static int setup_userns_id_maps(uid_t uid, gid_t gid) {
    (void)write_proc_str("/proc/self/setgroups", "deny");
    char buf[64];
    snprintf(buf, sizeof(buf), "0 %u 1\n", (unsigned)uid);
    if (write_proc_str("/proc/self/uid_map", buf) != 0) {
        return -1;
    }
    snprintf(buf, sizeof(buf), "0 %u 1\n", (unsigned)gid);
    if (write_proc_str("/proc/self/gid_map", buf) != 0) {
        return -1;
    }
    return 0;
}

static int drop_all_capabilities(void) {
    for (int cap = 0; cap < 64; cap++) {
        if (prctl(PR_CAPBSET_DROP, cap, 0, 0, 0) != 0 && (errno == EINVAL || errno == EPERM)) {
            break;
        }
    }
    (void)prctl(PR_CAP_AMBIENT, PR_CAP_AMBIENT_CLEAR_ALL, 0, 0, 0);

    struct {
        uint32_t version;
        int32_t pid;
    } hdr;
    struct {
        uint32_t effective;
        uint32_t permitted;
        uint32_t inheritable;
    } data[2];

    hdr.version = 0x20080522u; /* _LINUX_CAPABILITY_VERSION_3 */
    hdr.pid = 0;
    memset(data, 0, sizeof(data));
    return syscall(SYS_capset, &hdr, data) == 0 ? 0 : -1;
}

static int apply_zero_fs_pivot_root(void) {
    if (mount(NULL, "/", NULL, MS_REC | MS_PRIVATE, NULL) != 0) {
        return -1;
    }
    const char *mnt = "/tmp";
    if (mount("none", mnt, "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=4k,nr_inodes=2,mode=0555") != 0) {
        mnt = "/mnt";
        if (mount("none", mnt, "tmpfs", MS_NOSUID | MS_NODEV | MS_NOEXEC, "size=4k,nr_inodes=2,mode=0555") != 0) {
            return -1;
        }
    }
    if (chdir(mnt) != 0) {
        int e = errno;
        (void)umount2(mnt, MNT_DETACH);
        errno = e;
        return -1;
    }
    if (syscall(SYS_pivot_root, ".", ".") != 0) {
        int e = errno;
        (void)chdir("/");
        (void)umount2(mnt, MNT_DETACH);
        errno = e;
        return -1;
    }
    if (umount2(".", MNT_DETACH) != 0) {
        return -1;
    }
    if (chdir("/") != 0) {
        return -1;
    }
    if (mount(NULL, "/", NULL, MS_BIND | MS_REMOUNT | MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC, NULL) != 0) {
        return -1;
    }
    return 0;
}

int32_t jam_sandbox_apply_zygote(int32_t *out_has_namespaces) {
    if (out_has_namespaces) {
        *out_has_namespaces = 0;
    }
    apply_base_rlimits();

    uid_t uid = getuid();
    gid_t gid = getgid();
    int zero_fs_ok = 0;
    int saved_errno = 0;
    if (unshare(CLONE_NEWUSER | CLONE_NEWNET | CLONE_NEWIPC | CLONE_NEWUTS | CLONE_NEWNS) == 0) {
        if (setup_userns_id_maps(uid, gid) == 0 && apply_zero_fs_pivot_root() == 0) {
            zero_fs_ok = 1;
        } else {
            saved_errno = errno;
        }
    } else {
        saved_errno = errno;
    }
    if (!zero_fs_ok) {
        fprintf(stderr, "jam zygote warning: Linux zero-FS namespace isolation unavailable (errno=%d); continuing with seccomp/MDWE/caps-drop\n", saved_errno);
    }
    (void)drop_all_capabilities();
    (void)prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0);
    /* Lock dumpable AFTER userns uid_map/gid_map writes so /proc/self/uid_map stays writable. */
    (void)prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    if (out_has_namespaces) {
        *out_has_namespaces = zero_fs_ok ? 1 : 0;
    }
    return 0;
}

int32_t jam_sandbox_prepare_worker(
    const JamSandboxConfig *cfg,
    int32_t zygote_has_namespaces,
    int32_t *out_posture
) {
    if (out_posture) {
        *out_posture = JAM_SANDBOX_PROCESS_ONLY;
    }
    apply_base_rlimits();

    if (cfg && cfg->max_open_files > 0) {
        struct rlimit nofile;
        nofile.rlim_cur = cfg->max_open_files;
        nofile.rlim_max = cfg->max_open_files;
        (void)setrlimit(RLIMIT_NOFILE, &nofile);
    }
#if !JAM_HAS_ASAN
    if (cfg && cfg->max_memory_bytes > 0) {
        struct rlimit data_lim;
        data_lim.rlim_cur = cfg->max_memory_bytes;
        data_lim.rlim_max = cfg->max_memory_bytes;
        (void)setrlimit(RLIMIT_DATA, &data_lim);
    }
#endif

    if (prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0) {
        return -7;
    }
    if (!zygote_has_namespaces && cfg && cfg->require_namespaces) {
        return -1;
    }
    if (drop_all_capabilities() != 0) {
        return -6;
    }
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) {
        return -2;
    }

    if (out_posture) {
        *out_posture = zygote_has_namespaces ? JAM_SANDBOX_LINUX_FULL : JAM_SANDBOX_PROCESS_ONLY;
    }
    return 0;
}

int32_t jam_sandbox_seal_worker(const JamSandboxConfig *cfg) {
    struct rlimit zero_lim;
    zero_lim.rlim_cur = 0;
    zero_lim.rlim_max = 0;
    (void)setrlimit(RLIMIT_FSIZE, &zero_lim);

    if (!cfg || cfg->enable_mdwe) {
        /* Linux >= 6.3 Memory-Deny-Write-Execute; EINVAL on older kernels is non-fatal. */
        (void)prctl(PR_SET_MDWE, PR_MDWE_REFUSE_EXEC_GAIN, 0, 0, 0);
    }

    if (!cfg || cfg->enable_seccomp) {
        _Static_assert(sizeof(JamSeccompInsn) == sizeof(struct sock_filter),
                       "JamSeccompInsn must match struct sock_filter");
        int32_t host_arch = -1;
#if defined(__x86_64__)
        host_arch = JAM_ARCH_X86_64;
#elif defined(__aarch64__)
        host_arch = JAM_ARCH_AARCH64;
#endif
        if (host_arch < 0) {
            return -5;
        }
        JamSeccompProgram prog;
        if (jam_sandbox_build_seccomp(host_arch, (int32_t)getpid(), &prog) != 0) {
            return -3;
        }
        struct sock_fprog fprog;
        fprog.len = prog.len;
        fprog.filter = (struct sock_filter *)prog.insns;
        if (prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &fprog) != 0) {
            return -4;
        }
    }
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
int32_t jam_sandbox_create_sealed_memfd(const uint8_t *data, size_t len) {
    if (!data || len == 0) {
        return -1;
    }
    int fd = (int)syscall(SYS_memfd_create, "jam_worker", MFD_CLOEXEC | MFD_ALLOW_SEALING | MFD_EXEC);
    if (fd < 0 && errno == EINVAL) {
        fd = (int)syscall(SYS_memfd_create, "jam_worker", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    }
    if (fd < 0) {
        return -1;
    }
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            close(fd);
            return -2;
        }
        if (n == 0) {
            close(fd);
            return -2;
        }
        off += (size_t)n;
    }
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SEAL | F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE) != 0) {
        close(fd);
        return -3;
    }
    (void)lseek(fd, 0, SEEK_SET);
    return fd;
}

#else
/* Non-Linux translation unit stub to satisfy strict C11 non-empty TU rules. */
typedef int jam_sandbox_linux_unused_t;
#endif
