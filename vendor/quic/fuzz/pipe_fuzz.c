/* Two ends of TlsPipe talk to each other in memory: random lengths, cuts and room, key updates in the middle,
 * spoiled records, ends that leave early. `pipe_fuzz.sh` builds and runs it under sanitizers.
 *
 *     pipe_fuzz RUNS SEED
 *
 * Run `r` with seed `s` is run 0 with seed `s + r`. The certificate and its key are the ones of conn_tests.blood. */
#include "quic_shim.c"
#include <stdio.h>
static const char CA[] = "-----BEGIN CERTIFICATE-----\n"
                         "MIIBfzCCASagAwIBAgIUVee9IEQwEe3DFxnjiFZKJ7tZuH4wCgYIKoZIzj0EAwIw\n"
                         "HTEbMBkGA1UEAwwSQmxvb2QgUVVJQyBUZXN0IENBMCAXDTI2MTIyMTE5MTExNFoY\n"
                         "DzIxMjYxMTI3MTkxMTE0WjAdMRswGQYDVQQDDBJCbG9vZCBRVUlDIFRlc3QgQ0Ew\n"
                         "WTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAASNPpJSBP6ylLaXpDSwls7QwExyxUaa\n"
                         "pA5W9+EUFukoT/oQYwy/aMOE8T7/uwYwt4wPa7EpDP3vWvTCy1l02ww1o0IwQDAd\n"
                         "BgNVHQ4EFgQU6x5JjbEdtDu5JwArEg3rZKLvzZMwDwYDVR0TAQH/BAUwAwEB/zAO\n"
                         "BgNVHQ8BAf8EBAMCAQYwCgYIKoZIzj0EAwIDRwAwRAIgYgdlb9FRx2bErJ5dG46s\n"
                         "WggNghtTAQnm+eSeRYgLz0kCIDd4n4rglX8Vu/SS0MjasCKXeQXXNmjXjiJw4ztW\n"
                         "WSP9\n"
                         "-----END CERTIFICATE-----\n";
static const char CERT[] = "-----BEGIN CERTIFICATE-----\n"
                           "MIIBlTCCATugAwIBAgIUfBMwtYVAiuBJPX7jv/5mLA/317IwCgYIKoZIzj0EAwIw\n"
                           "HTEbMBkGA1UEAwwSQmxvb2QgUVVJQyBUZXN0IENBMCAXDTI2MTIyMTE5MTExNFoY\n"
                           "DzIxMjYxMTI3MTkxMTE0WjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwWTATBgcqhkjO\n"
                           "PQIBBggqhkjOPQMBBwNCAATUp1hu4aErHAVJ4GO6y7mugkzAaNL+cYZJnkclE8Pr\n"
                           "om+6RGL3AqcwAfRaCzR1x0f304rrE/zGBT2rAc4YrGaGo2AwXjAJBgNVHRMEAjAA\n"
                           "MA4GA1UdDwEB/wQEAwIHgDATBgNVHSUEDDAKBggrBgEFBQcDATAsBgNVHREEJTAj\n"
                           "gglsb2NhbGhvc3SHBH8AAAGHEAAAAAAAAAAAAAAAAAAAAAEwCgYIKoZIzj0EAwID\n"
                           "SAAwRQIgWZ0kB4DxsC4LZZJXdP23iqDNjKlpObrBsVi3DMTgIqECIQDVth1UEkce\n"
                           "Z+lK34vAv7Dnedo/ZJeq0pv7NIOMI52tYQ==\n"
                           "-----END CERTIFICATE-----\n";
static const char KEY[] = "-----BEGIN EC PRIVATE KEY-----\n"
                          "MHcCAQEEINLRTojfHWkezABubbp1m/0IbAOfGiVzC9ietcfPUdJFoAoGCCqGSM49\n"
                          "AwEHoUQDQgAE1KdYbuGhKxwFSeBjusu5roJMwGjS/nGGSZ5HJRPD66JvukRi9wKn\n"
                          "MAH0Wgs0dcdH99OK6xP8xgU9qwHOGKxmhg==\n"
                          "-----END EC PRIVATE KEY-----\n";

