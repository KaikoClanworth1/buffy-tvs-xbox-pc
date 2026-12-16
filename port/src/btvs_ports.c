/* Kaiko's Ports client (btvs_ports.h; the server's side is the SvR 2011 port's
 * docs/KAIKOS_PORTS.md; ours is docs/reports-online.md).
 *
 * Where it goes: https://sho-ti.me/svr, port id "buffy-tvs-xbox-pc" (public).
 * BTVS_REPORT_SERVER=http://127.0.0.1:<port>/svr sends to a server on this PC
 * instead; any other address in it is refused. A test run (BTVS_NO_WINDOW or
 * BTVS_MUTE set) never sends to the real one.
 *
 * What goes: only the files named in k_text / k_other below, each text file
 * with the Windows user's and the PC's name, e-mail and IP addresses taken out.
 * Never: saved games, the launch data, memory dumps (.dmp holds the game's own
 * memory), or anything else of the game's. */
#include "btvs_ports.h"

#include <winhttp.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <ctype.h>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "windowscodecs.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "advapi32.lib")

#define LIVE_BASE    "https://sho-ti.me/svr"
#define PORT_ID      "buffy-tvs-xbox-pc"
#define RECEIPTS     L"btvs_sent_reports.txt"      /* beside the exe; never part of a report */
#define ZIP_MAX      (14u << 20)                    /* the server takes 15 MB */
#define TEXT_MAX     (3u << 20)                     /* of one log: its end */
#define PICTURE_MAX  (4u << 20)                     /* the server takes 5 MB */

/* ── a growing buffer ──────────────────────────────────────────────────── */

typedef struct { char *p; size_t n, cap; int bad; } buf_t;

static void put(buf_t *b, const void *d, size_t n)
{
    if (b->bad) return;
    if (b->n + n + 1 > b->cap) {
        size_t c = (b->n + n + 1) * 3 / 2 + 1024;
        char *q = (char *)realloc(b->p, c);
        if (!q) { b->bad = 1; return; }
        b->p = q; b->cap = c;
    }
    if (n) memcpy(b->p + b->n, d, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void puts_(buf_t *b, const char *s) { put(b, s, strlen(s)); }

static void put_json(buf_t *b, const char *s, size_t max)
{
    size_t i;
    char t[8];
    puts_(b, "\"");
    for (i = 0; s && s[i] && i < max; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = (char)c; put(b, t, 2); }
        else if (c < 32) { sprintf_s(t, sizeof t, "\\u%04x", c); puts_(b, t); }
        else put(b, &s[i], 1);
    }
    /* never end inside a UTF-8 character */
    if (s && s[i] && ((unsigned char)s[i] & 0xC0) == 0x80) {
        while (b->n && ((unsigned char)b->p[b->n - 1] & 0xC0) == 0x80) b->n--;
        if (b->n) b->n--;
        b->p[b->n] = 0;
    }
    puts_(b, "\"");
}

static void field(buf_t *b, const char *key, const char *value, size_t max)
{
    if (!value || !value[0]) return;
    if (b->n > 1) puts_(b, ", ");
    put_json(b, key, 64);
    puts_(b, ": ");
    put_json(b, value, max);
}

static void say(char *err, size_t cap, const char *s) { if (err && cap) strncpy_s(err, cap, s, _TRUNCATE); }

/* ── reading JSON (the server's answers: small and flat) ───────────────── */

static const char *jws(const char *p) { while (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t') p++; return p; }

static const char *jskip(const char *p, int depth)      /* past one value, NULL when broken */
{
    p = jws(p);
    if (depth > 16) return NULL;
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++)
            if (*p == '\\' && !*++p) return NULL;
        return *p ? p + 1 : NULL;
    }
    if (*p == '{' || *p == '[') {
        char end = *p == '{' ? '}' : ']';
        int obj = *p == '{';
        p = jws(p + 1);
        if (*p == end) return p + 1;
        for (;;) {
            if (obj) {
                if (*jws(p) != '"' || !(p = jskip(p, depth + 1))) return NULL;
                p = jws(p);
                if (*p++ != ':') return NULL;
            }
            if (!(p = jskip(p, depth + 1))) return NULL;
            p = jws(p);
            if (*p == end) return p + 1;
            if (*p++ != ',') return NULL;
        }
    }
    if (!*p || strchr(",:]}", *p)) return NULL;
    while (*p && !strchr(",]} \t\r\n", *p)) p++;
    return p;
}

static const char *jget(const char *obj, const char *key)
{
    size_t n = strlen(key);
    const char *p, *k;
    if (!obj) return NULL;
    p = jws(obj);
    if (*p != '{' || !jskip(p, 0)) return NULL;
    p = jws(p + 1);
    while (*p == '"') {
        k = p + 1;
        p = jws(jskip(p, 0)) + 1;       /* (past the colon: jskip checked the whole object) */
        if (!strncmp(k, key, n) && k[n] == '"') return jws(p);
        p = jws(jskip(p, 0));
        if (*p != ',') break;
        p = jws(p + 1);
    }
    return NULL;
}

static unsigned hex4(const char *p)
{
    unsigned v = 0;
    int i;
    for (i = 0; i < 4; i++) {
        if (!isxdigit((unsigned char)p[i])) return 0xFFFD;
        v = v * 16 + (unsigned)(isdigit((unsigned char)p[i]) ? p[i] - '0' : (tolower(p[i]) - 'a' + 10));
    }
    return v;
}

static void jstr(const char *v, char *out, size_t cap)
{
    size_t n = 0;
    out[0] = 0;
    if (!v || *v != '"') return;
    for (v++; *v && *v != '"' && n + 5 < cap; v++) {
        unsigned c;
        if (*v != '\\') { out[n++] = *v; continue; }
        v++;
        switch (*v) {
        case 'n': out[n++] = '\n'; break;
        case 't': out[n++] = '\t'; break;
        case 'r': case 'b': case 'f': break;
        case 'u':
            c = hex4(v + 1);
            if (!isxdigit((unsigned char)v[1]) || !isxdigit((unsigned char)v[2]) || !isxdigit((unsigned char)v[3])
                    || !isxdigit((unsigned char)v[4])) { out[n] = 0; return; }
            v += 4;
            if (c >= 0xD800 && c < 0xDC00 && v[1] == '\\' && v[2] == 'u') {
                unsigned d = hex4(v + 3);
                if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); v += 6; }
            }
            if (c < 0x20) break;
            if (c < 0x80) out[n++] = (char)c;
            else if (c < 0x800) { out[n++] = (char)(0xC0 | c >> 6); out[n++] = (char)(0x80 | (c & 63)); }
            else if (c < 0x10000) { out[n++] = (char)(0xE0 | c >> 12); out[n++] = (char)(0x80 | (c >> 6 & 63)); out[n++] = (char)(0x80 | (c & 63)); }
            else { out[n++] = (char)(0xF0 | c >> 18); out[n++] = (char)(0x80 | (c >> 12 & 63)); out[n++] = (char)(0x80 | (c >> 6 & 63)); out[n++] = (char)(0x80 | (c & 63)); }
            break;
        default: out[n++] = *v;
        }
    }
    out[n] = 0;
}

