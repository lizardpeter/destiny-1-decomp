/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Bots as players of the game's own session (together.py puts it there; the game runs it between two frames).
 *
 * The console that holds the simulation lists every player of the activity in its session, sends that list to the other
 * consoles, and makes a player in the world of everybody on it (its watcher, 0xBA6830). A bot goes onto that list with the
 * game's own "find or add player" (0xB82670) as one more player of this console, so that every game in the activity makes
 * the same player, and whoever joins later as well.
 *
 * All a console's players sit in seat 0: the message has no room for more (a second seat does not come through it). The
 * seat names one of them, and this game asks it for "me" in some forty places (0xB25A80 every frame: whoever sits there and
 * is somebody else is put out). So here it always names the player who sits here. The others fill the seat from the message
 * with the last of the console's players, and the list's checksum covers it: `tell` has the seat say that while the message
 * is made (0xB82FB0), and only then.
 *
 * Build 56578. gcc -O2 -fPIC -ffreestanding -fno-stack-protector -mno-red-zone -fcf-protection=none -c together.c
 */
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
typedef int i32;

#define WORLD 0x2801518            /* -> the simulation world */
#define WORLD_SESSION 0x5B180      /* i32: which of its session views is in use */
#define VIEWS 0x12A78              /* the views, VIEW_STRIDE each; +0x10 the session's handle */
#define VIEW_STRIDE 0x18258
#define SESSION_OF 0x75F130        /* (handle) -> the session */
#define FIND_OR_ADD 0xB82670       /* (list, console, seat, &id, names, 5 x flag) -> player */
#define SET_PROPERTIES 0xB82B60    /* (list, player, update, controller, which, properties, 0, -1, 16 bytes) */
#define REMOVE 0xB82A40            /* (list, player) */

#define STATE 0x8C48               /* 6 to 9: this console holds the session (0xB8ADEC) */
#define LIST 0x620
#define ME 0x5D0C                  /* in the list: this console */
#define TOLD 0x5D24                /* + 0x40 * console: the last list it has (0xB71D20), -1: it is sent the whole list */
#define SEAT 0x18C                 /* + 0x168 * console: the player its seat names */
#define PLAYERS 0x1C54             /* a bit for each player; the entries follow at ENTRY */
#define ENTRY 0x1C5C
#define ENTRY_SIZE 0xE8
enum { E_ID = 0, E_CONSOLE = 8, E_FLAG = 0x14, E_CONTROLLER = 0x18, E_PROPERTIES = 0x1C, E_NAMES = 0x44, E_BITS = 0x74, E_ACCOUNT = 0x84, E_CHARACTER = 0x8C,
       E_LAST = 0xD4, E_UPDATE = -4 };
#define MOST 20
#define BOTS 11                    /* of one console */
#define BOT_ID 0x0B070000ull       /* the player ids of bots (d1_mp::identity::bot_ids): this and the bot's number << 16, + 1 */

#define AT(t, a) (*(volatile t *)(u64)(a))

enum { ADD = 1, OUT = 2, LOOK = 3 };
enum { NO_SESSION = 1, NOT_OURS = 2, NO_PLAYER = 3, FULL = 4 };

struct order {
    u64 base;                      /* of the game */
    u32 what, count;               /* ADD: how many bots play along; OUT: all of them go */
    i32 why, players, console, me; /* the answer */
    i32 at[MOST];                  /* where each bot is, -1: nowhere */
    struct { u64 player, account, character; } id[MOST];
};

static inline __attribute__((always_inline)) int is_bot(u64 id) { return (id & 0xFFFF) == 1 && id >= BOT_ID && id < BOT_ID + ((u64)MOST << 16); }

static u64 entry(u64 list, i32 i) { return list + ENTRY + (u64)i * ENTRY_SIZE; }

/* The player who sits at this console: the first of its players that is no bot. */
static inline __attribute__((always_inline)) i32 mine(u64 list, i32 console)
{
    u32 there = AT(u32, list + PLAYERS);
    for (i32 i = 0; i < MOST; i++)
        if (there >> i & 1 && AT(i32, entry(list, i) + E_CONSOLE) == console && !is_bot(AT(u64, entry(list, i) + E_ID)))
            return i;
    return -1;
}

/* Called in place of the game's own making of the message (0xB82FB0; it is `make`), with what it is given. */
void tell(u64 list, u64 told, u64 known, u64 message, void (*make)(u64, u64, u64, u64))
{
    i32 console = AT(i32, list + ME), seat = 0;
    int ours = console >= 0 && console < MOST;
    if (ours) {
        seat = AT(i32, list + SEAT + (u64)console * 0x168);
        for (i32 i = 0; i < MOST; i++)
            if (AT(u32, list + PLAYERS) >> i & 1 && AT(i32, entry(list, i) + E_CONSOLE) == console)
                AT(i32, list + SEAT + (u64)console * 0x168) = i;
    }
    make(list, told, known, message);
    if (ours)
        AT(i32, list + SEAT + (u64)console * 0x168) = seat;
}

/* Called in place of the game's own adding of a player to its world (0x90EE70; it is `real`), with the player's record.
 * A bot has the machine id of this console, which is how the game knows its own player: it would give the bot the camera,
 * the controls and a body of its own. So here, and only in this game, a bot is of some other machine. */
