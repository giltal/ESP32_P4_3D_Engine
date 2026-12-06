/*
 * Space Karting: ESP-NOW multiplayer (the plan is in net.h).
 */
#include "sk.h"
#include "net.h"

#include <stdio.h>

static const papp_if_espn_t *s_en;
static uint32_t s_id, s_session;
static int      s_role = NR_OFF, s_chan;
static char     s_status[48];

/* ── Packets ─────────────────────────────────────────────────────────────── */
typedef struct __attribute__((packed)) {
    net_hdr_t h;
    uint8_t   track, laps, level, ai, np, racing;
    struct __attribute__((packed)) { uint32_t id; uint8_t kind; } pl[4];
} msg_lobby_t;

typedef struct __attribute__((packed)) {
    net_hdr_t h;
    uint8_t   kind;
} msg_join_t;

typedef struct __attribute__((packed)) {
    net_hdr_t h;
    uint32_t  seed;
    uint8_t   race_no, track, laps, level, nk;
    uint8_t   kind[4];
    uint32_t  owner[4];
} msg_start_t;

typedef struct __attribute__((packed)) {
    net_hdr_t    h;
    uint8_t      slot, n, race_no;
    uint32_t     tick;              /* the newest step: in[0]; in[j] is step tick - j */
    kart_input_t in[NET_IN_N];
} msg_input_t;

/* the snapshot: this header, then nk kart_t, MAX_POD floats, then nobj x (slot byte + obj_t) */
typedef struct __attribute__((packed)) {
    net_hdr_t    h;
    uint8_t      race_no, nk, laps, state, track, finished, nobj, pad;
    uint32_t     tick, rng;
    float        t, race_t;
    int16_t      margin[4];         /* per slot: newest input step received - tick */
    kart_input_t applied[4];        /* the inputs used at this step */
    ai_t         ai[4];
} msg_snap_t;

#define SNAP_MAX 1470
#define SNAP_FIXED (sizeof(msg_snap_t) + MAX_KARTS * sizeof(kart_t) + MAX_POD * sizeof(float))
_Static_assert(SNAP_FIXED + 4 * (1 + sizeof(obj_t)) <= SNAP_MAX, "snapshot too big for one ESP-NOW packet");

static void hdr(net_hdr_t *h, int type)
{
    h->magic = NET_MAGIC;
    h->version = NET_VERSION;
    h->type = (uint8_t)type;
    h->from = s_id;
    h->session = s_session;
}

static uint32_t s_sent, s_send_fail, s_rx, s_snaps_in, s_snaps_used, s_resim_steps, s_resim_max, s_hard;
static int64_t  s_us_poll, s_us_sync, s_us_after, s_us_frames;
static float    s_err_me, s_err_me_max, s_err_other, s_err_other_max;   /* metres moved by corrections */
static int      s_err_n;
static void send(const void *p, size_t n)
{
    if (!s_en)
        return;
    int r = s_en->send(NULL, p, n);
    if (r > 0)
        s_sent++;
    else
        s_send_fail++;
}

/* ── Opening ─────────────────────────────────────────────────────────────── */
bool net_present(void)
{
    const papp_if_espn_t *en = papp_espn();
    papp_espn_info_t ei;
    return en && en->info(&ei) == PAPP_E_OK && ei.present;
}

bool net_open(void)
{
    if (s_en)
        return true;
    const papp_if_espn_t *en = papp_espn();
    papp_espn_info_t ei;
    if (!en || en->info(&ei) != PAPP_E_OK || !ei.present || en->start(1) != PAPP_E_OK || en->info(&ei) != PAPP_E_OK) {
        snprintf(s_status, sizeof(s_status), "NO ESP-NOW ON THIS BOARD");
        return false;
    }
    s_en = en;
    s_id = (uint32_t)ei.mac[2] << 24 | (uint32_t)ei.mac[3] << 16 | (uint32_t)ei.mac[4] << 8 | ei.mac[5];
    if (!s_id)
        s_id = 1;
    s_chan = ei.channel;
    snprintf(s_status, sizeof(s_status), "CHANNEL %d%s", s_chan, ei.joined ? " (WI-FI)" : "");
    papp_log("spacekarting: net: ESP-NOW on channel %d%s, id %08lx, snapshot %u B + %u B a shot\n", s_chan,
             ei.joined ? " (the Wi-Fi network's)" : "", (unsigned long)s_id, (unsigned)SNAP_FIXED,
             (unsigned)(1 + sizeof(obj_t)));
    return true;
}

