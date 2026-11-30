/* btvs_audio_dsound.c - the game's Xbox DirectSound, on the port's mixer.
 *
 * On the console the DSOUND library drives the MCPX audio chip. Here the
 * library is cut off at its API: every entry point the game calls (the flat
 * C functions, and the IDirectSoundStream methods reached through the vtable)
 * is replaced by a host function below. Nothing under them (CMcpxAPU, voices,
 * the DSP image) runs any more. See docs/audio.md for the full list and how
 * the game uses each call.
 *
 * How the replacement is linked: each function is listed in
 * port/src/manual_functions.json, so the recompiler leaves its body out and
 * the name becomes an undefined symbol; "/alternatename" then points it at the
 * host function here. Until the translated code has been regenerated with
 * that list the original body is still in btvs_recomp.lib and wins, so this
 * file links either way (and the port has no sound before the regen).
 *
 * Calling convention: everything is stdcall, `this` first. [esp] is the
 * return address, the arguments follow, the callee pops them.
 */
#include <windows.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "recomp_types.h"
#include "btvs.h"
#include "btvs_audio.h"

extern uint32_t xbox_HeapAlloc(uint32_t size, uint32_t alignment);

#define HOOK(name) \
    void btvs_ds_##name(void); \
    __pragma(comment(linker, "/alternatename:" #name "=btvs_ds_" #name)) \
    void btvs_ds_##name(void)

/* ---- guest-side objects ----------------------------------------------------
 * The game only ever holds these as opaque handles (and, for streams, calls
 * through the vtable in the first word). One 16-byte slot each:
 *   +0  vtable (streams: the game's own IDirectSoundStream vtable, whose
 *       entries are the functions replaced below), 0 otherwise
 *   +4  magic   +8  mixer voice id   +12 reference count */
#define SLOTS            400
#define SLOT_SIZE        16
#define MAGIC_DEVICE     0x44565442u      /* 'BTVD' */
#define MAGIC_BUFFER     0x42565442u      /* 'BTVB' */
#define MAGIC_STREAM     0x53565442u      /* 'BTVS' */
#define STREAM_VTABLE    0x0071295Cu      /* ??_7CDirectSoundStream@DirectSound@@6BIDirectSoundStream@@@ */

#define DS_OK                 0u
#define DSERR_OUTOFMEMORY     0x8007000Eu
#define DSERR_INVALIDPARAM    0x80070057u
#define DSBSTATUS_PLAYING     0x00000001u
#define DSBSTATUS_LOOPING     0x00000004u
#define DSBPLAY_LOOPING       0x00000001u
#define DSSTREAMSTATUS_READY    0x00000001u
#define DSSTREAMSTATUS_PLAYING  0x00010000u
#define DSSTREAMSTATUS_PAUSED   0x00020000u
#define DSSTREAMSTATUS_STARVED  0x00040000u
#define DS3D_DEFERRED         1u

static uint32_t s_pool, s_device, s_fx_desc;
static uint8_t  s_slot_used[SLOTS];
static uint32_t s_stream_max[SLOTS];
static CRITICAL_SECTION s_cs;
static int      s_ready, s_warned_event;
static int      s_trace = -1;               /* BTVS_AUDIO_LOG: stream traffic, once a second */
static struct { uint32_t packets, bytes, starves; uint64_t at; } s_tr[SLOTS];
static int32_t  s_vol_traced[512];          /* BTVS_AUDIO_LOG: the last volume logged per voice (1: none yet) */

/* the listener as the game last set it, pushed to the mixer on commit */
static float    s_lpos[3], s_lfront[3] = { 0, 0, 1 }, s_ltop[3] = { 0, 1, 0 };
static float    s_distance = 1.0f, s_rolloff = 1.0f;

static void log_line(const char *line) { btvs_log("audio", "%s", line); }

static void dlog(const char *fmt, ...)
{
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    log_line(line);
}

static void ret_stdcall(uint32_t result, uint32_t arg_bytes)
{
    g_eax = result;
    g_esp += 4 + arg_bytes;
}

static uint32_t arg(int i) { return MEM32(g_esp + 4 + 4 * (uint32_t)i); }

static float farg(int i)
{
    uint32_t v = arg(i);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

static float memf(uint32_t va)
{
    uint32_t v = MEM32(va);
    float f;
    memcpy(&f, &v, 4);
    return f;
}

/* ---- settings ---------------------------------------------------------------
 * [audio] master / music / effects / speech, 0..100 (Menu area's store). The
 * slider is squared so that the middle of the range sounds like half volume. */
static float pct_gain(const char *key)
{
    int p = btvs_setting_int("audio", key, 100);
    float g;
    if (p < 0) p = 0;
    if (p > 100) p = 100;
    g = (float)p / 100.0f;
    return g * g;
}

static void apply_settings(const char *section, const char *key, void *user)
{
    (void)section; (void)key; (void)user;
    btvs_audio_set_master(pct_gain("master"));
    btvs_audio_set_category(BTVS_CAT_MUSIC, pct_gain("music"));
    btvs_audio_set_category(BTVS_CAT_EFFECTS, pct_gain("effects"));
    btvs_audio_set_category(BTVS_CAT_SPEECH, pct_gain("speech"));
}

static void at_exit(void) { btvs_audio_shutdown(); }

/* Start the mixer and read the volume settings. Also called by the WMA
 * self-test, which has no DirectSoundCreate. */
void btvs_audio_start(int flags)
{
    if (s_ready) return;
    InitializeCriticalSection(&s_cs);
    btvs_audio_set_log(log_line);
    { const char *e = getenv("BTVS_AUDIO_LOG"); s_trace = e && *e && *e != '0'; }
    btvs_audio_init(flags);
    apply_settings(NULL, NULL, NULL);
    btvs_setting_on_change("audio", NULL, apply_settings, NULL);
    atexit(at_exit);
    s_ready = 1;
}

/* ---- slots ----------------------------------------------------------------- */

static uint32_t slot_new(uint32_t magic, int voice)
{
    uint32_t i, va = 0;
    EnterCriticalSection(&s_cs);
    if (!s_pool) {
        s_pool = xbox_HeapAlloc(SLOTS * SLOT_SIZE + 64, 16);
        if (s_pool) {
            memset((void *)XBOX_PTR(s_pool), 0, SLOTS * SLOT_SIZE + 64);
            s_fx_desc = s_pool + SLOTS * SLOT_SIZE;      /* an empty DSEFFECTIMAGEDESC */
        }
    }
    for (i = 0; s_pool && i < SLOTS; i++) {
        if (!s_slot_used[i]) {
            s_slot_used[i] = 1;
            va = s_pool + i * SLOT_SIZE;
            MEM32(va) = magic == MAGIC_STREAM ? STREAM_VTABLE : 0;
            MEM32(va + 4) = magic;
            MEM32(va + 8) = (uint32_t)voice;
            MEM32(va + 12) = 1;
            break;
        }
    }
    LeaveCriticalSection(&s_cs);
    return va;
}

/* The mixer voice behind a guest handle, or -1. */
static int voice_of(uint32_t va, uint32_t magic)
{
    if (!s_pool || va < s_pool || va >= s_pool + SLOTS * SLOT_SIZE || ((va - s_pool) % SLOT_SIZE))
        return -1;
    if (!s_slot_used[(va - s_pool) / SLOT_SIZE] || MEM32(va + 4) != magic)
        return -1;
    return (int)MEM32(va + 8);
}

static uint32_t slot_addref(uint32_t va)
{
    return ++MEM32(va + 12);
}

static uint32_t slot_release(uint32_t va, uint32_t magic)
{
    int v = voice_of(va, magic);
    uint32_t n;
    if (v < 0 && magic != MAGIC_DEVICE) return 0;
    if (magic == MAGIC_DEVICE && (va != s_device || !va)) return 0;
    n = MEM32(va + 12);
    if (n) n--;
    MEM32(va + 12) = n;
    if (n == 0 && magic != MAGIC_DEVICE) {       /* the device handle stays valid */
        btvs_audio_voice_free(v);
        MEM32(va + 4) = 0;
        s_slot_used[(va - s_pool) / SLOT_SIZE] = 0;
    }
    return n;
}

/* WAVEFORMATEX in game memory -> the voice's format. Returns 0 if unsupported. */
static int set_format(int v, uint32_t wfx)
{
    uint32_t tag, ch, rate, block, bits;
    if (!wfx) return 0;
    tag = MEM16(wfx); ch = MEM16(wfx + 2); rate = MEM32(wfx + 4);
    block = MEM16(wfx + 12); bits = MEM16(wfx + 14);
    if ((tag != BTVS_FMT_PCM && tag != BTVS_FMT_XBOX_ADPCM) || ch < 1 || ch > 2) {
        dlog("unsupported sound format: tag 0x%04X, %u channels, %u Hz", tag, ch, rate);
        return 0;
    }
    btvs_audio_voice_format(v, (int)tag, (int)ch, (int)rate, (int)bits, (int)block);
    return 1;
}

/* ---- the device ------------------------------------------------------------ */

/* HRESULT DirectSoundCreate(LPGUID, LPDIRECTSOUND *ppDS, LPUNKNOWN) */
HOOK(DirectSoundCreate_005A8D07)
{
    uint32_t pp = arg(1);
    btvs_audio_start(0);
    if (!s_device) {
        s_device = slot_new(MAGIC_DEVICE, -1);
        dlog("DirectSound replaced by the port's mixer (XAudio2 output)");
    } else {
        slot_addref(s_device);
    }
    if (pp) MEM32(pp) = s_device;
    ret_stdcall(s_device ? DS_OK : DSERR_OUTOFMEMORY, 12);
}

HOOK(IDirectSound_Release_005A6D18)
{
    ret_stdcall(slot_release(arg(0), MAGIC_DEVICE), 4);
}

HOOK(IDirectSound_SetCooperativeLevel_005A6D13) { ret_stdcall(DS_OK, 12); }
HOOK(DirectSoundUseFullHRTF_005A6D44)           { ret_stdcall(DS_OK, 0); }
HOOK(IDirectSound_EnableHeadphones_005A7E50)    { ret_stdcall(DS_OK, 8); }

/* The mixer runs on its own thread; there is no work to pump. */
/* ---- the game's sound manager and time ---------------------------------------
 * TSoundManager::UpdateStatus (0x69350) runs once a frame. It calls DoWork
 * (return address 0x6936D), then takes the time since its last call from
 * GetTickCount (the last value is at 0x7CFD2C) and, on every n-th call, moves
 * each sound's fade level by that time: a sound stopped with a fade-out time
 * (TSoundManager::Stop) is only marked as fading, and is ended here once its
 * level reaches zero.
 *
 * In the port the kernel's tick count stands still, so that time was always
 * zero: no fade ever moved, and a sound the game stopped with a fade went on
 * for ever -- for a loop (the whoosh of a character sent flying), until the
 * level ended. DoWork is ours and is called just before the game reads the
 * clock, so it sets the game's "last tick" back by the real time since the
 * last call. Only the sound manager sees it; the frozen tick itself is the
 * runtime's (docs/AREAS.md). BTVS_SOUND_FADES=0 turns this off (to compare).
 *
 * The manager, in esi at that call: [+8] count, [+0xC] array of sounds,
 * [+0x34] "every n-th call". A sound: [+4] sample ([+0x10] its name), [+0xC]
 * fade level, [+0x10] fade per second, [+0x14] fading out, [+0x2C] handle,
 * [+0x38] flags (2: looping), [+0x3C] its DirectSound buffer. */
#define SM_RETURN      0x0006936Du
#define SM_LAST_TICK   0x007CFD2Cu
#define SM_TICK_PTR    0x00616DC4u

static struct { uint32_t handle; uint64_t since, fading_since, warned; char name[64]; int loop, seen; } s_watch[64];
#define TLOG(...) do { if (s_trace > 0) dlog(__VA_ARGS__); } while (0)

static void sound_manager_time(void)
{
    static int on = -1;
    static LARGE_INTEGER last, freq;
    static double carry;
    LARGE_INTEGER now;
    uint32_t tick;

    if (on < 0) {
        const char *e = getenv("BTVS_SOUND_FADES");
        on = !(e && *e == '0');
        QueryPerformanceFrequency(&freq);
        if (!on) dlog("BTVS_SOUND_FADES=0: the game's sound fades get no time (as before the fix)");
    }
    if (!on) return;
    QueryPerformanceCounter(&now);
    tick = MEM32(MEM32(SM_TICK_PTR));
    if (last.QuadPart && MEM32(SM_LAST_TICK)) {
        double ms = (double)(now.QuadPart - last.QuadPart) * 1000.0 / (double)freq.QuadPart + carry;
        uint32_t whole;
        if (ms > 2000.0) ms = 2000.0;               /* a stall is not two seconds of fade */
        whole = (uint32_t)ms;
        carry = ms - (double)whole;
        MEM32(SM_LAST_TICK) = tick - whole;         /* the game computes tick - last */
    }
    last = now;
}

/* Every loop and every fading sound in the game's list is followed from the
 * frame it appears to the frame it is gone: in full with BTVS_AUDIO_LOG, and
 * always for the two warnings at the end. */
static void trace_game_sounds(uint32_t mgr)
{
    static uint64_t last, last_check;
    static uint32_t calls;
    uint32_t n = MEM32(mgr + 8), arr = MEM32(mgr + 0xC), i;
    uint64_t now = GetTickCount64();
    int k, loops = 0, fading = 0;

    for (k = 0; k < 64; k++) s_watch[k].seen = 0;
    for (i = 0; i < n && i < 256 && arr; i++) {
        uint32_t s = MEM32(arr + i * 4), smp, name, h;
        int loop, fade, free_k = -1;
        if (!s) continue;
        loop = (MEM8(s + 0x38) & 2) != 0; fade = MEM8(s + 0x14) != 0;
        loops += loop; fading += fade;
        if (!loop && !fade) continue;
        h = MEM32(s + 0x2C);
        for (k = 0; k < 64; k++) {
            if (s_watch[k].handle == h) break;
            if (!s_watch[k].handle && free_k < 0) free_k = k;
        }
        if (k == 64) {
            if (free_k < 0) continue;
            k = free_k;
            memset(&s_watch[k], 0, sizeof s_watch[k]);
            s_watch[k].handle = h; s_watch[k].since = now; s_watch[k].loop = loop;
            smp = MEM32(s + 4); name = smp ? MEM32(smp + 0x10) : 0;
            strncpy_s(s_watch[k].name, sizeof s_watch[k].name, name ? (const char *)XBOX_PTR(name) : "?", _TRUNCATE);
            if (loop)
                TLOG("game: loop %X starts: %s (volume %.0f, fade-out time %.2f s, buffer #%d)", h, s_watch[k].name, memf(s + 0x20), memf(s + 0x18),
                     MEM32(s + 0x3C) ? voice_of(MEM32(s + 0x3C), MAGIC_BUFFER) : -1);
        }
        s_watch[k].seen = 1;
        if (fade && !s_watch[k].fading_since) {
            s_watch[k].fading_since = now;
            TLOG("game: %s %X is told to fade out: %s (level %.3f, %.3f a second)", loop ? "loop" : "sound", h,
                 s_watch[k].name, memf(s + 0xC), memf(s + 0x10));
        }
    }
    for (k = 0; k < 64; k++) {
        if (!s_watch[k].handle || s_watch[k].seen) continue;
        if (s_watch[k].fading_since)
            TLOG("game: %s %X ended %.2f s after it was told to fade out: %s", s_watch[k].loop ? "loop" : "sound",
                 s_watch[k].handle, (double)(now - s_watch[k].fading_since) / 1000.0, s_watch[k].name);
        else if (s_watch[k].loop)
            TLOG("game: loop %X ended after %.2f s (stopped at once): %s", s_watch[k].handle,
                 (double)(now - s_watch[k].since) / 1000.0, s_watch[k].name);
        s_watch[k].handle = 0;
    }
    calls++;
    /* Always, whatever the log switch: a player's log must name a sound that
     * will not end. (1) A sound still in the game's list more than 10 s after
     * the game told it to fade out. (2) Eight or more copies of one sample
     * alive at once (the same sound started again and again). Each at most
     * once in 30 s. */
    if (now - last_check >= 1000) {
        static uint64_t piled_at;
        uint32_t j, worst = 0, worst_smp = 0;
        last_check = now;
        for (k = 0; k < 64; k++)
            if (s_watch[k].handle && s_watch[k].fading_since && now - s_watch[k].fading_since > 10000 &&
                (!s_watch[k].warned || now - s_watch[k].warned > 30000)) {
                s_watch[k].warned = now;
                dlog("a sound will not end: %s %s (handle %X) is still playing %.0f s after the game told it to fade out",
                     s_watch[k].loop ? "the loop" : "the sound", s_watch[k].name, s_watch[k].handle,
                     (double)(now - s_watch[k].fading_since) / 1000.0);
            }
        for (i = 0; i < n && i < 256 && arr; i++) {
            uint32_t a = MEM32(arr + i * 4), smp = a ? MEM32(a + 4) : 0, c = 0;
            if (!smp) continue;
            for (j = 0; j < n && j < 256; j++) {
                uint32_t b = MEM32(arr + j * 4);
                if (b && MEM32(b + 4) == smp && MEM32(b + 0x3C)) c++;
            }
            if (c > worst) { worst = c; worst_smp = smp; }
        }
        if (worst >= 8 && (!piled_at || now - piled_at > 30000)) {
            uint32_t name = MEM32(worst_smp + 0x10);
            piled_at = now;
            dlog("a sound is piling up: %u copies of %s are playing at once (%u sounds in the game's list)", worst,
                 name ? (const char *)XBOX_PTR(name) : "?", n);
        }
    }
    if (s_trace > 0 && now - last >= 5000) {
        int stuck = 0;
        for (k = 0; k < 64; k++)
            if (s_watch[k].handle && s_watch[k].fading_since && now - s_watch[k].fading_since > 3000) {
                stuck++;
                TLOG("game: STILL SOUNDING %.1f s after it was told to fade out: %s %X %s",
                     (double)(now - s_watch[k].fading_since) / 1000.0, s_watch[k].loop ? "loop" : "sound",
                     s_watch[k].handle, s_watch[k].name);
            }
        TLOG("game sounds: %u in the list, %d loops, %d fading (%d of them for more than 3 s); %u updates in 5 s, "
             "every %u. one works; the game's tick is %u", n, loops, fading, stuck, calls, MEM32(mgr + 0x34),
             MEM32(MEM32(SM_TICK_PTR)));
        last = now; calls = 0;
    }
}

/* (testing) BTVS_TEST_SOUND_FADE=<seconds>[:<fade seconds>]: that long after
 * the first sound update, the first looping sound in the game's list is
 * marked exactly as TSoundManager::Stop(handle, fade) marks it (0x695C3:
 * fade time, level 1, rate = [0x618C70] / time, "fading out"). The game's own
 * update then has to end it. Off unless set. */
static void test_sound_fade(uint32_t mgr)
{
    static int state = -1;
    static double at, fade_s = 1.0;
    static uint64_t t0;
    uint32_t n, arr, i;

    if (state < 0) {
        const char *e = getenv("BTVS_TEST_SOUND_FADE"), *c;
        state = e && *e ? 1 : 0;
        if (state) {
            at = atof(e);
            if ((c = strchr(e, ':')) != NULL && atof(c + 1) > 0.0) fade_s = atof(c + 1);
        }
    }
    if (state != 1) return;
    if (!t0) {
        if (MEM32(mgr + 8) == 0) return;            /* count from the first frame with sounds */
        t0 = GetTickCount64();
    }
    if ((double)(GetTickCount64() - t0) < at * 1000.0) return;
    n = MEM32(mgr + 8); arr = MEM32(mgr + 0xC);
    for (i = 0; i < n && i < 256 && arr; i++) {
        uint32_t s = MEM32(arr + i * 4), smp, name;
        float f;
        if (!s || !(MEM8(s + 0x38) & 2) || MEM8(s + 0x14) || !MEM32(s + 0x3C)) continue;
        smp = MEM32(s + 4); name = smp ? MEM32(smp + 0x10) : 0;
        f = (float)fade_s;            memcpy((void *)XBOX_PTR(s + 0x18), &f, 4);
        f = 1.0f;                     memcpy((void *)XBOX_PTR(s + 0x0C), &f, 4);
        f = memf(0x00618C70u) / (float)fade_s; memcpy((void *)XBOX_PTR(s + 0x10), &f, 4);
        MEM8(s + 0x14) = 1;
        dlog("BTVS_TEST_SOUND_FADE: loop %X (%s, buffer #%d) marked as the game's Stop with a %.2f s fade marks it "
             "(rate %.3f a second)", MEM32(s + 0x2C), name ? (const char *)XBOX_PTR(name) : "?",
             voice_of(MEM32(s + 0x3C), MAGIC_BUFFER), fade_s, f);
        state = 2;
        return;
    }
}

HOOK(DirectSoundDoWork_005A7835)
{
    if (MEM32(g_esp) == SM_RETURN && g_esi) {
        test_sound_fade(g_esi);
        trace_game_sounds(g_esi);
        sound_manager_time();
    }
    ret_stdcall(DS_OK, 0);
}

/* HRESULT DownloadEffectsImage(pDS, pvImage, dwSize, pImageLoc, ppImageDesc)
 * dsstdfx.bin is DSP microcode for the console's effects processor (reverb
 * sends, the 3D cross-talk filters). It is not run; see docs/audio.md. */
HOOK(IDirectSound_DownloadEffectsImage_005A7738)
{
    uint32_t pp = arg(4);
    if (pp) MEM32(pp) = s_fx_desc;
    ret_stdcall(DS_OK, 20);
}

/* HRESULT GetTime(pDS, REFERENCE_TIME *prt): the audio clock in 100 ns units. */
HOOK(IDirectSound_GetTime_005A775F)
{
    uint32_t p = arg(1);
    uint64_t t = btvs_audio_clock() * 625u / 3u;       /* frames at 48 kHz -> 100 ns */
    if (p) { MEM32(p) = (uint32_t)t; MEM32(p + 4) = (uint32_t)(t >> 32); }
    ret_stdcall(DS_OK, 8);
}

static void listener_push(void)
{
    btvs_audio_listener(s_lpos, s_lfront, s_ltop);
    btvs_audio_listener_factors(s_distance, s_rolloff);
}

HOOK(IDirectSound_SetPosition_005A8789)
{
    s_lpos[0] = farg(1); s_lpos[1] = farg(2); s_lpos[2] = farg(3);
    if (arg(4) != DS3D_DEFERRED) listener_push();
    ret_stdcall(DS_OK, 20);
}

HOOK(IDirectSound_SetOrientation_005A873F)
{
    s_lfront[0] = farg(1); s_lfront[1] = farg(2); s_lfront[2] = farg(3);
    s_ltop[0] = farg(4); s_ltop[1] = farg(5); s_ltop[2] = farg(6);
    if (arg(7) != DS3D_DEFERRED) listener_push();
    ret_stdcall(DS_OK, 32);
}

HOOK(IDirectSound_SetDistanceFactor_005A86F7)
{
    s_distance = farg(1);
    if (arg(2) != DS3D_DEFERRED) listener_push();
    ret_stdcall(DS_OK, 12);
}

HOOK(IDirectSound_SetRolloffFactor_005A87BE)
{
    s_rolloff = farg(1);
    if (arg(2) != DS3D_DEFERRED) listener_push();
    ret_stdcall(DS_OK, 12);
}

/* Doppler shift, listener velocity and the I3DL2 reverb are not modelled. */
HOOK(IDirectSound_SetDopplerFactor_005A871B)    { ret_stdcall(DS_OK, 12); }
HOOK(IDirectSound_SetVelocity_005A87E2)         { ret_stdcall(DS_OK, 20); }
HOOK(IDirectSound_SetI3DL2Listener_005A8817)    { ret_stdcall(DS_OK, 12); }

HOOK(IDirectSound_CommitDeferredSettings_005A7E6C)
{
    listener_push();
    ret_stdcall(DS_OK, 4);
}

/* ---- buffers --------------------------------------------------------------- */

/* HRESULT CreateSoundBuffer(pDS, const DSBUFFERDESC *, LPDIRECTSOUNDBUFFER *, LPUNKNOWN)
 * DSBUFFERDESC { dwSize, dwFlags, dwBufferBytes, lpwfxFormat, lpMixBins, dwInputMixBin }
 * The game always asks for 0 bytes and attaches its sample with SetBufferData. */
HOOK(IDirectSound_CreateSoundBuffer_005A8B4D)
{
    uint32_t desc = arg(1), pp = arg(2), va = 0, hr = DSERR_INVALIDPARAM;
    int v;
    if (pp) MEM32(pp) = 0;
    if (desc && pp) {
        v = btvs_audio_voice_new(0);
        if (v < 0) {
            hr = DSERR_OUTOFMEMORY;
        } else if (!set_format(v, MEM32(desc + 12)) || (va = slot_new(MAGIC_BUFFER, v)) == 0) {
            btvs_audio_voice_free(v);
        } else {
            MEM32(pp) = va;
            hr = DS_OK;
        }
    }
    ret_stdcall(hr, 16);
}

HOOK(IDirectSoundBuffer_Release_005A6D2E)
{
    ret_stdcall(slot_release(arg(0), MAGIC_BUFFER), 4);
}

/* HRESULT SetBufferData(pBuffer, LPVOID pvData, DWORD dwBytes): the sample
 * stays in game memory and is decoded from there as it plays. (NULL, 0)
 * detaches it; the game does that before it frees a sample. */
HOOK(IDirectSoundBuffer_SetBufferData_005A8837)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    uint32_t data = arg(1), bytes = arg(2);
    if (s_trace > 0 && v >= 0) {
        /* The sample's file name, if the game keeps the pak's layout in
         * memory: a path string just before the RIFF the data sits in. */
        char name[80] = "";
        if (data > 0x10400) {
            const uint8_t *p = (const uint8_t *)XBOX_PTR(data);
            int back, e, b;
            for (back = 8; back < 256; back++)
                if (!memcmp(p - back, "RIFF", 4)) break;
            if (back < 256) {
                e = back;
                while (e - back < 16 && p[-e - 1] == 0) e++;
                b = e;
                while (b - e < 70 && p[-b - 1] >= 32 && p[-b - 1] < 127) b++;
                if (b - e >= 4) { memcpy(name, p - b, (size_t)(b - e)); name[b - e] = 0; }
            }
        }
        dlog("ds   #%d SetBufferData %08X %u bytes %s", v, data, bytes, name);
        s_vol_traced[v & 511] = 1;
    }
    if (v >= 0) {
        if (!data || !bytes) {
            btvs_audio_voice_data(v, NULL, 0);
        } else {
            /* Dialogue lines are RIFF files with lip-sync chunks ("wrds",
             * "phon") right after the sample data; effects have none. That
             * is what tells speech from effects for the volume sliders. */
            /* (CSample keeps the whole file and points into it; its chunk
             * walk does not pad odd sizes.) */
            const uint8_t *end = (const uint8_t *)XBOX_PTR(data + bytes);
            int speech = !memcmp(end, "wrds", 4) || !memcmp(end, "phon", 4);
            btvs_audio_voice_category(v, speech ? BTVS_CAT_SPEECH : BTVS_CAT_EFFECTS);
            btvs_audio_voice_data(v, (const void *)XBOX_PTR(data), bytes);
        }
    }
    ret_stdcall(DS_OK, 12);
}

/* HRESULT Play(pBuffer, dwReserved1, dwReserved2, dwFlags) */
HOOK(IDirectSoundBuffer_Play_005A77B3)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    if (s_trace && v >= 0)
        dlog("ds   #%d Play flags %x%s", v, arg(3), btvs_audio_voice_playing(v) ? " (already playing)" : "");
    if (v >= 0) btvs_audio_voice_play(v, (arg(3) & DSBPLAY_LOOPING) != 0);
    ret_stdcall(DS_OK, 16);
}

HOOK(IDirectSoundBuffer_Stop_005A77D7)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    if (s_trace && v >= 0)
        dlog("ds   #%d Stop%s", v, btvs_audio_voice_playing(v) ? "" : " (not playing)");
    if (v >= 0) btvs_audio_voice_stop(v);
    ret_stdcall(DS_OK, 4);
}

