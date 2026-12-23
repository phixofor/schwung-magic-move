/*
 * rtc.h -- the motion of the phone, straight from a page on the web to Move.
 *
 * Browsers give motion only to pages with a real certificate, which Move can't have. So the
 * page lives on the web, and reaches Move over the local network with WebRTC, which asks
 * for no such certificate: the page knows the fingerprint of ours. The code on Move's screen
 * holds the address, and the rest of what WebRTC has to agree on is the same every time, so
 * no server is needed to introduce them.
 *
 * Of WebRTC this is the least that works, for one small text each way:
 *   STUN   the browser asks "are you there?", again and again; we say yes (RFC 8445, ice-lite)
 *   DTLS   the encryption, by Mbed TLS
 *   SCTP   packets of messages (RFC 9260). Only the newest message matters, so nothing is
 *          sent twice, and what was lost is acknowledged like the rest.
 *
 * All of it runs in one thread of its own at normal priority. The audio thread only reads
 * the atomics in W.
 */
#ifndef RTC_H
#define RTC_H
#include <math.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/md.h"
#include "mbedtls/pk.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "cert.h"

#ifndef PORT
#define PORT      7443
#endif
#define UFRAG     "magicmove"                /* as in page.html */
#define PWD       "magicmove-magicmove-magicmove"
#define PHONES    4
#define PATHS     6                          /* addresses one phone may try from */
#define GONE      10000                      /* ms without a word */
#define PACKET    1500

enum { STARTING, LISTENING, NO_PORT, NO_TLS };

typedef struct {
    int used, up;                            /* up: the encryption is agreed on */
    char ufrag[40];                          /* who it is, whatever address it comes from */
    struct sockaddr_in path[PATHS], at;      /* at: where it talks from */
    int paths;
    long heard;
    mbedtls_ssl_context ssl;
    long timer, soon, late;                  /* for Mbed TLS: started, and its two limits; late 0 = off */
    const uint8_t *in;                       /* the packet it is reading */
    size_t left;
    int joined;                              /* SCTP: 1 = greeted, 2 = open */
    uint32_t theirs, ours, last, next;       /* tags; the newest number we got; the next we give */
    int key;                                 /* what we told it last, and when */
    long told;
    long played;                             /* when its hand last came */
} phone_t;

static struct {
    _Atomic float x, y, shake, pitch;        /* from the phone: -1 to 1, 0 to 1, 0 to 1, a MIDI note */
    _Atomic int theremin;
    _Atomic unsigned posts;                  /* counts up with every one */
    _Atomic int status, stop, key;           /* key: root * 4096 + the notes in it as bits */

    pthread_t thread;
    int started, fd;
    phone_t p[PHONES], *player;              /* player: the one that is listened to */
    uint32_t crc[2][256];
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt crt;
    mbedtls_pk_context pk;
} W;

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }
static uint16_t get16(const uint8_t *b) { return (uint16_t)(b[0] << 8 | b[1]); }
static uint32_t get32(const uint8_t *b) { return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3]; }
static uint8_t *put16(uint8_t *b, unsigned v) { b[0] = (uint8_t)(v >> 8); b[1] = (uint8_t)v; return b + 2; }
static uint8_t *put32(uint8_t *b, uint32_t v) { return put16(put16(b, v >> 16), v & 0xFFFF); }

/* the two checksums: 0 = CRC-32 for STUN, 1 = CRC-32C for SCTP */
static void crc_ready(void)
{
    static const uint32_t poly[2] = { 0xEDB88320u, 0x82F63B78u };
    for (int k = 0; k < 2; k++)
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t v = i;
            for (int b = 0; b < 8; b++) v = v & 1 ? v >> 1 ^ poly[k] : v >> 1;
            W.crc[k][i] = v;
        }
}
static uint32_t crc(int k, const uint8_t *b, size_t n) { uint32_t v = ~0u; while (n--) v = v >> 8 ^ W.crc[k][(v ^ *b++) & 255]; return ~v; }