static void leave(void)
{
    if (s_en && s_role != NR_OFF && s_role != NR_SEARCH) {
        net_hdr_t h;
        hdr(&h, NM_LEAVE);
        for (int i = 0; i < 3; i++)
            send(&h, sizeof(h));
    }
}

void net_close(void)
{
    leave();
    if (s_en)
        s_en->stop();
    s_en = NULL;
    s_role = NR_OFF;
}

int net_role(void) { return s_role; }
uint32_t net_my_id(void) { return s_id; }
int net_channel(void) { return s_chan; }
const char *net_status(void) { return s_status; }

/* ── Host: lobby and players ─────────────────────────────────────────────── */
typedef struct {
    uint32_t id;
    uint8_t  kind;
    int64_t  seen_us;
    /* in the race */
    int      slot;
    kart_input_t ring[128];
    uint32_t tag[128];
    uint32_t newest, applied_upto;
    kart_input_t hold;
    uint8_t  late_edges;
} client_t;
static client_t s_cl[3];
static int      s_ncl;
static net_lobby_t s_mine;              /* host: the lobby offered */
static uint8_t  s_race_no;
static net_start_t s_start;
static int64_t  s_start_until, s_next_lobby, s_next_join, s_next_start, s_next_input;
static int      s_my_slot = -1;
static uint32_t s_last_snap_tick;

static bool kind_taken(int kind, int skip)
{
    if (skip != 0 && s_mine.pl[0].kind == kind)
        return true;
    for (int i = 0; i < s_ncl; i++)
        if (i + 1 != skip && s_cl[i].kind == kind)
            return true;
    return false;
}

void net_host_begin(int track, int laps, int level, int ai, int kind)
{
    if (s_role != NR_HOST && s_role != NR_RACE_HOST) {
        s_ncl = 0;
        papp_random(&s_session, sizeof(s_session));
        s_session |= 1u;
    }
    s_role = NR_HOST;
    s_mine = (net_lobby_t){ .host = s_id, .session = s_session, .track = (uint8_t)track, .laps = (uint8_t)laps,
                            .level = (uint8_t)level, .ai = (uint8_t)ai };
    s_mine.pl[0] = (net_player_t){ s_id, (uint8_t)kind };
    s_next_lobby = 0;
}

int net_host_players(net_player_t *out)
{
    out[0] = s_mine.pl[0];
    for (int i = 0; i < s_ncl; i++)
        out[i + 1] = (net_player_t){ s_cl[i].id, s_cl[i].kind };
    return 1 + s_ncl;
}

static void host_join(uint32_t id, int kind, int64_t now)
{
    for (int i = 0; i < s_ncl; i++)
        if (s_cl[i].id == id) {
            s_cl[i].seen_us = now;
            return;
        }
    if (s_ncl >= 3 || s_role != NR_HOST)
        return;
    client_t *c = &s_cl[s_ncl++];
    memset(c, 0, sizeof(*c));
    c->id = id;
    c->seen_us = now;
    c->slot = -1;
    int k = kind & 3;
    for (int n = 0; n < 4 && kind_taken(k, s_ncl); n++)
        k = (k + 1) & 3;
    c->kind = (uint8_t)k;
    papp_log("spacekarting: net: %08lx joined as %s\n", (unsigned long)id, k_drivers[k].name);
}

static void host_drop(int i)
{
    papp_log("spacekarting: net: %08lx left\n", (unsigned long)s_cl[i].id);
    if (s_role == NR_RACE_HOST && s_cl[i].slot >= 0 && s_cl[i].slot < g_w.nk)
        g_w.k[s_cl[i].slot].human = false;     /* a computer driver takes the kart */
    for (int j = i; j < s_ncl - 1; j++)
        s_cl[j] = s_cl[j + 1];
    s_ncl--;
}