HOOK(IDirectSoundBuffer_GetStatus_005A77EF)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    uint32_t p = arg(1);
    if (p) MEM32(p) = (v >= 0 && btvs_audio_voice_playing(v)) ? DSBSTATUS_PLAYING : 0;
    ret_stdcall(DS_OK, 8);
}

/* HRESULT GetCurrentPosition(pBuffer, LPDWORD pdwPlay, LPDWORD pdwWrite), in bytes */
HOOK(IDirectSoundBuffer_GetCurrentPosition_005A780B)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    uint32_t play = arg(1), write = arg(2), pos = v >= 0 ? btvs_audio_voice_cursor(v) : 0;
    if (play) MEM32(play) = pos;
    if (write) MEM32(write) = pos;
    ret_stdcall(DS_OK, 12);
}

HOOK(IDirectSoundBuffer_SetVolume_005A777B)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    if (s_trace > 0 && v >= 0) {
        /* volume moves of more than 8 dB (a loop faded in or out by the game) */
        int32_t mb = (int32_t)arg(1), was = s_vol_traced[v & 511];
        if (was == 1 || mb - was > 800 || was - mb > 800) {
            if (was != 1) dlog("ds   #%d SetVolume %d (was %d)", v, mb, was);
            s_vol_traced[v & 511] = mb;
        }
    }
    if (v >= 0) btvs_audio_voice_volume(v, (int32_t)arg(1));
    ret_stdcall(DS_OK, 8);
}

