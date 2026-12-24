#ifndef JAM_ARTIFACT_VERIFY_H
#define JAM_ARTIFACT_VERIFY_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Default hard artifact size cap (16 MiB). */
#define JAM_ARTIFACT_DEFAULT_MAX_BYTES (16u * 1024u * 1024u)

/* Return codes from jam_verify_artifact / jam_verify_artifact_bytes. */
#define JAM_VERIFY_OK               0
#define JAM_VERIFY_ERR_IO          -1
#define JAM_VERIFY_ERR_SIZE        -2
#define JAM_VERIFY_ERR_FORMAT      -3
#define JAM_VERIFY_ERR_WX_SEGMENT  -4
#define JAM_VERIFY_ERR_BAD_IMPORT  -5
#define JAM_VERIFY_ERR_NO_DESC     -6
#define JAM_VERIFY_ERR_CORRUPT     -7

/* Zero-execution static verifier for ELF64 (.so) and Mach-O 64-bit (.dylib) worker artifacts.
 * Rejects:
 *  - oversized, empty, or malformed binaries
 *  - writable + executable (W^X) segments or executable stacks
 *  - external undefined symbols outside the minimal compiler-rt / jam_* ABI whitelist
 *  - binaries missing the exported `jam_worker_descriptor` symbol */
int32_t jam_verify_artifact_bytes(
    const uint8_t *buf,
    size_t len,
    uint64_t max_bytes,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
);

int32_t jam_verify_artifact(
    const uint8_t *path,
    size_t path_len,
    uint64_t max_bytes,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
);

#ifdef __cplusplus
}
#endif

#endif /* JAM_ARTIFACT_VERIFY_H */