void net_host_start(net_start_t *st)
{
    int np = 1 + s_ncl, ai = s_mine.ai;
    if (np + ai > MAX_KARTS)
        ai = MAX_KARTS - np;
    memset(st, 0, sizeof(*st));
    papp_random(&st->seed, sizeof(st->seed));
    st->seed |= 1u;
    st->race_no = ++s_race_no;
    st->track = s_mine.track;
    st->laps = s_mine.laps;
    st->level = s_mine.level;
    st->nk = (uint8_t)(np + ai);
    /* computer drivers at the front, the players behind: the host, then the clients */
    bool used[4] = { false };
    used[s_mine.pl[0].kind & 3] = true;
    for (int i = 0; i < s_ncl; i++)
        used[s_cl[i].kind & 3] = true;
    int k = 0;
    for (int i = 0; i < ai; i++) {
        while (k < 3 && used[k])
            k++;
        used[k] = true;
        st->kind[i] = (uint8_t)k;
        st->owner[i] = 0;
    }
    st->kind[ai] = s_mine.pl[0].kind;
    st->owner[ai] = s_id;
    s_my_slot = ai;
    for (int i = 0; i < s_ncl; i++) {
        client_t *c = &s_cl[i];
        c->slot = ai + 1 + i;
        st->kind[c->slot] = c->kind;
        st->owner[c->slot] = c->id;
        memset(c->tag, 0xFF, sizeof(c->tag));
        c->newest = c->applied_upto = 0;
        memset(&c->hold, 0, sizeof(c->hold));
        c->late_edges = 0;
    }
    s_start = *st;
    s_role = NR_RACE_HOST;
    s_start_until = papp_time_us() + 1500000;
    s_next_start = 0;
    s_last_snap_tick = 0;
    s_mine.racing = 1;
    papp_log("spacekarting: net: race %d starts, %d players, %d karts\n", st->race_no, np, st->nk);
}

/* ── Client: hosts heard, joining ────────────────────────────────────────── */
static net_lobby_t s_found[NET_MAX_HOSTS];
static int      s_nfound;
static uint32_t s_join_host;
static uint8_t  s_kind;
static bool     s_listed;
static net_start_t s_new_start;
static bool     s_have_start;
static uint8_t  s_cur_race;

void net_search_begin(int kind)
{
    s_role = NR_SEARCH;
    s_kind = (uint8_t)kind;
    s_nfound = 0;
    s_session = 0;
    s_join_host = 0;
}

int net_found(net_lobby_t *out, int max)
{
    int64_t now = papp_time_us();
    int n = 0;
    for (int i = 0; i < s_nfound && n < max; i++)
        if (now - s_found[i].seen_us < 2000000)
            out[n++] = s_found[i];
    return n;
}

void net_join(uint32_t host)
{
    for (int i = 0; i < s_nfound; i++)
        if (s_found[i].host == host) {
            s_join_host = host;
            s_session = s_found[i].session;
            s_role = NR_JOINED;
            s_listed = false;
            s_next_join = 0;
            s_have_start = false;
            s_cur_race = 0;
            papp_log("spacekarting: net: joining %08lx\n", (unsigned long)host);
            return;
        }
}

const net_lobby_t *net_joined(void)
{
    for (int i = 0; i < s_nfound; i++)
        if (s_found[i].host == s_join_host)
            return s_listed ? &s_found[i] : NULL;
    return NULL;
}

void net_back_to_lobby(void)
{
    if (s_role == NR_RACE_HOST) {
        s_role = NR_HOST;
        s_mine.racing = 0;
        s_next_lobby = 0;
    } else if (s_role == NR_RACE_CLIENT) {
        s_role = NR_JOINED;
        s_next_join = 0;
    }
}

bool net_start_received(net_start_t *st)
{
    if (!s_have_start)
        return false;
    s_have_start = false;
    *st = s_new_start;
    return true;
}

int net_my_slot(void) { return s_my_slot; }
void net_set_slot(int slot) { s_my_slot = slot; }

/* ── Client: inputs kept by step, snapshots ──────────────────────────────── */
#define HIST 256
static kart_input_t s_hist[HIST];
static uint32_t     s_hist_tag[HIST];
static kart_input_t s_hold[4];          /* the other players' inputs, from the last snapshot */
static uint8_t      s_snap[SNAP_MAX];
static int          s_snap_len;
static bool         s_snap_new;
static uint32_t     s_snap_tick;
static int64_t      s_snap_us;
static float        s_adjust;
static int          s_margin = 99;