HOOK(IDirectSoundBuffer_SetHeadroom_005A7797)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    if (v >= 0) btvs_audio_voice_headroom(v, (int32_t)arg(1));
    ret_stdcall(DS_OK, 8);
}

HOOK(IDirectSoundBuffer_SetFrequency_005A7E84)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    if (v >= 0) btvs_audio_voice_frequency(v, (int)arg(1));
    ret_stdcall(DS_OK, 8);
}

/* HRESULT SetAllParameters(pBuffer, const DS3DBUFFER *, DWORD dwApply)
 * DS3DBUFFER (XDK 4432, 0x4C bytes): +4 vPosition, +16 vVelocity, +28/+32 cone
 * angles, +36 vConeOrientation, +48 lConeOutsideVolume, +52 flMinDistance,
 * +56 flMaxDistance, +60 dwMode, +64 distance / +68 rolloff / +72 doppler.
 * The game sets min = max = 1e6 (no distance roll-off: it works out the
 * attenuation itself and sends it with SetVolume), so only the direction is
 * left for us. Cones, velocity and the per-buffer factors are not modelled. */
HOOK(IDirectSoundBuffer_SetAllParameters_005A7EA0)
{
    int v = voice_of(arg(0), MAGIC_BUFFER);
    uint32_t p = arg(1);
    if (v >= 0 && p) {
        float pos[3];
        pos[0] = memf(p + 4); pos[1] = memf(p + 8); pos[2] = memf(p + 12);
        btvs_audio_voice_3d(v, (int)MEM32(p + 60), pos, memf(p + 52), memf(p + 56));
    }
    ret_stdcall(DS_OK, 12);
}

