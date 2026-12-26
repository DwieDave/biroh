/*
 * Narrow C11 shim bridging Blood's `pkg/quic` to libngtcp2 + libngtcp2_crypto_ossl + OpenSSL.
 *
 * Security & architecture notes:
 * - Zero bespoke cryptography: TLS 1.3 (RFC 9001), X.509 validation, CSPRNG (`RAND_bytes`),
 *   AEAD packet protection, header protection, and key updates are delegated to OpenSSL and
 *   libngtcp2_crypto_ossl.
 * - QUIC v1 transport state machine (RFC 9000 / 9002 / 9221) is delegated to libngtcp2.
 * - TX stream data uses fixed-address chunk nodes recycled through a per-connection freelist so
 *   pointers retained by ngtcp2 until `acked_stream_data_offset` never move or dangle.
 * - RX stream data uses fixed-size chunk queues bounded by QUIC flow control.
 * - Per-connection state has no shared mutable globals beyond one-time `ngtcp2_crypto_ossl_init`.
 */

#ifdef __linux__
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#endif
#ifdef __APPLE__
/* For IPV6_DONTFRAG. */
#define __APPLE_USE_RFC_3542
#endif

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include <ngtcp2/ngtcp2.h>
#include <ngtcp2/ngtcp2_crypto.h>
#include <ngtcp2/ngtcp2_crypto_ossl.h>

#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

/* -------------------------------------------------------------------------- */
/* Flat C-ABI status/error codes shared with `pkg/quic/ffi.blood`             */
/* -------------------------------------------------------------------------- */

#define BQ_OK                     0
#define BQ_ERR_INVALID_ARG       -1
#define BQ_ERR_NOMEM             -2
#define BQ_ERR_TLS               -3
#define BQ_ERR_PROTO             -4
#define BQ_ERR_INVALID_STATE     -5
#define BQ_ERR_STREAM_NOT_FOUND  -6
#define BQ_ERR_STREAM_LIMIT      -7
#define BQ_ERR_STREAM_STATE      -8
#define BQ_ERR_FLOW_CONTROL      -9
#define BQ_ERR_WOULD_BLOCK       -10
#define BQ_ERR_CLOSING           -11
#define BQ_ERR_DRAINING          -12
#define BQ_ERR_IDLE_CLOSE        -13
#define BQ_ERR_HANDSHAKE_TIMEOUT -14
#define BQ_ERR_BUF_TOO_SMALL     -15
#define BQ_ERR_VERSION_NEG       -16
#define BQ_ERR_DROP_CONN         -17
#define BQ_ERR_INTERNAL          -18
#define BQ_ERR_DISCARD           -19

/* Event tags matching `pkg/quic/ffi.blood` */
#define BQ_EV_HANDSHAKE_COMPLETED 1u
#define BQ_EV_STREAM_OPENED       2u
#define BQ_EV_STREAM_READABLE     3u
#define BQ_EV_STREAM_WRITABLE     4u
#define BQ_EV_STREAM_RESET        5u
#define BQ_EV_STREAM_STOP_SENDING 6u
#define BQ_EV_STREAM_CLOSED       7u
#define BQ_EV_DATAGRAM_RECEIVED   8u
#define BQ_EV_CONNECTION_CLOSED   9u
#define BQ_EV_NEW_SCID            10u
#define BQ_EV_RETIRE_SCID         11u

#define BQ_SCID_LEN               16u
/* How long a client has to come back with the token of a Retry. */
#define BQ_RETRY_TIMEOUT          (10u * NGTCP2_SECONDS)
#define BQ_CHUNK_SMALL            4096u
#define BQ_CHUNK_MED              16384u
#define BQ_CHUNK_LARGE            65536u
#define BQ_MAX_FREE_SMALL         4u
#define BQ_MAX_FREE_MED           4u
#define BQ_MAX_FREE_LARGE         8u
#define BQ_MAX_CLOSED_TOMBSTONES  64u
#define BQ_MAX_EVENTS             65536u
#define BQ_MAX_TX_BUF_PER_STREAM  (8u * 1024u * 1024u)
#define BQ_MAX_DGRAM_QUEUE        256u

/* -------------------------------------------------------------------------- */
/* Flat C-ABI data structs                                                    */
/* -------------------------------------------------------------------------- */

typedef struct {
    uint8_t ip[16];
    uint32_t scope_id;
    uint16_t port;
    uint8_t family; /* 4 = IPv4, 6 = IPv6 */
    uint8_t pad;
} bq_addr;

typedef struct {
    uint64_t max_idle_timeout_ns;
    uint64_t initial_max_data;
    uint64_t initial_max_stream_data_bidi_local;
    uint64_t initial_max_stream_data_bidi_remote;
    uint64_t initial_max_stream_data_uni;
    uint64_t initial_max_streams_bidi;
    uint64_t initial_max_streams_uni;
    uint64_t max_udp_payload_size;
    uint64_t max_datagram_frame_size;
    uint64_t keep_alive_ns;
    uint64_t handshake_timeout_ns;
    uint64_t max_stream_window;
    uint32_t cc_algo; /* 0 = Reno, 1 = Cubic, 2 = BBR */
    uint32_t grease_quic_bit;
    uint32_t allow_migration;
    uint32_t address_discovery; /* A server tells clients their address, a client asks for it. */
} bq_transport_cfg;

typedef struct {
    uint32_t handshake_completed;
    uint32_t closing;
    uint32_t draining;
    uint32_t closed;
    uint32_t close_is_app;
    uint32_t has_close_err;
    uint64_t close_code;
    uint64_t close_frame_type;
    uint64_t streams_bidi_left;
    uint64_t streams_uni_left;
    uint64_t max_data_left;
    uint64_t max_datagram_size;
} bq_conn_status;

typedef struct {
    uint64_t latest_rtt_ns;
    uint64_t min_rtt_ns;
    uint64_t smoothed_rtt_ns;
    uint64_t rttvar_ns;
    uint64_t cwnd;
    uint64_t bytes_in_flight;
    uint64_t pkt_sent;
    uint64_t bytes_sent;
    uint64_t pkt_recv;
    uint64_t bytes_recv;
    uint64_t pkt_lost;
    uint64_t bytes_lost;
} bq_conn_stats;

typedef struct {
    uint64_t max_idle_timeout_ns;
    uint64_t initial_max_data;
    uint64_t initial_max_stream_data_bidi_local;
    uint64_t initial_max_stream_data_bidi_remote;
    uint64_t initial_max_stream_data_uni;
    uint64_t initial_max_streams_bidi;
    uint64_t initial_max_streams_uni;
    uint64_t max_udp_payload_size;
    uint64_t max_datagram_frame_size;
    uint64_t active_connection_id_limit;
} bq_remote_params;

typedef struct {
    uint64_t readable_bytes;
    uint64_t tx_queued_bytes;
    uint64_t tx_writable_bytes;
    uint64_t peer_reset_code;
    uint64_t peer_stop_sending_code;
    uint32_t rx_fin;
    uint32_t tx_fin_queued;
    uint32_t tx_fin_sent;
    uint32_t peer_reset;
    uint32_t peer_stop_sending;
    uint32_t closed;
} bq_stream_state;

typedef struct {
    uint32_t kind;
    uint32_t extra;
    int64_t stream_id;
    uint64_t code;
} bq_event;

/* -------------------------------------------------------------------------- */
/* One-time OpenSSL / ngtcp2_crypto_ossl initialization                       */
/* -------------------------------------------------------------------------- */

static pthread_once_t g_bq_init_once = PTHREAD_ONCE_INIT;
static int g_bq_init_ok = 0;

static void bq_do_init(void) {
    if (ngtcp2_crypto_ossl_init() == 0) {
        g_bq_init_ok = 1;
    }
}

static int bq_ensure_init(void) {
    pthread_once(&g_bq_init_once, bq_do_init);
    return g_bq_init_ok ? 0 : -1;
}

static void bq_set_err(uint8_t *err_buf, size_t err_cap, size_t *err_len, const char *msg) {
    if (!err_len) return;
    if (!err_buf || err_cap == 0 || !msg) {
        *err_len = 0;
        return;
    }
    size_t n = strlen(msg);
    if (n > err_cap) n = err_cap;
    memcpy(err_buf, msg, n);
    *err_len = n;
}

static void bq_set_ossl_err(uint8_t *err_buf, size_t err_cap, size_t *err_len, const char *fallback) {
    unsigned long e = ERR_get_error();
    if (e != 0) {
        char buf[256];
        ERR_error_string_n(e, buf, sizeof(buf));
        bq_set_err(err_buf, err_cap, err_len, buf);
        while (ERR_get_error() != 0) {}
    } else {
        bq_set_err(err_buf, err_cap, err_len, fallback);
    }
}

static int bq_addr_to_sockaddr(const bq_addr *a, struct sockaddr_storage *ss, socklen_t *out_len) {
    memset(ss, 0, sizeof(*ss));
    if (a->family == 4) {
        struct sockaddr_in *s4 = (struct sockaddr_in *)ss;
        s4->sin_family = AF_INET;
        s4->sin_port = htons(a->port);
        memcpy(&s4->sin_addr, a->ip, 4);
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
        s4->sin_len = (uint8_t)sizeof(struct sockaddr_in);
#endif
        *out_len = (socklen_t)sizeof(struct sockaddr_in);
        return 0;
    } else if (a->family == 6) {
        struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)ss;
        s6->sin6_family = AF_INET6;
        s6->sin6_port = htons(a->port);
        s6->sin6_scope_id = a->scope_id;
        memcpy(&s6->sin6_addr, a->ip, 16);
#if defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
        s6->sin6_len = (uint8_t)sizeof(struct sockaddr_in6);
#endif
        *out_len = (socklen_t)sizeof(struct sockaddr_in6);
        return 0;
    }
    return -1;
}

static void bq_sockaddr_to_addr(const struct sockaddr *sa, socklen_t salen, bq_addr *out) {
    memset(out, 0, sizeof(*out));
    if (!sa || salen < (socklen_t)sizeof(struct sockaddr)) return;
    if (sa->sa_family == AF_INET && salen >= (socklen_t)sizeof(struct sockaddr_in)) {
        struct sockaddr_in s4;
        memcpy(&s4, sa, sizeof(s4));
        out->family = 4;
        out->port = ntohs(s4.sin_port);
        memcpy(out->ip, &s4.sin_addr, 4);
    } else if (sa->sa_family == AF_INET6 && salen >= (socklen_t)sizeof(struct sockaddr_in6)) {
        struct sockaddr_in6 s6;
        memcpy(&s6, sa, sizeof(s6));
        out->family = 6;
        out->port = ntohs(s6.sin6_port);
        out->scope_id = s6.sin6_scope_id;
        memcpy(out->ip, &s6.sin6_addr, 16);
    }
}

static void bq_copy_path_remote(const ngtcp2_path *path, bq_addr *out) {
    if (!out) return;
    if (path && path->remote.addr) {
        bq_sockaddr_to_addr(path->remote.addr, path->remote.addrlen, out);
    } else {
        memset(out, 0, sizeof(*out));
    }
}

static int32_t bq_map_ngtcp2_err(int rv) {
    if (rv >= 0) return BQ_OK;
    switch (rv) {
    case NGTCP2_ERR_INVALID_ARGUMENT: return BQ_ERR_INVALID_ARG;
    case NGTCP2_ERR_NOMEM: return BQ_ERR_NOMEM;
    case NGTCP2_ERR_CRYPTO: return BQ_ERR_TLS;
    case NGTCP2_ERR_INVALID_STATE: return BQ_ERR_INVALID_STATE;
    case NGTCP2_ERR_STREAM_NOT_FOUND: return BQ_ERR_STREAM_NOT_FOUND;
    case NGTCP2_ERR_STREAM_ID_BLOCKED:
    case NGTCP2_ERR_STREAM_LIMIT: return BQ_ERR_STREAM_LIMIT;
    case NGTCP2_ERR_STREAM_STATE:
    case NGTCP2_ERR_STREAM_SHUT_WR: return BQ_ERR_STREAM_STATE;
    case NGTCP2_ERR_STREAM_DATA_BLOCKED:
    case NGTCP2_ERR_FLOW_CONTROL: return BQ_ERR_FLOW_CONTROL;
    case NGTCP2_ERR_CLOSING: return BQ_ERR_CLOSING;
    case NGTCP2_ERR_DRAINING: return BQ_ERR_DRAINING;
    case NGTCP2_ERR_IDLE_CLOSE: return BQ_ERR_IDLE_CLOSE;
    case NGTCP2_ERR_HANDSHAKE_TIMEOUT: return BQ_ERR_HANDSHAKE_TIMEOUT;
    case NGTCP2_ERR_NOBUF: return BQ_ERR_BUF_TOO_SMALL;
    case NGTCP2_ERR_RECV_VERSION_NEGOTIATION:
    case NGTCP2_ERR_VERSION_NEGOTIATION:
    case NGTCP2_ERR_VERSION_NEGOTIATION_FAILURE: return BQ_ERR_VERSION_NEG;
    case NGTCP2_ERR_DROP_CONN: return BQ_ERR_DROP_CONN;
    case NGTCP2_ERR_DISCARD_PKT: return BQ_ERR_DISCARD;
    default: return BQ_ERR_PROTO;
    }
}

/* -------------------------------------------------------------------------- */
/* Reusable TLS context                                                       */
/* -------------------------------------------------------------------------- */

typedef struct {
    SSL_CTX *ssl_ctx;
    uint8_t *alpn_wire;
    size_t alpn_wire_len;
    _Atomic uint64_t refs;
    uint32_t is_server;
    uint32_t verify_peer;
    uint32_t has_expected_peer;
    uint8_t expected_peer[32];
    uint8_t ca_sha256[32];
} bq_tls_ctx;

static bq_tls_ctx *bq_tls_retain(bq_tls_ctx *ctx) {
    if (!ctx) return NULL;
    uint64_t cur = atomic_load_explicit(&ctx->refs, memory_order_relaxed);
    for (;;) {
        if (cur == 0 || cur == UINT64_MAX) abort();
        if (atomic_compare_exchange_weak_explicit(
                &ctx->refs, &cur, cur + 1, memory_order_relaxed, memory_order_relaxed)) {
            return ctx;
        }
    }
}

static void bq_tls_release(bq_tls_ctx *ctx) {
    if (!ctx) return;
    uint64_t prev = atomic_fetch_sub_explicit(&ctx->refs, 1, memory_order_acq_rel);
    if (prev == 0) abort();
    if (prev == 1) {
        if (ctx->ssl_ctx) SSL_CTX_free(ctx->ssl_ctx);
        free(ctx->alpn_wire);
        free(ctx);
    }
}

static int bq_alpn_select_cb(
    SSL *ssl,
    const unsigned char **out,
    unsigned char *outlen,
    const unsigned char *in,
    unsigned int inlen,
    void *arg
) {
    (void)ssl;
    bq_tls_ctx *ctx = (bq_tls_ctx *)arg;
    if (!ctx || !ctx->alpn_wire || ctx->alpn_wire_len == 0) {
        return SSL_TLSEXT_ERR_ALERT_FATAL;
    }
    unsigned char *selected = NULL;
    unsigned char selected_len = 0;
    int rv = SSL_select_next_proto(
        &selected,
        &selected_len,
        ctx->alpn_wire,
        (unsigned int)ctx->alpn_wire_len,
        in,
        inlen
    );
    if (rv != OPENSSL_NPN_NEGOTIATED) {
        return SSL_TLSEXT_ERR_ALERT_FATAL;
    }
    *out = selected;
    *outlen = selected_len;
    return SSL_TLSEXT_ERR_OK;
}

void *blood_quic_tls_client_new(
    const uint8_t *alpn_wire,
    size_t alpn_len,
    const uint8_t *ca_pem,
    size_t ca_pem_len,
    const uint8_t *ca_file,
    size_t ca_file_len,
    uint32_t verify_peer,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (err_len) *err_len = 0;
    if (bq_ensure_init() != 0) {
        bq_set_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_init failed");
        return NULL;
    }
    if (!alpn_wire || alpn_len == 0 || alpn_len > 65535u) {
        bq_set_err(err_buf, err_cap, err_len, "invalid ALPN list");
        return NULL;
    }

    bq_tls_ctx *ctx = (bq_tls_ctx *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        bq_set_err(err_buf, err_cap, err_len, "out of memory");
        return NULL;
    }
    atomic_init(&ctx->refs, 1);
    ctx->is_server = 0;
    ctx->verify_peer = verify_peer ? 1u : 0u;

    ctx->ssl_ctx = SSL_CTX_new(TLS_client_method());
    if (!ctx->ssl_ctx) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_CTX_new failed");
        free(ctx);
        return NULL;
    }
    SSL_CTX_set_mode(ctx->ssl_ctx, SSL_MODE_RELEASE_BUFFERS);
    SSL_CTX_set_session_cache_mode(ctx->ssl_ctx, SSL_SESS_CACHE_OFF);
    if (SSL_CTX_set_min_proto_version(ctx->ssl_ctx, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(ctx->ssl_ctx, TLS1_3_VERSION) != 1) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "failed to pin TLS 1.3");
        SSL_CTX_free(ctx->ssl_ctx);
        free(ctx);
        return NULL;
    }

    if (SSL_CTX_set_alpn_protos(ctx->ssl_ctx, alpn_wire, (unsigned int)alpn_len) != 0) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_CTX_set_alpn_protos failed");
        SSL_CTX_free(ctx->ssl_ctx);
        free(ctx);
        return NULL;
    }

    if (verify_peer) {
        SSL_CTX_set_verify(ctx->ssl_ctx, SSL_VERIFY_PEER, NULL);
        if (ca_pem && ca_pem_len > 0) {
            if (ca_pem_len > (size_t)INT_MAX) {
                bq_set_err(err_buf, err_cap, err_len, "CA PEM too large");
                SSL_CTX_free(ctx->ssl_ctx);
                free(ctx);
                return NULL;
            }
            BIO *bio = BIO_new_mem_buf(ca_pem, (int)ca_pem_len);
            if (!bio) {
                bq_set_ossl_err(err_buf, err_cap, err_len, "BIO_new_mem_buf failed");
                SSL_CTX_free(ctx->ssl_ctx);
                free(ctx);
                return NULL;
            }
            X509_STORE *store = SSL_CTX_get_cert_store(ctx->ssl_ctx);
            int loaded = 0, broken = 0;
            ERR_clear_error();
            while (!broken) {
                X509 *cert = PEM_read_bio_X509(bio, NULL, NULL, NULL);
                if (!cert) {
                    /* No further one begins: the end of the list. Anything else is one that cannot be read. */
                    broken = ERR_GET_REASON(ERR_peek_last_error()) != PEM_R_NO_START_LINE;
                    break;
                }
                broken = X509_STORE_add_cert(store, cert) != 1;
                loaded++;
                X509_free(cert);
            }
            BIO_free(bio);
            ERR_clear_error();
            if (loaded == 0 || broken) {
                bq_set_err(err_buf, err_cap, err_len, loaded == 0 ? "no valid certificates in CA PEM" : "a broken certificate in CA PEM");
                SSL_CTX_free(ctx->ssl_ctx);
                free(ctx);
                return NULL;
            }
        } else if (ca_file && ca_file_len > 0) {
            if (ca_file_len >= 4096u || memchr(ca_file, 0, ca_file_len) != NULL) {
                bq_set_err(err_buf, err_cap, err_len, "invalid CA file path");
                SSL_CTX_free(ctx->ssl_ctx);
                free(ctx);
                return NULL;
            }
            char path_buf[4096];
            memcpy(path_buf, ca_file, ca_file_len);
            path_buf[ca_file_len] = '\0';
            if (SSL_CTX_load_verify_locations(ctx->ssl_ctx, path_buf, NULL) != 1) {
                bq_set_ossl_err(err_buf, err_cap, err_len, "failed to load CA file");
                SSL_CTX_free(ctx->ssl_ctx);
                free(ctx);
                return NULL;
            }
        } else {
            if (SSL_CTX_set_default_verify_paths(ctx->ssl_ctx) != 1) {
                bq_set_ossl_err(err_buf, err_cap, err_len, "failed to load default CA paths");
                SSL_CTX_free(ctx->ssl_ctx);
                free(ctx);
                return NULL;
            }
#ifdef __linux__
            /* The folder of hashes above is Debian's way. Others have one file, in one of these places. */
            if (!getenv(X509_get_default_cert_file_env()) && !getenv(X509_get_default_cert_dir_env())) {
                static const char *const bundles[] = {
                    "/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/ca-bundle.pem",
                    "/etc/pki/tls/cacert.pem", "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",
                };
                for (size_t i = 0; i < sizeof(bundles) / sizeof(bundles[0]); i++) {
                    if (SSL_CTX_load_verify_locations(ctx->ssl_ctx, bundles[i], NULL) == 1) break;
                }
                ERR_clear_error();
            }
#endif
        }
    } else {
        SSL_CTX_set_verify(ctx->ssl_ctx, SSL_VERIFY_NONE, NULL);
    }

    ctx->alpn_wire = (uint8_t *)malloc(alpn_len);
    if (!ctx->alpn_wire) {
        bq_set_err(err_buf, err_cap, err_len, "out of memory");
        SSL_CTX_free(ctx->ssl_ctx);
        free(ctx);
        return NULL;
    }
    memcpy(ctx->alpn_wire, alpn_wire, alpn_len);
    ctx->alpn_wire_len = alpn_len;
    return ctx;
}