static void client_got_start(const msg_start_t *m)
{
    int slot = -1;
    for (int i = 0; i < m->nk && i < 4; i++)
        if (m->owner[i] == s_id)
            slot = i;
    if (slot < 0 || m->race_no == s_cur_race)
        return;
    net_start_t *st = &s_new_start;
    st->seed = m->seed;
    st->race_no = m->race_no;
    st->track = m->track;
    st->laps = m->laps;
    st->level = m->level;
    st->nk = m->nk;
    memcpy(st->kind, m->kind, 4);
    memcpy(st->owner, m->owner, sizeof(st->owner));
    s_have_start = true;
    s_cur_race = m->race_no;
    s_my_slot = slot;
    s_role = NR_RACE_CLIENT;
    s_snap_len = 0;
    s_snap_new = false;
    s_snap_tick = 0;
    s_snap_us = papp_time_us();
    memset(s_hist_tag, 0xFF, sizeof(s_hist_tag));
    memset(s_hold, 0, sizeof(s_hold));
    papp_log("spacekarting: net: race %d: slot %d of %d\n", m->race_no, slot, m->nk);
}

/* ── Receiving ───────────────────────────────────────────────────────────── */
static void host_input(const msg_input_t *m, int64_t now)
{
    for (int i = 0; i < s_ncl; i++) {
        client_t *c = &s_cl[i];
        if (c->id != m->h.from)
            continue;
        c->seen_us = now;
        if (s_role != NR_RACE_HOST || m->race_no != s_start.race_no || c->slot < 0)
            return;
        /* back from a pause (or a dropout): the kart is the player's again */
        if (c->slot < g_w.nk && !g_w.k[c->slot].human && !g_w.k[c->slot].done) {
            g_w.k[c->slot].human = true;
            papp_log("spacekarting: net: %08lx is back\n", (unsigned long)c->id);
        }
        int n = m->n > NET_IN_N ? NET_IN_N : m->n;
        for (int j = n - 1; j >= 0; j--) {
            if (m->tick < (uint32_t)j + 1)
                continue;
            uint32_t t = m->tick - (uint32_t)j;
            if (t <= c->applied_upto) {
                /* came too late: a press in it still counts, at the next step */
                if (c->tag[t % 128] != t) {
                    c->late_edges |= m->in[j].btn & (KI_USE | KI_NEXT | KI_PREV);
                    c->tag[t % 128] = t;
                }
                continue;
            }
            c->ring[t % 128] = m->in[j];
            c->tag[t % 128] = t;
        }
        if (m->tick > c->newest)
            c->newest = m->tick;
        return;
    }
}

static void poll(void);
void net_poll(void)
{
    if (!s_en)
        return;
    int64_t t0 = papp_time_us();
    poll();
    s_us_poll += papp_time_us() - t0;
    s_us_frames++;
}

