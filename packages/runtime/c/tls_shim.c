#include "tls_shim.h"

#include <arpa/inet.h>
#include <limits.h>
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>
#include <stdlib.h>
#include <string.h>

#define JAM_TLS_MAX_HOST_LEN 253u
#define JAM_TLS_MAX_PEM_LEN  (4u * 1024u * 1024u)

struct JamTlsCtx {
    SSL_CTX *ctx;
};

struct JamTlsConn {
    SSL *ssl;
    int32_t last_verify_err;
};

static const unsigned char kAlpnHttp11[] = { 8u, 'h', 't', 't', 'p', '/', '1', '.', '1' };

static int map_ssl_error(JamTlsConn *conn, int ssl_ret) {
    int err = SSL_get_error(conn->ssl, ssl_ret);
    if (err == SSL_ERROR_WANT_READ) return JAM_TLS_WANT_READ;
    if (err == SSL_ERROR_WANT_WRITE) return JAM_TLS_WANT_WRITE;
    if (err == SSL_ERROR_ZERO_RETURN) return JAM_TLS_EOF;
    long vr = SSL_get_verify_result(conn->ssl);
    conn->last_verify_err = (vr >= INT32_MIN && vr <= INT32_MAX) ? (int32_t)vr : -1;
    if (vr != X509_V_OK) {
        ERR_clear_error();
        return JAM_TLS_ERR_VERIFY;
    }
    /* SSL_read_ex/SSL_write_ex always return 0 on failure; treat SSL_ERROR_SYSCALL as ERR. */
    ERR_clear_error();
    return JAM_TLS_ERR;
}

static int valid_dns_host(const char *host_z, size_t host_len) {
    if (host_len == 0u || host_z[host_len - 1u] == '.') return 0;
    for (size_t i = 0u; i < host_len; i++) {
        unsigned char c = (unsigned char)host_z[i];
        if (c <= 0x20u || c >= 0x7Fu) return 0;
    }
    unsigned char addr_buf[16];
    if (inet_pton(AF_INET, host_z, addr_buf) == 1 || inet_pton(AF_INET6, host_z, addr_buf) == 1) {
        return 0;
    }
    return 1;
}

static int load_ca_pem_into_ctx(SSL_CTX *ctx, const uint8_t *pem, size_t pem_len) {
    if (!pem || pem_len == 0u || pem_len > JAM_TLS_MAX_PEM_LEN || pem_len > (size_t)INT_MAX) {
        return -1;
    }
    X509_STORE *store = SSL_CTX_get_cert_store(ctx);
    if (!store) return -1;
    BIO *bio = BIO_new_mem_buf(pem, (int)pem_len);
    if (!bio) return -1;
    int count = 0;
    int failed = 0;
    for (;;) {
        ERR_clear_error();
        X509 *cert = PEM_read_bio_X509(bio, NULL, NULL, NULL);
        if (!cert) {
            unsigned long e = ERR_peek_last_error();
            if (ERR_GET_LIB(e) == ERR_LIB_PEM && ERR_GET_REASON(e) == PEM_R_NO_START_LINE && count > 0) {
                ERR_clear_error();
                break;
            }
            ERR_clear_error();
            failed = 1;
            break;
        }
        int added = X509_STORE_add_cert(store, cert);
        X509_free(cert);
        if (added != 1) {
            unsigned long e = ERR_peek_last_error();
            if (!(ERR_GET_LIB(e) == ERR_LIB_X509 && ERR_GET_REASON(e) == X509_R_CERT_ALREADY_IN_HASH_TABLE)) {
                ERR_clear_error();
                failed = 1;
                break;
            }
            ERR_clear_error();
        }
        count++;
    }
    BIO_free(bio);
    return (failed || count == 0) ? -1 : 0;
}

static JamTlsCtx *fail_ctx(SSL_CTX *ctx) {
    if (ctx) SSL_CTX_free(ctx);
    ERR_clear_error();
    return NULL;
}

static JamTlsConn *fail_conn(SSL *ssl) {
    if (ssl) SSL_free(ssl);
    ERR_clear_error();
    return NULL;
}

JamTlsCtx *jam_tls_ctx_new(const uint8_t *ca_pem, size_t ca_pem_len, int32_t load_default_paths) {
    if (ca_pem_len > 0u && !ca_pem) return NULL;
    if (ca_pem_len > JAM_TLS_MAX_PEM_LEN) return NULL;
    ERR_clear_error();
    SSL_CTX *ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx) return fail_ctx(NULL);
    if (SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) != 1) return fail_ctx(ctx);
    SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, NULL);
    SSL_CTX_set_options(ctx, SSL_OP_NO_COMPRESSION);
    if (load_default_paths != 0 && SSL_CTX_set_default_verify_paths(ctx) != 1) return fail_ctx(ctx);
    if (ca_pem_len > 0u && load_ca_pem_into_ctx(ctx, ca_pem, ca_pem_len) != 0) return fail_ctx(ctx);
    JamTlsCtx *wrap = (JamTlsCtx *)calloc(1u, sizeof(JamTlsCtx));
    if (!wrap) return fail_ctx(ctx);
    wrap->ctx = ctx;
    return wrap;
}

