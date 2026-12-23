/*
 * Magic Move -- the phone in your hand plays the sound of Move.
 *
 * web.h serves a page to the phone and gets its motion back; fx.h does it to the sound.
 * Loaded as an effect at the end of the chain, so it hears everything Move plays, after the
 * volume knob. Our own voice therefore has to follow that knob by itself.
 */
#define _GNU_SOURCE
#include "host/audio_fx_api_v2.h"
#define MOVE_INFO_NO_READER
#include "host/move_info.h"
#include "fx.h"
#include "web.h"

/* Exported by Schwung; weak, so an older Schwung without it still loads us. */
extern int schwung_move_info(move_info_t *out, size_t cap) __attribute__((weak));

#define AWAY (RATE / 128)                    /* a second without a word from the phone: it is gone */

static const host_api_v1_t *host;
static struct {
    unsigned block, posts, heard;            /* heard: the block of the last post */
    double beat;
    float master;
} S;

static int here(void) { return S.posts && S.block - S.heard < AWAY; }

/* shortcut: with Link Audio routing on, Schwung runs us before the volume knob, so our voice
 * is turned down twice there. Quiet, never loud. Better when Schwung tells which it is. */
static float volume(void)
{
    move_info_t mi;
    if (!schwung_move_info || !schwung_move_info(&mi, sizeof mi) || !mi.valid || mi.master_db <= -1000) return .1f;
    return mi.master_db <= -69.5f ? 0 : powf(10, fminf(mi.master_db, 0) / 20);
}

static void process(void *i, int16_t *io, int frames)
{
    (void)i;
    unsigned posts = atomic_load(&W.posts);
    if (S.block++ % 16 == 0) S.master = volume();
    if (posts != S.posts) { S.posts = posts; S.heard = S.block; }
    float bpm = host && host->get_bpm ? host->get_bpm() : 120;
    double beat = host && host->get_beat_position ? host->get_beat_position() : -1;
    S.beat = beat >= 0 ? beat : S.beat + frames * (double)(bpm > 0 ? bpm : 120) / 60 / RATE;
    hand_t h = { .pitch = atomic_load(&W.pitch), .theremin = atomic_load(&W.theremin) };
    if (here()) { h.x = atomic_load(&W.x); h.y = atomic_load(&W.y); h.shake = atomic_load(&W.shake); }
    if (h.pitch < 1) h.pitch = 69;
    fx_block(io, frames, h, S.beat, bpm > 0 ? bpm : 120, S.master);
}

static void *create(const char *dir, const char *json)
{
    (void)json;
    memset(&S, 0, sizeof S);
    fx_reset();
    return web_start(dir) ? &S : NULL;
}
static void destroy(void *i) { (void)i; web_stop(); }
static void on_midi(void *i, const uint8_t *m, int len, int source) { (void)i; (void)m; (void)len; (void)source; }

/* ip: "192.168.1.5"; key: "root notes", the notes as bits */
static void set_param(void *i, const char *key, const char *val)
{
    unsigned a, b, c, d;
    (void)i;
    if (!strcmp(key, "ip")) { if (sscanf(val, "%u.%u.%u.%u", &a, &b, &c, &d) == 4 && (a | b | c | d) < 256) atomic_store(&W.ip, a << 24 | b << 16 | c << 8 | d); }
    else if (!strcmp(key, "key")) { if (sscanf(val, "%u %u", &a, &b) == 2 && a < 12 && b < 4096) atomic_store(&W.key, (int)(a * 4096 + b)); }
}
/* "state": the server, is the phone here, theremin, x, y, shake (of 100), pitch (of 10) */
static int get_param(void *i, const char *key, char *buf, int len)
{
    (void)i;
    if (strcmp(key, "state")) return -1;
    int n = snprintf(buf, (size_t)len, "%d %d %d %d %d %d %d", atomic_load(&W.status), here(), atomic_load(&W.theremin), (int)lrintf(atomic_load(&W.x) * 100),
                     (int)lrintf(atomic_load(&W.y) * 100), (int)lrintf(atomic_load(&W.shake) * 100), (int)lrintf(atomic_load(&W.pitch) * 10));
    return n < len ? n : -1;
}

__attribute__((visibility("default")))
audio_fx_api_v2_t *move_audio_fx_init_v2(const host_api_v1_t *h)
{
    static audio_fx_api_v2_t api = { AUDIO_FX_API_VERSION_2, create, destroy, process, set_param, get_param, on_midi };
    host = h;
    return &api;
}