/* Per-source reverb sends (occlusion, obstruction) are not modelled. */
HOOK(IDirectSoundBuffer_SetI3DL2Source_005A7EC0) { ret_stdcall(DS_OK, 12); }

/* ---- streams ---------------------------------------------------------------
 * Used for the WMA music (the game decodes 8 KB packets with the WMA decoder
 * and keeps up to 6 queued) and by the WMV movie player. */

/* HRESULT DirectSoundCreateStream(const DSSTREAMDESC *, LPDIRECTSOUNDSTREAM *)
 * DSSTREAMDESC { dwFlags, dwMaxAttachedPackets, lpwfxFormat, lpfnCallback,
 *                lpvContext, lpMixBins } */
HOOK(DirectSoundCreateStream_005A8D4E)
{
    uint32_t desc = arg(0), pp = arg(1), va = 0, hr = DSERR_INVALIDPARAM;
    int v;
    btvs_audio_start(0);
    if (pp) MEM32(pp) = 0;
    if (desc && pp) {
        v = btvs_audio_voice_new(1);
        if (v < 0) {
            hr = DSERR_OUTOFMEMORY;
        } else if (!set_format(v, MEM32(desc + 8)) || (va = slot_new(MAGIC_STREAM, v)) == 0) {
            btvs_audio_voice_free(v);
        } else {
            s_stream_max[(va - s_pool) / SLOT_SIZE] = MEM32(desc + 4) ? MEM32(desc + 4) : 1;
            if (MEM32(desc + 12))
                dlog("stream %08X wants a packet callback (%08X): not supported", va, MEM32(desc + 12));
            MEM32(pp) = va;
            hr = DS_OK;
                    if (s_trace) {
                uint32_t w = MEM32(desc + 8);
                dlog("stream %08X: tag %u, %u Hz, %u ch, %u bits, %u packets max, flags %X", va,
                     MEM16(w), MEM32(w + 4), MEM16(w + 2), MEM16(w + 14), MEM32(desc + 4), MEM32(desc));
                memset(&s_tr[(va - s_pool) / SLOT_SIZE], 0, sizeof s_tr[0]);
            }
        }
    }
    ret_stdcall(hr, 8);
}

