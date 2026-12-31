#ifndef JAM_TLS_SHIM_H
#define JAM_TLS_SHIM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Tri-state non-blocking TLS return codes (zero C -> Blood re-entrancy). */
#define JAM_TLS_OK         0
#define JAM_TLS_WANT_READ  1
#define JAM_TLS_WANT_WRITE 2
#define JAM_TLS_EOF        3
#define JAM_TLS_ERR        (-1)
#define JAM_TLS_ERR_VERIFY (-2)

typedef struct JamTlsCtx JamTlsCtx;
typedef struct JamTlsConn JamTlsConn;

/* Creates a client SSL_CTX enforcing TLS 1.2+ and mandatory SSL_VERIFY_PEER.
 * Loads system default trust store when load_default_paths != 0, and appends
 * PEM certificates from ca_pem (memory BIO; zero file path parsing in C). */
JamTlsCtx *jam_tls_ctx_new(
    const uint8_t *ca_pem,
    size_t ca_pem_len,
    int32_t load_default_paths
);
void jam_tls_ctx_free(JamTlsCtx *ctx);

/* Creates a non-blocking client TLS connection over an already-connected fd.
 * Configures ALPN http/1.1, sets SNI + hostname verification for DNS names,
 * or IP SAN verification (without SNI, per RFC 6066) when is_ip_literal != 0. */
JamTlsConn *jam_tls_conn_new(
    JamTlsCtx *ctx,
    int32_t fd,
    const uint8_t *host,
    size_t host_len,
    int32_t is_ip_literal
);
void jam_tls_conn_free(JamTlsConn *conn);

int32_t jam_tls_handshake(JamTlsConn *conn);
int32_t jam_tls_read(
    JamTlsConn *conn,
    uint8_t *out,
    size_t out_cap,
    size_t *out_n
);
int32_t jam_tls_write(
    JamTlsConn *conn,
    const uint8_t *in,
    size_t in_len,
    size_t *out_n
);
int32_t jam_tls_shutdown(JamTlsConn *conn);
int32_t jam_tls_last_verify_err(const JamTlsConn *conn);
int32_t jam_tls_alpn_is_http11(const JamTlsConn *conn);

/* Stateless test-only loopback server helpers (in-memory PEM; no file I/O). */
JamTlsCtx *jam_tls_test_server_ctx_new(
    const uint8_t *cert_pem,
    size_t cert_pem_len,
    const uint8_t *key_pem,
    size_t key_pem_len
);
JamTlsConn *jam_tls_test_server_conn_new(JamTlsCtx *ctx, int32_t fd);

#ifdef __cplusplus
}
#endif

#endif /* JAM_TLS_SHIM_H */