/* What the generator goes on from; xorshift64. */
static uint64_t seed;
static uint32_t rnd(uint32_t n) {
    seed ^= seed << 13;
    seed ^= seed >> 7;
    seed ^= seed << 17;
    return (uint32_t)((seed >> 11) % n);
}
#define CHECK(x)                                                                                                     \
    do {                                                                                                             \
        if (!(x)) {                                                                                                  \
            printf("FAILED line %d: %s\n", __LINE__, #x);                                                            \
            exit(1);                                                                                                 \
        }                                                                                                            \
    } while (0)
typedef struct {
    uint8_t *b;
    size_t n, at;
} buf;
static void put(buf *q, const uint8_t *d, size_t n) {
    if (!n) return;
    q->b = realloc(q->b, q->n + n);
    memcpy(q->b + q->n, d, n);
    q->n += n;
}
/* What `who` says at place `i`, so that a byte lost, doubled or moved is seen. */
static uint8_t say(size_t i, int who) { return (uint8_t)((i * 131 + i / 251 + (size_t)who * 77) & 255); }
typedef struct {
    void *p;
    buf heard, wire;
    size_t said, total;
    int who, over, broken, updates;
} end;
/* How much room the caller has. */
static size_t room(void) {
    switch (rnd(5)) {
    case 0:
        return 1 + rnd(4);
    case 1:
        return 1 + rnd(64);
    case 2:
        return 1024;
    case 3:
        return 16384 + rnd(100);
    default:
        return 1 + rnd(70000);
    }
}
/* Buffers are exactly as long as we say, so that one byte too far is seen. */
static void hear(end *e, const uint8_t *d, size_t n) {
    uint8_t *in = malloc(n ? n : 1);
    memcpy(in, d, n);
    size_t at = 0;
    for (;;) {
        size_t cap = room(), used = 0, got = 0, el = 0;
        uint8_t err[64];
        uint8_t *part = malloc(n - at ? n - at : 1);
        memcpy(part, in + at, n - at);
        uint8_t *out = malloc(cap);
        int rc = blood_quic_pipe_open(e->p, part, n - at, &used, out, cap, &got, err, sizeof err, &el);
        CHECK(((bq_pipe *)e->p)->in == NULL && ((bq_pipe *)e->p)->in_len == 0);
        CHECK(used <= n - at && got <= cap && el <= sizeof err);
        put(&e->heard, out, got);
        free(out);
        free(part);
        at += used;
        if (rc == BQ_OK) {
            CHECK(got == cap);
            continue;
        }
        if (rc == BQ_ERR_WOULD_BLOCK) {
            CHECK(at == n);
            break;
        }
        if (rc == BQ_ERR_CLOSING) {
            e->over = 1;
            break;
        }
        CHECK(rc == BQ_ERR_TLS);
        e->broken = 1;
        break;
    }
    free(in);
}
static void speak(end *e) {
    size_t n = e->total - e->said;
    if (n > 60000) n = rnd(60000);
    if (rnd(4) == 0) n = 0;
    uint8_t *d = malloc(n ? n : 1);
    for (size_t i = 0; i < n; i++) d[i] = say(e->said + i, e->who);
    size_t at = 0;
    for (int k = 0;; k++) {
        size_t cap = rnd(2) ? room() : n - at + (n - at) / 512 + 1024, took = 0, made = 0;
        uint8_t *part = malloc(n - at ? n - at : 1);
        memcpy(part, d + at, n - at);
        uint8_t *out = malloc(cap);
        int rc = blood_quic_pipe_seal(e->p, part, n - at, &took, out, cap, &made);
        CHECK(((bq_pipe *)e->p)->out == NULL && took <= n - at && made <= cap);
        put(&e->wire, out, made);
        free(out);
        free(part);
        at += took;
        if (rc == BQ_OK) break;
        if (rc == BQ_ERR_WOULD_BLOCK) continue;
        CHECK(rc == BQ_ERR_TLS);
        e->broken = 1;
        break;
    }
    e->said += at;
    free(d);
}
/* How much arrives at once. Mode 1: byte by byte; mode 2: five, the length of a record's head. */
static size_t cut(int mode) {
    if (mode == 1) return 1;
    if (mode == 2) return 5;
    switch (rnd(4)) {
    case 0:
        return 1 + rnd(8);
    case 1:
        return 1 + rnd(1500);
    case 2:
        return 5;
    default:
        return 1 + rnd(70000);
    }
}
/* `spoil`: one piece in so many is changed, made of noise, or given the head of another record. */
static void carry(end *from, end *to, int mode, int spoil) {
    size_t left = from->wire.n - from->wire.at;
    while (left) {
        size_t n = cut(mode);
        if (n > left) n = left;
        uint8_t *d = malloc(n);
        memcpy(d, from->wire.b + from->wire.at, n);
        if (spoil && rnd((uint32_t)spoil) == 0) {
            int m = rnd(3);
            if (m == 0) d[rnd((uint32_t)n)] ^= (uint8_t)(1 + rnd(255));
            else if (m == 1)
                for (size_t i = 0; i < n; i++) d[i] = (uint8_t)rnd(256);
            else if (n > 4) {
                d[0] = (uint8_t)(20 + rnd(5));
                d[1] = 3;
                d[2] = 3;
                d[3] = (uint8_t)rnd(256);
                d[4] = (uint8_t)rnd(256);
            }
        }
        hear(to, d, n);
        free(d);
        from->wire.at += n;
        left -= n;
        if (rnd(6) == 0) speak(to); /* seals, and lets buffers go, in the middle of a record */
        if (to->broken || to->over) return;
    }
    free(from->wire.b);
    memset(&from->wire, 0, sizeof from->wire);
}
/* A peer that asks for new keys without end, reads no answer, and says a byte in between if it `talks`. */
static void flood(void *st, void *ct, int talks) {
    uint8_t err[256];
    size_t el;
    end c = {0}, s = {0};
    c.total = s.total = 1;
    s.p = blood_quic_pipe_new(st, NULL, 0, 0, err, 256, &el);
    c.p = blood_quic_pipe_new(ct, (const uint8_t *)"localhost", 9, 0, err, 256, &el);
    for (int k = 0; c.heard.n < 1 || s.heard.n < 1; k++) {
        CHECK(k < 100);
        speak(&c);
        carry(&c, &s, 0, 0);
        speak(&s);
        carry(&s, &c, 0, 0);
    }
    int asked = 0;
    while (!s.broken && asked < 1000) {
        uint8_t out[256], in[1] = {7};
        size_t took, made;
        CHECK(blood_quic_pipe_rekey(c.p) == BQ_OK);
        asked++;
        CHECK(blood_quic_pipe_seal(c.p, in, talks ? 1 : 0, &took, out, sizeof out, &made) == BQ_OK);
        hear(&s, out, made);
    }
    CHECK(s.broken && asked == BQ_MOST_UPDATES + 1);
    blood_quic_pipe_free(c.p);
    blood_quic_pipe_free(s.p);
    free(c.heard.b);
    free(s.heard.b);
    free(c.wire.b);
    free(s.wire.b);
}
int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "pipe_fuzz RUNS SEED\n");
        return 2;
    }
    size_t runs = (size_t)atoi(argv[1]), whole = 0, broke = 0, closed = 0, early = 0, peak = 0;
    uint8_t err[256];
    size_t el;
    const uint8_t alpn[] = "\x08http/1.1";
    void *st = blood_quic_tls_server_new((const uint8_t *)CERT, sizeof CERT - 1, (const uint8_t *)KEY, sizeof KEY - 1,
                                         alpn, 9, err, 256, &el);
    void *ct = blood_quic_tls_client_new(alpn, 9, (const uint8_t *)CA, sizeof CA - 1, NULL, 0, 1, err, 256, &el);
    CHECK(st && ct);
    for (size_t r = 0; r < runs; r++) {
        seed = 0x9e3779b97f4a7c15ull * (r + 1 + (size_t)atoi(argv[2]));
        int mode = (int)rnd(6), spoil = rnd(2) ? 0 : 2 + (int)rnd(200), shut = rnd(4) == 0,
            quit = rnd(6) == 0 ? 1 + (int)rnd(12) : 0;
        end c = {0}, s = {0};
        c.who = 1;
        s.who = 2;
        c.total = rnd(3) ? rnd(200000) : rnd(200);
        s.total = rnd(3) ? rnd(200000) : rnd(200);
        if (mode == 1) {
            c.total %= 20000;
            s.total %= 20000;
        }
        s.p = blood_quic_pipe_new(st, NULL, 0, 0, err, 256, &el);
        c.p = blood_quic_pipe_new(ct, (const uint8_t *)"localhost", 9, 0, err, 256, &el);
        CHECK(s.p && c.p);
        for (int k = 0; k < 400; k++) {
            if (quit && k == quit) {
                early++;
                break;
            }
            speak(&c);
            carry(&c, &s, mode, spoil);
            if (s.broken || s.over) break;
            speak(&s);
            carry(&s, &c, mode, spoil);
            if (c.broken || c.over) break;
            end *w = rnd(2) ? &c : &s;
            SSL *ssl = ((bq_pipe *)w->p)->ssl;
            if (rnd(5) == 0 && SSL_is_init_finished(ssl)) {
                ((bq_pipe *)c.p)->updates = ((bq_pipe *)s.p)->updates = 0; /* flood() is about too many */
                SSL_key_update(ssl, rnd(2) ? SSL_KEY_UPDATE_REQUESTED
                                           : SSL_KEY_UPDATE_NOT_REQUESTED); /* as a peer does that asks for it */
                CHECK(SSL_do_handshake(ssl) == 1);
                w->updates++;
            }
            if (c.said == c.total && s.said == s.total && c.heard.n == s.total && s.heard.n == c.total) {
                if (shut && !spoil && SSL_is_init_finished(((bq_pipe *)c.p)->ssl) &&
                    SSL_is_init_finished(((bq_pipe *)s.p)->ssl)) {
                    SSL_shutdown(ssl);
                    speak(w);
                    carry(w, w == &c ? &s : &c, mode, 0);
                    CHECK((w == &c ? &s : &c)->over);
                    closed++;
                }
                break;
            }
        }
        for (size_t i = 0; i < s.heard.n; i++) CHECK(s.heard.b[i] == say(i, 1));
        for (size_t i = 0; i < c.heard.n; i++) CHECK(c.heard.b[i] == say(i, 2));
        /* Whatever comes after the end must not hurt either. */
        if (c.broken || s.broken) {
            broke++;
            CHECK(spoil);
            for (int k = 0; k < 4; k++) {
                uint8_t junk[40];
                for (int i = 0; i < 40; i++) junk[i] = (uint8_t)rnd(256);
                hear(&c, junk, rnd(41));
                hear(&s, junk, rnd(41));
                speak(&c);
                speak(&s);
            }
        } else if (!quit && !spoil) {
            if (c.heard.n != s.total || s.heard.n != c.total)
                printf("run %zu: heard %zu of %zu and %zu of %zu\n", r, c.heard.n, s.total, s.heard.n, c.total);
            CHECK(c.heard.n == s.total && s.heard.n == c.total);
            whole++;
        }
        if (c.updates + s.updates > (int)peak) peak = (size_t)(c.updates + s.updates);
        blood_quic_pipe_free(c.p);
        blood_quic_pipe_free(s.p);
        free(c.heard.b);
        free(s.heard.b);
        free(c.wire.b);
        free(s.wire.b);
    }
    printf("runs %zu whole %zu broken %zu closed %zu left early %zu, up to %zu key updates\n", runs, whole, broke,
           closed, early, peak);
    flood(st, ct, 0);
    flood(st, ct, 1);
    blood_quic_tls_free(st);
    blood_quic_tls_free(ct);
    return 0;
}
