/*
 * web.h -- the phone's side of it: one page over HTTPS, and the motion it sends back.
 *
 * HTTPS, because browsers give motion only to pages that came over it. The certificate is
 * our own, made here, so the phone warns the first time. Plain requests, because Safari
 * refuses WebSockets with such a certificate even after the warning.
 *
 * All of it runs in one thread of its own at normal priority. The audio thread only reads
 * the atomics in W. No signals, no processes, nothing is left when web_stop() returns.
 */
#ifndef WEB_H
#define WEB_H
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>
#include "mbedtls/ctr_drbg.h"
#include "mbedtls/entropy.h"
#include "mbedtls/net_sockets.h"             /* only for its error codes */
#include "mbedtls/oid.h"
#include "mbedtls/pem.h"
#include "mbedtls/pk.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"

#ifndef PORT
#define PORT      7443
#endif
#define CONNS     8
#define REQUEST   4096                       /* bytes, headers and all */
#define BODY      256
#define KEEP      "/data/UserData/schwung/config"     /* outlives updates of the module */

enum { STARTING, LISTENING, NO_PORT, NO_TLS };

typedef struct {
    int fd, up, writes;                      /* up: the handshake is done; writes: it waits to write */
    long at;                                 /* last heard from, in ms */
    int n;
    char in[REQUEST + 1];
    mbedtls_ssl_context ssl;
} conn_t;

static struct {
    _Atomic float x, y, shake, pitch;        /* from the phone: -1 to 1, 0 to 1, 0 to 1, a MIDI note */
    _Atomic int theremin;
    _Atomic unsigned posts;                  /* counts up with every one */
    _Atomic int status, stop, key;           /* key: root * 4096 + the notes in it as bits */
    _Atomic uint32_t ip;                     /* ours, as 4 bytes in order; 0 = not known yet */

    pthread_t thread;
    int started;
    char dir[400], *page;
    size_t page_len;
    conn_t c[CONNS];
    mbedtls_entropy_context entropy;
    mbedtls_ctr_drbg_context rng;
    mbedtls_ssl_config conf;
    mbedtls_x509_crt crt;
    mbedtls_pk_context pk;
} W;

static long now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000L + t.tv_nsec / 1000000; }

/* ---------- the certificate ---------- */
static int load_cert(const char *file, const char *ip)
{
    char buf[4096];
    FILE *f = fopen(file, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, sizeof buf - 1, f), len = strlen(ip);
    fclose(f);
    buf[n] = 0;
    return !strncmp(buf, ip, len) && buf[len] == '\n' &&           /* the first line: the address it is for */
           !mbedtls_x509_crt_parse(&W.crt, (unsigned char *)buf, n + 1) &&
           !mbedtls_pk_parse_key(&W.pk, (unsigned char *)buf, n + 1, NULL, 0, mbedtls_ctr_drbg_random, &W.rng) &&
           !mbedtls_x509_time_is_past(&W.crt.valid_to);
}
static void stamp(char out[16], time_t t) { struct tm m; gmtime_r(&t, &m); strftime(out, 16, "%Y%m%d%H%M%S", &m); }