static void send_to(const struct sockaddr_in *a, const uint8_t *b, size_t n) { (void)!sendto(W.fd, b, n, MSG_NOSIGNAL, (const struct sockaddr *)a, sizeof *a); }
static int same(const struct sockaddr_in *a, const struct sockaddr_in *b) { return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port; }

/* ---------- phones ---------- */
static int net_send(void *ctx, const unsigned char *b, size_t n) { send_to(&((phone_t *)ctx)->at, b, n); return (int)n; }     /* lost or not */
static int net_recv(void *ctx, unsigned char *b, size_t n)
{
    phone_t *p = ctx;
    if (!p->left) return MBEDTLS_ERR_SSL_WANT_READ;
    if (n > p->left) n = p->left;
    memcpy(b, p->in, n);
    p->left = 0;                             /* one packet is read at once */
    return (int)n;
}
static void set_timer(void *ctx, uint32_t soon, uint32_t late) { phone_t *p = ctx; p->timer = now_ms(); p->soon = soon; p->late = late; }
static int get_timer(void *ctx) { phone_t *p = ctx; long t = now_ms() - p->timer; return !p->late ? -1 : t >= p->late ? 2 : t >= p->soon ? 1 : 0; }

static void forget(phone_t *p) { if (p->used) mbedtls_ssl_free(&p->ssl); if (W.player == p) W.player = NULL; memset(p, 0, sizeof *p); }

static phone_t *phone_of(const char *ufrag)
{
    phone_t *p = &W.p[0];                    /* that one, or a free one, or the one that has been quiet the longest */
    for (int i = 0; i < PHONES; i++) if (W.p[i].used && !strcmp(W.p[i].ufrag, ufrag)) return &W.p[i];
    for (int i = 0; i < PHONES; i++) if (!W.p[i].used) { p = &W.p[i]; break; } else if (W.p[i].heard < p->heard) p = &W.p[i];
    forget(p);
    p->used = 1;
    snprintf(p->ufrag, sizeof p->ufrag, "%s", ufrag);
    mbedtls_ssl_init(&p->ssl);
    if (mbedtls_ssl_setup(&p->ssl, &W.conf)) { forget(p); return NULL; }
    mbedtls_ssl_set_bio(&p->ssl, p, net_send, net_recv, NULL);
    mbedtls_ssl_set_timer_cb(&p->ssl, p, set_timer, get_timer);
    mbedtls_ssl_set_mtu(&p->ssl, 1200);
    return p;
}

/* ---------- STUN: "are you there?" ---------- */
static void hmac(const uint8_t *b, size_t n, uint8_t out[20]) { mbedtls_md_hmac(mbedtls_md_info_from_type(MBEDTLS_MD_SHA1), (const uint8_t *)PWD, strlen(PWD), b, n, out); }

static void stun(uint8_t *m, size_t n, const struct sockaddr_in *from)
{
    static const size_t me = sizeof UFRAG;   /* with the ':' after it */
    char who[40] = "";
    size_t at = 20, sum = 0;
    if (n < 20 || get16(m) != 1 || get16(m + 2) != n - 20 || get32(m + 4) != 0x2112A442) return;
    for (size_t len; at + 4 <= n; at += 4 + ((len + 3) & ~(size_t)3)) {
        unsigned type = get16(m + at);
        len = get16(m + at + 2);
        if (at + 4 + len > n) return;
        if (type == 6 && len > me && len - me < sizeof who && !memcmp(m + at + 4, UFRAG ":", me)) { memcpy(who, m + at + 4 + me, len - me); who[len - me] = 0; }
        if (type == 8 && len == 20) { sum = at; break; }
    }
    uint8_t want[20], diff = 0, r[72], *b = r;
    if (!*who || !sum) return;
    put16(m + 2, (unsigned)sum + 24 - 20);                         /* signed as if it ended here */
    hmac(m, sum, want);
    for (int i = 0; i < 20; i++) diff |= want[i] ^ m[sum + 4 + i];
    if (diff) return;

    phone_t *p = phone_of(who);
    if (!p) return;
    p->heard = now_ms();
    int k = 0;
    while (k < p->paths && !same(&p->path[k], from)) k++;
    if (k == p->paths) {
        for (int i = 0; i < PHONES; i++) for (int j = 0; j < W.p[i].paths; j++) if (same(&W.p[i].path[j], from)) W.p[i].path[j] = W.p[i].path[--W.p[i].paths];
        if (p->paths == PATHS) memmove(p->path, p->path + 1, sizeof p->path - sizeof p->path[0]), p->paths--;
        p->path[p->paths++] = *from;
    }
    b = put32(put16(put16(b, 0x0101), 12 + 24 + 8), 0x2112A442);   /* yes, and this is where I see you */
    memcpy(b, m + 8, 12); b += 12;
    b = put16(put16(put16(b, 0x20), 8), 1);
    b = put32(put16(b, ntohs(from->sin_port) ^ 0x2112), ntohl(from->sin_addr.s_addr) ^ 0x2112A442);
    put16(r + 2, 12 + 24);
    hmac(r, (size_t)(b - r), want);
    b = put16(put16(b, 8), 20); memcpy(b, want, 20); b += 20;
    put16(r + 2, 12 + 24 + 8);
    uint32_t c = crc(0, r, (size_t)(b - r)) ^ 0x5354554E;
    b = put32(put16(put16(b, 0x8028), 4), c);
    send_to(from, r, (size_t)(b - r));
}

