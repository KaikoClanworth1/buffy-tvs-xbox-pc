/* The launcher's Reports window: write to the developer (a problem or an
 * idea), and read the answers. Part of btvs_launcher.c. The sending itself is
 * ../src/btvs_ports.c, which the game's own Report a Problem uses too.
 *
 * Nothing is sent before the player presses Send. Nothing is asked of the
 * server before they press Check for answers. docs/reports-online.md. */
#include "../src/btvs_ports.h"

#define RW 760
#define RH 612
#define R_ITEMS 100
#define WM_APP_REPDONE (WM_APP + 40)        /* wParam what (RJ_*), lParam the job */

enum { R_KIND = 100, R_HAPPENS, R_PROBLEM, R_TITLE, R_WHAT, R_BEFORE, R_CONTACT, R_FILES, R_OWNPIC, R_ADDPIC, R_SEND,
       R_LIST, R_CHECK, R_OPEN, R_DETAIL, R_ANSWER, R_REPLY, R_STATUS, R_ABOUT,
       R_L_PROBLEM = 200, R_L_WHAT, R_L_BEFORE, R_L_FILES, R_L_OTHER };
enum { RJ_SEND, RJ_STATUS, RJ_REPLY };

typedef struct {
    int what, ok, suggestion, own_picture, n, at;
    WCHAR game[MAX_PATH], folder[MAX_PATH], pic[BTVS_PORTS_PICTURES][MAX_PATH];
    char problem[700], happens[100], text[13000], before[13000], contact[700], err[600];
    btvs_ports_item item[R_ITEMS];
} RepJob;

static HWND   s_rep;
static HBRUSH s_rep_back, s_rep_panel;
static int    s_rep_busy, s_rep_npic, s_rep_n, s_rep_err;
static WCHAR  s_rep_pic[BTVS_PORTS_PICTURES][MAX_PATH], (*s_rep_dir)[40];
static int    s_rep_ndir, s_rep_ownpic;
static btvs_ports_item s_rep_item[R_ITEMS];

static const WCHAR *const k_rep_problem[] = { L"The game crashed or froze", L"The graphics look wrong", L"Sound or music", L"Controls",
    L"Stuck in the game", L"Installing or updating", L"Something else" };
static const WCHAR *const k_rep_happens[] = { L"Every time", L"Sometimes", L"Once", L"I don't know" };

static HWND rc(int id) { return GetDlgItem(s_rep, id); }

static void rep_text(int id, char *out, int cap)        /* a field as UTF-8, its line ends as \n */
{
    static WCHAR w[4100];
    char *r, *o;
    GetWindowTextW(rc(id), w, _countof(w));
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, cap, NULL, NULL))
        out[0] = 0;
    for (r = o = out; *r; r++)
        if (*r != '\r')
            *o++ = *r;
    *o = 0;
}

static void rep_set(int id, const char *utf8)           /* and back, with Windows' line ends */
{
    static WCHAR w[5000], l[10000];
    int i, n = 0;
    if (!MultiByteToWideChar(CP_UTF8, 0, utf8, -1, w, _countof(w)))
        w[_countof(w) - 1] = 0;
    for (i = 0; w[i]; i++) {
        if (w[i] == L'\n')
            l[n++] = L'\r';
        l[n++] = w[i];
    }
    l[n] = 0;
    SetWindowTextW(rc(id), l);
}

static void rep_status(int err, const char *utf8)
{
    s_rep_err = err;
    rep_set(R_STATUS, utf8);
    InvalidateRect(rc(R_STATUS), NULL, TRUE);
}

static int rep_idea(void) { return SendMessageW(rc(R_KIND), CB_GETCURSEL, 0, 0) == 1; }