void jam_tls_ctx_free(JamTlsCtx *ctx) {
    if (!ctx) return;
    if (ctx->ctx) SSL_CTX_free(ctx->ctx);
    free(ctx);
}

JamTlsConn *jam_tls_conn_new(
    JamTlsCtx *ctx,
    int32_t fd,
    const uint8_t *host,
    size_t host_len,
    int32_t is_ip_literal
) {
    if (!ctx || !ctx->ctx || fd < 0 || !host) return NULL;
    if (host_len == 0u || host_len > JAM_TLS_MAX_HOST_LEN) return NULL;
    if (memchr(host, '\0', host_len) != NULL) return NULL;

    char host_z[JAM_TLS_MAX_HOST_LEN + 1u];
    memcpy(host_z, host, host_len);
    host_z[host_len] = '\0';

    ERR_clear_error();
    SSL *ssl = SSL_new(ctx->ctx);
    if (!ssl) return fail_conn(NULL);
    (void)SSL_set_mode(ssl, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (SSL_set_alpn_protos(ssl, kAlpnHttp11, (unsigned int)sizeof(kAlpnHttp11)) != 0) return fail_conn(ssl);
    X509_VERIFY_PARAM *vp = SSL_get0_param(ssl);
    if (!vp) return fail_conn(ssl);
    if (is_ip_literal != 0) {
        /* RFC 6066 §3: literal IP addresses must not be sent as SNI. */
        if (X509_VERIFY_PARAM_set1_ip_asc(vp, host_z) != 1) return fail_conn(ssl);
    } else {
        if (!valid_dns_host(host_z, host_len)) return fail_conn(ssl);
        X509_VERIFY_PARAM_set_hostflags(vp, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS | X509_CHECK_FLAG_NEVER_CHECK_SUBJECT);
        if (SSL_set_tlsext_host_name(ssl, host_z) != 1 || SSL_set1_host(ssl, host_z) != 1) return fail_conn(ssl);
    }
    if (SSL_set_fd(ssl, fd) != 1) return fail_conn(ssl);
    SSL_set_connect_state(ssl);
    JamTlsConn *conn = (JamTlsConn *)calloc(1u, sizeof(JamTlsConn));
    if (!conn) return fail_conn(ssl);
    conn->ssl = ssl;
    conn->last_verify_err = X509_V_OK;
    return conn;
}

void jam_tls_conn_free(JamTlsConn *conn) {
    if (!conn) return;
    if (conn->ssl) SSL_free(conn->ssl);
    free(conn);
}

int32_t jam_tls_handshake(JamTlsConn *conn) {
    if (!conn || !conn->ssl) return JAM_TLS_ERR;
    ERR_clear_error();
    int rc = SSL_do_handshake(conn->ssl);
    if (rc == 1) {
        conn->last_verify_err = X509_V_OK;
        return JAM_TLS_OK;
    }
    return map_ssl_error(conn, rc);
}

int32_t jam_tls_read(JamTlsConn *conn, uint8_t *out, size_t out_cap, size_t *out_n) {
    if (!out_n) return JAM_TLS_ERR;
    *out_n = 0u;
    if (!conn || !conn->ssl || (out_cap > 0u && !out)) return JAM_TLS_ERR;
    if (out_cap == 0u) return JAM_TLS_OK;
    ERR_clear_error();
    size_t read_bytes = 0u;
    int rc = SSL_read_ex(conn->ssl, out, out_cap, &read_bytes);
    if (rc == 1) {
        *out_n = read_bytes;
        return JAM_TLS_OK;
    }
    return map_ssl_error(conn, rc);
}

int32_t jam_tls_write(JamTlsConn *conn, const uint8_t *in, size_t in_len, size_t *out_n) {
    if (!out_n) return JAM_TLS_ERR;
    *out_n = 0u;
    if (!conn || !conn->ssl || (in_len > 0u && !in)) return JAM_TLS_ERR;
    if (in_len == 0u) return JAM_TLS_OK;
    ERR_clear_error();
    size_t written = 0u;
    int rc = SSL_write_ex(conn->ssl, in, in_len, &written);
    if (rc == 1) {
        *out_n = written;
        return JAM_TLS_OK;
    }
    return map_ssl_error(conn, rc);
}

int32_t jam_tls_shutdown(JamTlsConn *conn) {
    if (!conn || !conn->ssl) return JAM_TLS_ERR;
    ERR_clear_error();
    int rc = SSL_shutdown(conn->ssl);
    if (rc == 1) return JAM_TLS_EOF;
    if (rc == 0) return JAM_TLS_OK;
    return map_ssl_error(conn, rc);
}

int32_t jam_tls_last_verify_err(const JamTlsConn *conn) {
    return conn ? conn->last_verify_err : -1;
}

int32_t jam_tls_alpn_is_http11(const JamTlsConn *conn) {
    if (!conn || !conn->ssl) return 0;
    const unsigned char *proto = NULL;
    unsigned int len = 0u;
    SSL_get0_alpn_selected(conn->ssl, &proto, &len);
    return (proto && len == 8u && memcmp(proto, "http/1.1", 8u) == 0) ? 1 : 0;
}

/* Test-only loopback server ALPN selector offering http/1.1. */
static int test_alpn_select_cb(
    SSL *ssl,
    const unsigned char **out,
    unsigned char *outlen,
    const unsigned char *in,
    unsigned int inlen,
    void *arg
) {
    (void)ssl;
    (void)arg;
    unsigned char *sel = NULL;
    unsigned char slen = 0u;
    if (SSL_select_next_proto(&sel, &slen, kAlpnHttp11, (unsigned int)sizeof(kAlpnHttp11), in, inlen) == OPENSSL_NPN_NEGOTIATED) {
        *out = sel;
        *outlen = slen;
        return SSL_TLSEXT_ERR_OK;
    }
    return SSL_TLSEXT_ERR_NOACK;
}

static int test_no_passphrase_cb(char *buf, int size, int rwflag, void *userdata) {
    (void)buf; (void)size; (void)rwflag; (void)userdata;
    return 0;
}

JamTlsCtx *jam_tls_test_server_ctx_new(
    const uint8_t *cert_pem,
    size_t cert_pem_len,
    const uint8_t *key_pem,
    size_t key_pem_len
) {
    if (!cert_pem || cert_pem_len == 0u || cert_pem_len > JAM_TLS_MAX_PEM_LEN || cert_pem_len > (size_t)INT_MAX) return NULL;
    if (!key_pem || key_pem_len == 0u || key_pem_len > JAM_TLS_MAX_PEM_LEN || key_pem_len > (size_t)INT_MAX) return NULL;
    ERR_clear_error();
    SSL_CTX *ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx) return NULL;
    if (SSL_CTX_set_min_proto_version(ctx, TLS1_2_VERSION) != 1) return fail_ctx(ctx);
    SSL_CTX_set_options(ctx, SSL_OP_NO_COMPRESSION);
    BIO *cbio = BIO_new_mem_buf(cert_pem, (int)cert_pem_len);
    BIO *kbio = BIO_new_mem_buf(key_pem, (int)key_pem_len);
    X509 *cert = cbio ? PEM_read_bio_X509(cbio, NULL, NULL, NULL) : NULL;
    EVP_PKEY *pkey = kbio ? PEM_read_bio_PrivateKey(kbio, NULL, test_no_passphrase_cb, NULL) : NULL;
    if (cbio) BIO_free(cbio);
    if (kbio) BIO_free(kbio);
    int ok = cert && pkey
        && SSL_CTX_use_certificate(ctx, cert) == 1
        && SSL_CTX_use_PrivateKey(ctx, pkey) == 1
        && SSL_CTX_check_private_key(ctx) == 1;
    if (cert) X509_free(cert);
    if (pkey) EVP_PKEY_free(pkey);
    if (!ok) return fail_ctx(ctx);
    SSL_CTX_set_alpn_select_cb(ctx, test_alpn_select_cb, NULL);
    JamTlsCtx *wrap = (JamTlsCtx *)calloc(1u, sizeof(JamTlsCtx));
    if (!wrap) return fail_ctx(ctx);
    wrap->ctx = ctx;
    return wrap;
}

JamTlsConn *jam_tls_test_server_conn_new(JamTlsCtx *ctx, int32_t fd) {
    if (!ctx || !ctx->ctx || fd < 0) return NULL;
    ERR_clear_error();
    SSL *ssl = SSL_new(ctx->ctx);
    if (!ssl) return fail_conn(NULL);
    if (SSL_set_fd(ssl, fd) != 1) return fail_conn(ssl);
    SSL_set_accept_state(ssl);
    JamTlsConn *conn = (JamTlsConn *)calloc(1u, sizeof(JamTlsConn));
    if (!conn) return fail_conn(ssl);
    conn->ssl = ssl;
    conn->last_verify_err = X509_V_OK;
    return conn;
}