HOOK(DirectSound_CDirectSoundStream_AddRef_005A7387)
{
    uint32_t va = arg(0);
    ret_stdcall(voice_of(va, MAGIC_STREAM) >= 0 ? slot_addref(va) : 0, 4);
}

HOOK(DirectSound_CDirectSoundStream_Release_005A73CE)
{
    ret_stdcall(slot_release(arg(0), MAGIC_STREAM), 4);
}

/* HRESULT GetInfo(this, XMEDIAINFO *): { dwFlags, dwInputSize, dwOutputSize, dwMaxLookahead } */
HOOK(DirectSound_CDirectSoundStream_GetInfo_005A741C)
{
    uint32_t p = arg(1);
    if (p) {
        MEM32(p) = 0x1 | 0x4;        /* fixed sample size, input completes asynchronously */
        MEM32(p + 4) = 4;
        MEM32(p + 8) = 0;
        MEM32(p + 12) = 0;
    }
    ret_stdcall(DS_OK, 8);
}

HOOK(DirectSound_CDirectSoundStream_GetStatus_005A751D)
{
    uint32_t va = arg(0), p = arg(1), st = 0;
    int v = voice_of(va, MAGIC_STREAM);
    if (v >= 0) {
        int q = btvs_audio_stream_queued(v);
        if ((uint32_t)q < s_stream_max[(va - s_pool) / SLOT_SIZE]) st |= DSSTREAMSTATUS_READY;
        if (btvs_audio_voice_playing(v)) st |= DSSTREAMSTATUS_PLAYING;
        else if (q) st |= DSSTREAMSTATUS_PAUSED;
        else st |= DSSTREAMSTATUS_STARVED;
    }
    if (p) MEM32(p) = st;
    ret_stdcall(DS_OK, 8);
}