/* What can be pressed, and which fields there are. */
static void rep_enable(void)
{
    int idea = rep_idea(), sel = (int)SendMessageW(rc(R_LIST), LB_GETCURSEL, 0, 0), files;
    const btvs_ports_item *it = sel >= 0 && sel < s_rep_n ? &s_rep_item[sel] : NULL;
    int ask = it && (!strcmp(it->state, "needs_info") || !strcmp(it->state, "replied"));
    WCHAR t[64];
    ShowWindow(rc(R_PROBLEM), idea ? SW_HIDE : SW_SHOWNA);
    ShowWindow(rc(R_TITLE), idea ? SW_SHOWNA : SW_HIDE);
    SetWindowTextW(rc(R_L_PROBLEM), idea ? L"A TITLE FOR YOUR IDEA" : L"WHAT KIND OF PROBLEM");
    SetWindowTextW(rc(R_L_WHAT), idea ? L"YOUR IDEA" : L"WHAT HAPPENED?");
    EnableWindow(rc(R_HAPPENS), !idea);
    EnableWindow(rc(R_BEFORE), !idea);
    EnableWindow(rc(R_FILES), !idea);
    files = (int)SendMessageW(rc(R_FILES), CB_GETCURSEL, 0, 0);
    EnableWindow(rc(R_OWNPIC), !idea && files >= 1 && files <= s_rep_ndir);
    swprintf_s(t, 64, s_rep_npic ? L"Pictures added: %d" : L"Add a picture...", s_rep_npic);
    SetWindowTextW(rc(R_ADDPIC), t);
    SetWindowTextW(rc(R_ABOUT), idea
        ? L"Sent when you press Send: what you wrote here and the pictures you add. English only, and no web addresses, please."
        : L"Sent when you press Send: what you wrote here, the game's logs, crash reports, settings and a record of the buttons "
          L"pressed, and the pictures. Your Windows name is taken out of the logs. Saved games are never sent. English only, "
          L"and no web addresses, please.");
    EnableWindow(rc(R_SEND), !s_rep_busy);
    EnableWindow(rc(R_CHECK), !s_rep_busy && s_rep_n > 0);
    EnableWindow(rc(R_ANSWER), ask);
    EnableWindow(rc(R_REPLY), ask && !s_rep_busy);
}

static void rep_detail(void)
{
    static char t[5200], st[4700];
    int sel = (int)SendMessageW(rc(R_LIST), LB_GETCURSEL, 0, 0);
    if (sel < 0 || sel >= s_rep_n) {
        rep_set(R_DETAIL, s_rep_n ? "Choose one to see its answer." : "Nothing has been sent from this game folder yet.");
    } else {
        btvs_ports_state_text(&s_rep_item[sel], st, sizeof st);
        sprintf_s(t, sizeof t, "%s\nSent %s\n\n%s", s_rep_item[sel].title, s_rep_item[sel].date, st);
        rep_set(R_DETAIL, t);
    }
    rep_enable();
}

/* The list from the receipts. Answers already fetched are kept. */
static void rep_fill(void)
{
    static btvs_ports_item now[R_ITEMS];
    int n = btvs_ports_receipts(s_game_dir, now, R_ITEMS), i, k, sel = (int)SendMessageW(rc(R_LIST), LB_GETCURSEL, 0, 0);
    char keep[40] = "";
    if (sel >= 0 && sel < s_rep_n)
        strcpy_s(keep, sizeof keep, s_rep_item[sel].id);
    SendMessageW(rc(R_LIST), LB_RESETCONTENT, 0, 0);
    for (i = 0; i < n; i++)
        for (k = 0; k < s_rep_n; k++)
            if (!strcmp(now[i].id, s_rep_item[k].id))
                now[i] = s_rep_item[k];
    memcpy(s_rep_item, now, sizeof now);
    s_rep_n = n;
    for (i = 0; i < n; i++) {
        WCHAR w[300], title[210];
        const char *s = now[i].state;
        MultiByteToWideChar(CP_UTF8, 0, now[i].title, -1, title, _countof(title));
        swprintf_s(w, 300, L"%s%.10hs  %s", !strcmp(s, "needs_info") ? L"(?) " : now[i].note[0] || !strcmp(s, "fixed") ? L"(answer) " : L"",
                   now[i].date, title);
        SendMessageW(rc(R_LIST), LB_ADDSTRING, 0, (LPARAM)w);
        if (keep[0] && !strcmp(keep, now[i].id))
            SendMessageW(rc(R_LIST), LB_SETCURSEL, (WPARAM)i, 0);
    }
    rep_detail();
}