static void poll(void)
{
    static uint8_t buf[SNAP_MAX];
    papp_espn_rx_t rx;
    int64_t now = papp_time_us();
    for (int guard = 0; guard < 64; guard++) {
        int n = s_en->recv(&rx, buf, sizeof(buf), 0);
        if (n < (int)sizeof(net_hdr_t))
            break;
        s_rx++;
        const net_hdr_t *h = (const net_hdr_t *)buf;
        if (h->magic != NET_MAGIC || h->version != NET_VERSION || h->from == s_id)
            continue;
        switch (h->type) {
        case NM_LOBBY:
            if ((s_role == NR_SEARCH || s_role == NR_JOINED || s_role == NR_RACE_CLIENT) && n >= (int)sizeof(msg_lobby_t)) {
                const msg_lobby_t *m = (const msg_lobby_t *)buf;
                int i = 0;
                while (i < s_nfound && s_found[i].host != h->from)
                    i++;
                if (i == s_nfound) {
                    if (s_nfound >= NET_MAX_HOSTS)
                        break;
                    s_nfound++;
                }
                net_lobby_t *l = &s_found[i];
                l->host = h->from;
                l->session = h->session;
                l->track = m->track;
                l->laps = m->laps;
                l->level = m->level;
                l->ai = m->ai;
                l->np = m->np > 4 ? 4 : m->np;
                l->racing = m->racing;
                for (int p = 0; p < l->np; p++)
                    l->pl[p] = (net_player_t){ m->pl[p].id, m->pl[p].kind };
                l->rssi = rx.rssi;
                l->seen_us = now;
                if (h->from == s_join_host) {
                    for (int p = 0; p < l->np; p++)
                        if (l->pl[p].id == s_id)
                            s_listed = true;
                    /* the host is back in its lobby: so are we */
                    if (s_role == NR_RACE_CLIENT && !m->racing && now - s_snap_us > 300000) {
                        s_role = NR_JOINED;
                        s_next_join = 0;
                    }
                }
            }
            break;
        case NM_JOIN:
            if ((s_role == NR_HOST || s_role == NR_RACE_HOST) && h->session == s_session && n >= (int)sizeof(msg_join_t))
                host_join(h->from, ((const msg_join_t *)buf)->kind, now);
            break;
        case NM_START:
            if ((s_role == NR_JOINED || s_role == NR_RACE_CLIENT) && h->session == s_session && h->from == s_join_host &&
                n >= (int)sizeof(msg_start_t))
                client_got_start((const msg_start_t *)buf);
            break;
        case NM_INPUT:
            if ((s_role == NR_RACE_HOST || s_role == NR_HOST) && h->session == s_session && n >= (int)sizeof(msg_input_t))
                host_input((const msg_input_t *)buf, now);
            break;
        case NM_SNAP:
            if (s_role == NR_RACE_CLIENT && h->session == s_session && h->from == s_join_host &&
                n >= (int)sizeof(msg_snap_t)) {
                const msg_snap_t *m = (const msg_snap_t *)buf;
                s_snaps_in++;
                if (m->race_no == s_cur_race && (m->tick > s_snap_tick || s_snap_len == 0)) {
                    memcpy(s_snap, buf, (size_t)n);
                    s_snap_len = n;
                    s_snap_new = true;
                    s_snap_tick = m->tick;
                    s_snap_us = now;
                }
            }
            break;
        case NM_LEAVE:
            if (s_role == NR_HOST || s_role == NR_RACE_HOST) {
                for (int i = 0; i < s_ncl; i++)
                    if (s_cl[i].id == h->from) {
                        host_drop(i);
                        break;
                    }
            } else if (h->from == s_join_host && (s_role == NR_JOINED || s_role == NR_RACE_CLIENT)) {
                papp_log("spacekarting: net: the host left\n");
                s_role = NR_SEARCH;
                s_join_host = 0;
            }
            break;
        }
    }
}

/* ── The inputs of one step ──────────────────────────────────────────────── */
static kart_input_t host_remote_input(client_t *c, uint32_t s)
{
    kart_input_t in;
    if (c->tag[s % 128] == s) {
        in = c->ring[s % 128];
        c->hold = in;
    } else {
        in = c->hold;
        in.btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV);
        c->tag[s % 128] = 0;           /* missing: a late copy only adds its presses */
    }
    in.btn |= c->late_edges;
    c->late_edges = 0;
    c->applied_upto = s;
    return in;
}

static kart_input_t s_applied[4];
void net_step_inputs(kart_input_t *ki, const kart_input_t *mine)
{
    uint32_t s = g_w.tick + 1;
    for (int i = 0; i < g_w.nk; i++) {
        const kart_t *k = &g_w.k[i];
        if (!k->human || k->done)
            ai_think(i, &ki[i]);
        else if (i == s_my_slot)
            ki[i] = *mine;
        else if (s_role == NR_RACE_HOST) {
            client_t *c = NULL;
            for (int j = 0; j < s_ncl; j++)
                if (s_cl[j].slot == i)
                    c = &s_cl[j];
            if (c)
                ki[i] = host_remote_input(c, s);
            else
                ai_think(i, &ki[i]);
        } else {
            ki[i] = s_hold[i];
            ki[i].btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV);
        }
        s_applied[i] = ki[i];
    }
    if (s_role == NR_RACE_CLIENT) {
        s_hist[s % HIST] = *mine;
        s_hist_tag[s % HIST] = s;
    }
}

/* ── Client: take the host's world, replay our own inputs ───────────────── */
static bool client_sync(void);
bool net_client_sync(void)
{
    int64_t t0 = papp_time_us();
    bool r = client_sync();
    s_us_sync += papp_time_us() - t0;
    return r;
}

