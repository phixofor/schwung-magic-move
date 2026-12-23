/* The real module running in real time, without a Move: ./host MODULE_DIR
 * Lines in: "KEY VALUE" sets, "KEY" asks. For tests/web.mjs. */
#define PORT 7543                            /* not in the way of a real one */
#include "../src/magic_move.c"
int schwung_move_info(move_info_t *o, size_t cap) { memset(o, 0, cap); o->valid = 1; return 1; }
static double get_beat(void) { return -1; }
static float get_bpm(void) { return 120; }
static host_api_v1_t H = { .get_beat_position = get_beat, .get_bpm = get_bpm };
int main(int n, char **v)
{
    char line[200], out[200];
    int16_t audio[256] = { 0 };
    if (n < 2) return 2;
    setvbuf(stdin, NULL, _IONBF, 0);         /* or poll() misses lines that came together */
    audio_fx_api_v2_t *P = move_audio_fx_init_v2(&H);
    void *me = P->create_instance(v[1], NULL);
    printf("%s\n", me ? "up" : "no"); fflush(stdout);
    for (;;) {
        struct pollfd p = { 0, POLLIN, 0 };
        if (poll(&p, 1, 3) > 0) {
            if (!fgets(line, sizeof line, stdin)) break;
            line[strcspn(line, "\n")] = 0;
            char *val = strchr(line, ' ');
            if (!strcmp(line, "again")) { P->destroy_instance(me); me = P->create_instance(v[1], NULL); puts("up"); }
            else if (val) { *val = 0; P->set_param(me, line, val + 1); }
            else puts(P->get_param(me, line, out, sizeof out) < 0 ? "?" : out);
            fflush(stdout);
        }
        P->process_block(me, audio, 128);
    }
    P->destroy_instance(me);
    puts("bye");
    return 0;
}