/* "The last time I played", the reports saved from inside the game (newest first), nothing. */
static void rep_folders(void)
{
    static WCHAR names[10][40];
    WCHAR pat[MAX_PATH];
    WIN32_FIND_DATAW fd;
    HANDLE h;
    int i, j;
    FILETIME now;
    ULARGE_INTEGER a, b;
    ULONGLONG newest_at = 0;
    s_rep_dir = names;
    s_rep_ndir = 0;
    join(pat, s_game_dir, REPORTS_DIR L"\\2*");
    h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || wcslen(fd.cFileName) < 15 || wcslen(fd.cFileName) > 20)
                continue;
            for (i = 0; i < s_rep_ndir && wcscmp(fd.cFileName, names[i]) <= 0; i++) ;
            if (i >= 10)
                continue;
            if (s_rep_ndir < 10)
                s_rep_ndir++;
            for (j = s_rep_ndir - 1; j > i; j--)
                wcscpy_s(names[j], 40, names[j - 1]);
            wcscpy_s(names[i], 40, fd.cFileName);
            if (i == 0) {
                a.LowPart = fd.ftCreationTime.dwLowDateTime; a.HighPart = fd.ftCreationTime.dwHighDateTime;
                newest_at = a.QuadPart;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    SendMessageW(rc(R_FILES), CB_RESETCONTENT, 0, 0);
    SendMessageW(rc(R_FILES), CB_ADDSTRING, 0, (LPARAM)L"From the last time I played");
    for (i = 0; i < s_rep_ndir; i++) {
        WCHAR w[80];
        const WCHAR *d = names[i];
        swprintf_s(w, 80, L"The report saved %.4s-%.2s-%.2s at %.2s:%.2s", d, d + 4, d + 6, d + 9, d + 11);
        SendMessageW(rc(R_FILES), CB_ADDSTRING, 0, (LPARAM)w);
    }
    SendMessageW(rc(R_FILES), CB_ADDSTRING, 0, (LPARAM)L"Send no logs");
    GetSystemTimeAsFileTime(&now);
    b.LowPart = now.dwLowDateTime; b.HighPart = now.dwHighDateTime;
    /* a report saved in the game in the last day is most likely what this is about */
    SendMessageW(rc(R_FILES), CB_SETCURSEL, s_rep_ndir && b.QuadPart - newest_at < 864000000000ull ? 1 : 0, 0);
}

static DWORD WINAPI rep_thread(LPVOID p)
{
    RepJob *j = (RepJob *)p;
    if (j->what == RJ_SEND) {
        btvs_ports_report r;
        int i;
        memset(&r, 0, sizeof r);
        r.app = "launcher";
        r.version = BTVS_VERSION;
        r.suggestion = j->suggestion;
        r.problem = j->problem;
        r.happens = j->happens;
        r.what = j->text;
        r.before = j->before;
        r.contact = j->contact;
        r.folder = j->folder[0] ? j->folder : NULL;
        r.own_picture = j->own_picture;
        for (i = 0; i < BTVS_PORTS_PICTURES; i++)
            r.pictures[i] = j->pic[i];
        j->ok = btvs_ports_send(j->game, &r, j->err, sizeof j->err);
    } else if (j->what == RJ_STATUS) {
        j->ok = btvs_ports_status(j->item, j->n, j->err, sizeof j->err);
    } else {
        j->ok = btvs_ports_reply(&j->item[j->at], j->text, j->err, sizeof j->err);
        if (j->ok)
            btvs_ports_status(j->item, j->n, j->err, sizeof j->err);
    }
    /* (the window may have been closed meanwhile: the launcher's own window frees the job then) */
    if (!PostMessageW(s_wnd, WM_APP_REPDONE, 0, (LPARAM)j))
        free(j);
    return 0;
}