void *blood_quic_tls_server_new(
    const uint8_t *cert_pem,
    size_t cert_len,
    const uint8_t *key_pem,
    size_t key_len,
    const uint8_t *alpn_wire,
    size_t alpn_len,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (err_len) *err_len = 0;
    if (bq_ensure_init() != 0) {
        bq_set_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_init failed");
        return NULL;
    }
    if (!cert_pem || cert_len == 0 || cert_len > (size_t)INT_MAX ||
        !key_pem || key_len == 0 || key_len > (size_t)INT_MAX ||
        !alpn_wire || alpn_len == 0 || alpn_len > 65535u) {
        bq_set_err(err_buf, err_cap, err_len, "invalid server TLS config");
        return NULL;
    }

    bq_tls_ctx *ctx = (bq_tls_ctx *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        bq_set_err(err_buf, err_cap, err_len, "out of memory");
        return NULL;
    }
    atomic_init(&ctx->refs, 1);
    ctx->is_server = 1;
    ctx->alpn_wire = (uint8_t *)malloc(alpn_len);
    if (!ctx->alpn_wire) {
        free(ctx);
        bq_set_err(err_buf, err_cap, err_len, "out of memory");
        return NULL;
    }
    memcpy(ctx->alpn_wire, alpn_wire, alpn_len);
    ctx->alpn_wire_len = alpn_len;

    ctx->ssl_ctx = SSL_CTX_new(TLS_server_method());
    if (!ctx->ssl_ctx) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_CTX_new failed");
        bq_tls_release(ctx);
        return NULL;
    }
    if (SSL_CTX_set_min_proto_version(ctx->ssl_ctx, TLS1_3_VERSION) != 1 ||
        SSL_CTX_set_max_proto_version(ctx->ssl_ctx, TLS1_3_VERSION) != 1) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "failed to pin TLS 1.3");
        goto fail;
    }

    /* Load certificate chain from PEM buffer */
    {
        BIO *cbio = BIO_new_mem_buf(cert_pem, (int)cert_len);
        if (!cbio) {
            bq_set_ossl_err(err_buf, err_cap, err_len, "BIO_new_mem_buf failed");
            goto fail;
        }
        X509 *leaf = PEM_read_bio_X509(cbio, NULL, NULL, NULL);
        if (!leaf) {
            BIO_free(cbio);
            bq_set_ossl_err(err_buf, err_cap, err_len, "invalid server certificate PEM");
            goto fail;
        }
        if (SSL_CTX_use_certificate(ctx->ssl_ctx, leaf) != 1) {
            X509_free(leaf);
            BIO_free(cbio);
            bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_CTX_use_certificate failed");
            goto fail;
        }
        X509_free(leaf);
        for (;;) {
            X509 *chain = PEM_read_bio_X509(cbio, NULL, NULL, NULL);
            if (!chain) break;
            if (SSL_CTX_add_extra_chain_cert(ctx->ssl_ctx, chain) != 1) {
                X509_free(chain);
                BIO_free(cbio);
                bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_CTX_add_extra_chain_cert failed");
                goto fail;
            }
        }
        BIO_free(cbio);
        ERR_clear_error();
    }

    /* Load private key from PEM buffer */
    {
        BIO *kbio = BIO_new_mem_buf(key_pem, (int)key_len);
        if (!kbio) {
            bq_set_ossl_err(err_buf, err_cap, err_len, "BIO_new_mem_buf failed");
            goto fail;
        }
        EVP_PKEY *pkey = PEM_read_bio_PrivateKey(kbio, NULL, NULL, NULL);
        BIO_free(kbio);
        if (!pkey) {
            bq_set_ossl_err(err_buf, err_cap, err_len, "invalid private key PEM");
            goto fail;
        }
        int ok = SSL_CTX_use_PrivateKey(ctx->ssl_ctx, pkey);
        EVP_PKEY_free(pkey);
        if (ok != 1 || SSL_CTX_check_private_key(ctx->ssl_ctx) != 1) {
            bq_set_ossl_err(err_buf, err_cap, err_len, "private key mismatch");
            goto fail;
        }
    }

    SSL_CTX_set_mode(ctx->ssl_ctx, SSL_MODE_RELEASE_BUFFERS);
    SSL_CTX_set_session_cache_mode(ctx->ssl_ctx, SSL_SESS_CACHE_OFF);
    SSL_CTX_set_num_tickets(ctx->ssl_ctx, 0);
    SSL_CTX_set_alpn_select_cb(ctx->ssl_ctx, bq_alpn_select_cb, ctx);
    return ctx;

fail:
    bq_tls_release(ctx);
    return NULL;
}

/*
 * RFC 7250 raw public keys on both sides, Ed25519 only, always mutually authenticated. OpenSSL
 * checks the CertificateVerify signature; this callback decides whether the key itself is wanted.
 * A client context names the one key it dials (expected_peer); a server context takes any
 * authenticated key, which its caller reads back with blood_quic_conn_peer_key.
 */
static int bq_raw_key_verify_cb(X509_STORE_CTX *store, void *arg) {
    bq_tls_ctx *ctx = (bq_tls_ctx *)arg;
    EVP_PKEY *peer = X509_STORE_CTX_get0_rpk(store);
    uint8_t key[32];
    size_t key_len = sizeof(key);
    if (!peer || EVP_PKEY_get_id(peer) != EVP_PKEY_ED25519 ||
        EVP_PKEY_get_raw_public_key(peer, key, &key_len) != 1 || key_len != sizeof(key) ||
        (ctx->has_expected_peer && CRYPTO_memcmp(key, ctx->expected_peer, sizeof(key)) != 0)) {
        X509_STORE_CTX_set_error(store, X509_V_ERR_RPK_UNTRUSTED);
        return 0;
    }
    X509_STORE_CTX_set_error(store, X509_V_OK);
    return 1;
}

void *blood_quic_tls_raw_key_new(
    uint32_t is_server,
    const uint8_t *seed,
    size_t seed_len,
    const uint8_t *expected_peer,
    size_t expected_len,
    const uint8_t *alpn_wire,
    size_t alpn_len,
    const uint8_t *groups,
    size_t groups_len,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    static const unsigned char rpk_only[] = { TLSEXT_cert_type_rpk };
    if (err_len) *err_len = 0;
    if (bq_ensure_init() != 0) {
        bq_set_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_init failed");
        return NULL;
    }
    char group_list[256];
    if (!seed || seed_len != 32 || (expected_len != 0 && expected_len != 32) ||
        (!is_server && expected_len != 32) || !alpn_wire || alpn_len == 0 || alpn_len > 65535u ||
        groups_len >= sizeof(group_list) || (groups_len > 0 && memchr(groups, 0, groups_len) != NULL)) {
        bq_set_err(err_buf, err_cap, err_len, "invalid raw-key TLS config");
        return NULL;
    }
    bq_tls_ctx *ctx = (bq_tls_ctx *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        bq_set_err(err_buf, err_cap, err_len, "out of memory");
        return NULL;
    }
    atomic_init(&ctx->refs, 1);
    ctx->is_server = is_server ? 1u : 0u;
    if (expected_len == 32) {
        memcpy(ctx->expected_peer, expected_peer, 32);
        ctx->has_expected_peer = 1;
    }
    EVP_PKEY *key = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed, seed_len);
    ctx->ssl_ctx = SSL_CTX_new(is_server ? TLS_server_method() : TLS_client_method());
    int ok = key && ctx->ssl_ctx &&
        SSL_CTX_set_min_proto_version(ctx->ssl_ctx, TLS1_3_VERSION) == 1 &&
        SSL_CTX_set_max_proto_version(ctx->ssl_ctx, TLS1_3_VERSION) == 1 &&
        SSL_CTX_use_PrivateKey(ctx->ssl_ctx, key) == 1 &&
        SSL_CTX_set1_sigalgs_list(ctx->ssl_ctx, "ed25519") == 1 &&
        SSL_CTX_set1_client_cert_type(ctx->ssl_ctx, rpk_only, sizeof(rpk_only)) == 1 &&
        SSL_CTX_set1_server_cert_type(ctx->ssl_ctx, rpk_only, sizeof(rpk_only)) == 1;
    EVP_PKEY_free(key);
    if (ok && groups_len > 0) {
        memcpy(group_list, groups, groups_len);
        group_list[groups_len] = '\0';
        ok = SSL_CTX_set1_groups_list(ctx->ssl_ctx, group_list) == 1;
    }
    /* The client compares the server's choice with it. */
    if (ok) {
        ctx->alpn_wire = (uint8_t *)malloc(alpn_len);
        ok = ctx->alpn_wire != NULL;
    }
    if (ok) {
        memcpy(ctx->alpn_wire, alpn_wire, alpn_len);
        ctx->alpn_wire_len = alpn_len;
    }
    if (ok && is_server) {
        SSL_CTX_set_alpn_select_cb(ctx->ssl_ctx, bq_alpn_select_cb, ctx);
        SSL_CTX_set_num_tickets(ctx->ssl_ctx, 0);
    } else if (ok) {
        ok = SSL_CTX_set_alpn_protos(ctx->ssl_ctx, alpn_wire, (unsigned int)alpn_len) == 0;
    }
    if (!ok) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "raw-key TLS setup failed");
        bq_tls_release(ctx);
        return NULL;
    }
    SSL_CTX_set_mode(ctx->ssl_ctx, SSL_MODE_RELEASE_BUFFERS);
    SSL_CTX_set_session_cache_mode(ctx->ssl_ctx, SSL_SESS_CACHE_OFF);
    SSL_CTX_set_verify(ctx->ssl_ctx, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, NULL);
    SSL_CTX_set_cert_verify_callback(ctx->ssl_ctx, bq_raw_key_verify_cb, ctx);
    return ctx;
}

void blood_quic_tls_free(void *tls_ctx) {
    bq_tls_release((bq_tls_ctx *)tls_ctx);
}

/* Names the server: SNI for a host name, and what its certificate has to be for. */
/* Blood supplies normalized DNS text or 4/16 network-order IP bytes. */
static int bq_set_server_name(SSL *ssl, const uint8_t *name, size_t len, uint32_t is_ip, uint32_t verify,
                              uint8_t *err_buf, size_t err_cap, size_t *err_len) {
    char host[512];
    if (is_ip ? (len != 4u && len != 16u) : (len >= sizeof(host) || memchr(name, 0, len) != NULL)) {
        bq_set_err(err_buf, err_cap, err_len, "invalid server_name");
        return -1;
    }
    if (!is_ip) {
        memcpy(host, name, len);
        host[len] = '\0';
        if (SSL_set_tlsext_host_name(ssl, host) != 1) {
            bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_set_tlsext_host_name failed");
            return -1;
        }
    }
    if (verify) {
        X509_VERIFY_PARAM *param = SSL_get0_param(ssl);
        X509_VERIFY_PARAM_set_hostflags(param, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
        if ((is_ip ? X509_VERIFY_PARAM_set1_ip(param, name, len) : X509_VERIFY_PARAM_set1_host(param, host, len)) != 1) {
            bq_set_ossl_err(err_buf, err_cap, err_len, "failed to configure peer host verification");
            return -1;
        }
    }
    return 0;
}

/* -------------------------------------------------------------------------- */
/* TLS 1.3 over a byte stream that the caller moves                           */
/* -------------------------------------------------------------------------- */

/* The last certificate the server sent has to be the pinned CA, and is then the only root. The chain,
 * the dates and the name are checked as always. */
static int bq_pinned_ca_verify_cb(X509_STORE_CTX *store, void *arg) {
    const bq_tls_ctx *ctx = (const bq_tls_ctx *)arg;
    STACK_OF(X509) *sent = X509_STORE_CTX_get0_untrusted(store);
    int count = sent ? sk_X509_num(sent) : 0;
    X509 *ca = count > 1 ? sk_X509_value(sent, count - 1) : NULL;
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    X509_STORE_CTX_set_error(store, X509_V_ERR_CERT_UNTRUSTED);
    if (!ca || X509_digest(ca, EVP_sha256(), digest, &digest_len) != 1 || digest_len != 32 ||
        CRYPTO_memcmp(digest, ctx->ca_sha256, 32) != 0) {
        return 0;
    }
    STACK_OF(X509) *roots = sk_X509_new_null();
    if (!roots || sk_X509_push(roots, ca) <= 0) {
        sk_X509_free(roots);
        X509_STORE_CTX_set_error(store, X509_V_ERR_OUT_OF_MEM);
        return 0;
    }
    X509_STORE_CTX_set_error(store, X509_V_OK);
    X509_STORE_CTX_set0_trusted_stack(store, roots);
    /* The pinned CA need not have signed itself. */
    X509_STORE_CTX_set_flags(store, X509_V_FLAG_PARTIAL_CHAIN);
    int ok = X509_verify_cert(store);
    X509_STORE_CTX_set0_trusted_stack(store, NULL);
    sk_X509_free(roots);
    return ok == 1;
}

/* Before the context's first use. */
int32_t blood_quic_tls_pin_ca(void *tls_ctx, const uint8_t *sha256, size_t len) {
    bq_tls_ctx *ctx = (bq_tls_ctx *)tls_ctx;
    if (!ctx || ctx->is_server || !ctx->verify_peer || !sha256 || len != 32) return BQ_ERR_INVALID_ARG;
    memcpy(ctx->ca_sha256, sha256, 32);
    SSL_CTX_set_cert_verify_callback(ctx->ssl_ctx, bq_pinned_ca_verify_cb, ctx);
    return BQ_OK;
}

/* TLS records go from the caller's bytes and into the caller's room, both lent for one call. */
typedef struct {
    SSL *ssl; /* owns its BIO, whose data is this */
    const uint8_t *in;
    size_t in_len;
    uint8_t *out;
    size_t out_len;
    size_t out_cap;
    BIO *held; /* sealed bytes there was no room for; NULL when there are none */
    int updates; /* KeyUpdates of the peer, and what it said since they were last forgotten */
    size_t heard;
    bq_tls_ctx *tls_ctx;
} bq_pipe;

/* So many KeyUpdates for each so many bytes. One costs us two new keys, and an answer that waits in `held` for
 * as long as the peer reads nothing. An honest peer sends one in millions of records. */
#define BQ_MOST_UPDATES 4
#define BQ_UPDATES_PER 1048576

static void bq_pipe_saw(int writes, int version, int type, const void *data, size_t len, SSL *ssl, void *arg) {
    (void)version; (void)ssl;
    bq_pipe *p = (bq_pipe *)arg;
    if (writes || type != SSL3_RT_HANDSHAKE || len == 0 || *(const uint8_t *)data != SSL3_MT_KEY_UPDATE) return;
    p->updates++;
}

static BIO_METHOD *bq_pipe_method;
static pthread_once_t bq_pipe_once = PTHREAD_ONCE_INIT;

static int bq_pipe_bio_read(BIO *b, char *to, int len) {
    bq_pipe *p = (bq_pipe *)BIO_get_data(b);
    BIO_clear_retry_flags(b);
    if (len <= 0) return 0;
    if (p->updates > BQ_MOST_UPDATES) return -1; /* for good */
    if (p->in_len == 0) {
        BIO_set_retry_read(b);
        return -1;
    }
    size_t n = p->in_len < (size_t)len ? p->in_len : (size_t)len;
    memcpy(to, p->in, n);
    p->in += n;
    p->in_len -= n;
    return (int)n;
}

static int bq_pipe_bio_write(BIO *b, const char *from, int len) {
    bq_pipe *p = (bq_pipe *)BIO_get_data(b);
    BIO_clear_retry_flags(b);
    if (len <= 0) return 0;
    if (!p->held && p->out_cap - p->out_len >= (size_t)len) {
        memcpy(p->out + p->out_len, from, (size_t)len);
        p->out_len += (size_t)len;
        return len;
    }
    if (!p->held && !(p->held = BIO_new(BIO_s_mem()))) return -1;
    return BIO_write(p->held, from, len);
}

static long bq_pipe_bio_ctrl(BIO *b, int cmd, long num, void *ptr) {
    (void)b; (void)num; (void)ptr;
    return cmd == BIO_CTRL_FLUSH;
}

static void bq_pipe_make_method(void) {
    BIO_METHOD *m = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "pipe");
    if (!m) return;
    BIO_meth_set_read(m, bq_pipe_bio_read);
    BIO_meth_set_write(m, bq_pipe_bio_write);
    BIO_meth_set_ctrl(m, bq_pipe_bio_ctrl);
    bq_pipe_method = m;
}

void blood_quic_pipe_free(void *pipe) {
    bq_pipe *p = (bq_pipe *)pipe;
    if (!p) return;
    SSL_free(p->ssl);
    BIO_free(p->held);
    bq_tls_release(p->tls_ctx);
    free(p);
}

/* Either end, as the context says. A client has to name the server, unless its context does not verify. */
void *blood_quic_pipe_new(void *tls_ctx, const uint8_t *server_name, size_t server_name_len, uint32_t is_ip,
                          uint8_t *err_buf, size_t err_cap, size_t *err_len) {
    bq_tls_ctx *ctx = (bq_tls_ctx *)tls_ctx;
    if (err_len) *err_len = 0;
    if (!ctx || (!ctx->is_server && ctx->verify_peer && (!server_name || server_name_len == 0))) {
        bq_set_err(err_buf, err_cap, err_len, "server_name must not be empty");
        return NULL;
    }
    bq_pipe *p = (bq_pipe *)calloc(1, sizeof(*p));
    if (!p) {
        bq_set_err(err_buf, err_cap, err_len, "out of memory");
        return NULL;
    }
    p->tls_ctx = bq_tls_retain(ctx);
    ERR_clear_error();
    p->ssl = SSL_new(ctx->ssl_ctx);
    BIO *bio = pthread_once(&bq_pipe_once, bq_pipe_make_method) == 0 && bq_pipe_method ? BIO_new(bq_pipe_method) : NULL;
    if (!p->ssl || !bio) {
        BIO_free(bio);
        bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_new failed");
        blood_quic_pipe_free(p);
        return NULL;
    }
    BIO_set_data(bio, p);
    BIO_set_init(bio, 1);
    SSL_set_bio(p->ssl, bio, bio);
    SSL_set_msg_callback(p->ssl, bq_pipe_saw);
    SSL_set_msg_callback_arg(p->ssl, p);
    SSL_set_mode(p->ssl, SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
    if (ctx->is_server) {
        SSL_set_accept_state(p->ssl);
        return p;
    }
    if (server_name_len > 0 &&
        bq_set_server_name(p->ssl, server_name, server_name_len, is_ip, ctx->verify_peer, err_buf, err_cap, err_len) != 0) {
        blood_quic_pipe_free(p);
        return NULL;
    }
    SSL_set_connect_state(p->ssl);
    /* Queues the first flight. */
    if (SSL_do_handshake(p->ssl) != 1 && SSL_get_error(p->ssl, -1) != SSL_ERROR_WANT_READ) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "TLS handshake failed");
        blood_quic_pipe_free(p);
        return NULL;
    }
    return p;
}

/* Opens what came from the peer, and moves the handshake on. `used` of `data` is taken in; the rest is
 * for the next call. BQ_OK: `out` is full. BQ_ERR_WOULD_BLOCK: that was all. BQ_ERR_CLOSING: the peer ended it. */
