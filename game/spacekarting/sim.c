/*
 * Space Karting: one fixed step of the race.
 *
 * sim_step() reads only g_w and the drivers' inputs and draws random numbers only from g_w.rng,
 * so a race is a function of (track, seed, inputs per step): the base for replays and for racing
 * other consoles over ESP-NOW (net.h). It never touches the screen, the sound or the clock.
 */
#include "sk.h"

world_t g_w;

uint32_t w_rand(void)
{
    uint32_t x = g_w.rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_w.rng = x ? x : 0x6D2B79F5u;
    return g_w.rng;
}
float w_randf(void) { return (float)(w_rand() >> 8) * (1.f / 16777216.f); }

void ev_push(int type, int kart, int a, int b)
{
    if (g_w.nev < MAX_EV)
        g_w.ev[g_w.nev++] = (event_t){ (uint8_t)type, (uint8_t)kart, (uint8_t)a, (uint8_t)b };
}

void sim_reset(int track, int nk, int laps, int human, int human_kind, uint32_t seed)
{
    memset(&g_w, 0, sizeof(g_w));
    g_w.rng = seed ? seed : 1u;
    g_w.nk = nk < 1 ? 1 : nk > MAX_KARTS ? MAX_KARTS : nk;
    g_w.laps = laps;
    g_w.track = track;
    g_w.state = RS_GRID;
    /* the human starts at the back; the others take the drivers left over */
    int kind = 0;
    for (int i = 0; i < g_w.nk; i++) {
        kart_t *k = &g_w.k[i];
        int slot = i == human ? g_w.nk - 1 : (i < human || human < 0 ? i : i - 1);
        kart_place(k, slot);
        if (i == human)
            k->kind = human_kind;
        else {
            if (kind == human_kind)
                kind++;
            k->kind = kind++ % MAX_KARTS;
        }
        k->human = i == human;
    }
    items_reset();
}

void sim_reset_slots(int track, int nk, int laps, const uint8_t *kinds, unsigned humans, uint32_t seed)
{
    memset(&g_w, 0, sizeof(g_w));
    g_w.rng = seed ? seed : 1u;
    g_w.nk = nk < 1 ? 1 : nk > MAX_KARTS ? MAX_KARTS : nk;
    g_w.laps = laps;
    g_w.track = track;
    g_w.state = RS_GRID;
    for (int i = 0; i < g_w.nk; i++) {
        kart_t *k = &g_w.k[i];
        kart_place(k, i);
        k->kind = kinds[i] % MAX_KARTS;
        k->human = (humans >> i) & 1u;
    }
    items_reset();
}

float kart_prog_lap(const kart_t *k)
{
    float p = k->prog / LOOP_L;
    return p - floorf(p);
}

static void use_buttons(int i, const kart_input_t *in)
{
    kart_t *k = &g_w.k[i];
    if (k->nheld <= 0) {
        k->sel = 0;
        return;
    }
    if (in->btn & KI_NEXT)
        k->sel = (k->sel + 1) % k->nheld;
    if (in->btn & KI_PREV)
        k->sel = (k->sel + k->nheld - 1) % k->nheld;
    if ((in->btn & KI_USE) && k->spin_t <= 0 && k->stall_t <= 0)
        items_use(i, (in->btn & KI_BACK) != 0);
}

static void laps_and_places(void)
{
    for (int i = 0; i < g_w.nk; i++) {
        kart_t *k = &g_w.k[i];
        k->prog += wrapx(k->x - k->px);
        if (k->done)
            continue;
        if (k->lap < 0 && k->prog >= 0) {
            k->lap = 0;
            k->lap_start = g_w.race_t;
        }
        while (k->lap >= 0 && k->prog >= (float)(k->lap + 1) * LOOP_L) {
            float lt = g_w.race_t - k->lap_start;
            if (k->best_lap <= 0 || lt < k->best_lap)
                k->best_lap = lt;
            k->lap++;
            k->lap_start = g_w.race_t;
            if (k->lap >= g_w.laps) {
                k->done = true;
                k->finish_t = g_w.race_t;
                g_w.finished++;
                ev_push(EV_FINISH, i, g_w.finished, 0);
                break;
            }
            ev_push(EV_LAP, i, k->lap, 0);
        }
    }
    /* places: finished karts by finish order, then by distance */
    int order[MAX_KARTS];
    for (int i = 0; i < g_w.nk; i++)
        order[i] = i;
    for (int a = 1; a < g_w.nk; a++)
        for (int b = a; b > 0; b--) {
            const kart_t *p = &g_w.k[order[b - 1]], *q = &g_w.k[order[b]];
            bool swap;
            if (p->done != q->done)
                swap = q->done;
            else if (p->done)
                swap = q->finish_t < p->finish_t;
            else
                swap = q->prog > p->prog;
            if (!swap)
                break;
            int t = order[b];
            order[b] = order[b - 1];
            order[b - 1] = t;
        }
    for (int r = 0; r < g_w.nk; r++) {
        kart_t *k = &g_w.k[order[r]];
        if (k->place != r + 1 && k->place > 0 && g_w.state == RS_RACE && !k->done)
            ev_push(EV_PASS, order[r], r + 1, k->place);
        k->place = r + 1;
    }
}

void sim_step(const kart_input_t *in)
{
    float dt = TICK_DT;
    g_w.tick++;
    g_w.t += dt;
    if (g_w.state == RS_GRID && g_w.t > 1.0f) {
        g_w.state = RS_COUNT;
        g_w.race_t = -3.f;
        ev_push(EV_BEEP, 0, 3, 0);
    }
    if (g_w.state == RS_COUNT) {
        float before = g_w.race_t;
        g_w.race_t += dt;
        if (floorf(before) != floorf(g_w.race_t) && g_w.race_t < 0)
            ev_push(EV_BEEP, 0, (int)-floorf(g_w.race_t), 0);
        if (g_w.race_t >= 0) {
            g_w.race_t = 0;
            g_w.state = RS_RACE;
            ev_push(EV_GO, 0, 0, 0);
        }
    } else if (g_w.state == RS_RACE || g_w.state == RS_DONE)
        g_w.race_t += dt;

    for (int i = 0; i < g_w.nk; i++) {
        if (g_w.state == RS_RACE && !g_w.k[i].done)
            use_buttons(i, &in[i]);
        kart_step(&g_w.k[i], i, &in[i], dt);
    }
    kart_collide_all();
    items_step(dt);
    laps_and_places();
    if (g_w.state == RS_RACE && g_w.finished >= g_w.nk)
        g_w.state = RS_DONE;
}