static void rep_start(int what)
{
    RepJob *j = (RepJob *)calloc(1, sizeof *j);
    HANDLE h;
    int files = (int)SendMessageW(rc(R_FILES), CB_GETCURSEL, 0, 0), i;
    if (!j || s_rep_busy) {
        free(j);
        return;
    }
    j->what = what;
    wcscpy_s(j->game, MAX_PATH, s_game_dir);
    if (what == RJ_SEND) {
        j->suggestion = rep_idea();
        rep_text(j->suggestion ? R_TITLE : R_PROBLEM, j->problem, sizeof j->problem);
        rep_text(R_WHAT, j->text, sizeof j->text);
        rep_text(R_CONTACT, j->contact, sizeof j->contact);
        if (!j->problem[0] || !j->text[0]) {
            rep_status(1, j->suggestion ? "Write a title and your idea first." : "Write what happened first.");
            free(j);
            return;
        }
        if (!j->suggestion) {
            rep_text(R_HAPPENS, j->happens, sizeof j->happens);
            rep_text(R_BEFORE, j->before, sizeof j->before);
            if (files == 0)
                wcscpy_s(j->folder, MAX_PATH, s_game_dir);
            else if (files <= s_rep_ndir) {
                WCHAR r[MAX_PATH];
                join(r, s_game_dir, REPORTS_DIR);
                join(j->folder, r, s_rep_dir[files - 1]);
                j->own_picture = s_rep_ownpic;
            }
        }
        for (i = 0; i < s_rep_npic; i++)
            wcscpy_s(j->pic[i], MAX_PATH, s_rep_pic[i]);
        rep_status(0, "Sending...");
    } else {
        j->n = s_rep_n;
        memcpy(j->item, s_rep_item, sizeof j->item);
        j->at = (int)SendMessageW(rc(R_LIST), LB_GETCURSEL, 0, 0);
        if (what == RJ_REPLY) {
            rep_text(R_ANSWER, j->text, sizeof j->text);
            if (j->at < 0 || !j->text[0]) {
                rep_status(1, "Write your answer first.");
                free(j);
                return;
            }
        }
        rep_status(0, what == RJ_REPLY ? "Sending your answer..." : "Checking for answers...");
    }
    s_rep_busy = 1;
    rep_enable();
    h = CreateThread(NULL, 0, rep_thread, j, 0, NULL);
    if (h)
        CloseHandle(h);
    else {
        s_rep_busy = 0;
        free(j);
        rep_status(1, "It could not be started. Try again.");
        rep_enable();
    }
}

/* (main window's WM_APP_REPDONE) a job has ended */
static void rep_done(RepJob *j)
{
    s_rep_busy = 0;
    if (s_rep) {
        if (j->what == RJ_SEND) {
            if (j->ok) {                    /* what was written goes only now that it arrived */
                SetWindowTextW(rc(R_WHAT), L"");
                SetWindowTextW(rc(R_BEFORE), L"");
                SetWindowTextW(rc(R_TITLE), L"");
                s_rep_npic = 0;
            }
            rep_status(!j->ok || j->err[0], j->err[0] ? j->err : "Sent. Thank you! The answer will be shown here.");
        } else {
            if (j->ok)
                memcpy(s_rep_item, j->item, sizeof s_rep_item);
            if (j->ok && j->what == RJ_REPLY)
                SetWindowTextW(rc(R_ANSWER), L"");
            rep_status(!j->ok, !j->ok ? j->err : j->what == RJ_REPLY ? "Your answer was sent." : "These are the newest answers.");
        }
        rep_fill();
    }
    free(j);
}