static int jtrue(const char *v) { return v && !strncmp(v, "true", 4); }

/* ── files ─────────────────────────────────────────────────────────────── */

static char *read_tail(const WCHAR *path, size_t max, size_t *n, int *cut)     /* a file's last `max` bytes */
{
    HANDLE h = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                           OPEN_EXISTING, 0, NULL);
    LARGE_INTEGER sz, at;
    char *p = NULL;
    DWORD got = 0;
    *n = 0;
    if (cut) *cut = 0;
    if (h == INVALID_HANDLE_VALUE) return NULL;
    if (GetFileSizeEx(h, &sz)) {
        at.QuadPart = sz.QuadPart > (long long)max ? sz.QuadPart - (long long)max : 0;
        if (cut) *cut = at.QuadPart > 0;
        p = (char *)malloc((size_t)(sz.QuadPart - at.QuadPart) + 1);
        if (p && SetFilePointerEx(h, at, NULL, FILE_BEGIN)
                && ReadFile(h, p, (DWORD)(sz.QuadPart - at.QuadPart), &got, NULL)) {
            p[got] = 0;
            *n = got;
        } else { free(p); p = NULL; }
    }
    CloseHandle(h);
    return p;
}

static void pathjoin(WCHAR *out, const WCHAR *a, const WCHAR *b) { _snwprintf_s(out, MAX_PATH, _TRUNCATE, L"%s\\%s", a, b); }