/* HRESULT Process(this, const XMEDIAPACKET *pInput, const XMEDIAPACKET *pOutput)
 * XMEDIAPACKET { pvBuffer, dwMaxSize, pdwCompletedSize, pdwStatus,
 *                hCompletionEvent / pContext, prtTimestamp }
 * The data is copied, so the game may reuse the buffer once the status it
 * polls leaves "pending"; that happens when the mixer has played the packet. */
HOOK(DirectSound_CDirectSoundStream_Process_005A756E)
{
    int v = voice_of(arg(0), MAGIC_STREAM);
    uint32_t in = arg(1), hr = DS_OK;
    if (v >= 0 && in) {
        uint32_t data = MEM32(in), size = MEM32(in + 4), done = MEM32(in + 8), status = MEM32(in + 12);
        if (MEM32(in + 16) && !s_warned_event) {
            s_warned_event = 1;
            dlog("a stream packet carries a completion event/context (%08X): not signalled", MEM32(in + 16));
        }
        if (!data ||
            !btvs_audio_stream_submit(v, (const void *)XBOX_PTR(data), size,
                                      status ? (volatile uint32_t *)XBOX_PTR(status) : NULL,
                                      done ? (volatile uint32_t *)XBOX_PTR(done) : NULL)) {
            if (status) MEM32(status) = 0x80004005u;
            hr = 0x80004005u;
            if (s_trace > 0) dlog("stream %08X: packet of %u bytes refused (%d queued)", arg(0), size,
                                  btvs_audio_stream_queued(v));
        } else if (s_trace > 0) {
            uint32_t i = (arg(0) - s_pool) / SLOT_SIZE;
            uint64_t now = btvs_audio_clock();
            s_tr[i].packets++; s_tr[i].bytes += size;
            if (now - s_tr[i].at >= BTVS_AUDIO_RATE) {
                uint32_t st = btvs_audio_stream_starves(v);
                dlog("stream %08X at %.1f s: %u packets, %u bytes in; %d queued; ran dry %u times; %llu late frames dropped so far",
                     arg(0), (double)now / BTVS_AUDIO_RATE, s_tr[i].packets, s_tr[i].bytes,
                     btvs_audio_stream_queued(v), st - s_tr[i].starves,
                     (unsigned long long)btvs_audio_stream_skipped(v));
                s_tr[i].packets = s_tr[i].bytes = 0; s_tr[i].starves = st; s_tr[i].at = now;
            }
        }
    }
    ret_stdcall(hr, 12);
}

