/* What strangers on the network can send: packets signed and summed right, so they get all the
 * way in, and wrong in every other way. For the address sanitizer. */
#include "../src/magic_move.c"
#include <assert.h>
#include <stdlib.h>
int schwung_move_info(move_info_t *o, size_t cap) { memset(o, 0, cap); return 1; }
static unsigned any(unsigned n) { return (unsigned)rand() % n; }
static void sign(uint8_t *m, size_t n) { put16(m + 2, (unsigned)n + 24 - 20); hmac(m, n, m + n + 4); put16(put16(m + n, 8), 20); }

int main(void)
{
    struct sockaddr_in from = { .sin_family = AF_INET, .sin_port = htons(9), .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    static const uint8_t kinds[] = { 0, 1, 3, 4, 5, 6, 7, 8, 9, 10, 14, 192, 130, 255 };
    int answered = 0, joined = 0;
    srand(7);
    crc_ready();
    mbedtls_entropy_init(&W.entropy); mbedtls_ctr_drbg_init(&W.rng); mbedtls_ssl_config_init(&W.conf); mbedtls_x509_crt_init(&W.crt); mbedtls_pk_init(&W.pk);
    mbedtls_ssl_conf_rng(&W.conf, mbedtls_ctr_drbg_random, &W.rng);
    assert(tls_ready());
    W.fd = socket(AF_INET, SOCK_DGRAM | SOCK_NONBLOCK, 0);

    for (int i = 0; i < 60000; i++) {                              /* on the heap, exactly as long as it is, so one byte too far is seen */
        uint8_t b[400];
        size_t n = 20;
        put32(put16(put16(b, any(20) ? 1 : any(65536)), 0), 0x2112A442);
        for (int k = (int)any(5); k >= 0; k--) {
            char name[80];
            int len = snprintf(name, sizeof name, "%s%.*s", any(6) ? UFRAG ":" : "magic", (int)any(50), "abcdefghijabcdefghijabcdefghijabcdefghijabcdefghijabcdefghij");
            if (any(2)) { put16(put16(b + n, 6), any(8) ? (unsigned)len : any(65536)); memcpy(b + n + 4, name, (size_t)len); n += 4 + (((size_t)len + 3) & ~(size_t)3); }
            else { put16(put16(b + n, any(4) ? 0x24 : any(65536)), any(8) ? 4 : any(65536)); n += 8; }
        }
        sign(b, n);
        if (!any(4)) b[any((unsigned)n + 24)] ^= (uint8_t)(1 << any(8));
        size_t whole = any(8) ? n + 24 : any((unsigned)n + 25);
        uint8_t *m = malloc(whole ? whole : 1);
        memcpy(m, b, whole);
        from.sin_port = htons((uint16_t)(1 + any(12)));
        stun(m, whole, &from);
        free(m);
    }
    for (int i = 0; i < PHONES; i++) { answered += W.p[i].used; assert(W.p[i].paths <= PATHS && strlen(W.p[i].ufrag) < sizeof W.p[i].ufrag); }
    assert(answered == PHONES);

    phone_t *p = &W.p[0];
    for (int i = 0; i < 300000; i++) {
        uint8_t b[600];
        size_t n = 12;
        if (!any(200)) p->joined = (int)any(3);
        put32(put32(put16(put16(b, 5000), 5000), any(5) ? p->ours : 0), 0);
        for (int k = (int)any(4); k >= 0 && n < 440; k--) {
            unsigned len = 4 + any(any(4) ? 40 : 140);
            for (unsigned j = 0; j < len + 3; j++) b[n + j] = (uint8_t)(any(2) ? any(256) : any(2) ? 0 : '0' + any(10));
            b[n] = kinds[any(sizeof kinds)]; if (any(2)) b[n + 1] = 3;
            put16(b + n + 2, any(10) ? len : any(700));
            if (any(3)) put32(b + n + 4, p->last + any(5) - 1);
            n += (len + 3) & ~3u;
        }
        if (!any(10)) n = any((unsigned)n + 1);
        if (n >= 12) { memset(b + 8, 0, 4); uint32_t c = crc(1, b, n); for (int k = 0; k < 4; k++) b[8 + k] = (uint8_t)(c >> (8 * k)); }
        uint8_t *m = malloc(n ? n : 1);
        memcpy(m, b, n);
        sctp(p, m, n);
        free(m);
        joined += p->joined > 0;
        assert(isfinite(W.x) && fabsf(W.x) <= 1 && W.y >= 0 && W.y <= 1 && W.shake >= 0 && W.shake <= 1);
    }
    assert(joined > 1000);

    static const char *bad[] = { "", "x", "1 2 3", "nan 0 0 60 effects", "0 inf 0 60 effects", "0 0 0 60", "0 0 0 60 effects more" };
    motion("0.5 0.5 0.5 60 effects");
    unsigned posts = W.posts;
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) motion(bad[i]);
    assert(W.posts == posts && W.x == .5f);
    motion("9 9 9 999 theremin");
    assert(W.x == 1 && W.y == 1 && W.shake == 1 && W.pitch == 96 && W.theremin);
    for (int i = 0; i < PHONES; i++) forget(&W.p[i]);
    close(W.fd);
    mbedtls_ssl_config_free(&W.conf); mbedtls_x509_crt_free(&W.crt); mbedtls_pk_free(&W.pk); mbedtls_ctr_drbg_free(&W.rng); mbedtls_entropy_free(&W.entropy);
    puts("ok   360000 bad packets: nothing read or written where it should not");
    return 0;
}