static bool client_sync(void)
{
    if (s_role != NR_RACE_CLIENT)
        return s_role == NR_JOINED;
    if (papp_time_us() - s_snap_us > 20000000)
        return false;
    if (!s_snap_new)
        return true;
    s_snap_new = false;
    const msg_snap_t *m = (const msg_snap_t *)s_snap;
    int nk = m->nk > MAX_KARTS ? MAX_KARTS : m->nk;
    if ((int)(sizeof(msg_snap_t) + (size_t)nk * sizeof(kart_t) + MAX_POD * sizeof(float)) +
            m->nobj * (int)(1 + sizeof(obj_t)) > s_snap_len)
        return true;
    s_snaps_used++;
    uint32_t c_tick = g_w.tick;
    float before[MAX_KARTS][3];
    for (int i = 0; i < MAX_KARTS; i++) {
        before[i][0] = g_w.k[i].x;
        before[i][1] = g_w.k[i].y;
        before[i][2] = g_w.k[i].z;
    }
    const uint8_t *p = s_snap + sizeof(msg_snap_t);
    g_w.tick = m->tick;
    g_w.rng = m->rng;
    g_w.nk = nk;
    g_w.laps = m->laps;
    g_w.state = m->state;
    g_w.track = m->track;
    g_w.finished = m->finished;
    g_w.t = m->t;
    g_w.race_t = m->race_t;
    memcpy(g_w.ai, m->ai, sizeof(g_w.ai));
    memcpy(g_w.k, p, (size_t)nk * sizeof(kart_t));
    p += (size_t)nk * sizeof(kart_t);
    memcpy(g_w.pod_t, p, MAX_POD * sizeof(float));
    p += MAX_POD * sizeof(float);
    memset(g_w.obj, 0, sizeof(g_w.obj));
    for (int i = 0; i < m->nobj; i++) {
        uint8_t slot = *p++;
        if (slot < MAX_OBJ)
            memcpy(&g_w.obj[slot], p, sizeof(obj_t));
        p += sizeof(obj_t);
    }
    for (int i = 0; i < 4; i++)
        s_hold[i] = m->applied[i];
    s_margin = s_my_slot >= 0 && s_my_slot < 4 ? m->margin[s_my_slot] : 99;

    /* where to replay to: our own step, unless that is far off (a hold, a pause, the start) */
    uint32_t to = c_tick;
    if (to < m->tick + 1 || to > m->tick + 90) {
        if (to + 30 < m->tick || to > m->tick + 90)
            papp_log("spacekarting: net: resync: our step %lu, the host's %lu\n", (unsigned long)c_tick, (unsigned long)m->tick);
        to = m->tick + NET_LEAD_STEPS;
        s_hard++;
        s_margin = NET_LEAD_STEPS;
    }
    int steps = 0;
    kart_input_t last = { 0 };
    while (g_w.tick < to) {
        uint32_t s = g_w.tick + 1;
        bool have = s_hist_tag[s % HIST] == s;
        kart_input_t mine = have ? s_hist[s % HIST] : last;
        if (!have)
            mine.btn &= (uint8_t)~(KI_USE | KI_NEXT | KI_PREV);
        last = mine;
        kart_input_t ki[MAX_KARTS];
        uint32_t keep_tag = s_hist_tag[s % HIST];
        kart_input_t keep = s_hist[s % HIST];
        net_step_inputs(ki, &mine);
        if (!have) {                      /* replaying doesn't make up history */
            s_hist_tag[s % HIST] = keep_tag;
            s_hist[s % HIST] = keep;
        }
        sim_step(ki);
        steps++;
    }
    g_w.nev = 0;                          /* the replay's sounds were played the first time */
    if (to == c_tick && g_w.state == RS_RACE) {
        for (int i = 0; i < nk; i++) {
            float dx = wrapx(g_w.k[i].x - before[i][0]), dy = g_w.k[i].y - before[i][1], dz = g_w.k[i].z - before[i][2];
            float d = sqrtf(dx * dx + dy * dy + dz * dz);
            if (i == s_my_slot) {
                s_err_me += d;
                s_err_me_max = fmaxf(s_err_me_max, d);
            } else {
                s_err_other += d;
                s_err_other_max = fmaxf(s_err_other_max, d);
            }
        }
        s_err_n++;
    }
    s_resim_steps += (uint32_t)steps;
    if ((uint32_t)steps > s_resim_max)
        s_resim_max = (uint32_t)steps;
    /* the clock: keep our inputs NET_LEAD_STEPS ahead of the host's use */
    float err = (float)(NET_LEAD_STEPS - s_margin);
    s_adjust += clampf(err, -4.f, 4.f) * 0.15f * TICK_DT;
    return true;
}