int32_t blood_quic_pipe_open(void *pipe, const uint8_t *data, size_t len, size_t *used,
                             uint8_t *out, size_t cap, size_t *opened,
                             uint8_t *err_buf, size_t err_cap, size_t *err_len) {
    bq_pipe *p = (bq_pipe *)pipe;
    if (!p || (!data && len > 0) || !used || !out || cap == 0 || !opened) return BQ_ERR_INVALID_ARG;
    *opened = 0;
    p->in = data;
    p->in_len = len;
    ERR_clear_error();
    int rc = 1;
    while (*opened < cap) {
        size_t n = 0;
        rc = SSL_read_ex(p->ssl, out + *opened, cap - *opened, &n);
        if (rc != 1) break;
        *opened += n;
        p->heard += n;
        if (p->heard >= BQ_UPDATES_PER) {
            p->heard = 0;
            p->updates = 0;
        }
    }
    *used = len - p->in_len;
    p->in = NULL;
    p->in_len = 0;
    if (rc == 1) return BQ_OK;
    int why = SSL_get_error(p->ssl, rc);
    if (why == SSL_ERROR_WANT_READ) {
        /* 33 KiB a connection; refuses while part of a record waits in them. */
        if (SSL_is_init_finished(p->ssl)) (void)SSL_free_buffers(p->ssl);
        return BQ_ERR_WOULD_BLOCK;
    }
    if (why == SSL_ERROR_ZERO_RETURN) return BQ_ERR_CLOSING;
    long verdict = SSL_get_verify_result(p->ssl);
    int flood = p->updates > BQ_MOST_UPDATES;
    if (flood || verdict != X509_V_OK) {
        bq_set_err(err_buf, err_cap, err_len, flood ? "too many key updates" : X509_verify_cert_error_string(verdict));
        ERR_clear_error();
    } else {
        bq_set_ossl_err(err_buf, err_cap, err_len, "TLS failed");
    }
    return BQ_ERR_TLS;
}

/* Asks the peer for new keys, and takes new ones. `seal` has the record. */
int32_t blood_quic_pipe_rekey(void *pipe) {
    bq_pipe *p = (bq_pipe *)pipe;
    if (!p || !SSL_is_init_finished(p->ssl)) return BQ_ERR_INVALID_ARG;
    ERR_clear_error();
    return SSL_key_update(p->ssl, SSL_KEY_UPDATE_REQUESTED) == 1 && SSL_do_handshake(p->ssl) == 1 ? BQ_OK : BQ_ERR_TLS;
}

/* Puts into `out` what waits for the peer, then `data`, sealed. Takes none of `data` before the handshake
 * is over: nothing may be said to a server that proved nothing. BQ_ERR_WOULD_BLOCK: call again with more room. */
int32_t blood_quic_pipe_seal(void *pipe, const uint8_t *data, size_t len, size_t *taken,
                             uint8_t *out, size_t cap, size_t *sealed) {
    bq_pipe *p = (bq_pipe *)pipe;
    if (!p || (!data && len > 0) || !taken || !out || !sealed) return BQ_ERR_INVALID_ARG;
    *taken = 0;
    *sealed = 0;
    if (p->held) {
        int n = BIO_read(p->held, out, cap > (size_t)INT_MAX ? INT_MAX : (int)cap);
        if (n > 0) *sealed = (size_t)n;
        if (BIO_ctrl_pending(p->held) > 0) return BQ_ERR_WOULD_BLOCK;
        BIO_free(p->held);
        p->held = NULL;
    }
    if (len == 0 || !SSL_is_init_finished(p->ssl)) return BQ_OK;
    p->out = out;
    p->out_len = *sealed;
    p->out_cap = cap;
    ERR_clear_error();
    int rc = 1;
    while (rc == 1 && *taken < len && !p->held) {
        size_t n = 0;
        rc = SSL_write_ex(p->ssl, data + *taken, len - *taken, &n);
        *taken += n;
    }
    *sealed = p->out_len;
    p->out = NULL;
    p->out_len = p->out_cap = 0;
    if (rc != 1) return BQ_ERR_TLS;
    (void)SSL_free_buffers(p->ssl);
    return p->held ? BQ_ERR_WOULD_BLOCK : BQ_OK;
}

/* -------------------------------------------------------------------------- */
/* Fixed-address chunk pool, streams, datagrams, events                       */
/* -------------------------------------------------------------------------- */

typedef struct bq_chunk {
    struct bq_chunk *next;
    uint32_t cap;
    uint32_t len;
    uint32_t pos; /* tx: acked pos; rx: read pos */
    uint8_t data[];
} bq_chunk;

typedef struct bq_stream {
    int64_t id;
    struct bq_stream *hash_next;

    /* Intrusive doubly-linked list of streams with pending TX work (or closed tombstones) */
    struct bq_stream *w_prev;
    struct bq_stream *w_next;
    uint8_t in_writable;

    /* TX chunk queue (stable addresses for ngtcp2 retransmission!) */
    bq_chunk *tx_head;
    bq_chunk *tx_tail;
    bq_chunk *tx_send_chunk;
    uint32_t tx_send_pos;
    size_t tx_unacked;
    size_t tx_unsent;
    /* Since when bytes are under way and none was acknowledged; 0 when none are. */
    uint64_t tx_since;

    /* RX chunk queue */
    bq_chunk *rx_head;
    bq_chunk *rx_tail;
    size_t rx_bytes;

    /* State & flags */
    uint64_t peer_reset_code;
    uint64_t peer_stop_sending_code;
    uint8_t tx_fin_queued;
    uint8_t tx_fin_sent;
    uint8_t tx_blocked;
    uint8_t tx_closed;
    uint8_t tx_write_stalled;
    uint8_t rx_fin;
    uint8_t rx_fin_delivered;
    uint8_t rx_fin_notified;
    uint8_t rx_partial_read;
    uint8_t rx_discarded;
    uint8_t peer_reset;
    uint8_t peer_stop_sending;
    uint8_t closed;
    uint8_t in_tombstone;
    uint8_t readable_notified;
} bq_stream;

typedef struct bq_dgram_node {
    struct bq_dgram_node *next;
    size_t len;
    uint8_t data[];
} bq_dgram_node;

typedef struct {
    ngtcp2_conn *conn;
    ngtcp2_crypto_ossl_ctx *ossl_ctx;
    ngtcp2_crypto_conn_ref conn_ref;
    SSL *ssl;
    bq_tls_ctx *tls_ctx;
    uint32_t is_server;
    uint32_t handshake_completed;
    uint32_t closed_event_emitted;
    uint32_t rng_failed;
    uint32_t alpn_failed;
    uint64_t max_tx_udp_payload_size;
    uint64_t max_stream_tx_buf;
    /* What that starts with and how far it may grow. See bq_fit_tx_buf. */
    uint64_t least_stream_tx_buf;
    uint64_t most_stream_tx_buf;
    uint64_t next_dgram_id;

    int bbr;
    /* The longest packet for now, and when to try the next longer one. See bq_fit_len. */
    size_t most;
    uint64_t longer_at;
    /* The path that is for, since when, and when to look at the streams again. */
    bq_addr most_to;
    uint64_t most_since;
    uint64_t look_at;
    /* When the packet being read came. */
    uint64_t read_at;
    /* Address discovery: 1 when we do our half, 2 when the peer does the other one; what we say in the handshake, the next report's number or
     * one more than the last one's that came, and what that said. */
    uint32_t agreed;
    uint8_t tls_params[266];
    uint64_t report_next;
    bq_addr seen;

    /* Path storage */
    struct sockaddr_storage local_ss;
    socklen_t local_len;
    struct sockaddr_storage remote_ss;
    socklen_t remote_len;

    /* 3-tier chunk freelists (4 KiB / 16 KiB / 64 KiB) */
    bq_chunk *free_small;
    bq_chunk *free_med;
    bq_chunk *free_large;
    uint32_t free_small_count;
    uint32_t free_med_count;
    uint32_t free_large_count;

    /* Lazily allocated UDP RX batch slab (avoids 128 KiB stack probe) */
    uint8_t *rx_slab;
    size_t rx_slab_pkts;

    /* Open-chained stream hash map (power-of-2 buckets) */
    bq_stream **buckets;
    size_t bucket_cap;
    size_t stream_count;

    /* Intrusive round-robin writable & flow-control-blocked stream lists */
    bq_stream *writable_head;
    bq_stream *writable_tail;
    bq_stream *blocked_head;
    bq_stream *blocked_tail;

    /* Bounded FIFO list of closed reset/stop-sending tombstones (capped at BQ_MAX_CLOSED_TOMBSTONES) */
    bq_stream *tomb_head;
    bq_stream *tomb_tail;
    uint32_t tomb_count;

    /* Unreliable datagram queues */
    bq_dgram_node *dgram_tx_head;
    bq_dgram_node *dgram_tx_tail;
    uint32_t dgram_tx_count;
    bq_dgram_node *dgram_rx_head;
    bq_dgram_node *dgram_rx_tail;
    uint32_t dgram_rx_count;
    uint8_t dgram_rx_notified;

    /* Event FIFO ring */
    bq_event *events;
    size_t ev_cap;
    size_t ev_head;
    size_t ev_len;
} bq_conn;

static bq_chunk *bq_chunk_alloc(bq_conn *c, size_t hint_bytes) {
    bq_chunk **head = NULL;
    uint32_t *cnt = NULL;
    uint32_t cap = BQ_CHUNK_SMALL;
    if (hint_bytes > BQ_CHUNK_MED) {
        cap = BQ_CHUNK_LARGE;
        head = &c->free_large;
        cnt = &c->free_large_count;
    } else if (hint_bytes > BQ_CHUNK_SMALL) {
        cap = BQ_CHUNK_MED;
        head = &c->free_med;
        cnt = &c->free_med_count;
    } else {
        cap = BQ_CHUNK_SMALL;
        head = &c->free_small;
        cnt = &c->free_small_count;
    }
    if (*head) {
        bq_chunk *ch = *head;
        *head = ch->next;
        (*cnt)--;
        ch->next = NULL;
        ch->len = 0;
        ch->pos = 0;
        return ch;
    }
    bq_chunk *ch = (bq_chunk *)malloc(sizeof(*ch) + cap);
    if (!ch) return NULL;
    ch->next = NULL;
    ch->cap = cap;
    ch->len = 0;
    ch->pos = 0;
    return ch;
}

static void bq_chunk_release(bq_conn *c, bq_chunk *ch) {
    if (!ch) return;
    if (ch->cap == BQ_CHUNK_SMALL && c->free_small_count < BQ_MAX_FREE_SMALL) {
        ch->next = c->free_small;
        c->free_small = ch;
        c->free_small_count++;
    } else if (ch->cap == BQ_CHUNK_MED && c->free_med_count < BQ_MAX_FREE_MED) {
        ch->next = c->free_med;
        c->free_med = ch;
        c->free_med_count++;
    } else if (ch->cap == BQ_CHUNK_LARGE && c->free_large_count < BQ_MAX_FREE_LARGE) {
        ch->next = c->free_large;
        c->free_large = ch;
        c->free_large_count++;
    } else {
        free(ch);
    }
}

static void bq_push_event(bq_conn *c, uint32_t kind, int64_t stream_id, uint64_t code, uint32_t extra) {
    if (c->ev_len == c->ev_cap) {
        if (c->ev_cap >= BQ_MAX_EVENTS) {
            /* Safety ceiling when caller never drains next_event(): drop oldest event to stay bounded */
            c->ev_head = (c->ev_head + 1u) % c->ev_cap;
            c->ev_len--;
        } else {
            size_t new_cap = c->ev_cap ? c->ev_cap * 2u : 64u;
            if (new_cap > BQ_MAX_EVENTS) new_cap = BQ_MAX_EVENTS;
            bq_event *ne = (bq_event *)malloc(new_cap * sizeof(bq_event));
            if (!ne) return;
            for (size_t i = 0; i < c->ev_len; i++) {
                ne[i] = c->events[(c->ev_head + i) % c->ev_cap];
            }
            free(c->events);
            c->events = ne;
            c->ev_cap = new_cap;
            c->ev_head = 0;
        }
    }
    size_t idx = (c->ev_head + c->ev_len) % c->ev_cap;
    c->events[idx].kind = kind;
    c->events[idx].extra = extra;
    c->events[idx].stream_id = stream_id;
    c->events[idx].code = code;
    c->ev_len++;
}

static inline size_t bq_stream_hash(int64_t id) {
    uint64_t x = (uint64_t)id;
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdULL;
    x ^= x >> 33;
    return (size_t)x;
}

static void bq_stream_rehash(bq_conn *c, size_t new_cap) {
    bq_stream **nb = (bq_stream **)calloc(new_cap, sizeof(bq_stream *));
    if (!nb) return;
    size_t mask = new_cap - 1u;
    for (size_t i = 0; i < c->bucket_cap; i++) {
        bq_stream *s = c->buckets[i];
        while (s) {
            bq_stream *next = s->hash_next;
            size_t bi = bq_stream_hash(s->id) & mask;
            s->hash_next = nb[bi];
            nb[bi] = s;
            s = next;
        }
    }
    free(c->buckets);
    c->buckets = nb;
    c->bucket_cap = new_cap;
}

static bq_stream *bq_stream_find(bq_conn *c, int64_t id) {
    if (!c->buckets || c->bucket_cap == 0) return NULL;
    size_t bi = bq_stream_hash(id) & (c->bucket_cap - 1u);
    for (bq_stream *s = c->buckets[bi]; s; s = s->hash_next) {
        if (s->id == id) return s;
    }
    return NULL;
}

