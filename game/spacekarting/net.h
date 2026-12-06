/*
 * Space Karting: racing other consoles over ESP-NOW (the launcher's ESPN interface, 0.39+ with the
 * C6 on "-lx1" firmware). Every console runs this same game.
 *
 * Model: host-authoritative, with prediction and replay on the clients.
 *   - Lobby: the host broadcasts NM_LOBBY (track, laps, level, computer drivers, players) 5 times a
 *     second; a client that picks it sends NM_JOIN (its driver) 3 times a second until the race starts.
 *   - NM_START (repeated for 1.5 s): seed, track, laps, the driver and the owner of each slot
 *     (0 = a computer driver, else the console's id). Computer karts take the front of the grid.
 *   - Race: the host runs sim_step() for everyone at 120 Hz. A remote player's kart reads that
 *     console's input for the same step (NM_INPUT, sent every frame, each packet carrying the last
 *     NET_IN_N steps, so a lost packet costs nothing); a step whose input hasn't come yet repeats the
 *     last one, and a button press that comes late is applied at the next step.
 *   - The host broadcasts NM_SNAP 15 times a second: the whole world at its step S (karts, shots,
 *     pods, the random generator: about 1 KB, one packet). A client steps the race itself at once
 *     with its own input (no lag on the controls), keeps its inputs by step, and on each snapshot
 *     takes the host's world and replays its own inputs from S to its current step. The step is
 *     deterministic (fixed step, the world's own random generator, the same code on every console),
 *     so the replay lands where the host will: corrections are small, and only the other players'
 *     karts (whose inputs are guessed as "the same as last") move a little.
 *   - Each snapshot says, per player, how many steps ahead of S that player's newest input was:
 *     the client speeds its clock up or down a little to keep that near NET_LEAD_STEPS.
 *   - A player silent for 3 s (a pause menu, a dropout) gets a computer driver until it is back, and
 *     is dropped after 20 s; a client without snapshots for 0.4 s holds the race,
 *     for 20 s gives up.
 * All packets are broadcast on the launcher's channel (a board on Wi-Fi uses its network's channel,
 * the others channel 1) and start with net_hdr_t.
 */
#pragma once

#include <stdbool.h>
#include <stdint.h>

#define NET_MAGIC      0x534B   /* "SK" */
#define NET_VERSION    3
#define NET_IN_N       16
#define NET_LEAD_STEPS 3
#define NET_SNAP_EVERY 8        /* steps: 15 snapshots a second */
#define NET_MAX_HOSTS  4

enum { NM_LOBBY = 1, NM_JOIN, NM_START, NM_INPUT, NM_SNAP, NM_LEAVE };

typedef struct __attribute__((packed)) {
    uint16_t magic;
    uint8_t  version, type;
    uint32_t from;                  /* the sender's id (from its MAC address) */
    uint32_t session;               /* the host's lobby: packets of other lobbies are ignored */
} net_hdr_t;

typedef struct { uint32_t id; uint8_t kind; } net_player_t;

typedef struct {                    /* a lobby heard (client) or offered (host) */
    uint32_t     host, session;
    uint8_t      track, laps, level, ai, np, racing;
    net_player_t pl[4];
    int8_t       rssi;
    int64_t      seen_us;
} net_lobby_t;

typedef struct {                    /* what NM_START carries */
    uint32_t seed;
    uint8_t  race_no, track, laps, level, nk;
    uint8_t  kind[4];
    uint32_t owner[4];              /* 0 = a computer driver */
} net_start_t;

enum { NR_OFF, NR_HOST, NR_SEARCH, NR_JOINED, NR_RACE_HOST, NR_RACE_CLIENT };

bool     net_present(void);         /* ESPN there and the C6 firmware has ESP-NOW */
bool     net_open(void);            /* ESP-NOW on */
void     net_close(void);           /* tells the others, ESP-NOW off */
int      net_role(void);
uint32_t net_my_id(void);
int      net_channel(void);
const char *net_status(void);       /* a line for the lobby screen */

/* lobby */
void net_host_begin(int track, int laps, int level, int ai, int kind);
int  net_host_players(net_player_t *out);              /* the host first */
void net_search_begin(int kind);
int  net_found(net_lobby_t *out, int max);
void net_join(uint32_t host);
const net_lobby_t *net_joined(void);                   /* NULL until the host lists us */
void net_back_to_lobby(void);                          /* after a race: host -> NR_HOST, client -> NR_JOINED */

/* race */
void net_host_start(net_start_t *st);                  /* fills st (slots), sends it; then sim_reset_slots */
bool net_start_received(net_start_t *st);              /* client: a new race to start */
int  net_my_slot(void);
void net_set_slot(int slot);
/* the inputs for the step about to run (tick g_w.tick + 1); mine = this console's player */
void net_step_inputs(kart_input_t *ki, const kart_input_t *mine);
bool net_client_sync(void);                            /* client: newest snapshot + replay; false = host lost */
bool net_waiting(void);                                /* client: no snapshot lately: hold the race */
float net_clock_adjust(void);                          /* client: seconds to add to the step clock */

void net_poll(void);                                   /* every frame, first: the packets that came in */
void net_after_frame(void);                            /* every frame, last: what's due to send */
void net_log_stats(void);