HOOK(DirectSound_CDirectSoundStream_Discontinuity_005A7483) { ret_stdcall(DS_OK, 4); }

HOOK(DirectSound_CDirectSoundStream_Flush_005A74D0)
{
    int v = voice_of(arg(0), MAGIC_STREAM);
    if (v >= 0 && s_trace > 0) dlog("stream %08X: flush (%d queued)", arg(0), btvs_audio_stream_queued(v));
    if (v >= 0) btvs_audio_stream_flush(v);
    ret_stdcall(DS_OK, 4);
}

HOOK(IDirectSoundStream_SetVolume_005A782B)
{
    int v = voice_of(arg(0), MAGIC_STREAM);
    static int32_t last = 1;
    if (v >= 0 && s_trace > 0 && (int32_t)arg(1) != last) {
        last = (int32_t)arg(1);
        dlog("stream %08X: volume %d", arg(0), last);
    }
    if (v >= 0) btvs_audio_voice_volume(v, (int32_t)arg(1));
    ret_stdcall(DS_OK, 8);
}

/* HRESULT Pause(pStream, DWORD dwPause): 0 resume, 1 pause */
HOOK(IDirectSoundStream_Pause_005A7830)
{
    int v = voice_of(arg(0), MAGIC_STREAM);
    if (v >= 0 && s_trace > 0) dlog("stream %08X: pause %u", arg(0), arg(1));
    if (v >= 0) btvs_audio_stream_pause(v, arg(1) != 0);
    ret_stdcall(DS_OK, 8);
}

/* ---- music file reads --------------------------------------------------------
 * The WMA decoder asks the game for file bytes through WMAStreamCallback
 * (fseek + fread on the music thread). It is reached through a pointer, so
 * recomp_manual.c can hand out this replacement instead (no regen needed).
 *
 * Why: the game keeps only 0.28 s of music queued, and a file read that the
 * disk holds up for longer than that (seen: 200-300 ms reads while other
 * programs used the disk) is a hole in the music. So the first read of a
 * track reads the whole file (1-3 MB) through the game's own fseek/fread into
 * host memory, and every later read is a copy. The game's bookkeeping
 * (buffer turn-taking, the "wrapped" flag its loop detection reads) is kept
 * exactly. BTVS_MUSIC_PRELOAD=0 gives the game's own callback back.
 *
 * CMusicBufferDS: +0x70 last offset, +0x74 the one before, +0x78 wrapped,
 * +0x7C FILE *, +0x80/+0x84 the two read buffers, +0x8C whose turn. */
extern void WMAStreamCallback_00067100(void);
extern void fseek_0057EE2A(void);
extern void fread_0057EF6B(void);
extern void TFileName_GetRoot_002B6000(void);

#define MUSIC_FILES   4
#define MUSIC_MAX     (64u << 20)
static struct { uint32_t self, file, size; uint8_t *data; char name[128]; } s_music[MUSIC_FILES];
static int s_music_next, s_preload = -1;

static uint32_t guest_cdecl(recomp_func_t fn, int nargs, const uint32_t *args)
{
    uint32_t saved = g_esp;
    int i;
    for (i = nargs - 1; i >= 0; i--) PUSH32(g_esp, args[i]);
    PUSH32(g_esp, 0);
    fn();
    g_esp = saved;
    return g_eax;
}

static uint32_t guest_read_at(uint32_t file, uint32_t off, uint32_t buf, uint32_t n)
{
    uint32_t a[4];
    a[0] = file; a[1] = off; a[2] = 0;
    guest_cdecl(fseek_0057EE2A, 3, a);
    a[0] = buf; a[1] = 1; a[2] = n; a[3] = file;
    return guest_cdecl(fread_0057EF6B, 4, a);
}

static double ms_since(const LARGE_INTEGER *t0)
{
    LARGE_INTEGER f, t;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&t);
    return (double)(t.QuadPart - t0->QuadPart) * 1000.0 / (double)f.QuadPart;
}

/* The whole track, read from the host file behind the path the game opened
 * (CMusicBufferDS::CreateSoundBuffer: sprintf("%s%s", TFileName::GetRoot(),
 * name), the name at [[this+4]+0x10]). NULL if it cannot be found. */
