/* Space Karting: sound (Gorgewing's synth): an engine hum and a roar set each frame, and
   one-shot effects. */
#include "sk.h"

#define SR 22050
typedef struct {
    int   left, delay, total;
    float ph, f, fmul, vol, lp;
    int   wave;
} voice_t;
#define NVOICES 10
static voice_t g_voice[NVOICES];
static papp_mutex_t *g_snd_lock;
static papp_audio_stream_t *g_snd;
static volatile bool g_snd_quit;
static uint32_t g_noise = 0x1234567u;
/* continuous sounds, set by the game each frame */
static volatile float s_eng_f, s_eng_vol, s_roar_vol;
bool g_sound_on = true;

void sfx_at(float f0, float f1, int ms, int wave, float vol, int delay_ms)
{
    if (!g_snd)
        return;
    papp_mutex_lock(g_snd_lock);
    int best = 0;
    for (int i = 0; i < NVOICES; i++) {
        if (g_voice[i].left == 0) {
            best = i;
            break;
        }
        if (g_voice[i].left < g_voice[best].left)
            best = i;
    }
    voice_t *v = &g_voice[best];
    int n = SR * ms / 1000;
    v->total = v->left = n > 0 ? n : 1;
    v->delay = SR * delay_ms / 1000;
    v->ph = 0;
    v->lp = 0;
    v->f = f0;
    v->fmul = powf(f1 / f0, 1.f / (float)v->total);
    v->vol = vol;
    v->wave = wave;
    papp_mutex_unlock(g_snd_lock);
}
void sfx(float f0, float f1, int ms, int wave, float vol) { sfx_at(f0, f1, ms, wave, vol, 0); }

static int audio_main(void *arg)
{
    (void)arg;
    static int16_t buf[256];
    float eph = 0, ef = 300.f, ev = 0, rv = 0, lp1 = 0, lp2 = 0, hp = 0;
    while (!g_snd_quit && !papp_exit_requested()) {
        papp_mutex_lock(g_snd_lock);
        float tf = s_eng_f, tv = s_eng_vol, tr = s_roar_vol;
        for (int i = 0; i < 256; i++) {
            ef += (tf - ef) * 0.0015f;
            ev += (tv - ev) * 0.002f;
            rv += (tr - rv) * 0.002f;
            g_noise = g_noise * 1664525u + 1013904223u;
            float nz = (float)(int32_t)g_noise * (1.f / 2147483648.f);
            /* the turbine: a soft whine and a roar (two-pole low-passed noise) */
            eph += ef * (1.f / SR);
            if (eph >= 1.f)
                eph -= 1.f;
            float tri = eph < 0.5f ? 4.f * eph - 1.f : 3.f - 4.f * eph;
            float acc = tri * ev * 0.35f;
            lp1 += (nz - lp1) * 0.10f;
            lp2 += (lp1 - lp2) * 0.10f;
            acc += lp2 * rv * 2.6f;
            hp += (nz - hp) * 0.5f;
            acc += (nz - hp) * rv * 0.10f;
            for (int k = 0; k < NVOICES; k++) {
                voice_t *v = &g_voice[k];
                if (!v->left)
                    continue;
                if (v->delay) {
                    v->delay--;
                    continue;
                }
                float env = (float)v->left / (float)v->total;
                env = env * (2.f - env);
                float s;
                if (v->wave == WAVE_SQUARE)
                    s = v->ph < 0.5f ? 1.f : -1.f;
                else if (v->wave == WAVE_TRI)
                    s = v->ph < 0.5f ? 4.f * v->ph - 1.f : 3.f - 4.f * v->ph;
                else if (v->wave == WAVE_NOISE)
                    s = nz;
                else {
                    /* a rumble: noise through a low-pass that closes as f falls */
                    v->lp += (nz - v->lp) * clampf(v->f * (PI2 / SR), 0.002f, 1.f);
                    s = v->lp * 2.4f;
                }
                acc += s * v->vol * env;
                v->ph += v->f * (1.f / SR);
                if (v->ph >= 1.f)
                    v->ph -= 1.f;
                v->f *= v->fmul;
                v->left--;
            }
            acc = clampf(acc, -1.f, 1.f);
            buf[i] = g_sound_on ? (int16_t)(acc * 22000.f) : 0;
        }
        papp_mutex_unlock(g_snd_lock);
        papp_audio_write(g_snd, buf, 256, 100);
    }
    return 0;
}

static papp_thread_t *g_aud;

bool audio_start(void)
{
    g_snd_lock = papp_mutex_create(false);
    papp_audio_cfg_t acfg = { .rate = SR, .channels = 1, .format = PAPP_AUDIO_S16, .latency_ms = 60 };
    g_snd = g_snd_lock ? papp_audio_open(&acfg) : NULL;
    papp_thread_cfg_t tc = { .name = "sk_audio", .stack_size = 4096, .prio = PAPP_PRIO_HIGH, .core = 1 };
    g_aud = g_snd ? papp_thread_create(audio_main, NULL, &tc) : NULL;
    if (!g_aud && g_snd) {
        papp_audio_close(g_snd);
        g_snd = NULL;
    }
    return g_aud != NULL;
}

void audio_stop(void)
{
    if (g_aud) {
        g_snd_quit = true;
        papp_thread_join(g_aud, 1000, NULL);
        papp_audio_close(g_snd);
        g_snd = NULL;
        g_aud = NULL;
    }
    if (g_snd_lock) {
        papp_mutex_destroy(g_snd_lock);
        g_snd_lock = NULL;
    }
}

void audio_engine(float f, float vol, float roar)
{
    s_eng_f = f;
    s_eng_vol = vol;
    s_roar_vol = roar;
}
