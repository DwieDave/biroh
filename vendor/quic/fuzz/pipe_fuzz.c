/* Two ends of TlsPipe talk to each other in memory: random lengths, cuts and room, key updates in the middle,
 * spoiled records, ends that leave early. `pipe_fuzz.sh` builds and runs it under sanitizers.
 *
 *     pipe_fuzz RUNS SEED
 *
 * Then address discovery: a packet's frames with reports among them, whole and cut, and connections in memory that lose,
 * repeat and swap packets, whose reports come, and in whose packets something is planted that no peer of ours sends.
 *
 * Run `r` with seed `s` is run 0 with seed `s + r`. The certificate and its key are the ones of conn_tests.blood. */
/* Before any header, as in the shim. */
#define _GNU_SOURCE
#define __APPLE_USE_RFC_3542
#include <ngtcp2/ngtcp2_crypto.h>
#include <string.h>
/* What the next packet with a short header says instead of what it should, at its start or its end. */
static struct {
    uint8_t b[64];
    size_t n;
    int at_end, done;
} plant;
static int plant_and_encrypt(uint8_t *dest, const ngtcp2_crypto_aead *aead, const ngtcp2_crypto_aead_ctx *ctx, const uint8_t *in, size_t len,
                             const uint8_t *nonce, size_t noncelen, const uint8_t *head, size_t headlen) {
    if (plant.n && !plant.done && !(head[0] & 0x80) && len >= plant.n && dest == in) {
        memset(dest, 0, len);
        memcpy(plant.at_end ? dest + len - plant.n : dest, plant.b, plant.n);
        plant.done = 1;
    }
    return ngtcp2_crypto_encrypt_cb(dest, aead, ctx, in, len, nonce, noncelen, head, headlen);
}
#define ngtcp2_crypto_encrypt_cb plant_and_encrypt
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
/* Frames, written from RFC 9000 and not from the shim's table. */
static void byte(buf *q, uint32_t b) { put(q, &(uint8_t){(uint8_t)b}, 1); }
static void bytes(buf *q, size_t n) {
    while (n--) byte(q, rnd(256));
}
static void num(buf *q, uint64_t v) {
    int least = v < 64 ? 0 : v < 16384 ? 1 : v < 1u << 30 ? 2 : 3, k = least + (int)rnd((uint32_t)(4 - least));
    for (int i = (1 << k) - 1; i >= 0; i--) byte(q, (uint32_t)(v >> 8 * i & 255) | (i == (1 << k) - 1 ? (uint32_t)k << 6 : 0));
}
static void any(buf *q, int n) {
    while (n--) num(q, rnd(4) ? rnd(70000) : (uint64_t)rnd(1u << 30) << 31);
}
static void lump(buf *q) {
    size_t n = rnd(80);
    num(q, n);
    bytes(q, n);
}
/* 1 when it goes to the end of the packet. */
static int frame(buf *q) {
    static const uint8_t with_one[] = {0x10, 0x12, 0x13, 0x14, 0x16, 0x17, 0x19};
    uint32_t n = rnd(5), t;
    switch (rnd(14)) {
    case 0: byte(q, 0); return 0;
    case 1: byte(q, 1); return 0;
    case 2:
        byte(q, t = 2 + rnd(2));
        any(q, 2);
        num(q, n);
        any(q, 1 + 2 * (int)n + (t == 3 ? 3 : 0));
        return 0;
    case 3: byte(q, t = 4 + rnd(2)); any(q, t == 4 ? 3 : 2); return 0;
    case 4: byte(q, 6); any(q, 1); lump(q); return 0;
    case 5: byte(q, 7); lump(q); return 0;
    case 6:
    case 7:
        byte(q, t = 8 + rnd(8));
        any(q, t & 4 ? 2 : 1);
        if (t & 2) lump(q); else bytes(q, rnd(40));
        return !(t & 2);
    case 8: byte(q, with_one[rnd(7)]); any(q, 1); return 0;
    case 9: byte(q, rnd(2) ? 0x11 : 0x15); any(q, 2); return 0;
    case 10: byte(q, 0x18); any(q, 2); byte(q, n = 1 + rnd(20)); bytes(q, n + 16); return 0;
    case 11: byte(q, 0x1a + rnd(2)); bytes(q, 8); return 0;
    case 12: byte(q, t = 0x1c + rnd(2)); any(q, t == 0x1c ? 2 : 1); lump(q); return 0;
    default:
        byte(q, t = rnd(3) ? 0x31 : rnd(2) ? 0x30 : 0x1e);
        if (t == 0x31) lump(q);
        if (t == 0x30) bytes(q, rnd(40));
        return t == 0x30;
    }
}
static bq_addr some_addr(void) {
    bq_addr a = {.port = (uint16_t)rnd(65536), .family = rnd(2) ? 4 : 6};
    for (int i = 0; i < (a.family == 4 ? 4 : 16); i++) a.ip[i] = (uint8_t)rnd(256);
    return a;
}
static void report(buf *q, uint64_t number, const bq_addr *a) {
    put(q, (const uint8_t *)(a->family == 4 ? "\x80\x9f\x81\xa6" : "\x80\x9f\x81\xa7"), 4);
    num(q, number);
    put(q, a->ip, a->family == 4 ? 4 : 16);
    byte(q, a->port >> 8);
    byte(q, a->port & 255);
}
static int same(const bq_addr *a, const bq_addr *b) { return memcmp(a, b, sizeof *a) == 0; }
/* One packet's frames, cut somewhere or not: the reports that are whole are taken, nothing else is touched. */
static void take(void) {
    buf in = {0}, out = {0};
    size_t ends[12] = {0}, from[12] = {0};
    uint64_t numbers[12];
    bq_addr at[12];
    int n = 0;
    for (int k = 1 + (int)rnd(12), last = 0; k > 0 && !last; k--) {
        if (rnd(3)) {
            size_t was = in.n;
            last = frame(&in);
            put(&out, in.b + was, in.n - was);
            continue;
        }
        from[n] = in.n;
        at[n] = some_addr();
        report(&in, numbers[n] = rnd(2) ? rnd(8) : (uint64_t)rnd(1u << 30) << rnd(32), &at[n]);
        ends[n] = in.n;
        byte(&out, 1);
        while (out.n < in.n) byte(&out, 0);
        n++;
    }
    size_t len = rnd(3) ? in.n : rnd((uint32_t)in.n + 1);
    uint8_t *p = malloc(len ? len : 1);
    if (len) memcpy(p, in.b, len);
    bq_conn c = {.report_next = rnd(4)};
    bq_addr want = {0};
    uint64_t next = c.report_next;
    for (int i = 0; i < n && ends[i] <= len; i++) {
        if (numbers[i] < next) continue;
        next = numbers[i] + 1;
        want = at[i];
    }
    bq_take_reports(&c, p, len);
    CHECK(c.report_next == next && same(&c.seen, &want));
    for (size_t i = 0; i < len; i++) {
        int cut = 0;
        for (int k = 0; k < n; k++) cut |= i >= from[k] && i < ends[k] && ends[k] > len;
        CHECK(p[i] == (cut ? in.b[i] : out.b[i]));
    }
    /* Noise, of which much looks like a report. */
    for (size_t i = 0; i < len; i++) p[i] = (uint8_t)(rnd(3) ? "\x80\x9f\x81\xa6\xa7\x00\x01\xff"[rnd(8)] : rnd(256));
    bq_take_reports(&c, p, len);
    free(p);
    free(in.b);
    free(out.b);
}
typedef struct {
    bq_conn *c;
    bq_addr at;
} side;
static uint64_t now;
static int give(side *to, side *from, const uint8_t *d, size_t n) {
    uint8_t *p = malloc(n);
    memcpy(p, d, n);
    int rc = blood_quic_conn_read_pkt(to->c, p, n, &to->at, &from->at, now);
    free(p);
    return rc;
}
/* Five milliseconds: each side sends what it has, and of `bad` packets one is lost, one comes twice and one before the
 * one that was sent first. */