static uint8_t *music_load(uint32_t self, uint32_t *size)
{
    extern int xbox_translate_path(const char *xbox_path, wchar_t *host, unsigned long n);
    char xpath[300], alt[320];
    wchar_t host[MAX_PATH];
    uint32_t info = MEM32(self + 4), name = info ? MEM32(info + 0x10) : 0, root;
    uint8_t *data = NULL;
    LARGE_INTEGER sz;
    DWORD got = 0;
    HANDLE h;

    if (!name) return NULL;
    root = guest_cdecl(TFileName_GetRoot_002B6000, 0, NULL);
    if (!root) return NULL;
    _snprintf_s(xpath, sizeof xpath, _TRUNCATE, "%s%s", (const char *)XBOX_PTR(root), (const char *)XBOX_PTR(name));
    _snprintf_s(alt, sizeof alt, _TRUNCATE, "\\??\\%s", xpath);
    if (!xbox_translate_path(xpath, host, MAX_PATH) && !xbox_translate_path(alt, host, MAX_PATH))
        return NULL;
    h = CreateFileW(host, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                    OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        if (xbox_translate_path(alt, host, MAX_PATH))
            h = CreateFileW(host, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                            OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
        if (h == INVALID_HANDLE_VALUE) {
            if (s_trace > 0) dlog("music: %s not found on the PC side; the game reads it itself", xpath);
            return NULL;
        }
    }
    if (GetFileSizeEx(h, &sz) && sz.QuadPart > 0 && sz.QuadPart <= MUSIC_MAX &&
        (data = (uint8_t *)malloc((size_t)sz.QuadPart)) != NULL) {
        if (!ReadFile(h, data, (DWORD)sz.QuadPart, &got, NULL) || got != (DWORD)sz.QuadPart) {
            free(data);
            data = NULL;
        }
    }
    CloseHandle(h);
    *size = data ? got : 0;
    return data;
}

static void wma_read(void)
{
    uint32_t self = arg(0), off = arg(1), n = arg(2), pp = arg(3);
    uint32_t turn, buf, file, prev, got, i;
    int slot = -1;
    const char *track;
    LARGE_INTEGER t0;

    if (s_preload < 0) {
        const char *e = getenv("BTVS_MUSIC_PRELOAD");
        s_preload = !(e && *e == '0');
    }
    QueryPerformanceCounter(&t0);
    if (!s_preload || !self || !n || !pp) {
        WMAStreamCallback_00067100();
        if (s_trace > 0 && ms_since(&t0) > 50.0) dlog("music: a file read took %.0f ms", ms_since(&t0));
        return;
    }
    turn = MEM32(self + 0x8C) & 1;
    buf = MEM32(self + 0x80 + turn * 4);
    file = MEM32(self + 0x7C);

    {
        uint32_t info = MEM32(self + 4), name = info ? MEM32(info + 0x10) : 0;
        track = name ? (const char *)XBOX_PTR(name) : "";
    }
    for (i = 0; i < MUSIC_FILES; i++)
        if (s_music[i].data && s_music[i].self == self && s_music[i].file == file) slot = (int)i;
    /* The game uses a music object and its FILE again for the next piece, and
     * 59 of the 62 tracks begin with the same 30 bytes (all the decoder asks
     * for first), so only the name tells a held track from a new one. Without
     * this the piece before was played again in place of the new one. */
    if (slot >= 0 && strncmp(s_music[slot].name, track, sizeof s_music[slot].name - 1)) {
        dlog("music: %s follows %s in the same music object; the held track is dropped", track,
             s_music[slot].name);
        free(s_music[slot].data);
        s_music[slot].data = NULL;
        slot = -1;
        if (off != 0) {                             /* mid-track: the game's own read */
            WMAStreamCallback_00067100();
            return;
        }
    }
    if (s_trace > 0 && off == 0)
        dlog("music: %08X reads %u bytes from the start of %s (FILE %08X)%s", self, n, track, file,
             slot >= 0 ? ", a track is held for it" : "");
    if (slot >= 0 && off == 0) {
        /* A read from the start: a new track may have been opened behind the
         * same FILE. One real read tells. */
        got = guest_read_at(file, 0, buf, n);
        if (got > s_music[slot].size || memcmp((void *)XBOX_PTR(buf), s_music[slot].data, got) ||
            (got < n && got != s_music[slot].size)) {
            free(s_music[slot].data);
            s_music[slot].data = NULL;
            slot = -1;
        }
    }
    if (slot < 0) {
        uint8_t *data = NULL;
        uint32_t size = 0;
        if (off == 0) {
            data = music_load(self, &size);
            /* it must be the file the game has open: its first bytes say */
            got = data ? guest_read_at(file, 0, buf, n) : 0;
            if (data && (got == 0 || got > n || got > size || memcmp((void *)XBOX_PTR(buf), data, got))) {
                free(data);
                data = NULL;
            }
        }
        if (!data) {                                /* not found or not the same: the game's way */
            WMAStreamCallback_00067100();
            return;
        }
        for (i = 0; i < MUSIC_FILES; i++)
            if (s_music[i].self == self) { slot = (int)i; break; }
        if (slot < 0) { slot = s_music_next; s_music_next = (s_music_next + 1) % MUSIC_FILES; }
        free(s_music[slot].data);
        s_music[slot].self = self; s_music[slot].file = file;
        s_music[slot].data = data; s_music[slot].size = size;
        strncpy_s(s_music[slot].name, sizeof s_music[slot].name, track, _TRUNCATE);
        if (s_trace > 0) dlog("music: track of %u bytes read ahead in %.0f ms", size, ms_since(&t0));
    }

    /* what the game's callback does, with a copy for the fseek + fread */
    MEM32(self + 0x8C) = (turn - 1) & 1;
    MEM32(pp) = buf;
    if (off < s_music[slot].size) {
        uint32_t have = s_music[slot].size - off;
        memcpy((void *)XBOX_PTR(buf), s_music[slot].data + off, have < n ? have : n);
    }
    prev = MEM32(self + 0x70);
    MEM32(self + 0x74) = prev;
    MEM32(self + 0x70) = off;
    if (prev > off) MEM8(self + 0x78) = 1;
    ret_stdcall(n, 16);
}

/* The game is about to be put back to its start inside this process
 * (btvs_boot_restart.c). Called on the game thread: the game's other threads
 * have ended and its memory is still there, to be wiped right after. All
 * that is known about the game by address is forgotten: the handle pool (a
 * block of the game's heap), the device handle, every buffer and stream with
 * its mixer voice, the listener, the music tracks held for the game's music
 * objects. The mixer thread, the sound device, the audio clock and a
 * BTVS_AUDIO_DUMP stay: one device and one dump file for the session. */
void btvs_audio_reboot(void)
{
    int i, slots = 0, tracks = 0, voices;

    if (!s_ready) return;
    /* First the voices, under the mixer's lock: after this the mixer thread
     * reads no sample from game memory and writes no packet status there. */
    voices = btvs_audio_reset_voices();

    EnterCriticalSection(&s_cs);
    for (i = 0; i < SLOTS; i++) slots += s_slot_used[i] != 0;
    memset(s_slot_used, 0, sizeof s_slot_used);
    memset(s_stream_max, 0, sizeof s_stream_max);
    memset(s_tr, 0, sizeof s_tr);
    memset(s_watch, 0, sizeof s_watch);
    s_pool = s_device = s_fx_desc = 0;          /* the new run's heap owns that address again */
    s_lpos[0] = s_lpos[1] = s_lpos[2] = 0.0f;
    s_lfront[0] = 0.0f; s_lfront[1] = 0.0f; s_lfront[2] = 1.0f;
    s_ltop[0] = 0.0f; s_ltop[1] = 1.0f; s_ltop[2] = 0.0f;
    s_distance = 1.0f; s_rolloff = 1.0f;
    for (i = 0; i < MUSIC_FILES; i++) {
        tracks += s_music[i].data != NULL;
        free(s_music[i].data);
    }
    memset(s_music, 0, sizeof s_music);
    s_music_next = 0;
    LeaveCriticalSection(&s_cs);

    dlog("the game restarts in this process: %d voices stopped and freed (%d handles, %d music tracks held); "
         "device, clock and dump carry on at %.1f s", voices, slots, tracks,
         (double)btvs_audio_clock() / 48000.0);
}

recomp_func_t btvs_audio_lookup(uint32_t va)
{
    return va == 0x00067100u ? wma_read : NULL;
}