static int make_cert(const char *file, const char *ip, const uint8_t addr[4])
{
    unsigned char crt[2048], key[1024], serial[16];
    char from[16], to[16];
    mbedtls_x509write_cert w;
    mbedtls_asn1_sequence use = { .buf = { MBEDTLS_ASN1_OID, MBEDTLS_OID_SIZE(MBEDTLS_OID_SERVER_AUTH), (unsigned char *)MBEDTLS_OID_SERVER_AUTH } };
    mbedtls_x509_san_list name = { .node = { .type = MBEDTLS_X509_SAN_DNS_NAME, .san.unstructured_name = { 0, 10, (unsigned char *)"move.local" } } };
    mbedtls_x509_san_list number = { .node = { .type = MBEDTLS_X509_SAN_IP_ADDRESS, .san.unstructured_name = { 0, 4, (unsigned char *)addr } }, .next = &name };
    int bad;

    stamp(from, time(NULL) - 86400);
    stamp(to, time(NULL) + 800L * 86400);                          /* Apple's limit is 825 days */
    mbedtls_x509write_crt_init(&w);
    bad = mbedtls_pk_setup(&W.pk, mbedtls_pk_info_from_type(MBEDTLS_PK_ECKEY)) ||
          mbedtls_ecp_gen_key(MBEDTLS_ECP_DP_SECP256R1, mbedtls_pk_ec(W.pk), mbedtls_ctr_drbg_random, &W.rng) ||
          mbedtls_ctr_drbg_random(&W.rng, serial, sizeof serial);
    serial[0] = (serial[0] & 0x7F) | 1;                            /* positive, and not zero */
    mbedtls_x509write_crt_set_subject_key(&w, &W.pk);
    mbedtls_x509write_crt_set_issuer_key(&w, &W.pk);
    mbedtls_x509write_crt_set_version(&w, MBEDTLS_X509_CRT_VERSION_3);
    mbedtls_x509write_crt_set_md_alg(&w, MBEDTLS_MD_SHA256);
    bad = bad || mbedtls_x509write_crt_set_subject_name(&w, "CN=Magic Move") || mbedtls_x509write_crt_set_issuer_name(&w, "CN=Magic Move") ||
          mbedtls_x509write_crt_set_serial_raw(&w, serial, sizeof serial) || mbedtls_x509write_crt_set_validity(&w, from, to) ||
          mbedtls_x509write_crt_set_basic_constraints(&w, 0, -1) || mbedtls_x509write_crt_set_key_usage(&w, MBEDTLS_X509_KU_DIGITAL_SIGNATURE) ||
          mbedtls_x509write_crt_set_ext_key_usage(&w, &use) || mbedtls_x509write_crt_set_subject_alternative_name(&w, &number) ||
          mbedtls_x509write_crt_pem(&w, crt, sizeof crt, mbedtls_ctr_drbg_random, &W.rng) || mbedtls_pk_write_key_pem(&W.pk, key, sizeof key) ||
          mbedtls_x509_crt_parse(&W.crt, crt, strlen((char *)crt) + 1);
    mbedtls_x509write_crt_free(&w);
    if (bad) return 0;
    int fd = open(file, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    FILE *f = fd < 0 ? NULL : fdopen(fd, "w");
    if (f) { fprintf(f, "%s\n%s%s", ip, crt, key); fclose(f); }     /* not kept: the phone warns once more, no harm */
    mbedtls_platform_zeroize(key, sizeof key);
    return 1;
}

static int tls_ready(uint32_t ip)
{
    uint8_t a[4] = { (uint8_t)(ip >> 24), (uint8_t)(ip >> 16), (uint8_t)(ip >> 8), (uint8_t)ip };
    char text[16], file[440];
    snprintf(text, sizeof text, "%d.%d.%d.%d", a[0], a[1], a[2], a[3]);
    snprintf(file, sizeof file, "%s/magic-move.pem", access(KEEP, W_OK) ? W.dir : KEEP);
    mbedtls_ssl_config_free(&W.conf); mbedtls_ssl_config_init(&W.conf);
    mbedtls_x509_crt_free(&W.crt); mbedtls_x509_crt_init(&W.crt);
    mbedtls_pk_free(&W.pk); mbedtls_pk_init(&W.pk);
    if (!load_cert(file, text)) {
        mbedtls_x509_crt_free(&W.crt); mbedtls_x509_crt_init(&W.crt);
        mbedtls_pk_free(&W.pk); mbedtls_pk_init(&W.pk);
        if (!make_cert(file, text, a)) return 0;
    }
    if (mbedtls_ssl_config_defaults(&W.conf, MBEDTLS_SSL_IS_SERVER, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) return 0;
    mbedtls_ssl_conf_rng(&W.conf, mbedtls_ctr_drbg_random, &W.rng);
    return !mbedtls_ssl_conf_own_cert(&W.conf, &W.crt, &W.pk);
}

/* ---------- connections ---------- */
static int net_send(void *ctx, const unsigned char *b, size_t n)
{
    ssize_t r = send(((conn_t *)ctx)->fd, b, n, MSG_NOSIGNAL);      /* a signal would end Move */
    return r >= 0 ? (int)r : errno == EAGAIN || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_NET_SEND_FAILED;
}
static int net_recv(void *ctx, unsigned char *b, size_t n)
{
    ssize_t r = recv(((conn_t *)ctx)->fd, b, n, 0);
    return r >= 0 ? (int)r : errno == EAGAIN || errno == EINTR ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_NET_RECV_FAILED;
}
static void hang_up(conn_t *c)
{
    if (c->fd < 0) return;
    if (c->up) mbedtls_ssl_close_notify(&c->ssl);
    mbedtls_ssl_free(&c->ssl);
    close(c->fd);
    c->fd = -1;
}
static void answer_call(int door)
{
    int fd = accept4(door, NULL, NULL, SOCK_NONBLOCK | SOCK_CLOEXEC), one = 1;
    if (fd < 0) return;
    conn_t *c = &W.c[0];                     /* a free one, or the one that has been quiet the longest */
    for (int i = 0; i < CONNS; i++) if (W.c[i].fd < 0) { c = &W.c[i]; break; } else if (W.c[i].at < c->at) c = &W.c[i];
    hang_up(c);
    setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    c->fd = fd; c->up = c->writes = c->n = 0; c->at = now_ms();
    mbedtls_ssl_init(&c->ssl);
    if (mbedtls_ssl_setup(&c->ssl, &W.conf)) { hang_up(c); return; }
    mbedtls_ssl_set_bio(&c->ssl, c, net_send, net_recv, NULL);
}

static int say(conn_t *c, const char *b, size_t n)
{
    for (int waits = 0; n;) {
        int r = mbedtls_ssl_write(&c->ssl, (const unsigned char *)b, n);
        if (r > 0) { b += r; n -= (size_t)r; continue; }
        if (r != MBEDTLS_ERR_SSL_WANT_WRITE || ++waits > 40 || atomic_load(&W.stop)) return 0;
        struct pollfd p = { c->fd, POLLOUT, 0 };
        poll(&p, 1, 50);
    }
    return 1;
}
static int reply(conn_t *c, const char *status, const char *type, const char *body, size_t len)
{
    char b[512];
    int n = snprintf(b, sizeof b, "HTTP/1.1 %s\r\nContent-Type: %s\r\nContent-Length: %zu\r\nCache-Control: no-store\r\nX-Content-Type-Options: nosniff\r\n\r\n", status, type, len);
    if (n + len <= sizeof b) { memcpy(b + n, body, len); return say(c, b, (size_t)n + len); }      /* in one packet */
    return say(c, b, (size_t)n) && say(c, body, len);
}

/* "x y shake pitch theremin" */
static int motion(const char *s)
{
    float v[4];
    int n = 0;
    char mode[12] = "";
    if (sscanf(s, "%f %f %f %f %11s%n", &v[0], &v[1], &v[2], &v[3], mode, &n) < 5 || s[n]) return 0;
    for (int i = 0; i < 4; i++) if (!isfinite(v[i])) return 0;
    atomic_store(&W.x, fminf(1, fmaxf(-1, v[0])));
    atomic_store(&W.y, fminf(1, fmaxf(0, v[1])));
    atomic_store(&W.shake, fminf(1, fmaxf(0, v[2])));
    atomic_store(&W.pitch, fminf(96, fmaxf(36, v[3])));
    atomic_store(&W.theremin, !strcmp(mode, "theremin"));
    atomic_fetch_add(&W.posts, 1);
    return 1;
}

/* One whole request, if there is one. 1 = answered, 0 = not all here yet, -1 = hang up. */
static int request(conn_t *c)
{
    c->in[c->n] = 0;
    char *end = strstr(c->in, "\r\n\r\n");
    if (!end) return c->n == REQUEST || (int)strlen(c->in) != c->n ? -1 : 0;
    long len = 0;
    int head = (int)(end - c->in) + 4, ok;
    for (char *l = strstr(c->in, "\r\n"); l && l < end; l = strstr(l + 2, "\r\n"))
        if (!strncasecmp(l + 2, "Content-Length:", 15)) len = strtol(l + 17, NULL, 10);
        else if (!strncasecmp(l + 2, "Transfer-Encoding:", 18)) return -1;
    if (len < 0 || len > BODY || head + len > REQUEST) return -1;
    if (c->n < head + len) return 0;

    char key[24], body[BODY + 1];
    int k = snprintf(key, sizeof key, "%d %d", atomic_load(&W.key) % 4096, atomic_load(&W.key) / 4096);
    memcpy(body, c->in + head, (size_t)len);
    body[len] = 0;
    if (!strncmp(c->in, "POST /m ", 8))
        ok = motion(body) ? reply(c, "200 OK", "text/plain", key, (size_t)k) : reply(c, "400 Bad Request", "text/plain", "", 0);
    else if (!strncmp(c->in, "GET /state ", 11)) ok = reply(c, "200 OK", "text/plain", key, (size_t)k);
    else if (!strncmp(c->in, "GET / ", 6)) ok = reply(c, "200 OK", "text/html; charset=utf-8", W.page, W.page_len);
    else ok = reply(c, "404 Not Found", "text/plain", "", 0);
    c->n -= head + (int)len;
    memmove(c->in, c->in + head + len, (size_t)c->n);
    return ok ? 1 : -1;
}

static void listen_to(conn_t *c)
{
    if (!c->up) {
        int r = mbedtls_ssl_handshake(&c->ssl);
        c->writes = r == MBEDTLS_ERR_SSL_WANT_WRITE;
        if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) return;
        if (r) { hang_up(c); return; }
        c->up = 1;
    }
    for (int turns = 0; turns < 16; turns++) {                     /* the others get theirs too */
        int r = mbedtls_ssl_read(&c->ssl, (unsigned char *)c->in + c->n, (size_t)(REQUEST - c->n));
        if (r == MBEDTLS_ERR_SSL_WANT_READ) return;
        if (r <= 0) { hang_up(c); return; }
        c->n += r;
        c->at = now_ms();
        while (c->n && (r = request(c)))
            if (r < 0) { hang_up(c); return; }
    }
}

/* ---------- the thread ---------- */
static int open_door(void)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_port = htons(PORT), .sin_addr.s_addr = htonl(INADDR_ANY) };
    int one = 1, fd = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    if (!bind(fd, (struct sockaddr *)&a, sizeof a) && !listen(fd, CONNS)) return fd;
    close(fd);
    return -1;
}