i32 enter(u32 index, u8 *record, u32 update, i32 (*real)(u32, u8 *, u32))
{
    u8 other[0xE8] __attribute__((aligned(16)));
    u64 id = AT(u64, record + 0x28);
    if (!is_bot(id))
        return real(index, record, update);
    for (int k = 0; k < 0xE8; k++)
        other[k] = AT(u8, record + k);
    other[0x13] ^= 0x40;
    other[0x12] ^= (u8)(id >> 16);
    return real(index, other, update);
}

static i32 find(u64 list, u64 id)
{
    u32 there = AT(u32, list + PLAYERS);
    for (i32 i = 0; i < MOST; i++)
        if (there >> i & 1 && AT(u64, entry(list, i) + E_ID) == id)
            return i;
    return -1;
}

static u64 list_of(u64 base)
{
    u64 world = AT(u64, base + WORLD), view, session;
    i32 k;
    if (!world || (k = AT(i32, world + WORLD_SESSION)) == -1)
        return 0;
    view = world + VIEWS + (long long)k * VIEW_STRIDE;
    session = ((u64(*)(u64))(base + SESSION_OF))(AT(u64, view + 0x10));
    return session ? session + LIST : 0;
}

/* Called by the hook: (unused, the order). */
u32 together(u32 unused, struct order *o)
{
    u64 base = o->base;
    u64 list = list_of(base), me, session;
    u8 properties[0x90] __attribute__((aligned(16)));
    u64 last[2], names[6];
    i32 seat;
    int gone = 0;
    (void)unused;
    o->players = o->console = o->me = -1;
    for (i32 n = 0; n < MOST; n++)
        o->at[n] = -1;
    if (!list) {
        o->why = NO_SESSION;
        return o->why;
    }
    session = list - LIST;
    o->console = AT(i32, list + ME);
    o->players = (i32)AT(u32, list + PLAYERS);
    o->me = mine(list, o->console);
    o->why = 0;
    if (AT(i32, session + STATE) < 6 || AT(i32, session + STATE) > 9 || o->console < 0 || o->console >= MOST)
        o->why = NOT_OURS;
    else if (o->me < 0)
        o->why = NO_PLAYER;
    if (o->why)
        return o->why;
    me = entry(list, o->me);
    for (i32 n = 0; n < MOST; n++) {
        i32 i = find(list, o->id[n].player);
        int want = o->what == ADD && (u32)n < o->count && n < BOTS;
        if (o->what == LOOK || !o->id[n].player || want == (i >= 0)) {
            o->at[n] = i;
            continue;
        }
        if (!want) {
            ((void (*)(u64, i32))(base + REMOVE))(list, i);
            gone = 1;
            continue;
        }
        if (AT(u32, list + PLAYERS) == (1u << MOST) - 1) {
            o->why = FULL;
            break;
        }
        /* What the player at this console has, with the bot's own account and character. */
        for (int k = 0; k < 6; k++)
            names[k] = AT(u64, me + E_NAMES + 8 * k);
        for (int k = 0; k < 0x90; k++)
            properties[k] = AT(u8, me + E_PROPERTIES + k);
        AT(u64, properties + E_ACCOUNT - E_PROPERTIES) = o->id[n].account;
        AT(u64, properties + E_CHARACTER - E_PROPERTIES) = o->id[n].character;
        last[0] = AT(u64, me + E_LAST);
        last[1] = AT(u64, me + E_LAST + 8);
        u16 bits = AT(u16, me + E_BITS);
        /* A seat that is taken loses its player to whoever is added there, so it is empty for a moment. */
        seat = AT(i32, list + SEAT + (u64)o->console * 0x168);
        AT(i32, list + SEAT + (u64)o->console * 0x168) = -1;
        i = ((i32(*)(u64, i32, i32, u64 *, u64 *, i32, u64, u64, u64, u64))(base + FIND_OR_ADD))(
            list, o->console, 0, &o->id[n].player, names, bits & 1, bits >> 4 & 1, bits >> 2 & 1, bits >> 3 & 1, AT(u8, me + E_FLAG));
        if (i < 0) {
            AT(i32, list + SEAT + (u64)o->console * 0x168) = seat;
            o->why = FULL;
            break;
        }
        /* The watcher makes nobody of a player without a controller (0xBA6E80), and the word that goes through the games about a
         * new player has room for 0 to 3. So several bots have the same one, which let_in (together.py) makes the games take. */
        ((void (*)(u64, i32, i32, i32, u32, u8 *, u64, u64, u64 *))(base + SET_PROPERTIES))(
            list, i, AT(i32, me + E_UPDATE), 1 + n % 3, 0x1FF, properties, 0, 0xFFFFFFFF, last);
        o->at[n] = i;
    }
    AT(i32, list + SEAT + (u64)o->console * 0x168) = mine(list, o->console);
    /* Told of one who left, a game empties the seat; told the whole list, it fills it with the last one. So that all agree,
     * everybody gets the whole list after that. */
    for (int c = 0; gone && c < MOST; c++)
        AT(i32, list + TOLD + 0x40 * c) = -1;
    o->players = (i32)AT(u32, list + PLAYERS);
    return o->why;
}