static int exists(const WCHAR *p)
{
    DWORD a = GetFileAttributesW(p);
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* ── taking names and addresses out ────────────────────────────────────── */

static int word(int c) { return isalnum(c & 0xFF) || c == '_' || (c & 0x80); }

static size_t email_end(const char *p, const char *end, const char *text, size_t *back)     /* p at '@' */
{
    const char *a = p, *b = p + 1, *dot = NULL;
    while (a > text && (isalnum((unsigned char)a[-1]) || strchr("._%+-", a[-1]))) a--;
    while (b < end && (isalnum((unsigned char)*b) || *b == '-' || *b == '.')) { if (*b == '.') dot = b; b++; }
    if (a == p || !dot || dot == p + 1 || b - dot < 3 || !isalpha((unsigned char)dot[1])) return 0;
    *back = (size_t)(p - a);
    return (size_t)(b - p);
}

static size_t ipv4(const char *p, const char *end)
{
    const char *q = p;
    int part, n, v;
    for (part = 0; part < 4; part++) {
        for (n = 0, v = 0; q < end && isdigit((unsigned char)*q) && n < 4; n++, q++) v = v * 10 + *q - '0';
        if (!n || n > 3 || v > 255) return 0;
        if (part < 3 && (q >= end || *q++ != '.')) return 0;
    }
    if (q < end && (word(*q) || (*q == '.' && q + 1 < end && isdigit((unsigned char)q[1])))) return 0;
    return (size_t)(q - p);
}

typedef struct { char s[8][260]; int n; } names_t;

static void add_name(names_t *t, const WCHAR *w, UINT cp)
{
    char a[260];
    int i;
    if (t->n >= 8 || !w[0] || !WideCharToMultiByte(cp, 0, w, -1, a, sizeof a, NULL, NULL) || strlen(a) < 3) return;
    if (!_stricmp(a, "user") || !_stricmp(a, "admin") || !_stricmp(a, "Administrator")) return;
    for (i = 0; i < t->n; i++) if (!_stricmp(a, t->s[i])) return;
    strcpy_s(t->s[t->n++], 260, a);
}

static void private_names(names_t *t)
{
    WCHAR w[260];
    DWORD n;
    const WCHAR *home;
    t->n = 0;
    n = 260; if (GetUserNameW(w, &n)) { add_name(t, w, CP_UTF8); add_name(t, w, CP_ACP); }
    n = 260; if (GetComputerNameW(w, &n)) { add_name(t, w, CP_UTF8); add_name(t, w, CP_ACP); }
    home = _wgetenv(L"USERPROFILE");
    if (home && wcsrchr(home, L'\\')) {
        wcsncpy_s(w, 260, wcsrchr(home, L'\\') + 1, _TRUNCATE);
        add_name(t, w, CP_UTF8); add_name(t, w, CP_ACP);
    }
}

static void scrub(buf_t *out, const char *t, size_t n)
{
    names_t names;
    const char *p = t, *end = t + n, *done = t;
    int i;
    private_names(&names);
    while (p < end) {
        size_t k = 0, back = 0;
        const char *with = NULL;
        int start = p == t || !word(p[-1]);
        /* \Users\<name>\ of anybody, with one or two separators */
        if ((*p == '\\' || *p == '/') && end - p > 7 && !_strnicmp(p + 1, "Users", 5) && (p[6] == '\\' || p[6] == '/')) {
            const char *q = p + 7;
            while (q < end && (*q == '\\' || *q == '/')) q++;
            put(out, done, (size_t)(q - done));
            done = q;
            while (q < end && !strchr("\\/\"\r\n<>|:*?;", *q)) q++;
            /* (a path that ends at the name may run on into the sentence: stop at a space then) */
            if (q >= end || (*q != '\\' && *q != '/')) { q = done; while (q < end && !strchr(" \"\r\n;", *q)) q++; }
            if (q > done) puts_(out, "<player>");
            p = done = q;
            continue;
        }
        if (*p == '@') { k = email_end(p, end, done, &back); with = "<e-mail>"; }
        else if (start && isdigit((unsigned char)*p) && (p == t || p[-1] != '.')) { k = ipv4(p, end); with = "<address>"; }
        for (i = 0; !k && start && i < names.n; i++) {
            size_t l = strlen(names.s[i]);
            if ((size_t)(end - p) >= l && !_strnicmp(p, names.s[i], l) && (p + l == end || !word(p[l]))) { k = l; with = "<player>"; back = 0; }
        }
        if (k) {
            put(out, done, (size_t)(p - back - done));
            puts_(out, with);
            p += k;
            done = p;
        } else p++;
    }
    put(out, done, (size_t)(end - done));
}

/* ── the zip (stored) ──────────────────────────────────────────────────── */

static uint32_t crc(const char *p, size_t n)
{
    uint32_t c = ~0u;
    int k;
    while (n--) {
        c ^= (unsigned char)*p++;
        for (k = 0; k < 8; k++) c = c >> 1 ^ (0xEDB88320u & (0u - (c & 1)));
    }
    return ~c;
}

typedef struct { buf_t body, dir; unsigned count; } zip_t;

static void num(buf_t *b, uint32_t v, int bytes) { char c; while (bytes--) { c = (char)v; put(b, &c, 1); v >>= 8; } }

static void zip_add(zip_t *z, const char *name, const char *d, size_t n)
{
    uint32_t c, at = (uint32_t)z->body.n, size = (uint32_t)n;
    int k;
    if (z->body.n + n + 400 > ZIP_MAX) return;      /* (small files come first) */
    c = crc(d, n);
    for (k = 0; k < 2; k++) {
        buf_t *b = k ? &z->dir : &z->body;
        if (k) { num(b, 0x02014B50, 4); num(b, 20, 2); } else num(b, 0x04034B50, 4);
        num(b, 20, 2); num(b, 0, 2); num(b, 0, 2); num(b, 0, 2); num(b, 0x21, 2);
        num(b, c, 4); num(b, size, 4); num(b, size, 4); num(b, (uint32_t)strlen(name), 2); num(b, 0, 2);
        if (k) { num(b, 0, 2); num(b, 0, 2); num(b, 0, 2); num(b, 0, 4); num(b, at, 4); }
        puts_(b, name);
    }
    put(&z->body, d, n);
    z->count++;
}

static void add_text(zip_t *z, const WCHAR *path, const char *name)
{
    size_t n;
    int cut;
    char *t = read_tail(path, TEXT_MAX, &n, &cut);
    buf_t b = { 0 };
    if (!t) return;
    if (cut) puts_(&b, "(only the end of this file was sent)\n");
    scrub(&b, t, n);
    if (b.n && !b.bad) zip_add(z, name, b.p, b.n);
    free(b.p);
    free(t);
}

/* The newest files of crashes\, newest first. */
static int newest(const WCHAR *dir, const WCHAR *pattern, WCHAR out[][MAX_PATH], int keep)
{
    WCHAR pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    FILETIME t[8];
    HANDLE h;
    int n = 0, i, j;
    _snwprintf_s(pat, MAX_PATH, _TRUNCATE, L"%s\\crashes\\%s", dir, pattern);
    h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;
    do {
        for (i = 0; i < n && CompareFileTime(&fd.ftLastWriteTime, &t[i]) <= 0; i++) ;
        if (i >= keep) continue;
        if (n < keep) n++;
        for (j = n - 1; j > i; j--) { wcscpy_s(out[j], MAX_PATH, out[j - 1]); t[j] = t[j - 1]; }
        _snwprintf_s(out[i], MAX_PATH, _TRUNCATE, L"%s\\crashes\\%s", dir, fd.cFileName);
        t[i] = fd.ftLastWriteTime;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return n;
}

static const struct { const WCHAR *file; const char *name; } k_text[] = {
    { L"report.txt", "report.txt" }, { L"report.json", "report.json" }, { L"replay.txt", "replay.txt" },
    { L"memory.txt", "memory.txt" },
    { L"settings.ini", "settings.ini" }, { L"btvs_settings.ini", "btvs_settings.ini" },
    { L"btvs_trail.txt", "btvs_trail.txt" }, { L"btvs_trail_previous.txt", "btvs_trail_previous.txt" },
    { L"btvs_log.txt", "btvs_log.txt" }, { L"btvs_log_previous.txt", "btvs_log_previous.txt" } };
/* What the player did, for a replay. Binary, the pad's samples and numbers only.
 * (In the game folder the same recordings have their own names.) */
static const struct { const WCHAR *file; const char *name; } k_other[] = {
    { L"frames.rec", "frames.rec" }, { L"input.rec", "input.rec" },
    { L"btvs_frames.rec", "frames.rec" }, { L"btvs_input.rec", "input.rec" } };

static int make_zip(const WCHAR *folder, buf_t *out)
{
    static const WCHAR *const pat[2] = { L"crash_*.txt", L"hang_*.txt" };
    zip_t z = { 0 };
    WCHAR p[MAX_PATH], f[3][MAX_PATH];
    char name[300];
    int i, k, n;
    for (k = 0; k < 2; k++)
        for (n = newest(folder, pat[k], f, 3 - k), i = 0; i < n; i++) {
            char leaf[200];
            WideCharToMultiByte(CP_UTF8, 0, wcsrchr(f[i], L'\\') + 1, -1, leaf, sizeof leaf, NULL, NULL);
            sprintf_s(name, sizeof name, "crashes/%s", leaf);
            add_text(&z, f[i], name);
        }
    for (i = 0; i < (int)_countof(k_text); i++) { pathjoin(p, folder, k_text[i].file); add_text(&z, p, k_text[i].name); }
    for (i = 0; i < (int)_countof(k_other); i++) {
        size_t len;
        int cut;
        char *d;
        pathjoin(p, folder, k_other[i].file);
        d = read_tail(p, 6u << 20, &len, &cut);
        if (d && len && !cut) zip_add(&z, k_other[i].name, d, len);     /* (half a recording is no use) */
        free(d);
    }
    if (z.count) {
        put(out, z.body.p, z.body.n);
        put(out, z.dir.p, z.dir.n);
        num(out, 0x06054B50, 4); num(out, 0, 4); num(out, z.count, 2); num(out, z.count, 2);
        num(out, (uint32_t)z.dir.n, 4); num(out, (uint32_t)z.body.n, 4); num(out, 0, 2);
    }
    if (z.body.bad || z.dir.bad) out->bad = 1;
    free(z.body.p);
    free(z.dir.p);
    return z.count && !out->bad;
}

int btvs_ports_zip_to(const WCHAR *folder, const WCHAR *out)
{
    buf_t b = { 0 };
    FILE *f = NULL;
    int ok = make_zip(folder, &b) && !_wfopen_s(&f, out, L"wb") && f;
    if (f) { ok = fwrite(b.p, 1, b.n, f) == b.n && ok; fclose(f); }
    free(b.p);
    return ok;
}

/* The line a crash is about, for reports of the same crash to be counted together. */
static void crash_line(const WCHAR *folder, char *out, size_t cap)
{
    WCHAR f[1][MAX_PATH];
    size_t n;
    char *t, *p, *e;
    out[0] = 0;
    if (!newest(folder, L"crash_*.txt", f, 1) || !(t = read_tail(f[0], 1u << 20, &n, NULL))) return;
    p = strstr(t, "[CRASH]");            /* (btvs_report_crash.c: the first line, fault and function) */
    if (p) {
        buf_t b = { 0 };
        e = strpbrk(p, "\r\n");
        scrub(&b, p, e ? (size_t)(e - p) : strlen(p));
        if (b.p && !b.bad) strncpy_s(out, cap, b.p, _TRUNCATE);
        free(b.p);
    }
    free(t);
}

/* ── pictures ──────────────────────────────────────────────────────────── */

/* A picture the server takes: as it is when it is a small PNG or JPEG, else a JPEG of it, 2560 wide at most. */
static int picture(const WCHAR *path, buf_t *out)
{
    size_t n;
    int cut, ok = 0, com;
    char *d = read_tail(path, PICTURE_MAX, &n, &cut);
    IWICImagingFactory *fac = NULL;
    IWICBitmapDecoder *dec = NULL;
    IWICBitmapFrameDecode *fr = NULL;
    IWICBitmapScaler *sc = NULL;
    IWICFormatConverter *cv = NULL;
    IWICBitmapEncoder *enc = NULL;
    IWICBitmapFrameEncode *fe = NULL;
    IStream *st = NULL;
    UINT w = 0, h = 0;
    if (!d) return 0;
    if (!cut && n > 8 && (!memcmp(d, "\x89PNG", 4) || !memcmp(d, "\xFF\xD8\xFF", 3))) {
        put(out, d, n);
        free(d);
        return !out->bad;
    }
    free(d);
    com = SUCCEEDED(CoInitializeEx(NULL, COINIT_MULTITHREADED));
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&fac))
            && SUCCEEDED(fac->lpVtbl->CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &dec))
            && SUCCEEDED(dec->lpVtbl->GetFrame(dec, 0, &fr)) && SUCCEEDED(fr->lpVtbl->GetSize(fr, &w, &h)) && w && h
            && SUCCEEDED(fac->lpVtbl->CreateBitmapScaler(fac, &sc)) && SUCCEEDED(fac->lpVtbl->CreateFormatConverter(fac, &cv))
            && SUCCEEDED(CreateStreamOnHGlobal(NULL, TRUE, &st))) {
        UINT big = w > h ? w : h;
        WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
        if (big > 2560) { w = (UINT)((unsigned long long)w * 2560 / big); h = (UINT)((unsigned long long)h * 2560 / big); }
        if (!w) w = 1;
        if (!h) h = 1;
        if (SUCCEEDED(sc->lpVtbl->Initialize(sc, (IWICBitmapSource *)fr, w, h, WICBitmapInterpolationModeFant))
                && SUCCEEDED(cv->lpVtbl->Initialize(cv, (IWICBitmapSource *)sc, &GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))
                && SUCCEEDED(fac->lpVtbl->CreateEncoder(fac, &GUID_ContainerFormatJpeg, NULL, &enc))
                && SUCCEEDED(enc->lpVtbl->Initialize(enc, st, WICBitmapEncoderNoCache))
                && SUCCEEDED(enc->lpVtbl->CreateNewFrame(enc, &fe, NULL)) && SUCCEEDED(fe->lpVtbl->Initialize(fe, NULL))
                && SUCCEEDED(fe->lpVtbl->SetSize(fe, w, h)) && SUCCEEDED(fe->lpVtbl->SetPixelFormat(fe, &fmt))
                && SUCCEEDED(fe->lpVtbl->WriteSource(fe, (IWICBitmapSource *)cv, NULL))
                && SUCCEEDED(fe->lpVtbl->Commit(fe)) && SUCCEEDED(enc->lpVtbl->Commit(enc))) {
            HGLOBAL g;
            STATSTG s;
            if (SUCCEEDED(GetHGlobalFromStream(st, &g)) && SUCCEEDED(st->lpVtbl->Stat(st, &s, STATFLAG_NONAME))) {
                void *m = GlobalLock(g);
                if (m && s.cbSize.QuadPart <= PICTURE_MAX) { put(out, m, (size_t)s.cbSize.QuadPart); ok = !out->bad; }
                GlobalUnlock(g);
            }
        }
    }
    if (fe) fe->lpVtbl->Release(fe);
    if (enc) enc->lpVtbl->Release(enc);
    if (st) st->lpVtbl->Release(st);
    if (cv) cv->lpVtbl->Release(cv);
    if (sc) sc->lpVtbl->Release(sc);
    if (fr) fr->lpVtbl->Release(fr);
    if (dec) dec->lpVtbl->Release(dec);
    if (fac) fac->lpVtbl->Release(fac);
    if (com) CoUninitialize();
    return ok;
}

