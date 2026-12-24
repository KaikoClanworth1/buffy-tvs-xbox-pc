/* Recomp Achievements (RecompLauncher): what the player has done, told to the
 * launcher that started the game. Outside RecompLauncher the library does
 * nothing at all and nothing is sent anywhere (third_party/rl_achievements;
 * its LICENSE is there). docs/achievements.md.
 *
 * The events come from what the trail already watches (btvs_trail.c: the
 * game's own Map_Loaded, Map_Completed and DieAsPlayer) and from one hook of
 * this file's own, ISecretCounter::Trigger:
 *
 *   mission_00 .. 11  a mission is finished: one of its maps was finished and
 *                     the game went on to a map that is not that mission's
 *   game_done         the ending began after the last mission's map
 *   secret_found      a secret was found
 *   secrets_map       every secret of the map being played
 *   map_no_death      a map played from its start to its end without dying
 *
 * The list of achievements is on recomplauncher.com (a copy: docs/achievements.json):
 * it names these events.
 *
 * Also sent: what the player is doing ("Cemetery"), and that a cheat or a
 * test switch is on (unlocks are then kept as casual, not ranked).
 *
 * (tests) RL_ACH_TEST=1 or =<list.json>, started without the launcher: the
 * library writes every message to rl_achievements_test.log (RL_ACH_TEST_LOG).
 * BTVS_TEST_ACH_SECRET=<secs>: that long into a level, a secret is counted as
 * found, through this file's own code and without the game.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <xbox/xboxrecomp.h>
#include "btvs_log.h"
#include "rl_achievements.h"

#ifndef RECOMP_TLS
#define RECOMP_TLS __declspec(thread)
#endif
extern ptrdiff_t g_xbox_mem_offset;
extern RECOMP_TLS uint32_t g_eax, g_ecx, g_edx, g_esp, g_ebx, g_esi, g_edi;

#define G_GAME      0x7D0090u       /* TGO's game object: +0x20 its options, +0x24 its run options */
#define RUN_CHEATS  0x34u           /* run options: a bit a cheat (TScriptFunction_General::CheatActivated) */
#define RUN_SECRETS 0x28u           /* run options: how many secrets the map has (ISecretCounter::GetCount) */
#define OPT_GOD     0x87u           /* options: god mode (TGO::GodMode) */
#define SECRET_SEEN 0x274u          /* ISecretCounter: how many it has counted */

void ISecretCounter_Trigger_0023C7A0(void);
void ISecretCounter_GetCount_0023C640(void);

static int s_on, s_casual;
static char s_map[96];              /* the map being played */
static char s_done[96];             /* the map finished last, until the next one is up */
static int s_from_start;            /* this map was entered at its start, by playing */
static int s_died;
static double s_loaded_at;

static int g_read(uint32_t va, void *out, size_t n)
{
    SIZE_T got = 0;
    if (!g_xbox_mem_offset || va < 0x10000u)
        return 0;
    return ReadProcessMemory(GetCurrentProcess(), (const void *)((uintptr_t)g_xbox_mem_offset + va), out, n, &got)
           && got == n;
}

static uint32_t g32(uint32_t va)
{
    uint32_t v = 0;
    return g_read(va, &v, 4) ? v : 0;
}

/* The library reads the console's memory through this (rules a list may
 * carry, the launcher's memory viewer): the game's own addresses. */
static uint32_t read_memory(uint32_t address, uint8_t *buffer, uint32_t n, void *ud)
{
    (void)ud;
    return n && g_read(address, buffer, n) ? n : 0;
}

/* "m03_cemetery_2" -> 3; -1 for a hub, an arena or anything else. */
static int mission_of(const char *map)
{
    if ((map[0] == 'm' || map[0] == 'M') && map[1] >= '0' && map[1] <= '9' && map[2] >= '0' && map[2] <= '9' && map[3] == '_')
        return (map[1] - '0') * 10 + (map[2] - '0');
    return -1;
}

static const char *place_of(const char *map)
{
    static const char *const k[] = { "Spanish Mission", "Sunnydale High", "The Bronze", "Cemetery", "Mausoleum",
        "Sunken Church", "Mansion", "Docks", "Sunnydale High at night", "Foundry", "Return to the Sunken Church",
        "Dream Realm", "The Apse" };
    int m = mission_of(map);
    if (m >= 0 && m < (int)(sizeof k / sizeof k[0]))
        return k[m];
    if (!_strnicmp(map, "arena", 5))
        return "Arena";
    if (!_strnicmp(map, "hub", 3))
        return "Between missions";
    return map[0] ? "Playing" : "In the menus";
}

static void event(const char *name)
{
    btvs_log("ach", "event %s%s", name, s_casual ? " (casual)" : "");
    rl_ach_event(name);
}

static void casual(const char *why)
{
    if (s_casual)
        return;
    s_casual = 1;
    btvs_log("ach", "unlocks are casual from here on: %s", why);
    rl_ach_casual(why);
}

/* Once, at start-up (main.c). Level loads restart the game inside this
 * process and come by here again: nothing is done twice. */
void btvs_ach_start(void)
{
    static const char *const k_tests[] = { "BTVS_MAP", "BTVS_PAD_SCRIPT", "BTVS_REPLAY", "BTVS_INPUT_PLAYBACK",
        "BTVS_TEST_RELAUNCH", "BTVS_FORCE_DT", "BTVS_TEST_ACH_SECRET" };
    int i, on;
    if (s_on)
        return;
    rl_ach_set_info("buffy-tvs-xbox-pc", BTVS_VERSION);
    on = rl_ach_init("xbox", read_memory, NULL);    /* (0: no launcher; every call is then a no-op) */
    s_on = 1;
    btvs_log("ach", on ? "Recomp Achievements: connected to RecompLauncher"
                       : "Recomp Achievements: not started from RecompLauncher, nothing is sent");
    rl_ach_presence("In the menus");
    /* What changes the game: unlocks with them are kept, not ranked. */
    for (i = 0; i < (int)(sizeof k_tests / sizeof k_tests[0]); i++)
        if (getenv(k_tests[i])) {
            casual("debug");
            break;
        }
}

