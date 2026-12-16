/* Kaiko's Ports: sending a problem report or a suggestion to the developer,
 * and reading the answer. Used by the game (Report a Problem) and by the
 * launcher (Reports). Nothing here runs by itself: every call is a button the
 * player pressed. docs/reports-online.md.
 *
 * All text is UTF-8, all paths are UTF-16. Every call waits for the network:
 * call from a helper thread. */
#ifndef BTVS_PORTS_H
#define BTVS_PORTS_H

#include <windows.h>

#define BTVS_PORTS_PICTURES 4       /* pictures the player adds (one more is the report's own) */

typedef struct {
    const char *app;                /* "game" or "launcher" */
    const char *version;            /* BTVS_VERSION */
    int         suggestion;         /* 1: an idea (no logs go with it) */
    const char *problem;            /* the kind of problem, or the idea's title */
    const char *happens;
    const char *what;
    const char *before;
    const char *contact;
    const char *signature;          /* NULL: the newest crash of this report, else the server decides */
    const WCHAR *folder;            /* a saved report's folder, the game folder (its newest logs), or NULL: no files */
    int         own_picture;        /* 1: the saved report's screenshot too */
    const WCHAR *pictures[BTVS_PORTS_PICTURES];
} btvs_ports_report;

typedef struct {
    char id[40], secret[200];
    char date[24], kind[16], title[204];        /* from the receipt */
    char state[24];                             /* "" until asked */
    char question[2048], note[2048], version[204];
    int  editable, replies;
} btvs_ports_item;

/* Each returns 1 when it worked; 0 with words to show the player in err. */
int btvs_ports_send(const WCHAR *game_dir, const btvs_ports_report *r, char *err, size_t errcap);
int btvs_ports_status(btvs_ports_item *items, int n, char *err, size_t errcap);
int btvs_ports_reply(const btvs_ports_item *item, const char *text, char *err, size_t errcap);

/* The receipts kept on this PC, newest first. Returns how many (cap at most). */
int btvs_ports_receipts(const WCHAR *game_dir, btvs_ports_item *items, int cap);

/* What a state means, in the player's words. */
void btvs_ports_state_text(const btvs_ports_item *item, char *out, size_t cap);

/* The zip and the cleaned texts as they would be sent, into a file (tests). */
int btvs_ports_zip_to(const WCHAR *folder, const WCHAR *out);

#endif