/* ---------- SCTP ---------- */
static void sctp_send(phone_t *p, uint32_t tag, const uint8_t *chunks, size_t n)
{
    uint8_t b[600];
    if (n + 12 > sizeof b) return;
    put32(put32(put16(put16(b, 5000), 5000), tag), 0);
    memcpy(b + 12, chunks, n);
    uint32_t c = crc(1, b, n + 12);
    for (int i = 0; i < 4; i++) b[8 + i] = (uint8_t)(c >> (8 * i));              /* this one is little-endian */
    mbedtls_ssl_write(&p->ssl, b, n + 12);
}

/* "x y shake pitch theremin" */
static void motion(const char *s)
{
    float v[4];
    int n = 0;
    char mode[12] = "";
    if (sscanf(s, "%f %f %f %f %11s%n", &v[0], &v[1], &v[2], &v[3], mode, &n) < 5 || s[n]) return;
    for (int i = 0; i < 4; i++) if (!isfinite(v[i])) return;
    atomic_store(&W.x, fminf(1, fmaxf(-1, v[0])));
    atomic_store(&W.y, fminf(1, fmaxf(0, v[1])));
    atomic_store(&W.shake, fminf(1, fmaxf(0, v[2])));
    atomic_store(&W.pitch, fminf(96, fmaxf(36, v[3])));
    atomic_store(&W.theremin, !strcmp(mode, "theremin"));
    atomic_fetch_add(&W.posts, 1);
}

/* Two hands at once would only fight: the phone that began last plays, until it is quiet for a second. */
static void play(phone_t *p, const char *s)
{
    long t = now_ms();
    if (!W.player || t - p->played > 1000 || t - W.player->played > 1000) W.player = p;
    p->played = t;
    if (p == W.player) motion(s);
}

/* "notes root", for the lines of the theremin; and a sign of life, once a second */
static void tell_key(phone_t *p)
{
    uint8_t b[64], *e = b;
    char s[24];
    p->key = atomic_load(&W.key);
    p->told = now_ms();
    int n = snprintf(s, sizeof s, "%d %d", p->key % 4096, p->key / 4096);
    e = put32(put16(put16(e, 192 << 8), 8), p->next - 1);          /* never mind what was lost before this */
    e = put32(put16(put16(e, 7), 16 + (unsigned)n), p->next++);    /* whole, in any order */
    e = put32(put32(e, 0), 51);                                    /* channel 0; text */
    memcpy(e, s, (size_t)n); e += n;
    while ((e - b) & 3) *e++ = 0;
    sctp_send(p, p->theirs, b, (size_t)(e - b));
}