/* The game's Map_Loaded has run (btvs_trail.c). */
void btvs_ach_level_loaded(const char *map)
{
    int chained = s_done[0] != 0, same = !_stricmp(map, s_map);
    if (!s_on || !map[0])
        return;
    if (chained) {
        int was = mission_of(s_done), now = mission_of(map);
        char name[40];
        if (was >= 0 && was != now && was <= 11) {
            sprintf_s(name, sizeof name, "mission_%02d", was);
            event(name);
        }
        if (was == 12 && !_stricmp(map, "m12_bronze-ending"))
            event("game_done");
    } else {
        /* not reached by finishing the map before: a new game, a saved game or a checkpoint */
        rl_ach_save_loaded();
    }
    /* a map counts as played from its start when the game came to it from the map before, or it is
     * the first map of a new game; coming back to the same map (a checkpoint after dying) keeps what it had */
    if (chained || !same) {
        s_from_start = chained || !_stricmp(map, "m00_spanishmission_1");
        s_died = 0;
    }
    s_done[0] = 0;
    strcpy_s(s_map, sizeof s_map, map);
    s_loaded_at = btvs_uptime();
    rl_ach_presence(place_of(map));
}

/* Before the game's Map_Completed (which saves): the map is finished. */
void btvs_ach_level_done(const char *map)
{
    if (!s_on || !map[0])
        return;
    btvs_log("ach", "map finished: %s", map);
    if (s_from_start && !s_died && mission_of(map) >= 0)
        event("map_no_death");
    if (!_stricmp(map, "m12_bronze-ending"))
        event("game_done");                 /* (should the ending count as a map of its own) */
    strcpy_s(s_done, sizeof s_done, map);
}

void btvs_ach_death(void)
{
    s_died = 1;
}

/* void ISecretCounter::GetCount(long &found, long &total) -- static, cdecl */
static int secrets(int *found, int *total)
{
    uint32_t r[7], scratch, v[2] = { 0, 0 };
    uint8_t *mem = (uint8_t *)(uintptr_t)g_xbox_mem_offset;
    if (!mem || !g32(G_GAME))
        return 0;
    r[0] = g_eax; r[1] = g_ecx; r[2] = g_edx; r[3] = g_ebx; r[4] = g_esi; r[5] = g_edi; r[6] = g_esp;
    scratch = (g_esp - 1024) & ~15u;            /* below anything live on the guest stack */
    memset(mem + scratch, 0, 8);
    g_esp = scratch - 16;
    g_esp -= 4; *(uint32_t *)(mem + g_esp) = scratch + 4;   /* total */
    g_esp -= 4; *(uint32_t *)(mem + g_esp) = scratch;       /* found */
    g_esp -= 4; *(uint32_t *)(mem + g_esp) = 0;             /* return address */
    ISecretCounter_GetCount_0023C640();
    memcpy(v, mem + scratch, 8);
    g_eax = r[0]; g_ecx = r[1]; g_edx = r[2]; g_ebx = r[3]; g_esi = r[4]; g_edi = r[5]; g_esp = r[6];
    *found = (int)v[0];
    *total = (int)v[1];
    return 1;
}

static void secret_found(int found, int total)
{
    btvs_log("ach", "secret %d of %d in %s", found, total, s_map);
    event("secret_found");
    if (total > 0 && found >= total)
        event("secrets_map");
}

/* ISecretCounter::Trigger (thiscall): counts a secret once for each thing that sets it off. */
void btvs_ach_hook_secret(void)
{
    uint32_t self = g_ecx, before = g32(self + SECRET_SEEN), after;
    int found = 0, total = 0;
    ISecretCounter_Trigger_0023C7A0();
    after = g32(self + SECRET_SEEN);
    if (s_on && after > before && after - before < 16 && secrets(&found, &total))
        secret_found(found, total);
}

/* Once a frame, on the game thread (btvs_trail.c's frame hook). */
void btvs_ach_frame(void)
{
    static unsigned n;
    if (!s_on)
        return;
    rl_ach_frame();
    if (++n % 30 == 0 && !s_casual) {       /* twice a second: is a cheat on? */
        uint32_t game = g32(G_GAME), opt = game ? g32(game + 0x20) : 0, run = game ? g32(game + 0x24) : 0;
        uint8_t god = 0;
        if (opt)
            g_read(opt + OPT_GOD, &god, 1);
        if ((run && g32(run + RUN_CHEATS)) || god)
            casual("cheats");
    }
    {   /* (testing) a secret, without the game */
        static int done;
        const char *e = getenv("BTVS_TEST_ACH_SECRET");
        if (e && !done && s_map[0] && s_loaded_at > 0 && btvs_uptime() - s_loaded_at >= atof(e)) {
            int found = 0, total = 0;
            done = 1;
            secrets(&found, &total);
            btvs_log("ach", "(test) the game says %d of %d secrets in %s; one more is pretended", found, total, s_map);
            secret_found(found + 1, total);
        }
    }
}

void btvs_ach_stop(void)
{
    if (s_on)
        rl_ach_shutdown();
    s_on = 0;
}