/* ── the server ────────────────────────────────────────────────────────── */

static int set_env(const char *name) { const char *v = getenv(name); return v && *v && strcmp(v, "0") != 0; }

static int base_address(char *out, size_t cap, char *err, size_t errcap)
{
    const char *v = getenv("BTVS_REPORT_SERVER");
    if (v && *v) {
        const char *p = v + 17;
        if (strncmp(v, "http://127.0.0.1:", 17) || !isdigit((unsigned char)*p)) goto refuse;
        while (isdigit((unsigned char)*p)) p++;
        if (*p && *p != '/') goto refuse;
        strncpy_s(out, cap, v, _TRUNCATE);
        return 1;
refuse:
        say(err, errcap, "BTVS_REPORT_SERVER may only be a server on this PC (http://127.0.0.1:<port>/svr).");
        return 0;
    }
    if (set_env("BTVS_NO_WINDOW") || set_env("BTVS_MUTE")) {
        say(err, errcap, "Not sent: this is a test run.");
        return 0;
    }
    strncpy_s(out, cap, LIVE_BASE, _TRUNCATE);
    return 1;
}

/* POST to <base>/api/<what>?port=... : 1 and the answer's JSON (free it), or 0 and words for the player. */
static int post(const char *what, const char *type, const buf_t *body, char **json, char *err, size_t errcap)
{
    char base[300], url[500];
    WCHAR wurl[500], host[256], path[600], head[200];
    URL_COMPONENTS u;
    HINTERNET s = NULL, c = NULL, r = NULL;
    DWORD status = 0, n = sizeof status;
    buf_t a = { 0 };
    int local, ok = 0;
    *json = NULL;
    if (body->bad) { say(err, errcap, "There is not enough memory to send this."); return 0; }
    if (!base_address(base, sizeof base, err, errcap)) return 0;
    local = !strncmp(base, "http://127.0.0.1:", 17);
    sprintf_s(url, sizeof url, "%s/api/%s?port=" PORT_ID, base, what);
    MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 500);
    _snwprintf_s(head, 200, _TRUNCATE, L"Content-Type: %hs", type);
    memset(&u, 0, sizeof u);
    u.dwStructSize = sizeof u;
    u.lpszHostName = host; u.dwHostNameLength = 256;
    u.lpszUrlPath = path; u.dwUrlPathLength = 600;
    if (!WinHttpCrackUrl(wurl, 0, 0, &u)) { say(err, errcap, "The address is wrong."); return 0; }
    s = WinHttpOpen(L"BuffyPort", local ? WINHTTP_ACCESS_TYPE_NO_PROXY : WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (s) WinHttpSetTimeouts(s, 10000, 15000, 120000, 120000);
    c = s ? WinHttpConnect(s, host, u.nPort, 0) : NULL;
    r = c ? WinHttpOpenRequest(c, L"POST", path, NULL, NULL, NULL, u.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) : NULL;
    if (r) {
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;     /* a report goes to this server or nowhere */
        WinHttpSetOption(r, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
    }
    if (r && WinHttpSendRequest(r, head, (DWORD)-1, body->p, (DWORD)body->n, (DWORD)body->n, 0) && WinHttpReceiveResponse(r, NULL)) {
        char chunk[4096];
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &n, NULL);
        while (a.n < (4u << 20) && WinHttpReadData(r, chunk, sizeof chunk, &n) && n) put(&a, chunk, n);
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    if (status == 200 && a.p && !a.bad && jtrue(jget(a.p, "ok"))) {
        *json = a.p;
        return 1;
    }
    {
        char msg[600] = "";
        if (a.p) jstr(jget(a.p, "error"), msg, sizeof msg);
        if (msg[0]) say(err, errcap, msg);
        else if (!status) say(err, errcap, "The report server could not be reached. Check the internet connection and try again.");
        else if (status == 413) say(err, errcap, "That is too large to send. Try fewer or smaller pictures.");
        else { sprintf_s(msg, sizeof msg, "The report server has a problem (%lu). Try again in a few minutes.", status); say(err, errcap, msg); }
    }
    free(a.p);
    return ok;
}

static void edge_make(char *out, size_t cap)
{
    GUID g;
    if (FAILED(CoCreateGuid(&g))) memset(&g, (int)GetTickCount(), sizeof g);
    sprintf_s(out, cap, "----btvs%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1],
              g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
}

static void part(buf_t *b, const char *edge, const char *name, const buf_t *d)
{
    char h[256];
    sprintf_s(h, sizeof h, "--%s\r\nContent-Disposition: form-data; name=\"%s\"; filename=\"%s\"\r\n\r\n", edge, name, name);
    puts_(b, h);
    put(b, d->p, d->n);
    puts_(b, "\r\n");
    if (d->bad) b->bad = 1;
}

static void os_text(char *out, size_t cap)
{
    typedef LONG (WINAPI *ver_t)(OSVERSIONINFOW *);
    ver_t f = (ver_t)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
    OSVERSIONINFOW v;
    memset(&v, 0, sizeof v);
    v.dwOSVersionInfoSize = sizeof v;
    out[0] = 0;
    if (f && f(&v) == 0) sprintf_s(out, cap, "%lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
}

/* ── receipts: "id <tab> secret <tab> date <tab> kind <tab> title" a line ── */

static int keep_receipt(const WCHAR *game_dir, const char *id, const char *secret, const btvs_ports_report *r)
{
    WCHAR path[MAX_PATH];
    char line[600], title[204];
    SYSTEMTIME t;
    HANDLE h;
    DWORD n;
    size_t i;
    BOOL ok;
    strncpy_s(title, sizeof title, r->problem ? r->problem : "", _TRUNCATE);
    for (i = 0; title[i]; i++) if ((unsigned char)title[i] < 32) title[i] = ' ';
    GetLocalTime(&t);
    sprintf_s(line, sizeof line, "%s\t%s\t%04u-%02u-%02u %02u:%02u\t%s\t%s\r\n", id, secret, t.wYear, t.wMonth, t.wDay,
              t.wHour, t.wMinute, r->suggestion ? "suggestion" : "report", title);
    pathjoin(path, game_dir, RECEIPTS);
    h = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    ok = WriteFile(h, line, (DWORD)strlen(line), &n, NULL) && n == strlen(line);
    CloseHandle(h);
    return ok;
}

int btvs_ports_receipts(const WCHAR *game_dir, btvs_ports_item *items, int cap)
{
    WCHAR path[MAX_PATH];
    size_t len;
    char *t, *e, *p;
    int n = 0;
    pathjoin(path, game_dir, RECEIPTS);
    t = read_tail(path, 1u << 20, &len, NULL);
    if (!t) return 0;
    for (e = t + len; e > t && n < cap;) {          /* from the last line up */
        char *f[5], *q;
        int k = 0;
        while (e > t && (e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
        for (p = e; p > t && p[-1] != '\n'; p--) ;
        e = p;
        for (q = p; q && k < 5; k++) { f[k] = q; q = strchr(q, '\t'); if (q) *q++ = 0; }
        if (k < 5) continue;
        memset(&items[n], 0, sizeof items[n]);
        strncpy_s(items[n].id, sizeof items[n].id, f[0], _TRUNCATE);
        strncpy_s(items[n].secret, sizeof items[n].secret, f[1], _TRUNCATE);
        strncpy_s(items[n].date, sizeof items[n].date, f[2], _TRUNCATE);
        strncpy_s(items[n].kind, sizeof items[n].kind, f[3], _TRUNCATE);
        strncpy_s(items[n].title, sizeof items[n].title, f[4], _TRUNCATE);
        n++;
    }
    free(t);
    return n;
}

/* ── the four calls ────────────────────────────────────────────────────── */

int btvs_ports_send(const WCHAR *game_dir, const btvs_ports_report *r, char *err, size_t errcap)
{
    buf_t meta = { 0 }, zip = { 0 }, body = { 0 };
    char edge[80], type[140], os[64], sig[301] = "", id[40], secret[200], *json = NULL;
    int i, n = 0, ok;

    say(err, errcap, "");
    if (!r->problem || !r->problem[0]) { say(err, errcap, r->suggestion ? "Give the idea a title." : "Choose the kind of problem."); return 0; }
    if (!base_address(type, sizeof type, err, errcap)) return 0;        /* (before any work) */
    os_text(os, sizeof os);
    if (r->signature) strncpy_s(sig, sizeof sig, r->signature, _TRUNCATE);
    else if (r->folder && !r->suggestion && strstr(r->problem, "rash")) crash_line(r->folder, sig, sizeof sig);
    /* Without one the server takes the last line of the logs that looks like an error, which is a harmless one in
     * every log of ours: all reports would count as the same problem. The player's words tell them apart. */
    if (!sig[0] && !r->suggestion) strncpy_s(sig, 160, r->what && r->what[0] ? r->what : "(no words)", _TRUNCATE);

    puts_(&meta, "{");
    field(&meta, "kind", r->suggestion ? "suggestion" : "report", 16);
    field(&meta, "app", r->app, 24);
    field(&meta, "version", r->version, 200);
    field(&meta, "platform", "windows", 200);
    field(&meta, "os", os, 200);
    field(&meta, "problem", r->problem, 200);
    field(&meta, "happens", r->happens, 200);
    field(&meta, "what", r->what, 4000);
    field(&meta, "before", r->before, 4000);
    field(&meta, "contact", r->contact, 200);
    field(&meta, "signature", sig, 300);
    puts_(&meta, "}");

    edge_make(edge, sizeof edge);
    part(&body, edge, "report", &meta);
    if (r->folder && !r->suggestion && make_zip(r->folder, &zip)) part(&body, edge, "zip", &zip);
    for (i = -1; i < BTVS_PORTS_PICTURES; i++) {
        buf_t pic = { 0 };
        WCHAR p[MAX_PATH];
        char name[16];
        if (i < 0) {
            if (!r->own_picture || !r->folder) continue;
            pathjoin(p, r->folder, L"screenshot.png");
            if (!exists(p)) continue;
        } else {
            if (!r->pictures[i] || !r->pictures[i][0]) continue;
            wcsncpy_s(p, MAX_PATH, r->pictures[i], _TRUNCATE);
        }
        if (picture(p, &pic)) {
            sprintf_s(name, sizeof name, "image%d", n++);
            part(&body, edge, name, &pic);
        } else if (i >= 0) {            /* one the player chose: say so instead of leaving it out */
            say(err, errcap, "One of the pictures could not be read. Take it off and try again.");
            free(pic.p); free(meta.p); free(zip.p); free(body.p);
            return 0;
        }
        free(pic.p);
    }
    puts_(&body, "--"); puts_(&body, edge); puts_(&body, "--\r\n");
    sprintf_s(type, sizeof type, "multipart/form-data; boundary=%s", edge);
    ok = post("reports", type, &body, &json, err, errcap);
    if (ok) {
        jstr(jget(json, "id"), id, sizeof id);
        jstr(jget(json, "secret"), secret, sizeof secret);
        if (!id[0] || !secret[0] || !keep_receipt(game_dir, id, secret, r))
            say(err, errcap, "It was sent, but the receipt could not be saved, so the answer can't be shown here.");
    }
    free(json); free(meta.p); free(zip.p); free(body.p);
    return ok;
}

int btvs_ports_status(btvs_ports_item *items, int n, char *err, size_t errcap)
{
    buf_t b = { 0 };
    char *json = NULL;
    const char *p;
    int i, ok;
    say(err, errcap, "");
    if (n <= 0) return 1;
    if (n > 100) n = 100;
    puts_(&b, "{\"reports\": [");
    for (i = 0; i < n; i++) {
        puts_(&b, i ? ", {\"id\": " : "{\"id\": ");
        put_json(&b, items[i].id, 40);
        puts_(&b, ", \"secret\": ");
        put_json(&b, items[i].secret, 200);
        puts_(&b, "}");
    }
    puts_(&b, "]}");
    ok = post("reports/status", "application/json", &b, &json, err, errcap);
    if (ok && (p = jget(json, "reports")) != NULL && *p == '[') {
        p = jws(p + 1);
        while (*p == '{') {
            char id[40];
            const char *next = jskip(p, 0), *v;
            if (!next) break;
            jstr(jget(p, "id"), id, sizeof id);
            for (i = 0; i < n; i++)
                if (id[0] && !strcmp(id, items[i].id)) {
                    jstr(jget(p, "state"), items[i].state, sizeof items[i].state);
                    jstr(jget(p, "question"), items[i].question, sizeof items[i].question);
                    jstr(jget(p, "note"), items[i].note, sizeof items[i].note);
                    jstr(jget(p, "version"), items[i].version, sizeof items[i].version);
                    items[i].editable = jtrue(jget(p, "editable"));
                    v = jget(p, "replies");
                    items[i].replies = v ? atoi(v) : 0;
                }
            p = jws(next);
            if (*p != ',') break;
            p = jws(p + 1);
        }
    }
    free(json);
    free(b.p);
    return ok;
}

int btvs_ports_reply(const btvs_ports_item *item, const char *text, char *err, size_t errcap)
{
    buf_t meta = { 0 }, body = { 0 };
    char edge[80], type[140], *json = NULL;
    int ok;
    say(err, errcap, "");
    if (!text || !text[0]) { say(err, errcap, "Write the answer first."); return 0; }
    puts_(&meta, "{");
    field(&meta, "id", item->id, 40);
    field(&meta, "secret", item->secret, 200);
    field(&meta, "text", text, 2000);
    puts_(&meta, "}");
    edge_make(edge, sizeof edge);
    part(&body, edge, "report", &meta);
    puts_(&body, "--"); puts_(&body, edge); puts_(&body, "--\r\n");
    sprintf_s(type, sizeof type, "multipart/form-data; boundary=%s", edge);
    ok = post("reports/reply", type, &body, &json, err, errcap);
    free(json); free(meta.p); free(body.p);
    return ok;
}

void btvs_ports_state_text(const btvs_ports_item *i, char *out, size_t cap)
{
    const char *s = i->state;
    int idea = !strcmp(i->kind, "suggestion");
    const char *gap = i->note[0] ? "\n" : "", *in = i->version[0] ? " in version " : "";
    if (!s[0]) strncpy_s(out, cap, "Sent. Press Check for answers to see the answer.", _TRUNCATE);
    else if (!strcmp(s, "looking")) strncpy_s(out, cap, "We're looking at it.", _TRUNCATE);
    else if (!strcmp(s, "needs_info")) _snprintf_s(out, cap, _TRUNCATE, "We need more information:\n%s", i->question);
    else if (!strcmp(s, "replied")) _snprintf_s(out, cap, _TRUNCATE, "Your answer was sent. The question was:\n%s", i->question);
    else if (!strcmp(s, "fixed")) _snprintf_s(out, cap, _TRUNCATE, "%s%s%s.%s%s", idea ? "Done" : "Fixed", in, i->version, gap, i->note);
    else if (!strcmp(s, "planned")) _snprintf_s(out, cap, _TRUNCATE, "Planned%s%s.%s%s", in, i->version, gap, i->note);
    else if (!strcmp(s, "not_planned")) _snprintf_s(out, cap, _TRUNCATE, "Not planned.%s%s", gap, i->note);
    else if (!strcmp(s, "done") || !strcmp(s, "duplicate")) strncpy_s(out, cap, "Closed.", _TRUNCATE);
    else if (!strcmp(s, "unknown")) strncpy_s(out, cap, "This one is no longer on the server.", _TRUNCATE);
    else strncpy_s(out, cap, "We have it.", _TRUNCATE);
}