bool net_waiting(void)
{
    return s_role == NR_RACE_CLIENT && papp_time_us() - s_snap_us > 400000;
}

float net_clock_adjust(void)
{
    float a = s_adjust;
    s_adjust = 0;
    return a;
}

/* ── Sending ─────────────────────────────────────────────────────────────── */
static void host_snapshot(void)
{
    static uint8_t b[SNAP_MAX];
    msg_snap_t *m = (msg_snap_t *)b;
    memset(m, 0, sizeof(*m));
    hdr(&m->h, NM_SNAP);
    m->race_no = s_start.race_no;
    m->nk = (uint8_t)g_w.nk;
    m->laps = (uint8_t)g_w.laps;
    m->state = (uint8_t)g_w.state;
    m->track = (uint8_t)g_w.track;
    m->finished = (uint8_t)g_w.finished;
    m->tick = g_w.tick;
    m->rng = g_w.rng;
    m->t = g_w.t;
    m->race_t = g_w.race_t;
    for (int i = 0; i < 4; i++) {
        m->applied[i] = s_applied[i];
        m->ai[i] = g_w.ai[i];
    }
    for (int j = 0; j < s_ncl; j++)
        if (s_cl[j].slot >= 0 && s_cl[j].slot < 4) {
            int d = (int)s_cl[j].newest - (int)g_w.tick;
            m->margin[s_cl[j].slot] = (int16_t)(d < -30000 ? -30000 : d > 30000 ? 30000 : d);
        }
    uint8_t *p = b + sizeof(msg_snap_t);
    memcpy(p, g_w.k, (size_t)g_w.nk * sizeof(kart_t));
    p += (size_t)g_w.nk * sizeof(kart_t);
    memcpy(p, g_w.pod_t, MAX_POD * sizeof(float));
    p += MAX_POD * sizeof(float);
    int no = 0, room = (int)((SNAP_MAX - (size_t)(p - b)) / (1 + sizeof(obj_t)));
    for (int i = 0; i < MAX_OBJ && no < room; i++)
        if (g_w.obj[i].on) {
            *p++ = (uint8_t)i;
            memcpy(p, &g_w.obj[i], sizeof(obj_t));
            p += sizeof(obj_t);
            no++;
        }
    m->nobj = (uint8_t)no;
    send(b, (size_t)(p - b));
}

static void after_frame(int64_t now);
void net_after_frame(void)
{
    if (!s_en)
        return;
    int64_t t0 = papp_time_us();
    after_frame(t0);
    s_us_after += papp_time_us() - t0;
}