static void rep_add_picture(void)
{
    OPENFILENAMEW of;
    WCHAR buf[MAX_PATH] = L"";
    if (s_rep_npic) {                       /* pressed again: more, or start over */
        int a = s_rep_npic >= BTVS_PORTS_PICTURES ? IDNO
            : MessageBoxW(s_rep, L"Add another picture? No takes off the ones you added.", GAME_TITLE, MB_YESNOCANCEL | MB_ICONQUESTION);
        if (a == IDNO)
            s_rep_npic = 0;
        if (a != IDYES) {
            rep_enable();
            return;
        }
    }
    memset(&of, 0, sizeof of);
    of.lStructSize = sizeof of;
    of.hwndOwner = s_rep;
    of.lpstrFilter = L"Pictures (*.png, *.jpg, *.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0";
    of.lpstrFile = buf;
    of.nMaxFile = MAX_PATH;
    of.lpstrTitle = L"Choose a picture of the problem";
    of.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    if (GetOpenFileNameW(&of))
        wcscpy_s(s_rep_pic[s_rep_npic++], MAX_PATH, buf);
    rep_enable();
}

static HWND rep_ctl(const WCHAR *cls, const WCHAR *t, DWORD style, int id, int x, int y, int w, int h, HFONT f)
{
    HWND c = CreateWindowExW(0, cls, t, WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), s_rep, (HMENU)(INT_PTR)id, s_inst, NULL);
    SendMessageW(c, WM_SETFONT, (WPARAM)f, 0);
    return c;
}

static void rep_label(int id, const WCHAR *t, int x, int y, int w) { rep_ctl(L"STATIC", t, SS_LEFT | SS_NOPREFIX, id, x, y, w, 15, s_f_label); }