static bq_stream *bq_stream_get_or_create(bq_conn *c, int64_t id, int *created) {
    if (created) *created = 0;
    bq_stream *s = bq_stream_find(c, id);
    if (s) return s;
    if (c->stream_count * 4u >= c->bucket_cap * 3u) {
        size_t nc = c->bucket_cap ? c->bucket_cap * 2u : 64u;
        bq_stream_rehash(c, nc);
        if (!c->buckets) return NULL;
    }
    s = (bq_stream *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->id = id;
    size_t bi = bq_stream_hash(id) & (c->bucket_cap - 1u);
    s->hash_next = c->buckets[bi];
    c->buckets[bi] = s;
    c->stream_count++;
    if (created) *created = 1;
    return s;
}

static void bq_writable_add(bq_conn *c, bq_stream *s) {
    if (s->in_writable || s->tx_blocked || s->tx_closed) return;
    if (s->tx_unsent == 0 && !(s->tx_fin_queued && !s->tx_fin_sent)) return;
    s->w_prev = c->writable_tail;
    s->w_next = NULL;
    if (c->writable_tail) {
        c->writable_tail->w_next = s;
    } else {
        c->writable_head = s;
    }
    c->writable_tail = s;
    s->in_writable = 1;
}

static void bq_writable_remove(bq_conn *c, bq_stream *s) {
    if (!s->in_writable) return;
    if (s->w_prev) {
        s->w_prev->w_next = s->w_next;
    } else {
        c->writable_head = s->w_next;
    }
    if (s->w_next) {
        s->w_next->w_prev = s->w_prev;
    } else {
        c->writable_tail = s->w_prev;
    }
    s->w_prev = NULL;
    s->w_next = NULL;
    s->in_writable = 0;
}

static void bq_writable_rotate(bq_conn *c, bq_stream *s) {
    if (!s->in_writable || c->writable_head == c->writable_tail) return;
    bq_writable_remove(c, s);
    bq_writable_add(c, s);
}

static void bq_blocked_add(bq_conn *c, bq_stream *s) {
    if (s->tx_blocked || s->tx_closed) return;
    bq_writable_remove(c, s);
    s->w_prev = c->blocked_tail;
    s->w_next = NULL;
    if (c->blocked_tail) {
        c->blocked_tail->w_next = s;
    } else {
        c->blocked_head = s;
    }
    c->blocked_tail = s;
    s->tx_blocked = 1;
}

static void bq_blocked_remove(bq_conn *c, bq_stream *s) {
    if (!s->tx_blocked) return;
    if (s->w_prev) {
        s->w_prev->w_next = s->w_next;
    } else {
        c->blocked_head = s->w_next;
    }
    if (s->w_next) {
        s->w_next->w_prev = s->w_prev;
    } else {
        c->blocked_tail = s->w_prev;
    }
    s->w_prev = NULL;
    s->w_next = NULL;
    s->tx_blocked = 0;
}

static void bq_wake_blocked_streams(bq_conn *c) {
    while (c->blocked_head) {
        bq_stream *s = c->blocked_head;
        bq_blocked_remove(c, s);
        bq_writable_add(c, s);
    }
}

static void bq_stream_free_tx(bq_conn *c, bq_stream *s) {
    bq_writable_remove(c, s);
    bq_blocked_remove(c, s);
    bq_chunk *ch = s->tx_head;
    while (ch) {
        bq_chunk *next = ch->next;
        bq_chunk_release(c, ch);
        ch = next;
    }
    s->tx_head = NULL;
    s->tx_tail = NULL;
    s->tx_send_chunk = NULL;
    s->tx_send_pos = 0;
    s->tx_unacked = 0;
    s->tx_unsent = 0;
    s->tx_since = 0;
}

static size_t bq_stream_free_rx(bq_conn *c, bq_stream *s) {
    size_t discarded = s->rx_bytes;
    bq_chunk *ch = s->rx_head;
    while (ch) {
        bq_chunk *next = ch->next;
        bq_chunk_release(c, ch);
        ch = next;
    }
    s->rx_head = NULL;
    s->rx_tail = NULL;
    s->rx_bytes = 0;
    s->readable_notified = 0;
    return discarded;
}

static void bq_tomb_remove(bq_conn *c, bq_stream *s) {
    if (!s->in_tombstone) return;
    if (s->w_prev) {
        s->w_prev->w_next = s->w_next;
    } else {
        c->tomb_head = s->w_next;
    }
    if (s->w_next) {
        s->w_next->w_prev = s->w_prev;
    } else {
        c->tomb_tail = s->w_prev;
    }
    s->w_prev = NULL;
    s->w_next = NULL;
    s->in_tombstone = 0;
    if (c->tomb_count > 0) c->tomb_count--;
}

static void bq_stream_free_all(bq_conn *c, bq_stream *s) {
    bq_stream_free_tx(c, s);
    bq_tomb_remove(c, s);
    (void)bq_stream_free_rx(c, s);
    free(s);
}

/* -------------------------------------------------------------------------- */
/* ngtcp2 callbacks                                                           */
/* -------------------------------------------------------------------------- */

static ngtcp2_conn *bq_get_conn_cb(ngtcp2_crypto_conn_ref *conn_ref) {
    bq_conn *c = (bq_conn *)conn_ref->user_data;
    return c->conn;
}

static int bq_client_alpn_matches(const bq_conn *c) {
    if (!c->tls_ctx || !c->tls_ctx->alpn_wire) return 0;
    const unsigned char *selected = NULL;
    unsigned int selected_len = 0;
    SSL_get0_alpn_selected(c->ssl, &selected, &selected_len);
    if (!selected || selected_len == 0) return 0;

    const uint8_t *wire = c->tls_ctx->alpn_wire;
    size_t wire_len = c->tls_ctx->alpn_wire_len;
    size_t off = 0;
    while (off < wire_len) {
        size_t proto_len = wire[off++];
        if (proto_len > wire_len - off) return 0;
        if (proto_len == (size_t)selected_len && memcmp(wire + off, selected, proto_len) == 0) {
            return 1;
        }
        off += proto_len;
    }
    return 0;
}

static int32_t bq_transport_error(const bq_conn *c) {
    if (c->rng_failed) return BQ_ERR_INTERNAL;
    if (c->alpn_failed) return BQ_ERR_TLS;
    return BQ_OK;
}

static void bq_rand_cb(uint8_t *dest, size_t destlen, const ngtcp2_rand_ctx *rand_ctx) {
    if (destlen == 0) return;
    if (RAND_bytes(dest, (int)destlen) != 1) {
        /* ngtcp2 uses this callback for non-cryptographic random values. */
        memset(dest, 0, destlen);
        if (rand_ctx && rand_ctx->native_handle) {
            bq_conn *c = (bq_conn *)rand_ctx->native_handle;
            c->rng_failed = 1;
        }
    }
}

static int bq_get_new_cid_cb(
    ngtcp2_conn *conn,
    ngtcp2_cid *cid,
    uint8_t *token,
    size_t cidlen,
    void *user_data
) {
    (void)conn;
    bq_conn *c = (bq_conn *)user_data;
    if (RAND_bytes(cid->data, (int)cidlen) != 1) {
        return NGTCP2_ERR_CALLBACK_FAILURE;
    }
    cid->datalen = cidlen;
    if (RAND_bytes(token, NGTCP2_STATELESS_RESET_TOKENLEN) != 1) {
        return NGTCP2_ERR_CALLBACK_FAILURE;
    }
    bq_push_event(c, BQ_EV_NEW_SCID, -1, 0, 0);
    return 0;
}

static int bq_remove_cid_cb(ngtcp2_conn *conn, const ngtcp2_cid *cid, void *user_data) {
    (void)conn;
    (void)cid;
    bq_conn *c = (bq_conn *)user_data;
    bq_push_event(c, BQ_EV_RETIRE_SCID, -1, 0, 0);
    return 0;
}

static int bq_handshake_completed_cb(ngtcp2_conn *conn, void *user_data) {
    (void)conn;
    bq_conn *c = (bq_conn *)user_data;
    if (!c->is_server && !bq_client_alpn_matches(c)) {
        c->alpn_failed = 1;
        return NGTCP2_ERR_CALLBACK_FAILURE;
    }
    if (!c->handshake_completed) {
        c->handshake_completed = 1;
        bq_push_event(c, BQ_EV_HANDSHAKE_COMPLETED, -1, 0, 0);
    }
    return 0;
}

static int bq_stream_open_cb(ngtcp2_conn *conn, int64_t stream_id, void *user_data) {
    (void)conn;
    bq_conn *c = (bq_conn *)user_data;
    int created = 0;
    bq_stream *s = bq_stream_get_or_create(c, stream_id, &created);
    if (!s) return NGTCP2_ERR_CALLBACK_FAILURE;
    bq_push_event(c, BQ_EV_STREAM_OPENED, stream_id, 0, 0);
    return 0;
}

static int bq_recv_stream_data_cb(
    ngtcp2_conn *conn,
    uint32_t flags,
    int64_t stream_id,
    uint64_t offset,
    const uint8_t *data,
    size_t datalen,
    void *user_data,
    void *stream_user_data
) {
    (void)conn;
    (void)offset;
    (void)stream_user_data;
    bq_conn *c = (bq_conn *)user_data;
    int created = 0;
    bq_stream *s = bq_stream_get_or_create(c, stream_id, &created);
    if (!s) return NGTCP2_ERR_CALLBACK_FAILURE;

    if (s->rx_discarded) {
        if (datalen > 0) {
            ngtcp2_conn_extend_max_offset(conn, datalen);
        }
        if (flags & NGTCP2_STREAM_DATA_FLAG_FIN) {
            s->rx_fin = 1;
            s->rx_fin_delivered = 1;
        }
        return 0;
    }

    size_t off = 0;
    while (off < datalen) {
        if (!s->rx_tail || s->rx_tail->len == s->rx_tail->cap) {
            size_t rem = datalen - off;
            size_t hint = s->rx_tail ? (s->rx_tail->cap >= BQ_CHUNK_MED ? BQ_CHUNK_LARGE : BQ_CHUNK_MED) : rem;
            if (rem > hint) hint = rem;
            bq_chunk *ch = bq_chunk_alloc(c, hint);
            if (!ch) return NGTCP2_ERR_CALLBACK_FAILURE;
            if (s->rx_tail) {
                s->rx_tail->next = ch;
            } else {
                s->rx_head = ch;
            }
            s->rx_tail = ch;
        }
        size_t space = s->rx_tail->cap - s->rx_tail->len;
        size_t take = datalen - off;
        if (take > space) take = space;
        memcpy(s->rx_tail->data + s->rx_tail->len, data + off, take);
        s->rx_tail->len += (uint32_t)take;
        s->rx_bytes += take;
        off += take;
    }

    int got_new_fin = 0;
    if ((flags & NGTCP2_STREAM_DATA_FLAG_FIN) && !s->rx_fin) {
        s->rx_fin = 1;
        got_new_fin = 1;
    }

    if ((!s->readable_notified && (s->rx_bytes > 0 || s->rx_fin)) ||
        (got_new_fin && s->rx_partial_read && !s->rx_fin_notified)) {
        s->readable_notified = 1;
        s->rx_partial_read = 0;
        if (s->rx_fin) s->rx_fin_notified = 1;
        bq_push_event(c, BQ_EV_STREAM_READABLE, stream_id, 0, s->rx_fin ? 1u : 0u);
    }
    return 0;
}

static int bq_acked_stream_data_offset_cb(
    ngtcp2_conn *conn,
    int64_t stream_id,
    uint64_t offset,
    uint64_t datalen,
    void *user_data,
    void *stream_user_data
) {
    (void)conn;
    (void)offset;
    (void)stream_user_data;
    bq_conn *c = (bq_conn *)user_data;
    bq_stream *s = bq_stream_find(c, stream_id);
    if (!s || datalen == 0) return 0;

    size_t rem = (size_t)datalen;
    if (rem > s->tx_unacked) rem = s->tx_unacked;
    s->tx_unacked -= rem;
    s->tx_since = s->tx_unacked > s->tx_unsent ? c->read_at : 0;

    while (rem > 0 && s->tx_head) {
        bq_chunk *ch = s->tx_head;
        uint32_t avail = ch->len - ch->pos;
        if (rem >= avail) {
            rem -= avail;
            s->tx_head = ch->next;
            if (s->tx_tail == ch) s->tx_tail = NULL;
            if (s->tx_send_chunk == ch) {
                s->tx_send_chunk = s->tx_head;
                s->tx_send_pos = 0;
            }
            bq_chunk_release(c, ch);
        } else {
            ch->pos += (uint32_t)rem;
            rem = 0;
        }
    }

    if (s->tx_write_stalled && s->tx_unacked < c->max_stream_tx_buf) {
        s->tx_write_stalled = 0;
        bq_push_event(c, BQ_EV_STREAM_WRITABLE, stream_id, 0, 0);
    }
    return 0;
}

/* What a stream may hold to send: twice what may be under way, so that as much again is there when that is acknowledged. */
static void bq_fit_tx_buf(bq_conn *c, uint64_t cwnd) {
    if (c->most_stream_tx_buf <= c->least_stream_tx_buf) return;
    uint64_t room = cwnd < c->most_stream_tx_buf / 2 ? 2 * cwnd : c->most_stream_tx_buf;
    c->max_stream_tx_buf = room > c->least_stream_tx_buf ? room : c->least_stream_tx_buf;
}

static int bq_extend_max_stream_data_cb(
    ngtcp2_conn *conn,
    int64_t stream_id,
    uint64_t max_data,
    void *user_data,
    void *stream_user_data
) {
    (void)conn;
    (void)max_data;
    (void)stream_user_data;
    bq_conn *c = (bq_conn *)user_data;
    bq_stream *s = bq_stream_find(c, stream_id);
    if (!s) return 0;
    if (s->tx_blocked) {
        bq_blocked_remove(c, s);
        bq_writable_add(c, s);
        bq_push_event(c, BQ_EV_STREAM_WRITABLE, stream_id, 0, 0);
    }
    return 0;
}

static int bq_stream_reset_cb(
    ngtcp2_conn *conn,
    int64_t stream_id,
    uint64_t final_size,
    uint64_t app_error_code,
    void *user_data,
    void *stream_user_data
) {
    (void)final_size;
    (void)stream_user_data;
    bq_conn *c = (bq_conn *)user_data;
    bq_stream *s = bq_stream_get_or_create(c, stream_id, NULL);
    if (s) {
        size_t discarded = bq_stream_free_rx(c, s);
        if (discarded > 0) {
            ngtcp2_conn_extend_max_offset(conn, discarded);
        }
        s->peer_reset = 1;
        s->peer_reset_code = app_error_code;
        s->rx_fin = 1;
        s->rx_fin_delivered = 1;
    }
    bq_push_event(c, BQ_EV_STREAM_RESET, stream_id, app_error_code, 0);
    return 0;
}

static int bq_recv_stop_sending_cb(
    ngtcp2_conn *conn,
    int64_t stream_id,
    uint64_t app_error_code,
    void *user_data,
    void *stream_user_data
) {
    (void)conn;
    (void)stream_user_data;
    bq_conn *c = (bq_conn *)user_data;
    bq_stream *s = bq_stream_get_or_create(c, stream_id, NULL);
    if (s) {
        s->peer_stop_sending = 1;
        s->peer_stop_sending_code = app_error_code;
    }
    bq_push_event(c, BQ_EV_STREAM_STOP_SENDING, stream_id, app_error_code, 0);
    return 0;
}

static void bq_stream_unlink_and_free(bq_conn *c, bq_stream *target) {
    if (!c->buckets || c->bucket_cap == 0 || !target) return;
    size_t bi = bq_stream_hash(target->id) & (c->bucket_cap - 1u);
    bq_stream **pp = &c->buckets[bi];
    while (*pp) {
        if (*pp == target) {
            *pp = target->hash_next;
            c->stream_count--;
            bq_stream_free_all(c, target);
            return;
        }
        pp = &(*pp)->hash_next;
    }
}

static void bq_tomb_push_or_evict(bq_conn *c, bq_stream *s) {
    if (s->in_tombstone) return;
    bq_writable_remove(c, s);
    bq_blocked_remove(c, s);
    s->w_prev = c->tomb_tail;
    s->w_next = NULL;
    if (c->tomb_tail) {
        c->tomb_tail->w_next = s;
    } else {
        c->tomb_head = s;
    }
    c->tomb_tail = s;
    s->in_tombstone = 1;
    c->tomb_count++;
    while (c->tomb_count > BQ_MAX_CLOSED_TOMBSTONES && c->tomb_head) {
        bq_stream *oldest = c->tomb_head;
        bq_stream_unlink_and_free(c, oldest);
    }
}

static int bq_stream_close_cb(
    ngtcp2_conn *conn,
    uint32_t flags,
    int64_t stream_id,
    uint64_t app_error_code,
    void *user_data,
    void *stream_user_data
) {
    (void)flags;
    (void)stream_user_data;
    bq_conn *c = (bq_conn *)user_data;
    bq_stream *s = bq_stream_find(c, stream_id);
    int is_local = ((uint32_t)(stream_id & 1) == c->is_server);
    int is_uni = ((stream_id & 2) != 0);
    if (!is_local) {
        if (is_uni) {
            ngtcp2_conn_extend_max_streams_uni(conn, 1);
        } else {
            ngtcp2_conn_extend_max_streams_bidi(conn, 1);
        }
    }
    if (s) {
        s->closed = 1;
        s->tx_closed = 1;
        bq_stream_free_tx(c, s);
        int rx_done = (is_local && is_uni) || (s->rx_bytes == 0 && s->rx_fin_delivered);
        if (rx_done) {
            if (!s->peer_reset && !s->peer_stop_sending) {
                bq_stream_unlink_and_free(c, s);
            } else {
                size_t discarded = bq_stream_free_rx(c, s);
                if (discarded > 0) {
                    ngtcp2_conn_extend_max_offset(conn, discarded);
                }
                bq_tomb_push_or_evict(c, s);
            }
        }
    }
    bq_push_event(c, BQ_EV_STREAM_CLOSED, stream_id, app_error_code, 0);
    return 0;
}

static int bq_recv_datagram_cb(
    ngtcp2_conn *conn,
    uint32_t flags,
    const uint8_t *data,
    size_t datalen,
    void *user_data
) {
    (void)conn;
    (void)flags;
    bq_conn *c = (bq_conn *)user_data;
    if (c->dgram_rx_count >= BQ_MAX_DGRAM_QUEUE) {
        /* Unreliable datagrams: drop oldest when receive queue is full */
        bq_dgram_node *old = c->dgram_rx_head;
        if (old) {
            c->dgram_rx_head = old->next;
            if (!c->dgram_rx_head) c->dgram_rx_tail = NULL;
            free(old);
            c->dgram_rx_count--;
        }
    }
    bq_dgram_node *node = (bq_dgram_node *)malloc(sizeof(*node) + datalen);
    if (!node) return NGTCP2_ERR_CALLBACK_FAILURE;
    node->next = NULL;
    node->len = datalen;
    if (datalen > 0) memcpy(node->data, data, datalen);
    if (c->dgram_rx_tail) {
        c->dgram_rx_tail->next = node;
    } else {
        c->dgram_rx_head = node;
    }
    c->dgram_rx_tail = node;
    c->dgram_rx_count++;
    if (!c->dgram_rx_notified) {
        c->dgram_rx_notified = 1;
        bq_push_event(c, BQ_EV_DATAGRAM_RECEIVED, -1, 0, 0);
    }
    return 0;
}

/* -------------------------------------------------------------------------- */
/* Address discovery (draft-seemann-quic-address-discovery)                   */
/* -------------------------------------------------------------------------- */

/* ngtcp2 does not know this extension and ends a connection on a frame it does not know. So the frame never gets to it:
 * a client takes it out of a packet that was just decrypted and leaves a PING, which has it acknowledged. A server gives
 * the report to ngtcp2 as a NEW_TOKEN of the same length, which it repeats when it is lost, and puts the right type in
 * front before the packet is encrypted. Our servers send no other NEW_TOKEN. All of this only with bq_transport_cfg's
 * address_discovery, and nothing is taken or sent unless both sides said in the handshake that they do their half. */

/* Reads a variable-length integer at *at and goes behind it. 0 when it is cut. */
static int bq_varint(const uint8_t *p, size_t n, size_t *at, uint64_t *out) {
    if (*at >= n || n - *at < (size_t)1 << (p[*at] >> 6)) return 0;
    size_t len = (size_t)1 << (p[*at] >> 6);
    *out = p[*at] & 63u;
    for (size_t i = 1; i < len; i++) *out = *out << 8 | p[*at + i];
    *at += len;
    return 1;
}

/* What follows the type of each frame of RFC 9000 and RFC 9221: v an integer, d a length and as many bytes, c the same with
 * a length of one byte, 8 and t so many bytes and 16, a the ranges of an ACK, r the rest of the packet. */
static const char *const bq_frame_parts[0x32] = {
    "", "", "vvav", "vvavvvv", "vvv", "vv", "vd", "d", "vr", "vr", "vd", "vd", "vvr", "vvr", "vvd", "vvd",
    "v", "vv", "v", "v", "v", "vv", "v", "v", "vvct", "v", "8", "8", "vvd", "vd", "", [0x30] = "r", [0x31] = "d",
};

/* How long the frame at `p` is; 0 when it is cut or unknown. ngtcp2 judges it, this only finds the next one. */
static size_t bq_frame_len(const uint8_t *p, size_t n) {
    if (n == 0 || p[0] >= 0x32 || !bq_frame_parts[p[0]]) return 0;
    size_t at = 1;
    uint64_t v = 0;
    for (const char *part = bq_frame_parts[p[0]]; *part; part++) {
        if (*part == 'v') {
            if (!bq_varint(p, n, &at, &v)) return 0;
        } else if (*part == 'a') {
            /* The number of ranges, the first one, and two integers for each other, of which the format has the last. */
            uint64_t ranges = 0;
            if (!bq_varint(p, n, &at, &ranges) || ranges > n) return 0;
            for (uint64_t i = 0; i < 2 * ranges; i++) if (!bq_varint(p, n, &at, &v)) return 0;
        } else {
            if (*part == 'd' && !bq_varint(p, n, &at, &v)) return 0;
            if (*part == 'c') v = at < n ? p[at++] : n;
            if (*part == '8') v = 8;
            if (*part == 't') v = 16;
            if (*part == 'r') v = n - at;
            if (v > n - at) return 0;
            at += (size_t)v;
        }
    }
    return at;
}

/* Whether a report is at `p`, type 0x9f81a6 for IPv4 or 0x9f81a7 for IPv6, after its first two bytes. */
static int bq_is_report(const uint8_t *p, size_t n) { return n >= 4 && p[2] == 0x81 && (p[3] | 1) == 0xa7; }

static void bq_take_reports(bq_conn *c, uint8_t *p, size_t n) {
    while (n > 0) {
        size_t len = bq_frame_len(p, n);
        if (bq_is_report(p, n) && p[0] == 0x80 && p[1] == 0x9f) {
            uint64_t number = 0;
            size_t ip = p[3] == 0xa7 ? 16 : 4;
            len = 4;
            /* What is cut stays, and ngtcp2 ends the connection. */
            if (!bq_varint(p, n, &len, &number) || n - len < ip + 2) return;
            if (number >= c->report_next) {
                c->report_next = number + 1;
                memset(&c->seen, 0, sizeof(c->seen));
                memcpy(c->seen.ip, p + len, ip);
                c->seen.port = (uint16_t)(p[len + ip] << 8 | p[len + ip + 1]);
                c->seen.family = ip == 16 ? 6 : 4;
            }
            len += ip + 2;
            memset(p, 0, len);
            p[0] = 1;
        }
        if (len == 0) return;
        p += len;
        n -= len;
    }
}

/* Whose packet ngtcp2 reads: its decrypt callback does not say. */
static _Thread_local bq_conn *bq_reading;

static int bq_read_pkt(bq_conn *c, const ngtcp2_path *path, const ngtcp2_pkt_info *pi, const uint8_t *pkt, size_t len, uint64_t now_ns) {
    if (!c->agreed) return ngtcp2_conn_read_pkt(c->conn, path, pi, pkt, len, now_ns);
    bq_reading = c;
    int rv = ngtcp2_conn_read_pkt(c->conn, path, pi, pkt, len, now_ns);
    bq_reading = NULL;
    return rv;
}

static int bq_decrypt_cb(uint8_t *dest, const ngtcp2_crypto_aead *aead, const ngtcp2_crypto_aead_ctx *aead_ctx, const uint8_t *in,
                         size_t len, const uint8_t *nonce, size_t noncelen, const uint8_t *head, size_t headlen) {
    int rv = ngtcp2_crypto_decrypt_cb(dest, aead, aead_ctx, in, len, nonce, noncelen, head, headlen);
    /* Only in packets with a short header, which come after the handshake's. */
    if (rv == 0 && bq_reading && bq_reading->agreed == 2 && !(head[0] & 0x80)) bq_take_reports(bq_reading, dest, len - aead->max_overhead);
    return rv;
}

static int bq_encrypt_cb(uint8_t *dest, const ngtcp2_crypto_aead *aead, const ngtcp2_crypto_aead_ctx *aead_ctx, const uint8_t *in,
                         size_t len, const uint8_t *nonce, size_t noncelen, const uint8_t *head, size_t headlen) {
    if (dest != in) memmove(dest, in, len);
    for (size_t at = 0, n; !(head[0] & 0x80) && (n = bq_frame_len(dest + at, len - at)) > 0; at += n) {
        if (dest[at] == 0x07 && bq_is_report(dest + at, n)) memcpy(dest + at, "\x80\x9f", 2);
    }
    return ngtcp2_crypto_encrypt_cb(dest, aead, aead_ctx, dest, len, nonce, noncelen, head, headlen);
}

/* Before each step of the handshake: ngtcp2 sets our transport parameters in one of them, ours has one more. */
static void bq_say_params(const SSL *ssl, int where, int ret) {
    (void)ret;
    ngtcp2_crypto_conn_ref *ref = (ngtcp2_crypto_conn_ref *)SSL_get_app_data(ssl);
    bq_conn *c = ref ? (bq_conn *)ref->user_data : NULL;
    if (!(where & SSL_CB_LOOP) || !c || !c->conn) return;
    ngtcp2_ssize n = ngtcp2_conn_encode_local_transport_params2(c->conn, c->tls_params, sizeof(c->tls_params) - 10);
    if (n < 0) return;
    /* 0x9f81a176, one byte: 0 tells, 1 asks. */
    memcpy(c->tls_params + n, "\xc0\x00\x00\x00\x9f\x81\xa1\x76\x01", 9);
    c->tls_params[n + 9] = !c->is_server;
    SSL_set_quic_tls_transport_params(c->ssl, c->tls_params, (size_t)n + 10);
}

/* What the peer said about it: 0 tells, 1 asks, 2 does both. */
static void bq_hear_params(SSL *ssl, int from_server, int type, const unsigned char *p, int n, void *arg) {
    (void)ssl, (void)from_server;
    bq_conn *c = (bq_conn *)arg;
    if (type != TLSEXT_TYPE_quic_transport_parameters || n < 0) return;
    uint64_t id = 0, len = 0;
    for (size_t at = 0; bq_varint(p, (size_t)n, &at, &id) && bq_varint(p, (size_t)n, &at, &len) && len <= (size_t)n - at; at += (size_t)len) {
        if (id == 0x9f81a176 && len == 1) c->agreed = p[at] == 2 || p[at] == c->is_server ? 2 : 1;
    }
}

static void bq_discover(bq_conn *c, const bq_transport_cfg *cfg, ngtcp2_callbacks *cb) {
    if (!cfg->address_discovery) return;
    c->agreed = 1;
    if (c->is_server) cb->encrypt = bq_encrypt_cb; else cb->decrypt = bq_decrypt_cb;
    SSL_set_info_callback(c->ssl, bq_say_params);
    SSL_set_tlsext_debug_callback(c->ssl, bq_hear_params);
    SSL_set_tlsext_debug_arg(c->ssl, c);
}

/* Tells the client that it is seen at `at`. */
int32_t blood_quic_conn_report(void *ptr, const bq_addr *at) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !at) return BQ_ERR_INVALID_ARG;
    if (!c->is_server || c->agreed != 2 || !c->handshake_completed || c->report_next >> 30) return BQ_ERR_INVALID_STATE;
    size_t ip = at->family == 6 ? 16 : 4;
    uint32_t number = 0x80000000u | (uint32_t)c->report_next;
    uint8_t token[24] = {0x81, ip == 16 ? 0xa7 : 0xa6, (uint8_t)(number >> 24), (uint8_t)(number >> 16), (uint8_t)(number >> 8), (uint8_t)number};
    memcpy(token + 6, at->ip, ip);
    token[6 + ip] = (uint8_t)(at->port >> 8);
    token[7 + ip] = (uint8_t)at->port;
    if (ngtcp2_conn_submit_new_token(c->conn, token, 8 + ip) != 0) return BQ_ERR_NOMEM;
    c->report_next++;
    return BQ_OK;
}

