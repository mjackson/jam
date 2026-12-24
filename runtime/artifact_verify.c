#include "artifact_verify.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void set_err(uint8_t *err_buf, size_t err_cap, size_t *err_len, const char *msg) {
    if (!msg) msg = "verification failed";
    size_t n = strlen(msg);
    if (err_buf && err_cap > 0) {
        size_t copy = n < err_cap ? n : err_cap;
        memcpy(err_buf, msg, copy);
        if (err_len) *err_len = copy;
    } else if (err_len) {
        *err_len = 0;
    }
}

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)(((uint16_t)p[0]) | ((uint16_t)p[1] << 8));
}

static uint32_t rd_u32(const uint8_t *p) {
    return ((uint32_t)p[0])
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static uint64_t rd_u64(const uint8_t *p) {
    return ((uint64_t)rd_u32(p)) | (((uint64_t)rd_u32(p + 4)) << 32);
}

/* Strict whitelist of permissible undefined external symbols in AOT-compiled worker
 * shared libraries. Because all runtime operations go through the `%JamHostApi` vtable
 * passed to `init_fn`, clean Jam workers typically have ZERO undefined symbols; only
 * benign compiler-rt intrinsics, math helpers, and standard CRT weak hooks are allowed. */
static int is_allowed_import_symbol(const char *raw_name) {
    if (!raw_name || raw_name[0] == '\0') {
        return 1;
    }
    const char *name = raw_name;
    /* Strip single leading underscore on Mach-O C symbols. */
    if (name[0] == '_') {
        name++;
    }
    if (strncmp(name, "jam_", 4) == 0) {
        return 1;
    }
    static const char *const WHITELIST[] = {
        "dyld_stub_binder",
        "memcpy",
        "memmove",
        "memset",
        "memcmp",
        "bzero",
        "__bzero",
        "__memcpy_chk",
        "__memmove_chk",
        "__memset_chk",
        "__chkstk_darwin",
        "fmod",
        "fmodf",
        "floor",
        "ceil",
        "trunc",
        "round",
        "sqrt",
        "__cxa_finalize",
        "__gmon_start__",
        "_ITM_deregisterTMCloneTable",
        "_ITM_registerTMCloneTable",
        "ITM_deregisterTMCloneTable",
        "ITM_registerTMCloneTable",
    };
    size_t count = sizeof(WHITELIST) / sizeof(WHITELIST[0]);
    for (size_t i = 0; i < count; i++) {
        if (strcmp(name, WHITELIST[i]) == 0 || strcmp(raw_name, WHITELIST[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int is_worker_descriptor_symbol(const char *raw_name) {
    if (!raw_name) return 0;
    return strcmp(raw_name, "jam_worker_descriptor") == 0
        || strcmp(raw_name, "_jam_worker_descriptor") == 0;
}

/* ---- Portable Mach-O 64-bit static verifier (runs on both macOS and Linux) ---- */

#define JAM_MH_MAGIC_64     0xFEEDFACFu
#define JAM_MH_DYLIB        6u
#define JAM_MH_BUNDLE       8u
#define JAM_LC_SYMTAB       0x02u
#define JAM_LC_SEGMENT_64   0x19u
#define JAM_VM_PROT_WRITE   0x02u
#define JAM_VM_PROT_EXECUTE 0x04u
#define JAM_N_STAB          0xE0u
#define JAM_N_TYPE          0x0Eu
#define JAM_N_EXT           0x01u
#define JAM_N_UNDF          0x00u

static int32_t verify_macho64(
    const uint8_t *buf,
    size_t len,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (len < 32u) {
        set_err(err_buf, err_cap, err_len, "Mach-O header truncated");
        return JAM_VERIFY_ERR_CORRUPT;
    }
    uint32_t filetype = rd_u32(buf + 12);
    uint32_t ncmds = rd_u32(buf + 16);
    uint32_t sizeofcmds = rd_u32(buf + 20);
    if (filetype != JAM_MH_DYLIB && filetype != JAM_MH_BUNDLE) {
        set_err(err_buf, err_cap, err_len, "Mach-O binary is not a shared library (MH_DYLIB/MH_BUNDLE)");
        return JAM_VERIFY_ERR_FORMAT;
    }
    if (32u + (size_t)sizeofcmds > len) {
        set_err(err_buf, err_cap, err_len, "Mach-O load commands exceed file length");
        return JAM_VERIFY_ERR_CORRUPT;
    }

    int found_descriptor = 0;
    size_t off = 32u;
    size_t cmd_end = 32u + (size_t)sizeofcmds;

    for (uint32_t i = 0; i < ncmds; i++) {
        if (off + 8u > cmd_end) {
            set_err(err_buf, err_cap, err_len, "Mach-O load command truncated");
            return JAM_VERIFY_ERR_CORRUPT;
        }
        uint32_t cmd = rd_u32(buf + off);
        uint32_t cmdsize = rd_u32(buf + off + 4);
        if (cmdsize < 8u || off + cmdsize > cmd_end) {
            set_err(err_buf, err_cap, err_len, "Mach-O load command size out of bounds");
            return JAM_VERIFY_ERR_CORRUPT;
        }

        if (cmd == JAM_LC_SEGMENT_64) {
            if (cmdsize < 72u) {
                set_err(err_buf, err_cap, err_len, "Mach-O LC_SEGMENT_64 truncated");
                return JAM_VERIFY_ERR_CORRUPT;
            }
            uint32_t maxprot = rd_u32(buf + off + 56);
            uint32_t initprot = rd_u32(buf + off + 60);
            uint32_t wx = JAM_VM_PROT_WRITE | JAM_VM_PROT_EXECUTE;
            if ((initprot & wx) == wx || (maxprot & wx) == wx) {
                char seg[17];
                memcpy(seg, buf + off + 8, 16);
                seg[16] = '\0';
                char msg[128];
                snprintf(msg, sizeof(msg), "W^X violation: Mach-O segment '%s' is writable and executable", seg);
                set_err(err_buf, err_cap, err_len, msg);
                return JAM_VERIFY_ERR_WX_SEGMENT;
            }
        } else if (cmd == JAM_LC_SYMTAB) {
            if (cmdsize < 24u) {
                set_err(err_buf, err_cap, err_len, "Mach-O LC_SYMTAB truncated");
                return JAM_VERIFY_ERR_CORRUPT;
            }
            uint32_t symoff = rd_u32(buf + off + 8);
            uint32_t nsyms = rd_u32(buf + off + 12);
            uint32_t stroff = rd_u32(buf + off + 16);
            uint32_t strsize = rd_u32(buf + off + 20);
            if ((uint64_t)symoff + (uint64_t)nsyms * 16ull > (uint64_t)len
                || (uint64_t)stroff + (uint64_t)strsize > (uint64_t)len) {
                set_err(err_buf, err_cap, err_len, "Mach-O symbol/string table out of bounds");
                return JAM_VERIFY_ERR_CORRUPT;
            }
            for (uint32_t s = 0; s < nsyms; s++) {
                size_t se = (size_t)symoff + (size_t)s * 16u;
                uint32_t strx = rd_u32(buf + se + 0);
                uint8_t n_type = buf[se + 4];
                if ((n_type & JAM_N_STAB) != 0) {
                    continue;
                }
                if (strx >= strsize) {
                    continue;
                }
                /* Ensure NUL termination within string table bounds. */
                size_t name_off = (size_t)stroff + (size_t)strx;
                size_t max_name = (size_t)strsize - (size_t)strx;
                const char *sym_name = (const char *)(buf + name_off);
                if (memchr(sym_name, '\0', max_name) == NULL) {
                    set_err(err_buf, err_cap, err_len, "Mach-O unterminated symbol string");
                    return JAM_VERIFY_ERR_CORRUPT;
                }
                uint8_t kind = n_type & JAM_N_TYPE;
                int is_ext = (n_type & JAM_N_EXT) != 0;
                if (is_ext && kind == JAM_N_UNDF) {
                    if (!is_allowed_import_symbol(sym_name)) {
                        char msg[192];
                        snprintf(msg, sizeof(msg), "disallowed external import symbol '%s'", sym_name);
                        set_err(err_buf, err_cap, err_len, msg);
                        return JAM_VERIFY_ERR_BAD_IMPORT;
                    }
                } else if (is_ext && kind != JAM_N_UNDF) {
                    if (is_worker_descriptor_symbol(sym_name)) {
                        found_descriptor = 1;
                    }
                }
            }
        }

        off += cmdsize;
    }

    if (!found_descriptor) {
        set_err(err_buf, err_cap, err_len, "missing required exported symbol 'jam_worker_descriptor'");
        return JAM_VERIFY_ERR_NO_DESC;
    }
    return JAM_VERIFY_OK;
}

/* ---- Portable ELF64 static verifier (runs on both Linux and macOS) ---- */

#define JAM_ELFCLASS64    2u
#define JAM_ELFDATA2LSB   1u
#define JAM_ET_DYN        3u
#define JAM_PT_LOAD       1u
#define JAM_PT_GNU_STACK  0x6474e551u
#define JAM_PF_X          1u
#define JAM_PF_W          2u
#define JAM_SHT_DYNSYM    11u
#define JAM_SHN_UNDEF     0u
#define JAM_STB_GLOBAL    1u

static int32_t verify_elf64(
    const uint8_t *buf,
    size_t len,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (len < 64u) {
        set_err(err_buf, err_cap, err_len, "ELF64 header truncated");
        return JAM_VERIFY_ERR_CORRUPT;
    }
    if (buf[4] != JAM_ELFCLASS64 || buf[5] != JAM_ELFDATA2LSB) {
        set_err(err_buf, err_cap, err_len, "ELF artifact must be 64-bit little-endian (ELF64)");
        return JAM_VERIFY_ERR_FORMAT;
    }
    uint16_t e_type = rd_u16(buf + 16);
    if (e_type != JAM_ET_DYN) {
        set_err(err_buf, err_cap, err_len, "ELF artifact must be a shared object (ET_DYN)");
        return JAM_VERIFY_ERR_FORMAT;
    }

    uint64_t e_phoff = rd_u64(buf + 32);
    uint64_t e_shoff = rd_u64(buf + 40);
    uint16_t e_phentsize = rd_u16(buf + 54);
    uint16_t e_phnum = rd_u16(buf + 56);
    uint16_t e_shentsize = rd_u16(buf + 58);
    uint16_t e_shnum = rd_u16(buf + 60);

    /* 1. Verify program headers for strict W^X and non-executable stack. */
    if (e_phnum > 0) {
        if (e_phentsize < 56u || e_phoff + (uint64_t)e_phnum * (uint64_t)e_phentsize > (uint64_t)len) {
            set_err(err_buf, err_cap, err_len, "ELF64 program header table out of bounds");
            return JAM_VERIFY_ERR_CORRUPT;
        }
        for (uint16_t i = 0; i < e_phnum; i++) {
            size_t ph = (size_t)(e_phoff + (uint64_t)i * (uint64_t)e_phentsize);
            uint32_t p_type = rd_u32(buf + ph + 0);
            uint32_t p_flags = rd_u32(buf + ph + 4);
            if (p_type == JAM_PT_LOAD && ((p_flags & (JAM_PF_W | JAM_PF_X)) == (JAM_PF_W | JAM_PF_X))) {
                set_err(err_buf, err_cap, err_len, "W^X violation: ELF64 PT_LOAD segment is writable and executable");
                return JAM_VERIFY_ERR_WX_SEGMENT;
            }
            if (p_type == JAM_PT_GNU_STACK && (p_flags & JAM_PF_X) != 0) {
                set_err(err_buf, err_cap, err_len, "W^X violation: ELF64 PT_GNU_STACK is executable");
                return JAM_VERIFY_ERR_WX_SEGMENT;
            }
        }
    }

    /* 2. Walk SHT_DYNSYM to validate imports and confirm `jam_worker_descriptor` export. */
    int found_descriptor = 0;
    if (e_shnum == 0 || e_shentsize < 64u || e_shoff + (uint64_t)e_shnum * (uint64_t)e_shentsize > (uint64_t)len) {
        set_err(err_buf, err_cap, err_len, "ELF64 section header table missing or out of bounds");
        return JAM_VERIFY_ERR_CORRUPT;
    }

    for (uint16_t i = 0; i < e_shnum; i++) {
        size_t sh = (size_t)(e_shoff + (uint64_t)i * (uint64_t)e_shentsize);
        uint32_t sh_type = rd_u32(buf + sh + 4);
        if (sh_type != JAM_SHT_DYNSYM) {
            continue;
        }
        uint64_t sym_off = rd_u64(buf + sh + 24);
        uint64_t sym_size = rd_u64(buf + sh + 32);
        uint32_t sh_link = rd_u32(buf + sh + 40);
        uint64_t sh_entsize = rd_u64(buf + sh + 56);
        if (sh_entsize < 24u || sh_link >= e_shnum || sym_off + sym_size > (uint64_t)len) {
            set_err(err_buf, err_cap, err_len, "ELF64 SHT_DYNSYM invalid or out of bounds");
            return JAM_VERIFY_ERR_CORRUPT;
        }
        size_t str_sh = (size_t)(e_shoff + (uint64_t)sh_link * (uint64_t)e_shentsize);
        uint64_t str_off = rd_u64(buf + str_sh + 24);
        uint64_t str_size = rd_u64(buf + str_sh + 32);
        if (str_off + str_size > (uint64_t)len) {
            set_err(err_buf, err_cap, err_len, "ELF64 dynstr out of bounds");
            return JAM_VERIFY_ERR_CORRUPT;
        }

        uint64_t count = sym_size / sh_entsize;
        for (uint64_t s = 0; s < count; s++) {
            size_t se = (size_t)(sym_off + s * sh_entsize);
            uint32_t st_name = rd_u32(buf + se + 0);
            uint8_t st_info = buf[se + 4];
            uint16_t st_shndx = rd_u16(buf + se + 6);
            if (st_name == 0 || st_name >= str_size) {
                continue;
            }
            const char *sym_name = (const char *)(buf + str_off + st_name);
            size_t max_name = (size_t)(str_size - st_name);
            if (memchr(sym_name, '\0', max_name) == NULL) {
                set_err(err_buf, err_cap, err_len, "ELF64 unterminated symbol name");
                return JAM_VERIFY_ERR_CORRUPT;
            }
            uint8_t bind = st_info >> 4;
            if (st_shndx == JAM_SHN_UNDEF) {
                if (!is_allowed_import_symbol(sym_name)) {
                    char msg[192];
                    snprintf(msg, sizeof(msg), "disallowed external import symbol '%s'", sym_name);
                    set_err(err_buf, err_cap, err_len, msg);
                    return JAM_VERIFY_ERR_BAD_IMPORT;
                }
            } else if (bind == JAM_STB_GLOBAL) {
                if (is_worker_descriptor_symbol(sym_name)) {
                    found_descriptor = 1;
                }
            }
        }
    }

    if (!found_descriptor) {
        set_err(err_buf, err_cap, err_len, "missing required exported symbol 'jam_worker_descriptor'");
        return JAM_VERIFY_ERR_NO_DESC;
    }
    return JAM_VERIFY_OK;
}

int32_t jam_verify_artifact_bytes(
    const uint8_t *buf,
    size_t len,
    uint64_t max_bytes,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (err_len) *err_len = 0;
    uint64_t cap = max_bytes > 0 ? max_bytes : JAM_ARTIFACT_DEFAULT_MAX_BYTES;
    if (!buf || len < 32u) {
        set_err(err_buf, err_cap, err_len, "artifact is empty or smaller than binary header");
        return JAM_VERIFY_ERR_SIZE;
    }
    if ((uint64_t)len > cap) {
        set_err(err_buf, err_cap, err_len, "artifact exceeds maximum permitted size cap");
        return JAM_VERIFY_ERR_SIZE;
    }

    uint32_t magic = rd_u32(buf);
    if (magic == JAM_MH_MAGIC_64) {
        return verify_macho64(buf, len, err_buf, err_cap, err_len);
    }
    if (buf[0] == 0x7fu && buf[1] == 'E' && buf[2] == 'L' && buf[3] == 'F') {
        return verify_elf64(buf, len, err_buf, err_cap, err_len);
    }
    set_err(err_buf, err_cap, err_len, "unrecognized binary format (expected ELF64 or Mach-O 64-bit)");
    return JAM_VERIFY_ERR_FORMAT;
}

int32_t jam_verify_artifact(
    const uint8_t *path,
    size_t path_len,
    uint64_t max_bytes,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (err_len) *err_len = 0;
    if (!path || path_len == 0 || path_len >= 512u) {
        set_err(err_buf, err_cap, err_len, "invalid artifact path");
        return JAM_VERIFY_ERR_IO;
    }
    char cpath[512];
    memcpy(cpath, path, path_len);
    cpath[path_len] = '\0';

    FILE *f = fopen(cpath, "rb");
    if (!f) {
        set_err(err_buf, err_cap, err_len, "failed to open artifact file");
        return JAM_VERIFY_ERR_IO;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        set_err(err_buf, err_cap, err_len, "failed to seek artifact file");
        return JAM_VERIFY_ERR_IO;
    }
    long sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        set_err(err_buf, err_cap, err_len, "failed to determine artifact size");
        return JAM_VERIFY_ERR_IO;
    }
    uint64_t cap = max_bytes > 0 ? max_bytes : JAM_ARTIFACT_DEFAULT_MAX_BYTES;
    if ((uint64_t)sz > cap) {
        fclose(f);
        set_err(err_buf, err_cap, err_len, "artifact exceeds maximum permitted size cap");
        return JAM_VERIFY_ERR_SIZE;
    }
    rewind(f);
    uint8_t *buf = (uint8_t *)malloc((size_t)(sz > 0 ? sz : 1));
    if (!buf) {
        fclose(f);
        set_err(err_buf, err_cap, err_len, "out of memory reading artifact");
        return JAM_VERIFY_ERR_IO;
    }
    size_t got = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
    fclose(f);
    if (got != (size_t)sz) {
        free(buf);
        set_err(err_buf, err_cap, err_len, "short read while reading artifact");
        return JAM_VERIFY_ERR_IO;
    }

    int32_t rc = jam_verify_artifact_bytes(buf, got, cap, err_buf, err_cap, err_len);
    free(buf);
    return rc;
}