static void rep_build(void)
{
    const DWORD edit = WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, area = WS_TABSTOP | WS_BORDER | ES_MULTILINE | ES_WANTRETURN | ES_AUTOVSCROLL;
    const DWORD combo = WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST, push = WS_TABSTOP | BS_OWNERDRAW;
    int i;
    rep_label(R_L_OTHER, L"WHAT IS IT", 24, 16, 190);
    rep_ctl(L"COMBOBOX", L"", combo, R_KIND, 24, 32, 194, 200, s_f_ui);
    rep_label(R_L_OTHER, L"HOW OFTEN", 230, 16, 190);
    rep_ctl(L"COMBOBOX", L"", combo, R_HAPPENS, 230, 32, 194, 200, s_f_ui);
    rep_label(R_L_PROBLEM, L"", 24, 70, 400);
    rep_ctl(L"COMBOBOX", L"", combo, R_PROBLEM, 24, 86, 400, 240, s_f_ui);
    rep_ctl(L"EDIT", L"", edit, R_TITLE, 24, 86, 400, 25, s_f_ui);
    rep_label(R_L_WHAT, L"", 24, 124, 400);
    rep_ctl(L"EDIT", L"", area, R_WHAT, 24, 140, 400, 104, s_f_ui);
    rep_label(R_L_BEFORE, L"WHAT DID YOU DO JUST BEFORE?  (OPTIONAL)", 24, 254, 400);
    rep_ctl(L"EDIT", L"", area, R_BEFORE, 24, 270, 400, 56, s_f_ui);
    rep_label(R_L_OTHER, L"HOW TO REACH YOU  (OPTIONAL, ONLY THE DEVELOPER SEES IT)", 24, 336, 400);
    rep_ctl(L"EDIT", L"", edit, R_CONTACT, 24, 352, 400, 25, s_f_ui);
    rep_label(R_L_FILES, L"THE GAME'S LOGS", 24, 388, 400);
    rep_ctl(L"COMBOBOX", L"", combo, R_FILES, 24, 404, 400, 260, s_f_ui);
    rep_ctl(L"BUTTON", L"With that report's picture", push, R_OWNPIC, 24, 436, 230, 28, s_f_ui);
    rep_ctl(L"BUTTON", L"", push, R_ADDPIC, 284, 436, 140, 28, s_f_ui);
    rep_ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, R_ABOUT, 24, 472, 400, 74, s_f_ui);
    rep_ctl(L"BUTTON", L"SEND", push, R_SEND, 24, 552, 140, 40, s_f_big);
    rep_ctl(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, R_STATUS, 176, 552, 250, 54, s_f_ui);
    rep_label(R_L_OTHER, L"SENT FROM THIS PC", 452, 16, 284);
    rep_ctl(L"LISTBOX", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY | LBS_NOINTEGRALHEIGHT, R_LIST, 452, 32, 284, 170, s_f_ui);
    rep_ctl(L"BUTTON", L"Check for answers", push, R_CHECK, 452, 210, 138, 28, s_f_ui);
    rep_ctl(L"BUTTON", L"Reports folder", push, R_OPEN, 598, 210, 138, 28, s_f_ui);
    rep_ctl(L"EDIT", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL, R_DETAIL, 452, 252, 284, 178, s_f_ui);
    rep_label(R_L_OTHER, L"YOUR ANSWER, WHEN WE ASK SOMETHING", 452, 442, 284);
    rep_ctl(L"EDIT", L"", area, R_ANSWER, 452, 458, 284, 84, s_f_ui);
    rep_ctl(L"BUTTON", L"Send answer", push, R_REPLY, 452, 552, 138, 28, s_f_ui);

    SendMessageW(rc(R_WHAT), EM_SETLIMITTEXT, 3900, 0);
    SendMessageW(rc(R_BEFORE), EM_SETLIMITTEXT, 3900, 0);
    SendMessageW(rc(R_ANSWER), EM_SETLIMITTEXT, 1900, 0);
    SendMessageW(rc(R_TITLE), EM_SETLIMITTEXT, 190, 0);
    SendMessageW(rc(R_CONTACT), EM_SETLIMITTEXT, 190, 0);
    SendMessageW(rc(R_KIND), CB_ADDSTRING, 0, (LPARAM)L"A problem");
    SendMessageW(rc(R_KIND), CB_ADDSTRING, 0, (LPARAM)L"A suggestion");
    SendMessageW(rc(R_KIND), CB_SETCURSEL, 0, 0);
    for (i = 0; i < (int)_countof(k_rep_problem); i++)
        SendMessageW(rc(R_PROBLEM), CB_ADDSTRING, 0, (LPARAM)k_rep_problem[i]);
    SendMessageW(rc(R_PROBLEM), CB_SETCURSEL, 0, 0);
    for (i = 0; i < (int)_countof(k_rep_happens); i++)
        SendMessageW(rc(R_HAPPENS), CB_ADDSTRING, 0, (LPARAM)k_rep_happens[i]);
    SendMessageW(rc(R_HAPPENS), CB_SETCURSEL, 3, 0);
    s_rep_ownpic = 1;
    rep_folders();
    rep_fill();
}