/* Where the server sees us, by its latest report. */
int32_t blood_quic_conn_seen(void *ptr, bq_addr *out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !out) return BQ_ERR_INVALID_ARG;
    *out = c->seen;
    return c->seen.family ? BQ_OK : BQ_ERR_WOULD_BLOCK;
}

/* The longest UDP payload to try: a jumbo frame's 9,000 bytes less the headers. `JUMBO` in burst.blood. */
#define BQ_JUMBO 8940

static int bq_apply_settings_and_params(
    ngtcp2_settings *settings,
    ngtcp2_transport_params *params,
    const bq_transport_cfg *cfg,
    uint64_t now_ns,
    int is_server
) {
    ngtcp2_settings_default(settings);
    settings->initial_ts = now_ns;
    if (cfg->cc_algo == 0) {
        settings->cc_algo = NGTCP2_CC_ALGO_RENO;
    } else if (cfg->cc_algo == 2) {
        settings->cc_algo = NGTCP2_CC_ALGO_BBR;
    } else {
        settings->cc_algo = NGTCP2_CC_ALGO_CUBIC;
    }
    size_t max_tx = (size_t)cfg->max_udp_payload_size;
    if (max_tx < NGTCP2_MAX_UDP_PAYLOAD_SIZE) max_tx = NGTCP2_MAX_UDP_PAYLOAD_SIZE;
    if (max_tx > NGTCP2_MAX_TX_UDP_PAYLOAD_SIZE) max_tx = NGTCP2_MAX_TX_UDP_PAYLOAD_SIZE;
    settings->max_tx_udp_payload_size = max_tx;
    /* Ethernet's size first: where that fails, ngtcp2 tries nothing longer. Then jumbo frames, which this machine's
     * own loopback takes as well, then ngtcp2's own. None is longer than max_tx or than the peer takes. */
    static const uint16_t probes[] = {1452, BQ_JUMBO, 1406, 1342, 1232, 1444};
    settings->pmtud_probes = probes;
    settings->pmtud_probeslen = sizeof(probes) / sizeof(probes[0]);
    /* An answer for every ten packets, or once an eighth of the round trip has passed, or at once where one is missing.
     * RFC 9000, section 13.2.2 allows it. For every two, answers cost both ends as much as the data. */
    settings->ack_thresh = 10;
    if (cfg->handshake_timeout_ns > 0) {
        settings->handshake_timeout = cfg->handshake_timeout_ns;
    }
    /* What may wait to be read: a stream's grows as far as the config says, the connection's not at all. */
    settings->max_window = 0;
    settings->max_stream_window = cfg->max_stream_window;

    ngtcp2_transport_params_default(params);
    params->max_idle_timeout = cfg->max_idle_timeout_ns;
    params->initial_max_data = cfg->initial_max_data;
    params->initial_max_stream_data_bidi_local = cfg->initial_max_stream_data_bidi_local;
    params->initial_max_stream_data_bidi_remote = cfg->initial_max_stream_data_bidi_remote;
    params->initial_max_stream_data_uni = cfg->initial_max_stream_data_uni;
    params->initial_max_streams_bidi = cfg->initial_max_streams_bidi;
    params->initial_max_streams_uni = cfg->initial_max_streams_uni;
    params->max_udp_payload_size = (uint64_t)max_tx;
    params->active_connection_id_limit = 8;
    params->grease_quic_bit = cfg->grease_quic_bit ? 1u : 0u;
    if (cfg->max_datagram_frame_size > 0) {
        params->max_datagram_frame_size = cfg->max_datagram_frame_size;
    }
    if (is_server) {
        params->disable_active_migration = cfg->allow_migration ? 0 : 1;
        if (RAND_bytes(params->stateless_reset_token, NGTCP2_STATELESS_RESET_TOKENLEN) != 1) {
            params->stateless_reset_token_present = 0;
            return -1;
        }
        params->stateless_reset_token_present = 1;
    }
    return 0;
}

static void bq_fill_callbacks(ngtcp2_callbacks *cb, int is_server) {
    memset(cb, 0, sizeof(*cb));
    if (is_server) {
        cb->recv_client_initial = ngtcp2_crypto_recv_client_initial_cb;
    } else {
        cb->client_initial = ngtcp2_crypto_client_initial_cb;
        cb->recv_retry = ngtcp2_crypto_recv_retry_cb;
    }
    cb->recv_crypto_data = ngtcp2_crypto_recv_crypto_data_cb;
    cb->handshake_completed = bq_handshake_completed_cb;
    cb->encrypt = ngtcp2_crypto_encrypt_cb;
    cb->decrypt = ngtcp2_crypto_decrypt_cb;
    cb->hp_mask = ngtcp2_crypto_hp_mask_cb;
    cb->update_key = ngtcp2_crypto_update_key_cb;
    cb->delete_crypto_aead_ctx = ngtcp2_crypto_delete_crypto_aead_ctx_cb;
    cb->delete_crypto_cipher_ctx = ngtcp2_crypto_delete_crypto_cipher_ctx_cb;
    cb->get_path_challenge_data2 = ngtcp2_crypto_get_path_challenge_data2_cb;
    cb->version_negotiation = ngtcp2_crypto_version_negotiation_cb;
    cb->rand = bq_rand_cb;
    cb->get_new_connection_id = bq_get_new_cid_cb;
    cb->remove_connection_id = bq_remove_cid_cb;
    cb->stream_open = bq_stream_open_cb;
    cb->recv_stream_data = bq_recv_stream_data_cb;
    cb->acked_stream_data_offset = bq_acked_stream_data_offset_cb;
    cb->extend_max_stream_data = bq_extend_max_stream_data_cb;
    cb->stream_reset = bq_stream_reset_cb;
    cb->recv_stop_sending = bq_recv_stop_sending_cb;
    cb->stream_close = bq_stream_close_cb;
    cb->recv_datagram = bq_recv_datagram_cb;
}

static bq_conn *bq_conn_alloc_base(const bq_addr *local, const bq_addr *remote, const bq_transport_cfg *cfg, int is_server) {
    bq_conn *c = (bq_conn *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->is_server = is_server ? 1u : 0u;
    c->bbr = cfg->cc_algo == 2;
    c->max_tx_udp_payload_size = cfg->max_udp_payload_size >= NGTCP2_MAX_UDP_PAYLOAD_SIZE
        ? cfg->max_udp_payload_size
        : NGTCP2_MAX_UDP_PAYLOAD_SIZE;
    c->most = (size_t)c->max_tx_udp_payload_size;
    c->max_stream_tx_buf = cfg->initial_max_stream_data_bidi_local;
    if (c->max_stream_tx_buf < 256u * 1024u) c->max_stream_tx_buf = 256u * 1024u;
    if (c->max_stream_tx_buf > BQ_MAX_TX_BUF_PER_STREAM) c->max_stream_tx_buf = BQ_MAX_TX_BUF_PER_STREAM;
    c->least_stream_tx_buf = c->max_stream_tx_buf;
    c->most_stream_tx_buf = cfg->max_stream_window;

    if (bq_addr_to_sockaddr(local, &c->local_ss, &c->local_len) != 0 ||
        bq_addr_to_sockaddr(remote, &c->remote_ss, &c->remote_len) != 0) {
        free(c);
        return NULL;
    }
    c->conn_ref.get_conn = bq_get_conn_cb;
    c->conn_ref.user_data = c;
    return c;
}

void blood_quic_conn_free(void *ptr) {
    if (!ptr) return;
    bq_conn *c = (bq_conn *)ptr;
    if (c->ssl) {
        SSL_set_app_data(c->ssl, NULL);
    }
    if (c->conn) {
        ngtcp2_conn_del(c->conn);
        c->conn = NULL;
    }
    if (c->ossl_ctx) {
        ngtcp2_crypto_ossl_ctx_del(c->ossl_ctx);
        c->ossl_ctx = NULL;
    }
    if (c->ssl) {
        SSL_free(c->ssl);
        c->ssl = NULL;
    }
    if (c->tls_ctx) {
        bq_tls_release(c->tls_ctx);
        c->tls_ctx = NULL;
    }
    for (size_t i = 0; i < c->bucket_cap; i++) {
        bq_stream *s = c->buckets[i];
        while (s) {
            bq_stream *next = s->hash_next;
            bq_stream_free_all(c, s);
            s = next;
        }
    }
    free(c->buckets);
    bq_chunk *ch = c->free_small;
    while (ch) { bq_chunk *next = ch->next; free(ch); ch = next; }
    ch = c->free_med;
    while (ch) { bq_chunk *next = ch->next; free(ch); ch = next; }
    ch = c->free_large;
    while (ch) { bq_chunk *next = ch->next; free(ch); ch = next; }
    free(c->rx_slab);
    bq_dgram_node *dn = c->dgram_tx_head;
    while (dn) {
        bq_dgram_node *next = dn->next;
        free(dn);
        dn = next;
    }
    dn = c->dgram_rx_head;
    while (dn) {
        bq_dgram_node *next = dn->next;
        free(dn);
        dn = next;
    }
    free(c->events);
    free(c);
}

/* The peer's authenticated Ed25519 raw public key, once the handshake has completed. */
int32_t blood_quic_conn_peer_key(void *ptr, uint8_t *out, size_t out_cap) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !c->ssl || !out || out_cap < 32) return BQ_ERR_INVALID_ARG;
    if (!ngtcp2_conn_get_handshake_completed(c->conn)) return BQ_ERR_INVALID_STATE;
    EVP_PKEY *peer = SSL_get0_peer_rpk(c->ssl);
    size_t len = 32;
    if (!peer || SSL_get_verify_result(c->ssl) != X509_V_OK ||
        EVP_PKEY_get_raw_public_key(peer, out, &len) != 1 || len != 32) {
        return BQ_ERR_TLS;
    }
    return BQ_OK;
}

