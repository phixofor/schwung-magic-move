/* What the hand does to the sound, measured. Runs the real module, without the phone: the
 * values are put where the web thread would put them. */
#include "../src/magic_move.c"
#include <assert.h>
#include <stdlib.h>

static double beat; static int playing = 1; static float bpm = 120, db = 0; static int fails;
static double get_beat(void) { return playing ? (double)(long)(beat * 24) / 24 : -1; }
static float get_bpm(void) { return bpm; }
int schwung_move_info(move_info_t *o, size_t cap) { memset(o, 0, cap); o->valid = 1; o->master_db = db; return 1; }
static host_api_v1_t H = { .get_beat_position = get_beat, .get_bpm = get_bpm };

#define N (RATE * 2)
static int16_t in[N * 2], out[N * 2];
static void hand(float x, float y, float shake, float pitch, int th) { W.x = x; W.y = y; W.shake = shake; W.pitch = pitch; W.theremin = th; }
static void fresh(void) { memset(&S, 0, sizeof S); fx_reset(); hand(0, 0, 0, 69, 0); beat = 0; playing = 1; bpm = 120; db = 0; }
static void run(int samples, int posting)
{
    memcpy(out, in, sizeof out);
    for (int i = 0; i + 128 <= samples; i += 128) { if (posting) W.posts++; process(0, out + i * 2, 128); beat += 128 * bpm / 60 / RATE; }
}
static void tone(double hz, double amp) { for (int i = 0; i < N; i++) in[i * 2] = in[i * 2 + 1] = (int16_t)lrint(amp * 32767 * sin(2 * M_PI * hz * i / RATE)); }
static double rms(const int16_t *b, int from, int n) { double s = 0; for (int i = from; i < from + n; i++) s += (double)b[i * 2] * b[i * 2]; return sqrt(s / n) / 32767; }
static double level(double hz, int from, int n) { double a = 0, b = 0; for (int i = 0; i < n; i++) { double w = 2 * M_PI * hz * i / RATE, h = .5 - .5 * cos(2 * M_PI * i / n), v = out[(from + i) * 2] / 32767.; a += h * v * cos(w); b += h * v * sin(w); } return 4 * hypot(a, b) / n; }
#define OK(c, ...) do { int ok_ = (c); fails += !ok_; printf("%s ", ok_ ? "ok  " : "FAIL"); printf(__VA_ARGS__); puts(""); } while (0)

