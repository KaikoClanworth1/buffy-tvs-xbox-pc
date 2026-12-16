# Sending reports and suggestions to the developer (Kaiko's Ports)

Since after v0.0.2. The player can send a problem report or a suggestion from the game and from the launcher, and
read the answer in the launcher. The server is the one the SvR 2011 port runs; its guide for other ports is
`port/docs/KAIKOS_PORTS.md` in that repository.

| | |
|---|---|
| Address | `https://sho-ti.me/svr` |
| This port's id | `buffy-tvs-xbox-pc` (public, can't change; registered 16 Dec 2026) |
| Code | `port/src/btvs_ports.c/.h` (the sending; used by both programs), `port/launcher/btvs_reports.inc` (the launcher's window), the report pages in `port/src/btvs_menu.c` |

**Nothing is sent by itself**, not even after a crash: only when the player presses Send (in the game: Send Report or
Send Suggestion). Answers are asked for only when they press Check for answers. F12 and the left-stick click save a
report on the PC, as before, and send nothing.

## In the game

Options or pause menu → Report a Problem: **Send Report** saves the report as before and sends it; **Save Only** keeps
it on the PC (it can still be sent from the page after it, or from the launcher later). The kind **Suggestion** sends
only the words. While it is sent the player can go back and play on. If it fails: the reason, and Try Again.

## In the launcher

**Report / suggest** at the bottom of the Play view. Left: a problem or a suggestion, with the logs of the last play or
of one of the ten newest saved reports (a report saved in the last day is chosen by itself), and up to four pictures.
Right: what was sent from this game folder, the answers, and a box to answer when the developer asks something.
What the player wrote stays until it has arrived.

## What is sent

- What the player wrote, the kind, how often, the port's version, Windows' version, and the contact if they gave one.
- `zip`, 14 MB at most: `report.txt`, `report.json`, `replay.txt`, `memory.txt`, the settings, both logs and trails (the last
  3 MB of each), the 3 newest crash and 2 newest hang texts, and the two recordings of the pad (`frames.rec`, `input.rec`).
- The report's picture (a JPEG of it, 2560 wide at most, when the PNG is over 4 MB), and the pictures the player added.

Never: **saved games, `launch.bin`, memory dumps (`.dmp`)** or any file of the game. So a report that came this way has no
save: a replay starts from a fresh game, at the report's level and spot.

Taken out of every text file: the Windows user's name, the PC's name, the name in any `\Users\<name>\` path, e-mail
addresses and IPv4 addresses. The player's own words and pictures are sent as they are.

A crash's first line (`[CRASH] ... at <function>`) goes as the signature, so reports of the same crash are counted together;
without a crash the first words of the player do.

## The receipt

`btvs_sent_reports.txt` beside the exe: one line per report (id, secret, date, kind, title). The secret is the only way
to see the answer; the file is never part of a report.

## Testing: never against the real server

`BTVS_REPORT_SERVER=http://127.0.0.1:<port>/svr` sends to a server on this PC (how to start one: section 10 of the
guide). Any other address in it is refused. A test run (`BTVS_NO_WINDOW` or `BTVS_MUTE`, so everything `run.sh` starts)
without it sends nothing and says so. The launcher's `--report-send`, `--report-status` and `--report-reply` work only with
it; `--report-zip <folder> <out.zip>` writes what would be sent of a folder and sends nothing.
`--capture reports|suggest <out.bmp> <game folder>` draws the window.