void *blood_quic_conn_client_new(
    void *tls_ctx_ptr,
    const uint8_t *server_name,
    size_t server_name_len,
    uint32_t is_ip,
    const bq_addr *local,
    const bq_addr *remote,
    const bq_transport_cfg *cfg,
    uint64_t now_ns,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (err_len) *err_len = 0;
    bq_tls_ctx *tctx = (bq_tls_ctx *)tls_ctx_ptr;
    if (!tctx || tctx->is_server || !local || !remote || !cfg) {
        bq_set_err(err_buf, err_cap, err_len, "invalid client connection arguments");
        return NULL;
    }

    bq_conn *c = bq_conn_alloc_base(local, remote, cfg, 0);
    if (!c) {
        bq_set_err(err_buf, err_cap, err_len, "invalid address or out of memory");
        return NULL;
    }

    c->ssl = SSL_new(tctx->ssl_ctx);
    if (!c->ssl) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_new failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    c->tls_ctx = bq_tls_retain(tctx);
    SSL_set_app_data(c->ssl, &c->conn_ref);
    SSL_set_connect_state(c->ssl);

    if (server_name && server_name_len > 0 &&
        bq_set_server_name(c->ssl, server_name, server_name_len, is_ip, tctx->verify_peer, err_buf, err_cap, err_len) != 0) {
        blood_quic_conn_free(c);
        return NULL;
    }

    if (ngtcp2_crypto_ossl_configure_client_session(c->ssl) != 0) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_configure_client_session failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    if (ngtcp2_crypto_ossl_ctx_new(&c->ossl_ctx, c->ssl) != 0) {
        bq_set_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_ctx_new failed");
        blood_quic_conn_free(c);
        return NULL;
    }

    ngtcp2_cid dcid, scid;
    dcid.datalen = BQ_SCID_LEN;
    scid.datalen = BQ_SCID_LEN;
    if (RAND_bytes(dcid.data, (int)dcid.datalen) != 1 ||
        RAND_bytes(scid.data, (int)scid.datalen) != 1) {
        bq_set_err(err_buf, err_cap, err_len, "RAND_bytes failed");
        blood_quic_conn_free(c);
        return NULL;
    }

    ngtcp2_callbacks cb;
    ngtcp2_settings settings;
    ngtcp2_transport_params params;
    bq_fill_callbacks(&cb, 0);
    bq_discover(c, cfg, &cb);
    if (bq_apply_settings_and_params(&settings, &params, cfg, now_ns, 0) != 0) {
        bq_set_err(err_buf, err_cap, err_len, "RAND_bytes failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    settings.rand_ctx.native_handle = c;

    ngtcp2_path path;
    path.local.addr = (struct sockaddr *)&c->local_ss;
    path.local.addrlen = c->local_len;
    path.remote.addr = (struct sockaddr *)&c->remote_ss;
    path.remote.addrlen = c->remote_len;
    path.user_data = NULL;

    int rv = ngtcp2_conn_client_new(
        &c->conn,
        &dcid,
        &scid,
        &path,
        NGTCP2_PROTO_VER_V1,
        &cb,
        &settings,
        &params,
        NULL,
        c
    );
    if (rv != 0) {
        bq_set_err(err_buf, err_cap, err_len, ngtcp2_strerror(rv));
        blood_quic_conn_free(c);
        return NULL;
    }
    if (c->rng_failed) {
        bq_set_err(err_buf, err_cap, err_len, "RAND_bytes failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    ngtcp2_conn_set_tls_native_handle(c->conn, c->ossl_ctx);
    if (cfg->keep_alive_ns > 0) {
        ngtcp2_conn_set_keep_alive_timeout(c->conn, cfg->keep_alive_ns);
    }
    return c;
}

/* `secret`: that of the Retry this Initial has to answer, or NULL. */
static void *bq_conn_server(
    const uint8_t *secret,
    size_t secret_len,
    void *tls_ctx_ptr,
    const uint8_t *initial_pkt,
    size_t initial_len,
    const bq_addr *local,
    const bq_addr *remote,
    const bq_transport_cfg *cfg,
    uint64_t now_ns,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    if (err_len) *err_len = 0;
    bq_tls_ctx *tctx = (bq_tls_ctx *)tls_ctx_ptr;
    if (!tctx || !tctx->is_server || !initial_pkt || initial_len < NGTCP2_MAX_UDP_PAYLOAD_SIZE ||
        !local || !remote || !cfg) {
        bq_set_err(err_buf, err_cap, err_len, "invalid server connection arguments or Initial < 1200B");
        return NULL;
    }

    ngtcp2_pkt_hd hd;
    int accept_rv = ngtcp2_accept(&hd, initial_pkt, initial_len);
    if (accept_rv != 0) {
        bq_set_err(err_buf, err_cap, err_len, ngtcp2_strerror(accept_rv));
        return NULL;
    }
    if (hd.version != NGTCP2_PROTO_VER_V1) {
        bq_set_err(err_buf, err_cap, err_len, "unsupported QUIC version");
        return NULL;
    }
    if (hd.type != NGTCP2_PKT_INITIAL) {
        bq_set_err(err_buf, err_cap, err_len, "new server connection requires a client Initial packet");
        return NULL;
    }
    if (hd.dcid.datalen < 8u) {
        bq_set_err(err_buf, err_cap, err_len, "client Initial DCID must be at least 8 bytes");
        return NULL;
    }

    bq_conn *c = bq_conn_alloc_base(local, remote, cfg, 1);
    if (!c) {
        bq_set_err(err_buf, err_cap, err_len, "invalid address or out of memory");
        return NULL;
    }
    ngtcp2_cid odcid = hd.dcid;
    if (secret && ngtcp2_crypto_verify_retry_token2(&odcid, hd.token, hd.tokenlen, secret, secret_len, hd.version,
                                                    (const struct sockaddr *)&c->remote_ss, c->remote_len, &hd.dcid,
                                                    BQ_RETRY_TIMEOUT, now_ns) != 0) {
        bq_set_err(err_buf, err_cap, err_len, "no valid Retry token");
        blood_quic_conn_free(c);
        return NULL;
    }

    c->ssl = SSL_new(tctx->ssl_ctx);
    if (!c->ssl) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "SSL_new failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    c->tls_ctx = bq_tls_retain(tctx);
    SSL_set_app_data(c->ssl, &c->conn_ref);
    SSL_set_accept_state(c->ssl);

    if (ngtcp2_crypto_ossl_configure_server_session(c->ssl) != 0) {
        bq_set_ossl_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_configure_server_session failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    if (ngtcp2_crypto_ossl_ctx_new(&c->ossl_ctx, c->ssl) != 0) {
        bq_set_err(err_buf, err_cap, err_len, "ngtcp2_crypto_ossl_ctx_new failed");
        blood_quic_conn_free(c);
        return NULL;
    }

    ngtcp2_cid scid;
    scid.datalen = BQ_SCID_LEN;
    if (RAND_bytes(scid.data, (int)scid.datalen) != 1) {
        bq_set_err(err_buf, err_cap, err_len, "RAND_bytes failed");
        blood_quic_conn_free(c);
        return NULL;
    }

    ngtcp2_callbacks cb;
    ngtcp2_settings settings;
    ngtcp2_transport_params params;
    bq_fill_callbacks(&cb, 1);
    bq_discover(c, cfg, &cb);
    if (bq_apply_settings_and_params(&settings, &params, cfg, now_ns, 1) != 0) {
        bq_set_err(err_buf, err_cap, err_len, "RAND_bytes failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    settings.rand_ctx.native_handle = c;
    params.original_dcid = odcid;
    params.original_dcid_present = 1;
    if (secret) {
        params.retry_scid = hd.dcid;
        params.retry_scid_present = 1;
        settings.token = hd.token;
        settings.tokenlen = hd.tokenlen;
        settings.token_type = NGTCP2_TOKEN_TYPE_RETRY;
    }

    ngtcp2_path path;
    path.local.addr = (struct sockaddr *)&c->local_ss;
    path.local.addrlen = c->local_len;
    path.remote.addr = (struct sockaddr *)&c->remote_ss;
    path.remote.addrlen = c->remote_len;
    path.user_data = NULL;

    int rv = ngtcp2_conn_server_new(
        &c->conn,
        &hd.scid,
        &scid,
        &path,
        hd.version,
        &cb,
        &settings,
        &params,
        NULL,
        c
    );
    if (rv != 0) {
        bq_set_err(err_buf, err_cap, err_len, ngtcp2_strerror(rv));
        blood_quic_conn_free(c);
        return NULL;
    }
    if (c->rng_failed) {
        bq_set_err(err_buf, err_cap, err_len, "RAND_bytes failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    ngtcp2_conn_set_tls_native_handle(c->conn, c->ossl_ctx);
    if (cfg->keep_alive_ns > 0) {
        ngtcp2_conn_set_keep_alive_timeout(c->conn, cfg->keep_alive_ns);
    }

    /* Immediately feed the Initial packet that opened the connection */
    ngtcp2_pkt_info pi;
    memset(&pi, 0, sizeof(pi));
    int read_rv = bq_read_pkt(c, &path, &pi, initial_pkt, initial_len, now_ns);
    if (bq_transport_error(c) != BQ_OK) {
        bq_set_err(err_buf, err_cap, err_len, c->rng_failed ? "RAND_bytes failed" : "client ALPN verification failed");
        blood_quic_conn_free(c);
        return NULL;
    }
    if (read_rv != 0) {
        bq_set_err(err_buf, err_cap, err_len, ngtcp2_strerror(read_rv));
        blood_quic_conn_free(c);
        return NULL;
    }
    ngtcp2_conn_info ci;
    memset(&ci, 0, sizeof(ci));
    ngtcp2_conn_get_conn_info2(c->conn, &ci);
    if (ci.pkt_recv == 0) {
        bq_set_err(err_buf, err_cap, err_len, "initial packet discarded");
        blood_quic_conn_free(c);
        return NULL;
    }
    return c;
}

void *blood_quic_conn_server_new(
    void *tls_ctx_ptr,
    const uint8_t *initial_pkt,
    size_t initial_len,
    const bq_addr *local,
    const bq_addr *remote,
    const bq_transport_cfg *cfg,
    uint64_t now_ns,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    return bq_conn_server(NULL, 0, tls_ctx_ptr, initial_pkt, initial_len, local, remote, cfg, now_ns, err_buf, err_cap, err_len);
}

void *blood_quic_conn_server_retried(
    const uint8_t *secret,
    size_t secret_len,
    void *tls_ctx_ptr,
    const uint8_t *initial_pkt,
    size_t initial_len,
    const bq_addr *local,
    const bq_addr *remote,
    const bq_transport_cfg *cfg,
    uint64_t now_ns,
    uint8_t *err_buf,
    size_t err_cap,
    size_t *err_len
) {
    return bq_conn_server(secret, secret_len, tls_ctx_ptr, initial_pkt, initial_len, local, remote, cfg, now_ns, err_buf, err_cap, err_len);
}

/* Answers a first packet with a Retry and keeps nothing: only who really has the address `remote` can go on. */
int32_t blood_quic_write_retry(
    const uint8_t *secret,
    size_t secret_len,
    const uint8_t *initial_pkt,
    size_t initial_len,
    const bq_addr *remote,
    uint64_t now_ns,
    uint8_t *out,
    size_t out_cap,
    size_t *written_out
) {
    if (!secret || !initial_pkt || !remote || !out || !written_out) return BQ_ERR_INVALID_ARG;
    *written_out = 0;
    ngtcp2_pkt_hd hd;
    struct sockaddr_storage ss;
    socklen_t ss_len = 0;
    if (ngtcp2_accept(&hd, initial_pkt, initial_len) != 0 || hd.version != NGTCP2_PROTO_VER_V1 ||
        bq_addr_to_sockaddr(remote, &ss, &ss_len) != 0) {
        return BQ_ERR_INVALID_ARG;
    }
    ngtcp2_cid scid;
    scid.datalen = BQ_SCID_LEN;
    if (RAND_bytes(scid.data, (int)scid.datalen) != 1) return BQ_ERR_TLS;
    uint8_t token[NGTCP2_CRYPTO_MAX_RETRY_TOKENLEN2];
    ngtcp2_ssize token_len = ngtcp2_crypto_generate_retry_token2(
        token, secret, secret_len, hd.version, (const struct sockaddr *)&ss, ss_len, &scid, &hd.dcid, now_ns);
    if (token_len < 0) return BQ_ERR_TLS;
    ngtcp2_ssize n = ngtcp2_crypto_write_retry(out, out_cap, hd.version, &hd.scid, &scid, &hd.dcid, token, (size_t)token_len);
    if (n < 0) return BQ_ERR_TLS;
    *written_out = (size_t)n;
    return BQ_OK;
}

/* -------------------------------------------------------------------------- */
/* Packet pump (read, write, batch write, expiry, close)                      */
/* -------------------------------------------------------------------------- */

int32_t blood_quic_conn_read_pkt(
    void *ptr,
    const uint8_t *pkt,
    size_t pkt_len,
    const bq_addr *local,
    const bq_addr *remote,
    uint64_t now_ns
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !pkt || pkt_len == 0 || !local || !remote) {
        return BQ_ERR_INVALID_ARG;
    }
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);

    struct sockaddr_storage lss, rss;
    socklen_t llen = 0, rlen = 0;
    if (bq_addr_to_sockaddr(local, &lss, &llen) != 0 ||
        bq_addr_to_sockaddr(remote, &rss, &rlen) != 0) {
        return BQ_ERR_INVALID_ARG;
    }

    ngtcp2_path path;
    path.local.addr = (struct sockaddr *)&lss;
    path.local.addrlen = llen;
    path.remote.addr = (struct sockaddr *)&rss;
    path.remote.addrlen = rlen;
    path.user_data = NULL;

    ngtcp2_pkt_info pi;
    memset(&pi, 0, sizeof(pi));

    ngtcp2_conn_info ci_before;
    memset(&ci_before, 0, sizeof(ci_before));
    ngtcp2_conn_get_conn_info2(c->conn, &ci_before);

    c->read_at = now_ns;
    int rv = bq_read_pkt(c, &path, &pi, pkt, pkt_len, now_ns);
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    if (rv == NGTCP2_ERR_DISCARD_PKT) {
        return BQ_ERR_DISCARD;
    }
    if (rv == 0) {
        ngtcp2_conn_info ci_after;
        memset(&ci_after, 0, sizeof(ci_after));
        ngtcp2_conn_get_conn_info2(c->conn, &ci_after);
        if (ci_after.pkt_recv == ci_before.pkt_recv) {
            return BQ_ERR_DISCARD;
        }
        bq_fit_tx_buf(c, ci_after.cwnd);
        if (c->blocked_head && ngtcp2_conn_get_max_data_left2(c->conn) > 0) {
            bq_wake_blocked_streams(c);
        }
        return BQ_OK;
    }
    if (rv == NGTCP2_ERR_DRAINING || rv == NGTCP2_ERR_CLOSING) {
        if (!c->closed_event_emitted) {
            c->closed_event_emitted = 1;
            const ngtcp2_ccerr *cc = ngtcp2_conn_get_ccerr2(c->conn);
            uint32_t is_app = (cc && cc->type == NGTCP2_CCERR_TYPE_APPLICATION) ? 1u : 0u;
            bq_push_event(c, BQ_EV_CONNECTION_CLOSED, -1, cc ? cc->error_code : 0u, is_app);
        }
    }
    return bq_map_ngtcp2_err(rv);
}

/* A path may stop taking long packets while its address stays: a VPN comes up, a route changes. ngtcp2 learns a path's
 * length only upwards, and what is short still arrives, so nothing would ever time out. So when nothing of a stream's
 * bytes under way is acknowledged for 3 PTO and a second, packets are as short as every path takes them. Each stream by
 * itself: others may get on with short packets. And whatever length they left in: what was lost goes out again in long
 * packets. Ten minutes later (RFC 8899, PMTU_RAISE_TIMER) Ethernet's length is tried again, after ten more the longest.
 * Another path starts anew.
 * note: that is tried with real data, which waits about a second if the path is still short; an own probe would not. */
#define BQ_ETHERNET 1452
#define BQ_LONGER_AFTER (600 * NGTCP2_SECONDS)

static size_t bq_len(const bq_conn *c) {
    size_t len = ngtcp2_conn_get_path_max_tx_udp_payload_size2(c->conn);
    return len < c->most ? len : c->most;
}

static void bq_fit_len(bq_conn *c, uint64_t now_ns) {
    bq_addr to;
    bq_copy_path_remote(ngtcp2_conn_get_path2(c->conn), &to);
    if (memcmp(&to, &c->most_to, sizeof(to)) != 0) {
        c->most_to = to;
        c->most_since = now_ns;
        c->most = (size_t)c->max_tx_udp_payload_size;
        return;
    }
    if (c->most < c->max_tx_udp_payload_size && now_ns >= c->longer_at) {
        c->most = c->most < BQ_ETHERNET ? BQ_ETHERNET : (size_t)c->max_tx_udp_payload_size;
        c->longer_at = now_ns + BQ_LONGER_AFTER;
        c->most_since = now_ns;
    }
    if (now_ns < c->look_at || bq_len(c) <= NGTCP2_MAX_UDP_PAYLOAD_SIZE) return;
    c->look_at = now_ns + 100 * NGTCP2_MILLISECONDS;
    uint64_t wait = 3 * ngtcp2_conn_get_pto2(c->conn);
    if (wait < NGTCP2_SECONDS) wait = NGTCP2_SECONDS;
    if (now_ns < c->most_since + wait) return;
    for (size_t i = 0; i < c->bucket_cap; i++) {
        for (const bq_stream *s = c->buckets[i]; s; s = s->hash_next) {
            if (s->tx_since == 0 || now_ns < s->tx_since + wait) continue;
            c->most = NGTCP2_MAX_UDP_PAYLOAD_SIZE;
            c->longer_at = now_ns + BQ_LONGER_AFTER;
            return;
        }
    }
}

static int32_t bq_write_one_pkt(
    bq_conn *c,
    uint8_t *out,
    size_t out_cap,
    uint64_t now_ns,
    size_t *written_out,
    bq_addr *remote_out
) {
    *written_out = 0;
    if (remote_out) memset(remote_out, 0, sizeof(*remote_out));
    if (ngtcp2_conn_in_closing_period2(c->conn) || ngtcp2_conn_in_draining_period2(c->conn)) {
        return BQ_OK;
    }

    size_t pkt_cap = out_cap;
    if (pkt_cap > c->max_tx_udp_payload_size) {
        pkt_cap = (size_t)c->max_tx_udp_payload_size;
    }
    if (pkt_cap > c->most) pkt_cap = c->most;
    if (pkt_cap < NGTCP2_MAX_UDP_PAYLOAD_SIZE) {
        return BQ_ERR_BUF_TOO_SMALL;
    }

    ngtcp2_path_storage ps;
    ngtcp2_path_storage_zero(&ps);
    ngtcp2_pkt_info pi;
    memset(&pi, 0, sizeof(pi));

    /* Emit queued unreliable datagrams first once handshake is complete */
    if (c->handshake_completed && c->dgram_tx_head) {
        bq_dgram_node *dn = c->dgram_tx_head;
        int accepted = 0;
        ngtcp2_ssize nwrite = ngtcp2_conn_write_datagram(
            c->conn,
            &ps.path,
            &pi,
            out,
            pkt_cap,
            &accepted,
            NGTCP2_WRITE_DATAGRAM_FLAG_NONE,
            c->next_dgram_id,
            dn->data,
            dn->len,
            now_ns
        );
        if (accepted) {
            c->next_dgram_id++;
            c->dgram_tx_head = dn->next;
            if (!c->dgram_tx_head) c->dgram_tx_tail = NULL;
            free(dn);
            c->dgram_tx_count--;
        }
        if (nwrite > 0) {
            *written_out = (size_t)nwrite;
            bq_copy_path_remote(&ps.path, remote_out);
            return BQ_OK;
        }
        if (nwrite < 0) {
            return bq_map_ngtcp2_err((int)nwrite);
        }
        /* nwrite == 0: congestion limited or waiting, fall through */
    }

    int coalescing = 0;
    for (;;) {
        /* ngtcp2 cannot see that a stream has more to send than the peer takes. CUBIC must not grow its window then. */
        uint32_t held = c->bbr && c->blocked_head ? NGTCP2_WRITE_STREAM_FLAG_HELD : NGTCP2_WRITE_STREAM_FLAG_NONE;
        bq_stream *s = c->handshake_completed ? c->writable_head : NULL;
        if (!s) {
            ngtcp2_ssize nwrite = ngtcp2_conn_writev_stream(
                c->conn,
                &ps.path,
                &pi,
                out,
                pkt_cap,
                NULL,
                held,
                -1,
                NULL,
                0,
                now_ns
            );
            if (nwrite < 0) {
                return bq_map_ngtcp2_err((int)nwrite);
            }
            *written_out = (size_t)nwrite;
            if (nwrite > 0) bq_copy_path_remote(&ps.path, remote_out);
            return BQ_OK;
        }

        /* Build up to 4 iovecs from s->tx_send_chunk */
        ngtcp2_vec vecs[4];
        size_t vec_cnt = 0;
        size_t total_vec = 0;
        while (s->tx_send_chunk && s->tx_send_pos == s->tx_send_chunk->len && s->tx_send_chunk->next) {
            s->tx_send_chunk = s->tx_send_chunk->next;
            s->tx_send_pos = 0;
        }
        bq_chunk *ch = s->tx_send_chunk;
        uint32_t pos = s->tx_send_pos;
        while (ch && vec_cnt < 4u) {
            if (ch->len > pos) {
                vecs[vec_cnt].base = ch->data + pos;
                vecs[vec_cnt].len = ch->len - pos;
                total_vec += vecs[vec_cnt].len;
                vec_cnt++;
            }
            ch = ch->next;
            pos = 0;
        }

        uint32_t flags = NGTCP2_WRITE_STREAM_FLAG_NONE;
        int sends_fin = (s->tx_fin_queued && !s->tx_fin_sent && total_vec == s->tx_unsent);
        if (sends_fin) {
            flags |= NGTCP2_WRITE_STREAM_FLAG_FIN;
        }
        if (s->w_next != NULL && total_vec < 1024u) {
            flags |= NGTCP2_WRITE_STREAM_FLAG_MORE;
        }

        ngtcp2_ssize wdatalen = -1;
        ngtcp2_ssize nwrite = ngtcp2_conn_writev_stream(
            c->conn,
            &ps.path,
            &pi,
            out,
            pkt_cap,
            &wdatalen,
            flags,
            s->id,
            vec_cnt > 0 ? vecs : NULL,
            vec_cnt,
            now_ns
        );

        if (wdatalen > 0) {
            size_t adv = (size_t)wdatalen;
            if (adv > s->tx_unsent) adv = s->tx_unsent;
            s->tx_unsent -= adv;
            while (adv > 0 && s->tx_send_chunk) {
                uint32_t avail = s->tx_send_chunk->len - s->tx_send_pos;
                if (adv >= avail) {
                    adv -= avail;
                    if (s->tx_send_chunk->next) {
                        s->tx_send_chunk = s->tx_send_chunk->next;
                        s->tx_send_pos = 0;
                    } else {
                        s->tx_send_pos = s->tx_send_chunk->len;
                    }
                } else {
                    s->tx_send_pos += (uint32_t)adv;
                    adv = 0;
                }
            }
        }
        if (wdatalen >= 0 && sends_fin && s->tx_unsent == 0) {
            s->tx_fin_sent = 1;
        }
        if (wdatalen > 0 && s->tx_since == 0) s->tx_since = now_ns;

        if (nwrite == NGTCP2_ERR_WRITE_MORE) {
            coalescing = 1;
            if (s->tx_unsent == 0 && (!s->tx_fin_queued || s->tx_fin_sent)) {
                bq_writable_remove(c, s);
            } else {
                bq_writable_rotate(c, s);
            }
            continue;
        }
        if (nwrite == NGTCP2_ERR_STREAM_DATA_BLOCKED) {
            bq_blocked_add(c, s);
            continue;
        }
        if (nwrite == NGTCP2_ERR_STREAM_SHUT_WR || nwrite == NGTCP2_ERR_STREAM_NOT_FOUND) {
            s->tx_closed = 1;
            bq_writable_remove(c, s);
            continue;
        }
        if (nwrite < 0) {
            return bq_map_ngtcp2_err((int)nwrite);
        }

        if (s->tx_unsent == 0 && (!s->tx_fin_queued || s->tx_fin_sent)) {
            bq_writable_remove(c, s);
        } else if (wdatalen > 0) {
            bq_writable_rotate(c, s);
        }

        if (nwrite > 0) {
            *written_out = (size_t)nwrite;
            bq_copy_path_remote(&ps.path, remote_out);
            return BQ_OK;
        }

        /* nwrite == 0: finalize if coalescing, else congestion/flow limited */
        if (coalescing) {
            ngtcp2_ssize fin_w = ngtcp2_conn_writev_stream(
                c->conn,
                &ps.path,
                &pi,
                out,
                pkt_cap,
                NULL,
                held,
                -1,
                NULL,
                0,
                now_ns
            );
            if (fin_w < 0) return bq_map_ngtcp2_err((int)fin_w);
            *written_out = (size_t)fin_w;
            if (fin_w > 0) bq_copy_path_remote(&ps.path, remote_out);
            return BQ_OK;
        }
        *written_out = 0;
        return BQ_OK;
    }
}

int32_t blood_quic_conn_write_pkt(
    void *ptr,
    uint8_t *out,
    size_t out_cap,
    uint64_t now_ns,
    size_t *written_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out || !written_out) return BQ_ERR_INVALID_ARG;
    *written_out = 0;
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    bq_fit_len(c, now_ns);
    int32_t rv = bq_write_one_pkt(c, out, out_cap, now_ns, written_out, NULL);
    if (bq_transport_error(c) != BQ_OK) {
        *written_out = 0;
        return bq_transport_error(c);
    }
    if (rv == BQ_OK && *written_out > 0) {
        ngtcp2_conn_update_pkt_tx_time(c->conn, now_ns);
    }
    return rv;
}

int32_t blood_quic_conn_write_batch(
    void *ptr,
    uint8_t *out,
    size_t out_cap,
    uint32_t *pkt_lens,
    size_t max_pkts,
    bq_addr *pkt_remotes,
    size_t pkt_remotes_cap,
    uint64_t now_ns,
    size_t *pkts_out,
    size_t *bytes_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out || !pkt_lens || (pkt_remotes_cap > 0 && !pkt_remotes) ||
        !pkts_out || !bytes_out) {
        return BQ_ERR_INVALID_ARG;
    }
    *pkts_out = 0;
    *bytes_out = 0;
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    if (max_pkts == 0) return BQ_OK;
    bq_fit_len(c, now_ns);

    size_t used = 0;
    size_t count = 0;
    size_t min_space = (size_t)c->max_tx_udp_payload_size;
    if (min_space < NGTCP2_MAX_UDP_PAYLOAD_SIZE) min_space = NGTCP2_MAX_UDP_PAYLOAD_SIZE;

    while (count < max_pkts && (out_cap - used) >= min_space) {
        size_t w = 0;
        bq_addr pkt_remote;
        int want_remote = (pkt_remotes_cap > 0 && count < pkt_remotes_cap);
        int32_t rv = bq_write_one_pkt(
            c,
            out + used,
            out_cap - used,
            now_ns,
            &w,
            want_remote ? &pkt_remote : NULL
        );
        if (bq_transport_error(c) != BQ_OK) rv = bq_transport_error(c);
        if (rv != BQ_OK) {
            if (count > 0) {
                ngtcp2_conn_update_pkt_tx_time(c->conn, now_ns);
                *pkts_out = count;
                *bytes_out = used;
            }
            return rv;
        }
        if (w == 0) break;
        pkt_lens[count] = (uint32_t)w;
        if (want_remote) {
            pkt_remotes[count] = pkt_remote;
        }
        used += w;
        count++;
    }
    if (count > 0) {
        ngtcp2_conn_update_pkt_tx_time(c->conn, now_ns);
    }
    *pkts_out = count;
    *bytes_out = used;
    return BQ_OK;
}

/* How many packets of the path's size may leave at once at the present pace: about a millisecond's worth, and at most 64 KiB.
 * Up to ten, fewer calls to the system are worth more than the exact pace. But on a slower path only an eighth of what the
 * window has left: where a stream begins, all of it would leave in one burst, and what another stream says next would wait
 * for the answer, a whole round trip. */
size_t blood_quic_conn_send_packets(void *ptr) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return 0;
    size_t most = ngtcp2_conn_get_send_quantum2(c->conn), pace = most / bq_len(c);
    uint64_t part = ngtcp2_conn_get_cwnd_left2(c->conn) / 8 / bq_len(c);
    if (part > 10 || most >= 65536) part = 10;
    return pace > part ? pace : (size_t)part;
}

uint64_t blood_quic_conn_expiry(void *ptr) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return UINT64_MAX;
    return ngtcp2_conn_get_expiry2(c->conn);
}

int32_t blood_quic_conn_handle_expiry(void *ptr, uint64_t now_ns) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return BQ_ERR_INVALID_ARG;
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    int rv = ngtcp2_conn_handle_expiry(c->conn, now_ns);
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    if (rv == NGTCP2_ERR_IDLE_CLOSE || rv == NGTCP2_ERR_HANDSHAKE_TIMEOUT) {
        if (!c->closed_event_emitted) {
            c->closed_event_emitted = 1;
            bq_push_event(c, BQ_EV_CONNECTION_CLOSED, -1, 0, 0);
        }
    }
    return bq_map_ngtcp2_err(rv);
}

int32_t blood_quic_conn_close(
    void *ptr,
    uint64_t app_code,
    const uint8_t *reason,
    size_t reason_len,
    uint8_t *out,
    size_t out_cap,
    uint64_t now_ns,
    size_t *written_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out || out_cap < NGTCP2_MAX_UDP_PAYLOAD_SIZE || !written_out) {
        return BQ_ERR_INVALID_ARG;
    }
    *written_out = 0;
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    if (ngtcp2_conn_in_draining_period2(c->conn)) {
        return BQ_OK;
    }
    ngtcp2_ccerr ccerr;
    ngtcp2_ccerr_default(&ccerr);
    /* A handshake that TLS refused: the peer has to hear why. */
    uint8_t alert = ngtcp2_conn_get_tls_alert2(c->conn);
    if (alert != 0) {
        ngtcp2_ccerr_set_tls_alert(&ccerr, alert, reason, reason_len);
    } else {
        ngtcp2_ccerr_set_application_error(&ccerr, app_code, reason, reason_len);
    }

    ngtcp2_path_storage ps;
    ngtcp2_path_storage_zero(&ps);
    ngtcp2_pkt_info pi;
    memset(&pi, 0, sizeof(pi));

    ngtcp2_ssize nwrite = ngtcp2_conn_write_connection_close(
        c->conn,
        &ps.path,
        &pi,
        out,
        out_cap,
        &ccerr,
        now_ns
    );
    if (bq_transport_error(c) != BQ_OK) {
        *written_out = 0;
        return bq_transport_error(c);
    }
    if (nwrite < 0) {
        return bq_map_ngtcp2_err((int)nwrite);
    }
    *written_out = (size_t)nwrite;
    return BQ_OK;
}

/* -------------------------------------------------------------------------- */
/* Connection metadata, stats, key update, SCIDs                              */
/* -------------------------------------------------------------------------- */

void blood_quic_conn_status(void *ptr, bq_conn_status *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return;

    out->handshake_completed = ngtcp2_conn_get_handshake_completed2(c->conn) ? 1u : 0u;
    out->closing = ngtcp2_conn_in_closing_period2(c->conn) ? 1u : 0u;
    out->draining = ngtcp2_conn_in_draining_period2(c->conn) ? 1u : 0u;
    out->closed = (out->closing || out->draining || c->closed_event_emitted) ? 1u : 0u;
    out->streams_bidi_left = ngtcp2_conn_get_streams_bidi_left2(c->conn);
    out->streams_uni_left = ngtcp2_conn_get_streams_uni_left2(c->conn);
    out->max_data_left = ngtcp2_conn_get_max_data_left2(c->conn);

    const ngtcp2_transport_params *rp = ngtcp2_conn_get_remote_transport_params2(c->conn);
    if (rp) {
        out->max_datagram_size = rp->max_datagram_frame_size;
    }

    const ngtcp2_ccerr *cc = ngtcp2_conn_get_ccerr2(c->conn);
    if (cc && (out->closing || out->draining || cc->error_code != 0 || cc->reasonlen > 0)) {
        out->has_close_err = 1u;
        out->close_is_app = (cc->type == NGTCP2_CCERR_TYPE_APPLICATION) ? 1u : 0u;
        out->close_code = cc->error_code;
        out->close_frame_type = cc->frame_type;
    }
}

int32_t blood_quic_conn_alpn(void *ptr, uint8_t *out, size_t out_cap) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->ssl) return 0;
    const unsigned char *alpn = NULL;
    unsigned int alpn_len = 0;
    SSL_get0_alpn_selected(c->ssl, &alpn, &alpn_len);
    if (!alpn || alpn_len == 0) return 0;
    if (alpn_len > out_cap) return BQ_ERR_BUF_TOO_SMALL;
    if (out) memcpy(out, alpn, alpn_len);
    return (int32_t)alpn_len;
}