static void *web(void *arg)
{
    (void)arg;
    int door = -1;
    uint32_t ip = 0;
    for (int i = 0; i < CONNS; i++) W.c[i].fd = -1;
    mbedtls_entropy_init(&W.entropy); mbedtls_ctr_drbg_init(&W.rng);
    mbedtls_ssl_config_init(&W.conf); mbedtls_x509_crt_init(&W.crt); mbedtls_pk_init(&W.pk);
    int seeded = !mbedtls_ctr_drbg_seed(&W.rng, mbedtls_entropy_func, &W.entropy, NULL, 0);

    while (!atomic_load(&W.stop)) {
        uint32_t want = atomic_load(&W.ip);
        if (want != ip) {                                          /* known at last, or another network */
            for (int i = 0; i < CONNS; i++) hang_up(&W.c[i]);
            if (!seeded || !tls_ready(want)) atomic_store(&W.status, NO_TLS);
            else {
                if (door < 0) door = open_door();
                atomic_store(&W.status, door < 0 ? NO_PORT : LISTENING);
            }
            ip = want;
        }
        struct pollfd p[CONNS + 1];
        p[0] = (struct pollfd){ atomic_load(&W.status) == LISTENING ? door : -1, POLLIN, 0 };
        for (int i = 0; i < CONNS; i++) p[i + 1] = (struct pollfd){ W.c[i].fd, W.c[i].writes ? POLLOUT : POLLIN, 0 };
        if (poll(p, CONNS + 1, 50) < 0 && errno != EINTR) break;
        long t = now_ms();
        for (int i = 0; i < CONNS; i++) {
            if (W.c[i].fd < 0) continue;
            if (p[i + 1].revents || (W.c[i].up && mbedtls_ssl_check_pending(&W.c[i].ssl))) listen_to(&W.c[i]);
            else if (t - W.c[i].at > (W.c[i].up ? 60000 : 10000)) hang_up(&W.c[i]);
        }
        if (p[0].revents) answer_call(door);
    }
    for (int i = 0; i < CONNS; i++) hang_up(&W.c[i]);
    if (door >= 0) close(door);
    mbedtls_ssl_config_free(&W.conf); mbedtls_x509_crt_free(&W.crt); mbedtls_pk_free(&W.pk);
    mbedtls_ctr_drbg_free(&W.rng); mbedtls_entropy_free(&W.entropy);
    return NULL;
}

