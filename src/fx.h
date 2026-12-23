/*
 * fx.h -- what the motion does to the sound. The same as the page plays on the phone when
 * there is no Move: side to side is a filter, leaning away an echo, shaking a stutter. Or a
 * theremin: side to side is the pitch, leaning away the loudness.
 *
 * With the phone at rest not a single bit of the sound is changed.
 */
#ifndef FX_H
#define FX_H
#include <math.h>
#include <stdint.h>
#include <string.h>

#define RATE     44100
#define ECHO     (2 * RATE)                  /* the longest */
#define CHUNK    16                          /* samples between new filter settings */
#define WAVE     1024

typedef struct { float a, b; } svf_t;        /* a filter's memory */

typedef struct { float x, y, shake, pitch; int theremin; } hand_t;

static struct {
    float x, y, shake, pitch, loud, wet;     /* on their way to where the hand is */
    float gate, master, delay;
    svf_t low[2], high[2];
    float dull[2], turn, wobble, wave[WAVE + 1];
    float echo[ECHO][2];
    int at, quiet;                           /* quiet: samples since anything came out of the echo */
} F;

static void fx_reset(void)
{
    static const float part[] = { 1, .45f, .22f, .1f, .05f, .03f };
    memset(&F, 0, sizeof F);
    F.gate = 1; F.pitch = 69; F.quiet = ECHO;
    for (int i = 0; i <= WAVE; i++)
        for (int h = 0; h < 6; h++) F.wave[i] += part[h] * sinf(2 * (float)M_PI * (h + 1) * i / WAVE) / 1.4f;
}

static inline float svf(svf_t *s, float in, float g, float k, int high)
{
    float a = 1 / (1 + g * (g + k)), v3 = in - s->b, v1 = a * (s->a + g * v3), v2 = s->b + g * v1;
    s->a = 2 * v1 - s->a; s->b = 2 * v2 - s->b;
    return high ? in - k * v1 - v2 : v2;
}
static inline float soft(float v)            /* bends only what would clip */
{
    float a = fabsf(v);
    return a <= .9f ? v : copysignf(.9f + .1f * tanhf((a - .9f) / .1f), v);
}

/* beat: where in the song, or where it would be; master: Move's volume, for what is added */
static void fx_block(int16_t *io, int frames, hand_t h, double beat, float bpm, float master)
{
    const float slow = 1 - expf(-CHUNK / (.025f * RATE)), fast = 1 - expf(-1 / (.003f * RATE)), even = 1 - expf(-1 / (.012f * RATE));
    const float k = 1 / 1.58f, damp = 1 - expf(-2 * (float)M_PI * 2600 / RATE);
    float x = h.theremin ? 0 : h.x, y = h.theremin ? 0 : h.y, shake = h.theremin ? 0 : h.shake, loud = h.theremin ? powf(h.y, 1.4f) : 0;
    float length = .75f * 60 / (bpm > 20 ? bpm : 20) * RATE;
    double part = beat * 4 - floor(beat * 4);                      /* of a sixteenth */
    float shut = shake > 0 && part >= .45 ? 1 - fminf(1, shake * 2) : 1;
    if (length > ECHO - 2) length = ECHO - 2;

    if (fabsf(F.x) < 1e-3f && fabsf(x) < 1e-3f && F.y < 1e-3f && y < 1e-3f && F.loud < 1e-4f && loud < 1e-4f && shut == 1 && F.gate > .9999f && F.quiet > (int)length + frames) {
        F.x = F.y = F.loud = 0; F.gate = 1; F.delay = length; F.pitch = h.pitch; F.master = master;
        return;
    }
    if (!F.delay) F.delay = length;

    for (int from = 0; from < frames; from += CHUNK) {
        F.x += (x - F.x) * slow; F.pitch += (h.pitch - F.pitch) * slow;
        float gl = tanf((float)M_PI * (F.x < 0 ? 18000 * powf(150 / 18000.f, -F.x) : 18000) / RATE);
        float gh = tanf((float)M_PI * (F.x > 0 ? 20 * powf(3500 / 20.f, F.x) : 20) / RATE);
        float wet = fminf(1, fabsf(F.x) * 12), wet0 = F.wet;
        F.wobble += 5.6f * CHUNK / RATE; F.wobble -= floorf(F.wobble);
        float step = 440 * exp2f((F.pitch - 69) / 12 + .0075f * sinf(2 * (float)M_PI * F.wobble)) / RATE * WAVE;
        F.delay += (length - F.delay) * .002f;                     /* the tempo was changed: glide there */

        for (int i = from; i < from + CHUNK && i < frames; i++) {
            float w = wet0 + (wet - wet0) * (float)(i - from + 1) / CHUNK;
            F.gate += (shut - F.gate) * fast; F.y += (y - F.y) * even; F.loud += (loud - F.loud) * even; F.master += (master - F.master) * even;
            F.turn += step; if (F.turn >= WAVE) F.turn -= WAVE;
            int t = (int)F.turn;
            float voice = (F.wave[t] + (F.wave[t + 1] - F.wave[t]) * (F.turn - t)) * F.loud * F.master * .35f;
            float back = (float)F.at - F.delay; if (back < 0) back += ECHO;
            int b0 = (int)back, b1 = b0 + 1 == ECHO ? 0 : b0 + 1;
            float peak = 0;
            for (int c = 0; c < 2; c++) {
                float in = io[i * 2 + c] / 32768.f;
                float f = svf(&F.high[c], svf(&F.low[c], in, gl, k, 0), gh, k, 1);
                float dry = (in + (f - in) * w) * F.gate;
                float e = F.echo[b0][c] + (F.echo[b1][c] - F.echo[b0][c]) * (back - b0);
                F.dull[c] += (e - F.dull[c]) * damp;
                if (fabsf(F.dull[c]) < 1e-9f) F.dull[c] = 0;
                F.echo[F.at][c] = soft(dry * F.y * .9f + voice * .3f + F.dull[c] * (.35f + .45f * F.y));
                peak = fmaxf(peak, fabsf(F.dull[c]));
                io[i * 2 + c] = (int16_t)lrintf(soft(dry + voice + F.dull[c]) * 32767);
            }
            F.quiet = peak > 2e-5f ? 0 : F.quiet < ECHO * 2 ? F.quiet + 1 : F.quiet;
            if (++F.at == ECHO) F.at = 0;
        }
        F.wet = wet;
    }
}
#endif