static void after_frame(int64_t now)
{
    switch (s_role) {
    case NR_HOST:
    case NR_RACE_HOST: {
        /* a player silent for 3 s: in the lobby gone; in a race a computer driver flies the kart
         * (the player's pause menu, a dropout) until the player is back, for 20 s at most */
        for (int i = 0; i < s_ncl; i++) {
            client_t *c = &s_cl[i];
            int64_t quiet = now - c->seen_us;
            bool racing = s_role == NR_RACE_HOST && c->slot >= 0 && c->slot < g_w.nk;
            if (racing && quiet > 3000000 && quiet <= 20000000 && g_w.k[c->slot].human) {
                g_w.k[c->slot].human = false;
                papp_log("spacekarting: net: %08lx is quiet: the computer flies its kart\n", (unsigned long)c->id);
            }
            if (quiet > (racing ? 20000000 : 3000000)) {
                host_drop(i);
                i--;
            }
        }
        if (now >= s_next_lobby) {
            msg_lobby_t m;
            memset(&m, 0, sizeof(m));
            hdr(&m.h, NM_LOBBY);
            m.track = s_mine.track;
            m.laps = s_mine.laps;
            m.level = s_mine.level;
            m.ai = s_mine.ai;
            m.racing = s_role == NR_RACE_HOST;
            net_player_t pl[4];
            m.np = (uint8_t)net_host_players(pl);
            for (int i = 0; i < m.np; i++) {
                m.pl[i].id = pl[i].id;
                m.pl[i].kind = pl[i].kind;
            }
            send(&m, sizeof(m));
            s_next_lobby = now + (s_role == NR_HOST ? 200000 : 1000000);
        }
        if (s_role == NR_RACE_HOST) {
            if (now < s_start_until && now >= s_next_start) {
                msg_start_t m;
                hdr(&m.h, NM_START);
                m.seed = s_start.seed;
                m.race_no = s_start.race_no;
                m.track = s_start.track;
                m.laps = s_start.laps;
                m.level = s_start.level;
                m.nk = s_start.nk;
                memcpy(m.kind, s_start.kind, 4);
                memcpy(m.owner, s_start.owner, sizeof(m.owner));
                send(&m, sizeof(m));
                s_next_start = now + 100000;
            }
            if (g_w.tick >= s_last_snap_tick + NET_SNAP_EVERY || g_w.tick < s_last_snap_tick) {
                host_snapshot();
                s_last_snap_tick = g_w.tick;
            }
        }
        break;
    }
    case NR_JOINED:
        if (now >= s_next_join) {
            msg_join_t m;
            hdr(&m.h, NM_JOIN);
            m.kind = s_kind;
            send(&m, sizeof(m));
            s_next_join = now + 300000;
        }
        break;
    case NR_RACE_CLIENT: {
        /* a packet a frame (60 a second at most), each with the last NET_IN_N steps (16 = 133 ms) */
        if (now < s_next_input)
            break;
        s_next_input = now + 15000;
        msg_input_t m;
        memset(&m, 0, sizeof(m));
        hdr(&m.h, NM_INPUT);
        m.slot = (uint8_t)s_my_slot;
        m.race_no = s_cur_race;
        m.tick = g_w.tick;
        for (int j = 0; j < NET_IN_N; j++) {
            if (g_w.tick < (uint32_t)j + 1)
                break;
            uint32_t t = g_w.tick - (uint32_t)j;
            if (s_hist_tag[t % HIST] != t)
                break;
            m.in[j] = s_hist[t % HIST];
            m.n++;
        }
        if (m.n)
            send(&m, sizeof(m));
        break;
    }
    }
}

void net_log_stats(void)
{
    if (!s_en || s_role == NR_OFF)
        return;
    papp_espn_stats_t st;
    memset(&st, 0, sizeof(st));
    int64_t t0 = papp_time_us();
    s_en->stats(&st);
    int stats_us = (int)(papp_time_us() - t0);
    double fr = s_us_frames ? (double)s_us_frames * 1000.0 : 1.0;
    papp_log("spacekarting: net: role %d, sent %lu (fail %lu), rx %lu (dropped %lu), snaps %lu/%lu, replay %.1f (max %lu), "
             "resyncs %lu, margin %d, players %d, stats %d us; per frame poll %.2f sync %.2f send %.2f ms; moved: mine %.2f "
             "(max %.2f), others %.2f (max %.2f) m\n",
             s_role, (unsigned long)s_sent, (unsigned long)s_send_fail, (unsigned long)s_rx, (unsigned long)st.rx_dropped,
             (unsigned long)s_snaps_used, (unsigned long)s_snaps_in,
             s_snaps_used ? (double)s_resim_steps / (double)s_snaps_used : 0.0, (unsigned long)s_resim_max,
             (unsigned long)s_hard, s_margin, 1 + s_ncl, stats_us, (double)s_us_poll / fr, (double)s_us_sync / fr,
             (double)s_us_after / fr, s_err_n ? (double)(s_err_me / (float)s_err_n) : 0.0, (double)s_err_me_max,
             s_err_n ? (double)(s_err_other / (float)s_err_n / (float)(g_w.nk > 1 ? g_w.nk - 1 : 1)) : 0.0,
             (double)s_err_other_max);
    s_us_poll = s_us_sync = s_us_after = s_us_frames = 0;
    s_err_me = s_err_me_max = s_err_other = s_err_other_max = 0;
    s_err_n = 0;
    s_resim_max = 0;
}