static void pass(side *a, side *b, uint32_t bad) {
    for (int k = 0; k < 2; k++) {
        side *from = k ? b : a, *to = k ? a : b;
        static uint8_t d[64][65536];
        size_t len[64], n = 0;
        while (n < 64) {
            CHECK(blood_quic_conn_write_pkt(from->c, d[n], sizeof d[n], now, &len[n]) == BQ_OK);
            if (!len[n]) break;
            n++;
        }
        for (size_t i = 0; i < n; i++) {
            size_t which = bad && i + 1 < n && rnd(bad) == 0 ? i + 1 : i;
            for (int times = bad && rnd(bad) == 0 ? 0 : bad && rnd(bad) == 0 ? 2 : 1; times > 0; times--) {
                int rc = give(to, from, d[which], len[which]);
                CHECK(rc == BQ_OK || rc == BQ_ERR_DISCARD);
            }
            if (which != i) {
                int rc = give(to, from, d[i], len[i]);
                CHECK(rc == BQ_OK || rc == BQ_ERR_DISCARD);
                i++;
            }
        }
    }
    now += 5000000;
    if (blood_quic_conn_expiry(a->c) <= now) CHECK(blood_quic_conn_handle_expiry(a->c, now) == BQ_OK);
    if (blood_quic_conn_expiry(b->c) <= now) CHECK(blood_quic_conn_handle_expiry(b->c, now) == BQ_OK);
}
static size_t agreed_runs, came, ended;
static void discover(void *st, void *ct) {
    uint8_t err[256], first[2048];
    size_t el, n;
    bq_transport_cfg cfg = {
        .max_idle_timeout_ns = 30000000000, .initial_max_data = 1 << 20, .initial_max_stream_data_uni = 1 << 20, .initial_max_streams_uni = 9,
        .max_udp_payload_size = 1452, .handshake_timeout_ns = 10000000000, .cc_algo = 1, .address_discovery = rnd(4) != 0,
    }, scfg = cfg;
    scfg.address_discovery = rnd(4) != 0;
    int both = cfg.address_discovery && scfg.address_discovery;
    uint32_t bad = rnd(2) ? 0 : 5 + rnd(20);
    side c = {.at = {.ip = {10, 0, 0, 1}, .port = 1, .family = 4}}, s = {.at = {.ip = {10, 0, 0, 2}, .port = 2, .family = 4}};
    now = 1000000000;
    c.c = blood_quic_conn_client_new(ct, (const uint8_t *)"localhost", 9, 0, &c.at, &s.at, &cfg, now, err, 256, &el);
    CHECK(c.c && blood_quic_conn_write_pkt(c.c, first, sizeof first, now, &n) == BQ_OK);
    s.c = blood_quic_conn_server_new(st, first, n, &s.at, &c.at, &scfg, now, err, 256, &el);
    CHECK(s.c);
    CHECK(blood_quic_conn_report(s.c, &c.at) == BQ_ERR_INVALID_STATE);
    for (int k = 0; !c.c->handshake_completed || !s.c->handshake_completed; k++) {
        CHECK(k < 1900);
        pass(&c, &s, bad);
    }
    CHECK((c.c->agreed == 2) == both && (s.c->agreed == 2) == both);
    bq_addr seen = {0}, got;
    for (int k = (int)rnd(5); k > 0; k--) {
        bq_addr at = some_addr();
        CHECK(blood_quic_conn_report(s.c, &at) == (both ? BQ_OK : BQ_ERR_INVALID_STATE));
        CHECK(blood_quic_conn_report(c.c, &at) == BQ_ERR_INVALID_STATE);
        if (both) seen = at;
        for (int i = (int)rnd(3); i > 0; i--) pass(&c, &s, bad);
        if (rnd(4) == 0) blood_quic_conn_key_update(rnd(2) ? c.c : s.c, now);
    }
    for (int k = 0; k < 20 || !same(&c.c->seen, &seen); k++) {
        CHECK(k < 2000);
        pass(&c, &s, bad);
    }
    CHECK(blood_quic_conn_seen(c.c, &got) == (seen.family ? BQ_OK : BQ_ERR_WOULD_BLOCK) && same(&got, &seen));
    agreed_runs += (size_t)both;
    for (int k = 0; k < 400; k++) pass(&c, &s, 0); /* until nothing waits to be acknowledged */
    /* Now one side says what it should not, or a server what ours does not say in this way. */
    int kind = (int)rnd(3), up = rnd(4) == 0;
    side *from = up ? &c : &s, *to = up ? &s : &c;
    buf q = {0};
    uint64_t next = c.c->report_next;
    bq_addr want = seen;
    if (kind == 0) {
        for (int k = 1 + (int)rnd(2); k > 0; k--) {
            uint64_t number = rnd(12);
            bq_addr at = some_addr();
            report(&q, number, &at);
            if (number >= next) next = number + 1, want = at;
        }
    } else {
        bq_addr at = some_addr();
        report(&q, rnd(12), &at);
        if (kind == 1) q.n = 4 + rnd((uint32_t)q.n - 4);
        else
            for (size_t i = 4; i < q.n; i++) q.b[i] = (uint8_t)rnd(256);
    }
    memcpy(plant.b, q.b, q.n);
    plant.n = q.n;
    plant.at_end = kind == 1;
    plant.done = 0;
    free(q.b);
    int64_t id;
    uint8_t text[200] = {0};
    CHECK(blood_quic_stream_open(from->c, 1, &id) == BQ_OK && blood_quic_stream_write(from->c, id, text, sizeof text, 0, &n) == BQ_OK);
    while (!plant.done) CHECK(blood_quic_conn_write_pkt(from->c, first, sizeof first, now, &n) == BQ_OK && n);
    plant.n = 0;
    int rc = give(to, from, first, n);
    if (up || !both || kind == 1) {
        CHECK(rc != BQ_OK && rc != BQ_ERR_DISCARD && same(&c.c->seen, &seen));
        ended++;
    } else if (kind == 0) {
        CHECK(rc == BQ_OK && same(&c.c->seen, &want));
        if (rnd(2)) CHECK(give(to, from, first, n) == BQ_ERR_DISCARD && same(&c.c->seen, &want));
        for (int k = 0; k < 20; k++) pass(&c, &s, bad);
        CHECK(same(&c.c->seen, &want));
        came++;
    }
    blood_quic_conn_free(c.c);
    blood_quic_conn_free(s.c);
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
    for (size_t r = 0; r < runs; r++) {
        seed = 0x9e3779b97f4a7c15ull * (r + 1 + (size_t)atoi(argv[2]));
        for (int k = 0; k < 100; k++) take();
        discover(st, ct);
    }
    printf("address discovery: %zu packets, %zu connections of which %zu agreed, %zu took what was planted, %zu ended on it\n",
           runs * 100, runs, agreed_runs, came, ended);
    blood_quic_tls_free(st);
    blood_quic_tls_free(ct);
    return 0;
}