static LRESULT CALLBACK rep_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLORBTN: {
        int id = GetDlgCtrlID((HWND)lp), box = m == WM_CTLCOLOREDIT || m == WM_CTLCOLORLISTBOX || id == R_DETAIL;
        SetBkColor((HDC)wp, box ? C_PANEL : RGB(0x10, 0x08, 0x0B));
        SetTextColor((HDC)wp, id == R_STATUS ? (s_rep_err ? C_ERROR : C_BONE) : box ? C_BONE : C_DIM);
        return (LRESULT)(box ? s_rep_panel : s_rep_back);
    }
    case WM_DRAWITEM: {
        const DRAWITEMSTRUCT *d = (const DRAWITEMSTRUCT *)lp;
        int x = d->rcItem.left, y = d->rcItem.top, cw = d->rcItem.right - x, ch = d->rcItem.bottom - y;
        int off = (d->itemState & ODS_DISABLED) != 0, down = (d->itemState & ODS_SELECTED) != 0, big = d->CtlID == R_SEND;
        WCHAR t[80];
        GetWindowTextW(d->hwndItem, t, 80);
        SetBkMode(d->hDC, TRANSPARENT);
        if (d->CtlID == R_OWNPIC) {         /* a tick box */
            int b = S(16), by = y + (ch - b) / 2;
            fill(d->hDC, x, y, cw, ch, RGB(0x10, 0x08, 0x0B));
            fill(d->hDC, x, by, b, b, C_PANEL);
            edge(d->hDC, x, by, b, b, (d->itemState & ODS_FOCUS) ? C_BONE : C_EDGE);
            if (s_rep_ownpic && !off)
                fill(d->hDC, x + S(4), by + S(4), b - 2 * S(4), b - 2 * S(4), C_BLOOD_HI);
            text(d->hDC, s_f_ui, off ? C_FAINT : C_BONE, x + S(24), y, cw - S(24), ch, DT_LEFT | DT_VCENTER | DT_SINGLELINE, t);
            return TRUE;
        }
        fill(d->hDC, x, y, cw, ch, big ? (off || down ? C_BLOOD_LO : C_BLOOD) : down ? C_BLOOD_LO : C_PANEL);
        edge(d->hDC, x, y, cw, ch, (d->itemState & ODS_FOCUS) ? C_BONE : big && !off ? C_BLOOD_HI : C_EDGE);
        text(d->hDC, big ? s_f_big : s_f_ui, off ? C_FAINT : C_BONE, x, y, cw, ch, DT_CENTER | DT_VCENTER | DT_SINGLELINE, t);
        return TRUE;
    }
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case R_KIND: case R_FILES:
            if (HIWORD(wp) == CBN_SELCHANGE) rep_enable();
            break;
        case R_LIST:
            if (HIWORD(wp) == LBN_SELCHANGE) rep_detail();
            break;
        case R_OWNPIC:
            s_rep_ownpic = !s_rep_ownpic;
            InvalidateRect(rc(R_OWNPIC), NULL, TRUE);
            break;
        case R_ADDPIC: rep_add_picture(); break;
        case R_SEND:   rep_start(RJ_SEND); break;
        case R_CHECK:  rep_start(RJ_STATUS); break;
        case R_REPLY:  rep_start(RJ_REPLY); break;
        case R_OPEN:   open_folder(REPORTS_DIR); break;
        case IDCANCEL: PostMessageW(w, WM_CLOSE, 0, 0); break;
        }
        return 0;
    case WM_CLOSE:
        if (GetWindowTextLengthW(rc(R_WHAT)) > 0 && MessageBoxW(w, L"What you wrote has not been sent. Close anyway?",
                                                                GAME_TITLE, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return 0;
        EnableWindow(s_wnd, TRUE);          /* (before this window goes, or another program comes to the front) */
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        s_rep = NULL;
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

static int rep_create(DWORD ex)
{
    static int once;
    RECT r = { 0, 0, 0, 0 }, o;
    BOOL dark = TRUE;
    const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
    if (!once) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = rep_proc;
        wc.hInstance = s_inst;
        wc.hCursor = LoadCursor(NULL, IDC_ARROW);
        wc.hIcon = LoadIconW(s_inst, MAKEINTRESOURCEW(1));
        s_rep_back = CreateSolidBrush(RGB(0x10, 0x08, 0x0B));
        s_rep_panel = CreateSolidBrush(C_PANEL);
        wc.hbrBackground = s_rep_back;
        wc.lpszClassName = L"BtvsReports";
        once = RegisterClassExW(&wc) != 0;
    }
    r.right = S(RW); r.bottom = S(RH);
    AdjustWindowRectEx(&r, style, FALSE, ex);
    memset(&o, 0, sizeof o);
    if (s_wnd)
        GetWindowRect(s_wnd, &o);
    s_rep_npic = 0;
    s_rep = CreateWindowExW(ex, L"BtvsReports", GAME_TITLE L" - reports and suggestions", style,
                            o.left + S(20), o.top > S(60) ? o.top - S(60) : 0, r.right - r.left, r.bottom - r.top, s_wnd, NULL, s_inst, NULL);
    if (!s_rep)
        return 0;
    DwmSetWindowAttribute(s_rep, 20, &dark, sizeof dark);
    {   /* all of it on the launcher's screen */
        MONITORINFO mi;
        RECT w;
        mi.cbSize = sizeof mi;
        GetWindowRect(s_rep, &w);
        if (s_wnd && GetMonitorInfoW(MonitorFromWindow(s_wnd, MONITOR_DEFAULTTONEAREST), &mi)) {
            int x = min(w.left, mi.rcWork.right - (w.right - w.left)), y = min(w.top, mi.rcWork.bottom - (w.bottom - w.top));
            SetWindowPos(s_rep, NULL, max(x, mi.rcWork.left), max(y, mi.rcWork.top), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    rep_build();
    return 1;
}

static void reports_open(void)
{
    if (s_rep || !rep_create(0))
        return;
    EnableWindow(s_wnd, FALSE);
    ShowWindow(s_rep, SW_SHOW);
    SetFocus(rc(R_WHAT));
}

/* --report-*: the same calls without a window, for tests. Only with a server on this PC (BTVS_REPORT_SERVER). */
static int reports_cli(int argc, WCHAR **argv)
{
    static RepJob j;
    static char text8[5000];
    int i;
    if (argc >= 4 && !wcscmp(argv[1], L"--report-zip")) {       /* what would be sent of a folder (sends nothing) */
        i = btvs_ports_zip_to(argv[2], argv[3]);
        wprintf(i ? L"written\n" : L"nothing written\n");
        return i ? 0 : 1;
    }
    if (!getenv("BTVS_REPORT_SERVER")) {
        fwprintf(stderr, L"set BTVS_REPORT_SERVER=http://127.0.0.1:<port>/svr: these are for tests\n");
        return 1;
    }
    if (argc >= 6 && !wcscmp(argv[1], L"--report-send")) {      /* <game folder> <report|suggestion> <problem> <what> [files|-] [picture] */
        btvs_ports_report r;
        char problem[700];
        memset(&r, 0, sizeof r);
        WideCharToMultiByte(CP_UTF8, 0, argv[4], -1, problem, sizeof problem, NULL, NULL);
        WideCharToMultiByte(CP_UTF8, 0, argv[5], -1, text8, sizeof text8, NULL, NULL);
        r.app = "launcher"; r.version = BTVS_VERSION; r.problem = problem; r.what = text8; r.happens = "Once";
        r.suggestion = !wcscmp(argv[3], L"suggestion");
        r.folder = argc >= 7 && wcscmp(argv[6], L"-") ? argv[6] : NULL;
        r.own_picture = 1;
        r.pictures[0] = argc >= 8 ? argv[7] : NULL;
        i = btvs_ports_send(argv[2], &r, j.err, sizeof j.err);
        printf("%s %s\n", i ? "sent" : "not sent:", j.err);
        return i ? 0 : 1;
    }
    if (argc >= 3) {
        j.n = btvs_ports_receipts(argv[2], j.item, R_ITEMS);
        if (argc >= 5 && !wcscmp(argv[1], L"--report-reply")) { /* <game folder> <which, 0 the newest> <text> */
            i = _wtoi(argv[3]);
            WideCharToMultiByte(CP_UTF8, 0, argv[4], -1, text8, sizeof text8, NULL, NULL);
            i = i >= 0 && i < j.n && btvs_ports_reply(&j.item[i], text8, j.err, sizeof j.err);
            printf("%s %s\n", i ? "answered" : "not answered:", j.err);
            return i ? 0 : 1;
        }
        if (!wcscmp(argv[1], L"--report-status")) {
            static char st[4700];
            int ok = btvs_ports_status(j.item, j.n, j.err, sizeof j.err);
            if (!ok)
                printf("no answer: %s\n", j.err);
            for (i = 0; ok && i < j.n; i++) {
                btvs_ports_state_text(&j.item[i], st, sizeof st);
                printf("%d %s %s [%s] %s\n", i, j.item[i].kind, j.item[i].title, j.item[i].state, st);
            }
            return ok ? 0 : 1;
        }
    }
    return 1;
}