/* Called where files may be read and threads made, not on the audio thread. */
static int web_start(const char *dir)
{
    char file[440];
    memset(&W, 0, sizeof W);
    snprintf(W.dir, sizeof W.dir, "%s", dir);
    snprintf(file, sizeof file, "%s/page.html", dir);
    FILE *f = fopen(file, "r");
    if (!f) return 0;
    W.page = malloc(65536);
    W.page_len = W.page ? fread(W.page, 1, 65536, f) : 0;
    fclose(f);

    pthread_attr_t a;
    struct sched_param normal = { 0 };
    sigset_t all, was;
    pthread_attr_init(&a);
    pthread_attr_setinheritsched(&a, PTHREAD_EXPLICIT_SCHED);      /* never at the priority of the audio */
    pthread_attr_setschedpolicy(&a, SCHED_OTHER);
    pthread_attr_setschedparam(&a, &normal);
    sigfillset(&all);
    pthread_sigmask(SIG_SETMASK, &all, &was);                      /* Move's signals are Move's */
    W.started = !pthread_create(&W.thread, &a, web, NULL);
    pthread_sigmask(SIG_SETMASK, &was, NULL);
    pthread_attr_destroy(&a);
    return W.started;
}
static void web_stop(void)
{
    atomic_store(&W.stop, 1);
    if (W.started) pthread_join(W.thread, NULL);
    W.started = 0;
    free(W.page);
    W.page = NULL;
}
#endif