static void sctp(phone_t *p, const uint8_t *m, size_t n)
{
    uint8_t copy[PACKET], r[256], *e = r;
    int news = 0;
    if (n < 16 || n > sizeof copy) return;
    memcpy(copy, m, n); memset(copy + 8, 0, 4);
    uint32_t c = crc(1, copy, n), tag = get32(m + 4);
    if (m[8] != (c & 255) || m[9] != (c >> 8 & 255) || m[10] != (c >> 16 & 255) || m[11] != c >> 24) return;

    for (size_t at = 12, len; at + 4 <= n; at += (len + 3) & ~(size_t)3) {
        const uint8_t *k = m + at;
        len = get16(k + 2);
        if (len < 4 || at + len > n) return;
        if (k[0] == 1) {                                           /* INIT: a greeting */
            if (tag || at != 12 || len < 20 || !get32(k + 4)) return;
            if (!p->joined || p->theirs != get32(k + 4)) {
                mbedtls_ctr_drbg_random(&W.rng, (uint8_t *)&p->ours, 4); mbedtls_ctr_drbg_random(&W.rng, (uint8_t *)&p->next, 4);
                p->ours |= 1; p->theirs = get32(k + 4); p->last = get32(k + 16) - 1; p->joined = 1;
            }
            e = put32(put32(put16(put16(e, 2 << 8), 36), p->ours), 65536);
            e = put32(put16(put16(e, 1), 1), p->next);
            e = put32(put16(put16(e, 7), 8), 0x4D4D4D4D);          /* the cookie: nothing we need to be reminded of */
            e = put16(put16(e, 0xC000), 4);                        /* we both may skip what was lost */
            put16(r + 2, (unsigned)(e - r));
            sctp_send(p, p->theirs, r, (size_t)(e - r));
            return;
        }
        if (!p->joined || tag != p->ours) return;
        if (k[0] == 10) { sctp_send(p, p->theirs, (const uint8_t[]){ 11, 0, 0, 4 }, 4); p->joined = 2; p->told = 0; }      /* COOKIE ECHO */
        else if (k[0] == 0 && len > 16 && p->joined == 2) {        /* DATA */
            uint32_t number = get32(k + 4);
            news = 1;
            if ((int32_t)(number - p->last) > 0) {
                char s[100];
                p->last = number;                                  /* what came before it and is missing, is old news */
                if ((k[1] & 3) == 3 && len - 16 < sizeof s && !get16(k + 8)) { memcpy(s, k + 16, len - 16); s[len - 16] = 0; play(p, s); }
            }
        } else if (k[0] == 192 && len >= 8) { news = 1; if ((int32_t)(get32(k + 4) - p->last) > 0) p->last = get32(k + 4); }   /* FORWARD TSN */
        else if (k[0] == 4 && len <= 200) { memcpy(r, k, len); r[0] = 5; r[1] = 0; memset(r + len, 0, 3); sctp_send(p, p->theirs, r, (len + 3) & ~(size_t)3); }     /* HEARTBEAT */
        else if (k[0] == 7) sctp_send(p, p->theirs, (const uint8_t[]){ 8, 0, 0, 4 }, 4);        /* SHUTDOWN */
        else if (k[0] == 6) { p->joined = 0; return; }             /* ABORT */
    }
    if (news) {
        e = put32(put32(put16(put16(r, 3 << 8), 16), p->last), 65536);           /* SACK */
        e = put32(e, 0);
        sctp_send(p, p->theirs, r, (size_t)(e - r));
    }
}

/* ---------- DTLS ---------- */
static void secret(phone_t *p, const uint8_t *m, size_t n)       /* n 0: only see to what is late */
{
    uint8_t b[PACKET];
    int r;
    p->in = m; p->left = n;
    if (!p->up) {
        r = mbedtls_ssl_handshake(&p->ssl);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return;
        if (r) { forget(p); return; }                              /* it will ask again */
        p->up = 1;
    }
    for (int i = 0; i < 20; i++) {
        r = mbedtls_ssl_read(&p->ssl, b, sizeof b);
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE || r == MBEDTLS_ERR_SSL_TIMEOUT) return;
        if (r <= 0) { forget(p); return; }
        sctp(p, b, (size_t)r);
    }
}