/* The TLS name of the key exchange both agreed on. */
int32_t blood_quic_conn_group(void *ptr, uint8_t *out, size_t out_cap) {
    bq_conn *c = (bq_conn *)ptr;
    const char *name = c && c->ssl ? SSL_get0_group_name(c->ssl) : NULL;
    if (!name || !out) return 0;
    size_t n = strlen(name);
    if (n > out_cap) return BQ_ERR_BUF_TOO_SMALL;
    memcpy(out, name, n);
    return (int32_t)n;
}

size_t blood_quic_conn_close_reason(void *ptr, uint8_t *out, size_t out_cap) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out || out_cap == 0) return 0;
    const ngtcp2_ccerr *cc = ngtcp2_conn_get_ccerr2(c->conn);
    if (!cc || !cc->reason || cc->reasonlen == 0) return 0;
    size_t n = cc->reasonlen;
    if (n > out_cap) n = out_cap;
    memcpy(out, cc->reason, n);
    return n;
}

void blood_quic_conn_stats(void *ptr, bq_conn_stats *out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return;
    ngtcp2_conn_info ci;
    memset(&ci, 0, sizeof(ci));
    ngtcp2_conn_get_conn_info2(c->conn, &ci);
    out->latest_rtt_ns = ci.latest_rtt;
    out->min_rtt_ns = ci.min_rtt;
    out->smoothed_rtt_ns = ci.smoothed_rtt;
    out->rttvar_ns = ci.rttvar;
    out->cwnd = ci.cwnd;
    out->bytes_in_flight = ci.bytes_in_flight;
    out->pkt_sent = ci.pkt_sent;
    out->bytes_sent = ci.bytes_sent;
    out->pkt_recv = ci.pkt_recv;
    out->bytes_recv = ci.bytes_recv;
    out->pkt_lost = ci.pkt_lost;
    out->bytes_lost = ci.bytes_lost;
}

int32_t blood_quic_conn_remote_params(void *ptr, bq_remote_params *out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out) return BQ_ERR_INVALID_ARG;
    const ngtcp2_transport_params *rp = ngtcp2_conn_get_remote_transport_params2(c->conn);
    if (!rp) return BQ_ERR_INVALID_STATE;
    out->max_idle_timeout_ns = rp->max_idle_timeout;
    out->initial_max_data = rp->initial_max_data;
    out->initial_max_stream_data_bidi_local = rp->initial_max_stream_data_bidi_local;
    out->initial_max_stream_data_bidi_remote = rp->initial_max_stream_data_bidi_remote;
    out->initial_max_stream_data_uni = rp->initial_max_stream_data_uni;
    out->initial_max_streams_bidi = rp->initial_max_streams_bidi;
    out->initial_max_streams_uni = rp->initial_max_streams_uni;
    out->max_udp_payload_size = rp->max_udp_payload_size;
    out->max_datagram_frame_size = rp->max_datagram_frame_size;
    out->active_connection_id_limit = rp->active_connection_id_limit;
    return BQ_OK;
}

int32_t blood_quic_conn_remote_addr(void *ptr, bq_addr *out) {
    if (!out) return BQ_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return BQ_ERR_INVALID_ARG;
    bq_copy_path_remote(ngtcp2_conn_get_path2(c->conn), out);
    return out->family != 0 ? BQ_OK : BQ_ERR_INVALID_STATE;
}

int32_t blood_quic_conn_migrate(void *ptr, const bq_addr *local, const bq_addr *remote, uint64_t now_ns) {
    bq_conn *c = (bq_conn *)ptr;
    /* ngtcp2 asserts on a server: only a client may move. */
    if (!c || !c->conn || c->is_server || !local || !remote) return BQ_ERR_INVALID_ARG;
    struct sockaddr_storage lss, rss;
    socklen_t llen = 0, rlen = 0;
    if (bq_addr_to_sockaddr(local, &lss, &llen) != 0 || bq_addr_to_sockaddr(remote, &rss, &rlen) != 0) {
        return BQ_ERR_INVALID_ARG;
    }
    ngtcp2_path path;
    path.local.addr = (struct sockaddr *)&lss;
    path.local.addrlen = llen;
    path.remote.addr = (struct sockaddr *)&rss;
    path.remote.addrlen = rlen;
    path.user_data = NULL;
    return bq_map_ngtcp2_err(ngtcp2_conn_initiate_migration(c->conn, &path, now_ns));
}

int32_t blood_quic_conn_key_update(void *ptr, uint64_t now_ns) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn) return BQ_ERR_INVALID_ARG;
    int rv = ngtcp2_conn_initiate_key_update(c->conn, now_ns);
    return bq_map_ngtcp2_err(rv);
}

size_t blood_quic_conn_scids(void *ptr, uint8_t *out, size_t max_cids, uint8_t *lens_out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out || !lens_out || max_cids == 0) return 0;
    size_t n = ngtcp2_conn_get_scid(c->conn, NULL);
    if (n == 0 || n > SIZE_MAX / sizeof(ngtcp2_cid)) return 0;
    ngtcp2_cid stack_cids[16];
    ngtcp2_cid *cids = n <= 16u ? stack_cids : (ngtcp2_cid *)malloc(n * sizeof(ngtcp2_cid));
    if (!cids) return 0;
    size_t got = ngtcp2_conn_get_scid(c->conn, cids);
    if (got > n) got = n;
    if (got > max_cids) got = max_cids;
    for (size_t i = 0; i < got; i++) {
        size_t len = cids[i].datalen;
        if (len > NGTCP2_MAX_CIDLEN) len = NGTCP2_MAX_CIDLEN;
        lens_out[i] = (uint8_t)len;
        memcpy(out + i * NGTCP2_MAX_CIDLEN, cids[i].data, len);
    }
    if (cids != stack_cids) free(cids);
    return got;
}

/* -------------------------------------------------------------------------- */
/* Streams                                                                    */
/* -------------------------------------------------------------------------- */

int32_t blood_quic_stream_open(void *ptr, uint32_t is_uni, int64_t *stream_id_out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !stream_id_out) return BQ_ERR_INVALID_ARG;
    int64_t sid = -1;
    int rv = is_uni
        ? ngtcp2_conn_open_uni_stream(c->conn, &sid, NULL)
        : ngtcp2_conn_open_bidi_stream(c->conn, &sid, NULL);
    if (rv != 0) return bq_map_ngtcp2_err(rv);
    bq_stream *s = bq_stream_get_or_create(c, sid, NULL);
    if (!s) return BQ_ERR_NOMEM;
    *stream_id_out = sid;
    return BQ_OK;
}

int32_t blood_quic_stream_write(
    void *ptr,
    int64_t stream_id,
    const uint8_t *data,
    size_t len,
    uint32_t fin,
    size_t *written_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !written_out || stream_id < 0 || (len > 0 && !data)) return BQ_ERR_INVALID_ARG;
    *written_out = 0;

    bq_stream *s = bq_stream_find(c, stream_id);
    if (!s) return BQ_ERR_STREAM_NOT_FOUND;
    if (((s->id & 2) != 0 && (uint32_t)(s->id & 1) != c->is_server) ||
        s->tx_closed || s->tx_fin_queued || s->peer_stop_sending) {
        return BQ_ERR_STREAM_STATE;
    }

    size_t avail_cap = (s->tx_unacked < c->max_stream_tx_buf)
        ? (c->max_stream_tx_buf - s->tx_unacked)
        : 0u;
    size_t to_write = len;
    if (to_write > avail_cap) {
        to_write = avail_cap;
        s->tx_write_stalled = 1;
    }

    size_t off = 0;
    while (off < to_write) {
        if (!s->tx_tail || s->tx_tail->len == s->tx_tail->cap) {
            size_t rem = to_write - off;
            size_t hint = s->tx_tail ? (s->tx_tail->cap >= BQ_CHUNK_MED ? BQ_CHUNK_LARGE : BQ_CHUNK_MED) : rem;
            if (rem > hint) hint = rem;
            bq_chunk *ch = bq_chunk_alloc(c, hint);
            if (!ch) return BQ_ERR_NOMEM;
            bq_chunk *prev_tail = s->tx_tail;
            if (prev_tail) {
                prev_tail->next = ch;
            } else {
                s->tx_head = ch;
            }
            s->tx_tail = ch;
            if (!s->tx_send_chunk || (s->tx_send_chunk == prev_tail && s->tx_send_pos == prev_tail->len)) {
                s->tx_send_chunk = ch;
                s->tx_send_pos = 0;
            }
        }
        size_t space = s->tx_tail->cap - s->tx_tail->len;
        size_t take = to_write - off;
        if (take > space) take = space;
        memcpy(s->tx_tail->data + s->tx_tail->len, data + off, take);
        s->tx_tail->len += (uint32_t)take;
        s->tx_unacked += take;
        s->tx_unsent += take;
        off += take;
    }

    if (fin && off == len) {
        s->tx_fin_queued = 1;
    }
    bq_writable_add(c, s);
    *written_out = off;
    return BQ_OK;
}

int32_t blood_quic_stream_readable(
    void *ptr,
    int64_t stream_id,
    size_t *avail_out,
    uint32_t *fin_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !avail_out || !fin_out || stream_id < 0) return BQ_ERR_INVALID_ARG;
    *avail_out = 0;
    *fin_out = 0;
    bq_stream *s = bq_stream_find(c, stream_id);
    if (!s) return BQ_ERR_STREAM_NOT_FOUND;
    *avail_out = s->rx_bytes;
    if (s->rx_bytes == 0) {
        s->readable_notified = 0;
        *fin_out = s->rx_fin ? 1u : 0u;
        if (s->rx_fin) s->rx_fin_delivered = 1;
        if (s->closed && s->rx_fin) {
            if (!s->peer_reset && !s->peer_stop_sending) {
                bq_stream_unlink_and_free(c, s);
            } else {
                bq_tomb_push_or_evict(c, s);
            }
        }
    }
    return BQ_OK;
}

int32_t blood_quic_stream_read(
    void *ptr,
    int64_t stream_id,
    uint8_t *out,
    size_t max_bytes,
    size_t *read_out,
    uint32_t *fin_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !read_out || !fin_out || stream_id < 0) return BQ_ERR_INVALID_ARG;
    *read_out = 0;
    *fin_out = 0;

    bq_stream *s = bq_stream_find(c, stream_id);
    if (!s) return BQ_ERR_STREAM_NOT_FOUND;

    size_t copied = 0;
    while (copied < max_bytes && s->rx_head) {
        bq_chunk *ch = s->rx_head;
        uint32_t avail = ch->len - ch->pos;
        size_t want = max_bytes - copied;
        size_t take = want < avail ? want : avail;
        if (take > 0 && out) {
            memcpy(out + copied, ch->data + ch->pos, take);
        }
        ch->pos += (uint32_t)take;
        copied += take;
        s->rx_bytes -= take;
        if (ch->pos == ch->len) {
            s->rx_head = ch->next;
            if (!s->rx_head) s->rx_tail = NULL;
            bq_chunk_release(c, ch);
        }
    }

    if (copied > 0) {
        ngtcp2_conn_extend_max_offset(c->conn, copied);
        if (!s->rx_fin && !s->peer_reset && !s->closed) {
            (void)ngtcp2_conn_extend_max_stream_offset(c->conn, stream_id, copied);
        }
    }

    if (s->rx_bytes == 0) {
        s->readable_notified = 0;
        s->rx_partial_read = 0;
        *fin_out = s->rx_fin ? 1u : 0u;
        if (s->rx_fin) s->rx_fin_delivered = 1;
        if (s->closed && s->rx_fin) {
            if (!s->peer_reset && !s->peer_stop_sending) {
                bq_stream_unlink_and_free(c, s);
            } else {
                bq_tomb_push_or_evict(c, s);
            }
        }
    } else {
        if (copied > 0) s->rx_partial_read = 1;
        *fin_out = 0u;
    }
    *read_out = copied;
    return BQ_OK;
}

int32_t blood_quic_stream_reset(void *ptr, int64_t stream_id, uint64_t app_code) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || stream_id < 0) return BQ_ERR_INVALID_ARG;
    int rv = ngtcp2_conn_shutdown_stream_write(c->conn, 0, stream_id, app_code);
    if (rv == 0) {
        bq_stream *s = bq_stream_find(c, stream_id);
        if (s) {
            s->tx_closed = 1;
            bq_stream_free_tx(c, s);
        }
    }
    return bq_map_ngtcp2_err(rv);
}

int32_t blood_quic_stream_stop_sending(void *ptr, int64_t stream_id, uint64_t app_code) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || stream_id < 0) return BQ_ERR_INVALID_ARG;
    int rv = ngtcp2_conn_shutdown_stream_read(c->conn, 0, stream_id, app_code);
    if (rv == 0) {
        bq_stream *s = bq_stream_find(c, stream_id);
        if (s) {
            size_t discarded = bq_stream_free_rx(c, s);
            if (discarded > 0) {
                ngtcp2_conn_extend_max_offset(c->conn, discarded);
            }
            s->rx_discarded = 1;
            s->rx_fin = 1;
            s->rx_fin_delivered = 1;
            if (s->closed && !s->peer_reset && !s->peer_stop_sending) {
                bq_stream_unlink_and_free(c, s);
            }
        }
    }
    return bq_map_ngtcp2_err(rv);
}

size_t blood_quic_conn_stream_count(void *ptr) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c) return 0;
    return c->stream_count;
}

int32_t blood_quic_stream_state(void *ptr, int64_t stream_id, bq_stream_state *out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || !out || stream_id < 0) return BQ_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    bq_stream *s = bq_stream_find(c, stream_id);
    if (!s) return BQ_ERR_STREAM_NOT_FOUND;
    out->readable_bytes = (uint64_t)s->rx_bytes;
    out->tx_queued_bytes = (uint64_t)s->tx_unacked;
    out->tx_writable_bytes = (s->tx_closed || s->tx_fin_queued || s->tx_unacked >= c->max_stream_tx_buf)
        ? 0u
        : (uint64_t)(c->max_stream_tx_buf - s->tx_unacked);
    out->peer_reset_code = s->peer_reset_code;
    out->peer_stop_sending_code = s->peer_stop_sending_code;
    out->rx_fin = s->rx_fin;
    out->tx_fin_queued = s->tx_fin_queued;
    out->tx_fin_sent = s->tx_fin_sent;
    out->peer_reset = s->peer_reset;
    out->peer_stop_sending = s->peer_stop_sending;
    out->closed = s->closed;
    return BQ_OK;
}

/* -------------------------------------------------------------------------- */
/* Events, datagrams, stateless version negotiation, UDP socket tuning        */
/* -------------------------------------------------------------------------- */

int32_t blood_quic_conn_next_event(void *ptr, bq_event *out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !out) return BQ_ERR_INVALID_ARG;
    if (c->ev_len == 0) {
        if (c->ev_cap > 256u) {
            bq_event *shrunk = (bq_event *)malloc(64u * sizeof(bq_event));
            if (shrunk) {
                free(c->events);
                c->events = shrunk;
                c->ev_cap = 64u;
                c->ev_head = 0;
            }
        }
        return 0;
    }
    *out = c->events[c->ev_head];
    c->ev_head = (c->ev_head + 1u) % c->ev_cap;
    c->ev_len--;
    if (c->ev_len == 0 && c->ev_cap > 256u) {
        bq_event *shrunk = (bq_event *)malloc(64u * sizeof(bq_event));
        if (shrunk) {
            free(c->events);
            c->events = shrunk;
            c->ev_cap = 64u;
            c->ev_head = 0;
        }
    }
    return 1;
}

int32_t blood_quic_dgram_send(void *ptr, const uint8_t *data, size_t len) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !c->conn || (len > 0 && !data)) return BQ_ERR_INVALID_ARG;
    const ngtcp2_transport_params *rp = ngtcp2_conn_get_remote_transport_params2(c->conn);
    if (!rp || rp->max_datagram_frame_size == 0) {
        return BQ_ERR_INVALID_STATE;
    }
    if (len > rp->max_datagram_frame_size || len > c->max_tx_udp_payload_size) {
        return BQ_ERR_INVALID_ARG;
    }
    if (c->dgram_tx_count >= BQ_MAX_DGRAM_QUEUE) {
        return BQ_ERR_WOULD_BLOCK;
    }
    bq_dgram_node *node = (bq_dgram_node *)malloc(sizeof(*node) + len);
    if (!node) return BQ_ERR_NOMEM;
    node->next = NULL;
    node->len = len;
    if (len > 0) memcpy(node->data, data, len);
    if (c->dgram_tx_tail) {
        c->dgram_tx_tail->next = node;
    } else {
        c->dgram_tx_head = node;
    }
    c->dgram_tx_tail = node;
    c->dgram_tx_count++;
    return BQ_OK;
}