int main(void)
{
    host = &H;
    srand(1); fresh(); for (int i = 0; i < N * 2; i++) in[i] = (int16_t)(rand() * 65535. / RAND_MAX - 32768);
    run(N, 0); OK(!memcmp(in, out, sizeof in / 128 * 127), "no phone: not a bit is changed");
    fresh(); run(N, 1); OK(!memcmp(in, out, sizeof in / 128 * 127), "phone at rest: not a bit is changed");

    double gain[3][3]; const double hz[3] = { 60, 1000, 8000 }; const float tilt[3] = { -1, 0.0f, 1 };
    for (int t = 0; t < 3; t++) for (int f = 0; f < 3; f++) { fresh(); tone(hz[f], .3); hand(tilt[t], 0, 0, 69, 0); run(N, 1); gain[t][f] = 20 * log10(rms(out, RATE, RATE / 2) / rms(in, RATE, RATE / 2) + 1e-9); }
    OK(gain[0][0] > -3 && gain[0][1] < -25 && gain[0][2] < -50, "tilt left is muffled: %.0f %.0f %.0f dB at 60, 1000, 8000 Hz", gain[0][0], gain[0][1], gain[0][2]);
    OK(gain[2][0] < -50 && gain[2][1] < -15 && gain[2][2] > -3, "tilt right is thin: %.0f %.0f %.0f dB", gain[2][0], gain[2][1], gain[2][2]);

    fresh(); memset(in, 0, sizeof in); for (int i = 0; i < 2000; i++) in[(RATE / 2 + i) * 2] = in[(RATE / 2 + i) * 2 + 1] = (int16_t)(12000 * sin(i * .15)); hand(0, 1, 0, 69, 0); run(N, 1);
    int d = (int)(.375 * RATE); double e1 = rms(out, RATE / 2 + d, 2000), e2 = rms(out, RATE / 2 + 2 * d, 2000), gap = rms(out, RATE / 2 + d / 2, 2000);
    OK(e1 > .1 && e2 > .05 && e2 < e1 && gap < .001, "lean away: an echo three sixteenths later, and again: %.2f %.2f, between %.4f", e1, e2, gap);
    hand(0, 0, 0, 69, 0); memset(in, 0, sizeof in); for (int i = 0; i < 6; i++) run(N, 1); OK(F.quiet > d && rms(out, 0, N - 128) == 0, "and it dies out when you hold it level");

    fresh(); tone(1000, .3); hand(0, 0, 1, 69, 0); run(N, 1); int s16 = RATE / 8, shut = 0, open_ = 0;
    for (int k = 4; k < 12; k++) { open_ += rms(out, k * s16 + s16 / 8, s16 / 4) > .15; shut += rms(out, k * s16 + s16 * 6 / 10, s16 / 4) < .02; }
    OK(open_ == 8 && shut == 8, "shake: cut in sixteenths, on the beat: %d open, %d shut of 8", open_, shut);
    fresh(); playing = 0; hand(0, 0, 1, 69, 0); run(N, 1); OK(rms(out, RATE, RATE / 2) < .19 && rms(out, RATE, RATE / 2) > .1, "with Move stopped too");

    memset(in, 0, sizeof in); double worst = 0;
    for (int n = 57; n <= 81; n++) { fresh(); hand(0, 1, 0, (float)n, 1); run(N, 1); double f0 = 440 * pow(2, (n - 69) / 12.), best = 0, at = 0; for (double c = -60; c <= 60; c += 2) { double l = level(f0 * pow(2, c / 1200), RATE / 2, RATE); if (l > best) { best = l; at = c; } } if (fabs(at) > worst) worst = fabs(at); }
    OK(worst <= 10, "theremin: in tune within %.0f cents over two octaves", worst);
    fresh(); hand(0, 0, 0, 69, 1); run(N, 1); OK(rms(out, 0, N - 128) == 0, "theremin: silent when level");
    double at0, at20, off; fresh(); hand(0, 1, 0, 69, 1); run(N, 1); at0 = rms(out, RATE, RATE / 2); fresh(); db = -20; hand(0, 1, 0, 69, 1); run(N, 1); at20 = rms(out, RATE, RATE / 2); fresh(); db = -70; hand(0, 1, 0, 69, 1); run(N, 1); off = rms(out, RATE, RATE / 2);
    OK(fabs(at0 / at20 - 10) < .5 && off == 0, "theremin follows Move's volume: %.3f, 20 dB down %.4f, off %.4f", at0, at20, off);
    fresh(); hand(0, 1, 0, 69, 1); run(RATE, 1); run(N, 0); run(N, 0); OK(rms(out, N - 8000, 7000) < 1e-3, "the phone is gone: it fades out by itself");

    /* anything at all, for a while: no jumps out of range, nothing that is not a number, and quiet at the end */
    fresh(); int bad = 0; double jump = 0; tone(220, .9);
    for (int k = 0; k < 400; k++) { hand(rand() % 201 / 100.f - 1, rand() % 101 / 100.f, rand() % 4 ? 0 : rand() % 101 / 100.f, 36 + rand() % 61, rand() % 3 == 0); if (k % 40 == 0) bpm = 40 + rand() % 180; if (k % 60 == 0) playing ^= 1; run(1024, 1); bad += !isfinite(F.x + F.y + F.gate + F.low[0].a + F.high[0].b + F.echo[F.at ? F.at - 1 : 0][0]); }
    OK(!bad, "400 random moves: all numbers stay numbers");
    fresh(); tone(220, .4); int16_t before = 0; for (int k = 0; k < 60; k++) { hand(k % 2 ? 1 : -1, 0, 0, 69, 0); run(1024, 1); for (int i = 0; i < 1024; i++) { double j = abs(out[i * 2] - (i ? out[i * 2 - 2] : before)) / 32767.; if (i && j > jump) jump = j; } before = out[1023 * 2]; }
    OK(jump < .12, "from side to side at once: no clicks (largest step %.3f)", jump);

    struct timespec a, b; fresh(); tone(220, .5); hand(-.5f, 1, .5f, 69, 0); clock_gettime(CLOCK_MONOTONIC, &a); for (int k = 0; k < 5; k++) run(N, 1); clock_gettime(CLOCK_MONOTONIC, &b);
    printf("     %.0f us of a block of 2902\n", ((b.tv_sec - a.tv_sec) * 1e6 + (b.tv_nsec - a.tv_nsec) / 1e3) / (5. * N / 128));
    printf("%d failed\n", fails);
    return fails != 0;
}