/* ---------- the thread ---------- */
static int tls_ready(void)
{
    return !mbedtls_ctr_drbg_seed(&W.rng, mbedtls_entropy_func, &W.entropy, NULL, 0) &&
           !mbedtls_x509_crt_parse_der(&W.crt, CERT, sizeof CERT) &&
           !mbedtls_pk_parse_key(&W.pk, CERT_KEY, sizeof CERT_KEY, NULL, 0, mbedtls_ctr_drbg_random, &W.rng) &&
           !mbedtls_ssl_config_defaults(&W.conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_DATAGRAM, MBEDTLS_SSL_PRESET_DEFAULT) &&
           !mbedtls_ssl_conf_own_cert(&W.conf, &W.crt, &W.pk);
}
static int open_door(void)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = htonl(INADDR_ANY) };
    W.fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    return W.fd >= 0 && !bind(W.fd, (struct sockaddr *)&a, sizeof a);
}

static void *rtc(void *arg)
{
    (void)arg;
    uint8_t m[2048];
    crc_ready();
    mbedtls_entropy_init(&W.entropy); mbedtls_ctr_drbg_init(&W.rng);
    mbedtls_ssl_config_init(&W.conf); mbedtls_x509_crt_init(&W.crt); mbedtls_pk_init(&W.pk);
    mbedtls_ssl_conf_rng(&W.conf, mbedtls_ctr_drbg_random, &W.rng);
    atomic_store(&W.status, !tls_ready() ? NO_TLS : !open_door() ? NO_PORT : LISTENING);

    while (!atomic_load(&W.stop)) {
        struct pollfd door = { atomic_load(&W.status) == LISTENING ? W.fd : -1, POLLIN, 0 };
        poll(&door, 1, 50);
        for (int i = 0; door.revents && i < 64; i++) {
            struct sockaddr_in from;
            socklen_t len = sizeof from;
            ssize_t n = recvfrom(W.fd, m, sizeof m, 0, (struct sockaddr *)&from, &len);
            if (n <= 0) break;
            if (m[0] < 4) stun(m, (size_t)n, &from);
            else if (m[0] >= 20 && m[0] < 64)
                for (int k = 0; k < PHONES; k++)
                    for (int j = 0; j < W.p[k].paths; j++)
                        if (same(&W.p[k].path[j], &from)) { W.p[k].at = from; W.p[k].heard = now_ms(); secret(&W.p[k], m, (size_t)n); goto next; }
        next:;
        }
        long t = now_ms();
        for (int i = 0; i < PHONES; i++) {
            phone_t *p = &W.p[i];
            if (!p->used) continue;
            if (t - p->heard > GONE) { forget(p); continue; }
            if (!p->up && get_timer(p) == 2) secret(p, NULL, 0);
            if (p->joined == 2 && (t - p->told > 1000 || p->key != atomic_load(&W.key))) tell_key(p);
        }
    }
    for (int i = 0; i < PHONES; i++) { if (W.p[i].up) mbedtls_ssl_close_notify(&W.p[i].ssl); forget(&W.p[i]); }
    if (W.fd >= 0) close(W.fd);
    mbedtls_ssl_config_free(&W.conf); mbedtls_x509_crt_free(&W.crt); mbedtls_pk_free(&W.pk);
    mbedtls_ctr_drbg_free(&W.rng); mbedtls_entropy_free(&W.entropy);
    return NULL;
}

/* Called where threads may be made, not on the audio thread. */
static int rtc_start(void)
{
    pthread_attr_t a;
    struct sched_param normal = { 0 };
    sigset_t all, was;
    memset(&W, 0, sizeof W);
    W.fd = -1;
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);      /* never at the priority of the audio */
    pthread_attr_setschedpolicy(&a, SCHED_OTHER);
    pthread_attr_setschedparam(&a, &normal);
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &was);                      /* Move's signals are Move's */
    W.started = !pthread_create(&W.thread, &a, rtc, NULL);
    pthread_sigmask(SIG_SETMASK, &was, NULL);
    pthread_attr_destroy(&a);
    return W.started;
}
static void rtc_stop(void)
{
    atomic_store(&W.stop, 1);
    if (W.started) pthread_join(W.thread, NULL);
    W.started = 0;
}
#endif