int32_t blood_quic_dgram_recv(void *ptr, uint8_t *out, size_t out_cap, size_t *len_out) {
    bq_conn *c = (bq_conn *)ptr;
    if (!c || !len_out) return BQ_ERR_INVALID_ARG;
    *len_out = 0;
    bq_dgram_node *dn = c->dgram_rx_head;
    if (!dn) {
        c->dgram_rx_notified = 0;
        return 0;
    }
    if (dn->len > out_cap) {
        *len_out = dn->len;
        return BQ_ERR_BUF_TOO_SMALL;
    }
    if (dn->len > 0 && out) {
        memcpy(out, dn->data, dn->len);
    }
    *len_out = dn->len;
    c->dgram_rx_head = dn->next;
    if (!c->dgram_rx_head) {
        c->dgram_rx_tail = NULL;
        c->dgram_rx_notified = 0;
    }
    free(dn);
    c->dgram_rx_count--;
    return 1;
}

int32_t blood_quic_write_version_neg(
    const uint8_t *dcid,
    size_t dcid_len,
    const uint8_t *scid,
    size_t scid_len,
    uint8_t *out,
    size_t out_cap,
    size_t *written_out
) {
    if (!out || !written_out || dcid_len > NGTCP2_MAX_CIDLEN || scid_len > NGTCP2_MAX_CIDLEN) {
        return BQ_ERR_INVALID_ARG;
    }
    *written_out = 0;
    uint8_t rand_byte = 0;
    if (RAND_bytes(&rand_byte, 1) != 1) {
        return BQ_ERR_INTERNAL;
    }
    const uint32_t sv[1] = { NGTCP2_PROTO_VER_V1 };
    ngtcp2_ssize n = ngtcp2_pkt_write_version_negotiation(
        out,
        out_cap,
        rand_byte,
        dcid,
        dcid_len,
        scid,
        scid_len,
        sv,
        1u
    );
    if (n < 0) return bq_map_ngtcp2_err((int)n);
    *written_out = (size_t)n;
    return BQ_OK;
}

/* Who is at the other end of a TCP connection. */
int32_t blood_quic_peer_of_fd(int32_t fd, bq_addr *out) {
    if (!out) return BQ_ERR_INVALID_ARG;
    memset(out, 0, sizeof(*out));
    struct sockaddr_storage ss;
    socklen_t len = sizeof(ss);
    if (getpeername(fd, (struct sockaddr *)&ss, &len) != 0) return BQ_ERR_INVALID_STATE;
    bq_sockaddr_to_addr((const struct sockaddr *)&ss, len, out);
    return out->family != 0 ? BQ_OK : BQ_ERR_INVALID_STATE;
}

/* No packet is cut in pieces on its way, so that a long one arrives only where the path takes it whole. As far as
 * the system can: without it packets still arrive, in pieces. */
void blood_quic_whole_udp_fd(int32_t fd) {
    int on = 1;
#if defined(__APPLE__)
    (void)setsockopt(fd, IPPROTO_IP, IP_DONTFRAG, &on, sizeof(on));
    (void)setsockopt(fd, IPPROTO_IPV6, IPV6_DONTFRAG, &on, sizeof(on));
#elif defined(__linux__)
    /* PROBE: the kernel's own idea of the path, which anyone's ICMP could shrink, is not asked. */
    on = IP_PMTUDISC_PROBE;
    (void)setsockopt(fd, IPPROTO_IP, IP_MTU_DISCOVER, &on, sizeof(on));
    on = IPV6_PMTUDISC_PROBE;
    (void)setsockopt(fd, IPPROTO_IPV6, IPV6_MTU_DISCOVER, &on, sizeof(on));
#else
    (void)fd; (void)on;
#endif
}

int32_t blood_quic_tune_udp_fd(int32_t fd, uint32_t buf_bytes) {
    if (fd < 0) return BQ_ERR_INVALID_ARG;
    int sz = (buf_bytes > (uint32_t)INT_MAX) ? INT_MAX : (int)buf_bytes;
    /* Best-effort kernel socket buffer sizing; fall back gracefully if capped by OS sysctl. */
    while (sz >= 262144) {
        int r1 = setsockopt(fd, SOL_SOCKET, SO_RCVBUF, &sz, (socklen_t)sizeof(sz));
        int r2 = setsockopt(fd, SOL_SOCKET, SO_SNDBUF, &sz, (socklen_t)sizeof(sz));
        if (r1 == 0 && r2 == 0) return BQ_OK;
        sz /= 2;
    }
    return BQ_OK;
}

/* A UDP socket on the same port as `fd` that talks with `remote` only: the system finds the way once and not for each
 * packet. What `remote` sends comes in there, all else still at `fd`. -1 where it can't be had: `fd` does it all then.
 *
 * It is bound to one address, never to all of them: macOS keeps other users away from a port only if one of the two
 * sockets names an address (in_pcbbind in XNU's bsd/netinet/in_pcb.c). `fd` takes SO_REUSEPORT only while this binds,
 * and only if it names an address itself. */
int32_t blood_quic_udp_beside(int32_t fd, const bq_addr *remote) {
#ifdef __APPLE__
    struct sockaddr_storage to;
    struct sockaddr_in at;
    socklen_t to_len = 0, len = sizeof(at);
    if (!remote || bq_addr_to_sockaddr(remote, &to, &to_len) != 0 || to.ss_family != AF_INET) return -1;
    if (getsockname(fd, (struct sockaddr *)&at, &len) != 0 || at.sin_family != AF_INET || at.sin_port == 0) return -1;
    int on = 1, off = 0;
    int all = at.sin_addr.s_addr == htonl(INADDR_ANY);
    if (all) {
        /* The address that packets to `remote` leave from. */
        struct sockaddr_in me;
        len = sizeof(me);
        int way = socket(AF_INET, SOCK_DGRAM, 0);
        if (way < 0) return -1;
        int known = connect(way, (struct sockaddr *)&to, to_len) == 0 && getsockname(way, (struct sockaddr *)&me, &len) == 0;
        close(way);
        if (!known || me.sin_addr.s_addr == htonl(INADDR_ANY)) return -1;
        at.sin_addr = me.sin_addr;
    }
    int s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s < 0) return -1;
    int ok = fcntl(s, F_SETFD, FD_CLOEXEC) == 0 && fcntl(s, F_SETFL, O_NONBLOCK) == 0
        && setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &on, sizeof(on)) == 0
        && (all || setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &on, sizeof(on)) == 0);
    ok = ok && bind(s, (struct sockaddr *)&at, sizeof(at)) == 0;
    if (!all) (void)setsockopt(fd, SOL_SOCKET, SO_REUSEPORT, &off, sizeof(off));
    if (ok && connect(s, (struct sockaddr *)&to, to_len) == 0) return s;
    close(s);
#else
    (void)fd; (void)remote;
#endif
    return -1;
}

#define BQ_UDP_BATCH_MAX 64u

#ifdef __APPLE__
struct bq_msghdr_x {
    void *msg_name;
    socklen_t msg_namelen;
    struct iovec *msg_iov;
    int msg_iovlen;
    void *msg_control;
    socklen_t msg_controllen;
    int msg_flags;
    size_t msg_datalen;
};
/* Private to Apple, so bound weakly: a macOS without them has to start this program all the same. */
extern ssize_t sendmsg_x(int s, const struct bq_msghdr_x *msgp, unsigned int cnt, int flags) __attribute__((weak_import));
extern ssize_t recvmsg_x(int s, struct bq_msghdr_x *msgp, unsigned int cnt, int flags) __attribute__((weak_import));
#endif

/* One call for each packet: where the system has no call for many, or refuses it. Up to the first that fails. */
int32_t blood_quic_udp_send_each(int32_t fd, const bq_addr *remote, const uint8_t *buf, const uint32_t *lens, size_t count, size_t *sent_out) {
    struct sockaddr_storage ss;
    socklen_t slen = 0;
    *sent_out = 0;
    if (remote->family != 0 && bq_addr_to_sockaddr(remote, &ss, &slen) != 0) return BQ_ERR_INVALID_ARG;
    for (size_t i = 0; i < count; i++) {
        ssize_t n = sendto(fd, buf, lens[i], 0, slen ? (const struct sockaddr *)&ss : NULL, slen);
        if (n < 0 && errno == EMSGSIZE) return *sent_out > 0 ? BQ_OK : BQ_ERR_INVALID_ARG;
        if (n < 0) return (*sent_out > 0 || errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS || errno == EINTR) ? BQ_OK : BQ_ERR_INTERNAL;
        buf += lens[i];
        (*sent_out)++;
    }
    return BQ_OK;
}

int32_t blood_quic_udp_recv_each(int32_t fd, uint8_t *buf, size_t slot_stride, uint32_t *lens_out, bq_addr *addrs_out, size_t max_pkts, size_t *recv_out) {
    for (*recv_out = 0; *recv_out < max_pkts; (*recv_out)++) {
        struct sockaddr_storage from;
        socklen_t flen = (socklen_t)sizeof(from);
        ssize_t n = recvfrom(fd, buf + *recv_out * slot_stride, slot_stride, MSG_DONTWAIT, (struct sockaddr *)&from, &flen);
        /* What came before an error is still good. */
        if (n < 0) return (*recv_out > 0 || errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) ? BQ_OK : BQ_ERR_INTERNAL;
        lens_out[*recv_out] = (uint32_t)n;
        bq_sockaddr_to_addr((const struct sockaddr *)&from, flen, &addrs_out[*recv_out]);
    }
    return BQ_OK;
}

int32_t blood_quic_udp_send_batch(
    int32_t fd,
    const bq_addr *remote,
    const uint8_t *buf,
    const uint32_t *lens,
    size_t count,
    size_t *sent_out
) {
    if (fd < 0 || !remote || !buf || !lens || !sent_out) return BQ_ERR_INVALID_ARG;
    *sent_out = 0;
    if (count == 0) return BQ_OK;
    if (count > BQ_UDP_BATCH_MAX) count = BQ_UDP_BATCH_MAX;

    struct sockaddr_storage ss;
    socklen_t slen = 0;
    void *msg_name = NULL;
    if (remote->family != 0) {
        if (bq_addr_to_sockaddr(remote, &ss, &slen) != 0) return BQ_ERR_INVALID_ARG;
        msg_name = &ss;
    }

#ifdef __APPLE__
    if (!sendmsg_x) return blood_quic_udp_send_each(fd, remote, buf, lens, count, sent_out);
    struct iovec iovs[BQ_UDP_BATCH_MAX];
    struct bq_msghdr_x hdrs[BQ_UDP_BATCH_MAX];
    size_t off = 0;
    for (size_t i = 0; i < count; i++) {
        iovs[i].iov_base = (void *)(buf + off);
        iovs[i].iov_len = lens[i];
        memset(&hdrs[i], 0, sizeof(hdrs[i]));
        hdrs[i].msg_name = msg_name;
        hdrs[i].msg_namelen = slen;
        hdrs[i].msg_iov = &iovs[i];
        hdrs[i].msg_iovlen = 1;
        off += lens[i];
    }
    ssize_t n = sendmsg_x(fd, hdrs, (unsigned int)count, 0);
    if (n < 0) {
        if (errno == ENOSYS || errno == EINVAL) return blood_quic_udp_send_each(fd, remote, buf, lens, count, sent_out);
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS || errno == EINTR) {
            return BQ_OK;
        }
        /* Too long for the path, which says nothing about the socket. */
        return errno == EMSGSIZE ? BQ_ERR_INVALID_ARG : BQ_ERR_INTERNAL;
    }
    *sent_out = (size_t)n;
    return BQ_OK;
#elif defined(__linux__)
    struct iovec iovs[BQ_UDP_BATCH_MAX];
    struct mmsghdr hdrs[BQ_UDP_BATCH_MAX];
    size_t off = 0;
    for (size_t i = 0; i < count; i++) {
        iovs[i].iov_base = (void *)(buf + off);
        iovs[i].iov_len = lens[i];
        memset(&hdrs[i], 0, sizeof(hdrs[i]));
        hdrs[i].msg_hdr.msg_name = msg_name;
        hdrs[i].msg_hdr.msg_namelen = slen;
        hdrs[i].msg_hdr.msg_iov = &iovs[i];
        hdrs[i].msg_hdr.msg_iovlen = 1;
        off += lens[i];
    }
    int n = sendmmsg(fd, hdrs, (unsigned int)count, MSG_DONTWAIT);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == ENOBUFS || errno == EINTR) {
            return BQ_OK;
        }
        return BQ_ERR_INTERNAL;
    }
    *sent_out = (size_t)n;
    return BQ_OK;
#else
    return blood_quic_udp_send_each(fd, remote, buf, lens, count, sent_out);
#endif
}

int32_t blood_quic_udp_recv_batch(
    int32_t fd,
    uint8_t *buf,
    size_t slot_stride,
    uint32_t *lens_out,
    bq_addr *addrs_out,
    size_t max_pkts,
    size_t *recv_out
) {
    if (fd < 0 || !buf || slot_stride == 0 || !lens_out || !addrs_out || !recv_out) {
        return BQ_ERR_INVALID_ARG;
    }
    *recv_out = 0;
    if (max_pkts == 0) return BQ_OK;
    if (max_pkts > BQ_UDP_BATCH_MAX) max_pkts = BQ_UDP_BATCH_MAX;

    struct sockaddr_storage addrs[BQ_UDP_BATCH_MAX];
    struct iovec iovs[BQ_UDP_BATCH_MAX];

#ifdef __APPLE__
    if (!recvmsg_x) return blood_quic_udp_recv_each(fd, buf, slot_stride, lens_out, addrs_out, max_pkts, recv_out);
    struct bq_msghdr_x hdrs[BQ_UDP_BATCH_MAX];
    for (size_t i = 0; i < max_pkts; i++) {
        iovs[i].iov_base = buf + i * slot_stride;
        iovs[i].iov_len = slot_stride;
        memset(&hdrs[i], 0, sizeof(hdrs[i]));
        hdrs[i].msg_name = &addrs[i];
        hdrs[i].msg_namelen = (socklen_t)sizeof(addrs[i]);
        hdrs[i].msg_iov = &iovs[i];
        hdrs[i].msg_iovlen = 1;
    }
    ssize_t n = recvmsg_x(fd, hdrs, (unsigned int)max_pkts, MSG_DONTWAIT);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return BQ_OK;
        if (errno == ENOSYS || errno == EINVAL) return blood_quic_udp_recv_each(fd, buf, slot_stride, lens_out, addrs_out, max_pkts, recv_out);
        return BQ_ERR_INTERNAL;
    }
    for (ssize_t i = 0; i < n; i++) {
        lens_out[i] = (uint32_t)hdrs[i].msg_datalen;
        bq_sockaddr_to_addr((const struct sockaddr *)&addrs[i], hdrs[i].msg_namelen, &addrs_out[i]);
    }
    *recv_out = (size_t)n;
    return BQ_OK;
#elif defined(__linux__)
    struct mmsghdr hdrs[BQ_UDP_BATCH_MAX];
    for (size_t i = 0; i < max_pkts; i++) {
        iovs[i].iov_base = buf + i * slot_stride;
        iovs[i].iov_len = slot_stride;
        memset(&hdrs[i], 0, sizeof(hdrs[i]));
        hdrs[i].msg_hdr.msg_name = &addrs[i];
        hdrs[i].msg_hdr.msg_namelen = (socklen_t)sizeof(addrs[i]);
        hdrs[i].msg_hdr.msg_iov = &iovs[i];
        hdrs[i].msg_hdr.msg_iovlen = 1;
    }
    int n = recvmmsg(fd, hdrs, (unsigned int)max_pkts, MSG_DONTWAIT, NULL);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR) return BQ_OK;
        return BQ_ERR_INTERNAL;
    }
    for (int i = 0; i < n; i++) {
        lens_out[i] = (uint32_t)hdrs[i].msg_len;
        bq_sockaddr_to_addr((const struct sockaddr *)&addrs[i], hdrs[i].msg_hdr.msg_namelen, &addrs_out[i]);
    }
    *recv_out = (size_t)n;
    return BQ_OK;
#else
    return blood_quic_udp_recv_each(fd, buf, slot_stride, lens_out, addrs_out, max_pkts, recv_out);
#endif
}

int32_t blood_quic_conn_recv_udp_batch(
    int32_t fd,
    void *ptr,
    const bq_addr *local,
    uint64_t now_ns,
    size_t max_pkts,
    size_t *read_out
) {
    bq_conn *c = (bq_conn *)ptr;
    if (fd < 0 || !c || !c->conn || !local || !read_out) return BQ_ERR_INVALID_ARG;
    *read_out = 0;
    if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
    if (max_pkts == 0) return BQ_OK;
    if (max_pkts > BQ_UDP_BATCH_MAX) max_pkts = BQ_UDP_BATCH_MAX;

    if (!c->rx_slab || c->rx_slab_pkts < max_pkts) {
        uint8_t *ns = (uint8_t *)realloc(c->rx_slab, max_pkts * 2048u);
        if (!ns) return BQ_ERR_NOMEM;
        c->rx_slab = ns;
        c->rx_slab_pkts = max_pkts;
    }
    uint32_t lens[BQ_UDP_BATCH_MAX];
    bq_addr remotes[BQ_UDP_BATCH_MAX];
    size_t got = 0;
    int32_t rrv = blood_quic_udp_recv_batch(fd, c->rx_slab, 2048u, lens, remotes, max_pkts, &got);
    if (rrv != BQ_OK) return rrv;
    if (got == 0) return BQ_OK;

    struct sockaddr_storage lss;
    socklen_t llen = 0;
    if (bq_addr_to_sockaddr(local, &lss, &llen) != 0) return BQ_ERR_INVALID_ARG;

    struct sockaddr_storage rss;
    socklen_t rlen = 0;
    int has_rss = 0;
    bq_addr last_remote;
    memset(&last_remote, 0, sizeof(last_remote));

    ngtcp2_pkt_info pi;
    memset(&pi, 0, sizeof(pi));
    for (size_t i = 0; i < got; i++) {
        if (lens[i] == 0) continue;
        if (!has_rss || memcmp(&last_remote, &remotes[i], sizeof(bq_addr)) != 0) {
            if (bq_addr_to_sockaddr(&remotes[i], &rss, &rlen) != 0) continue;
            last_remote = remotes[i];
            has_rss = 1;
        }
        ngtcp2_path path;
        path.local.addr = (struct sockaddr *)&lss;
        path.local.addrlen = llen;
        path.remote.addr = (struct sockaddr *)&rss;
        path.remote.addrlen = rlen;
        path.user_data = NULL;
        c->read_at = now_ns;
        int rv = bq_read_pkt(c, &path, &pi, c->rx_slab + i * 2048u, lens[i], now_ns);
        if (bq_transport_error(c) != BQ_OK) return bq_transport_error(c);
        if (rv == 0) {
            (*read_out)++;
        } else if (rv == NGTCP2_ERR_DISCARD_PKT) {
            continue;
        } else {
            if (rv == NGTCP2_ERR_DRAINING || rv == NGTCP2_ERR_CLOSING) {
                if (!c->closed_event_emitted) {
                    c->closed_event_emitted = 1;
                    const ngtcp2_ccerr *cc = ngtcp2_conn_get_ccerr2(c->conn);
                    uint32_t is_app = (cc && cc->type == NGTCP2_CCERR_TYPE_APPLICATION) ? 1u : 0u;
                    bq_push_event(c, BQ_EV_CONNECTION_CLOSED, -1, cc ? cc->error_code : 0u, is_app);
                }
            }
            return bq_map_ngtcp2_err(rv);
        }
    }
    if (*read_out > 0) {
        ngtcp2_conn_info ci;
        memset(&ci, 0, sizeof(ci));
        ngtcp2_conn_get_conn_info2(c->conn, &ci);
        bq_fit_tx_buf(c, ci.cwnd);
    }
    if (*read_out > 0 && c->blocked_head && ngtcp2_conn_get_max_data_left2(c->conn) > 0) {
        bq_wake_blocked_streams(c);
    }
    return BQ_OK;
}