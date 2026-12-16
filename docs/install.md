# Install, packaging, releases (Extras)

The player's flow: open **Buffy Launcher.exe** → choose the disc image → choose a folder →
**Install** → **Play**. Everything else is set in the game, so the launcher has nothing else:
Install, Play, "Report / suggest" (docs/reports-online.md), "Game folder", "Install again", and the version.

| File | What |
|---|---|
| `port/launcher/btvs_launcher.c` | the launcher (`buffy_tvs_launcher` target → `Buffy Launcher.exe`) |
| `port/launcher/btvs_release.h` | which `Default.xbe` this build is made from (title, region, version, size, SHA-256) |
| `port/launcher/Read Me.txt` | the player's read-me, shipped in the zip and copied into the game folder |
| `port/src/btvs_xbecheck.c` | the game's own check of the installed `Default.xbe` at start |
| `port/tools/deploy.sh` | a playable `GAME/` folder from the build + `game_files/` |
| `port/tools/package.sh` | the release zip, checked to hold no game data |

## What "installed" means

A game folder is:

```
<folder>\
  Default.xbe, DVD.txt, final.map, install.dat     the disc's root, as on the disc
  pak\  media\  interfc\  dialogue\  Sound\         the disc's folders, as on the disc
  buffy_tvs.exe, buffy_tvs.pdb                      the PC program (copied from beside the launcher)
  Buffy Launcher.exe, Read Me.txt                   so the folder stands on its own
  SDL3.dll, vcruntime140*.dll, msvcp140.dll         when they ship beside the launcher
  btvs_settings.ini                                 written by install only when missing (first-start defaults)
  XboxData\                                         made by the game: HardDisk\ (saved games, the game's own
                                                    settings), Cache\ (its 105 MB install); never touched by install
  btvs_log*.txt, btvs_trail*.txt, btvs_input.rec,   written by the game (Logs); never touched by install
  reports\, crashes\, replay\, ShaderCache\, xbox_kernel.log
  btvs_console.txt                                  the game's stdout and stderr, new at each start
```

- **Saves**: the owner's rule was `SaveData\` beside the exe; the game as built keeps its hard disk in
  `XboxData\` beside the exe (`btvs_log.c`: `btvs_save_dir()`), so that is the name the launcher, deploy
  and the Read Me now use. Renaming it is one line in the Logs area; nothing in Extras depends on the name
  beyond `SAVE_DIR` in the launcher.
- **Default settings**: a missing `btvs_settings.ini` is written with `[display] mode=1 width=0 height=0
  vsync=1` (borderless at the desktop's size) and `[audio]` volumes at 100. Those are also what the game
  uses with no file at all; an existing file is the player's and is never rewritten.

- The launcher treats a folder as a game folder when it has `Default.xbe`, `pak\` and `media\`;
  Play is enabled when `buffy_tvs.exe` is there too.
- **Nothing is converted at install time.** The disc's files are copied as they are (152 files,
  2,007,716,654 bytes for the supported release). Whether the logo movies (`interfc\*.wmv`), music
  (`Sound\Music\*.wma`) or dialogue (`dialogue\*.rpe`) need a one-time conversion is asked of
  Graphics and Audio in `docs/AREAS.md`; if one is needed it becomes a step after the copy in
  `install_run()`.
- The disc's `final.map` (the linker map) is copied too: it is on the disc, and crash reports can
  use it for guest function names.
- Installing over an existing install rewrites the disc's files and the program, and leaves
  everything else alone (saves, settings, logs, reports).
- `launcher.ini` beside the launcher remembers `GameFolder` and `DiscImage`. A launcher sitting
  in a game folder needs no ini. With a game folder known, the launcher opens on Play.
- Choosing a folder that already has other things in it installs into a
  `Buffy the Vampire Slayer` subfolder of it.

### Safety

- The image is opened `GENERIC_READ` only; nothing writes to it.
- File names in the image that could escape the install folder (`..`, a slash, a colon) make the
  launcher refuse the whole image as damaged.
- Free space is checked before copying (what is missing or of a different size, plus 64 MB).
- A cancelled or failed copy deletes the file it was writing.

## Releases

The game's translated code is compiled into `buffy_tvs.exe`, so an exe belongs to exactly one
`Default.xbe`. This build:

| | |
|---|---|
| Title ID | `0x45410012` (EA-018), "Buffy: The Vampire Slayer" |
| Certificate region | `0x4` (rest of world: the European / PAL disc) |
| Certificate version | 2 |
| `Default.xbe` | 7,819,264 bytes |
| SHA-256 | `f91cd33c980f6b5514aa98925397338ee1de6e7b432dd393efd470c0f0702f40` |

Both the launcher (before installing, and it will not install another release) and the game (at
start, `btvs_xbe_check`) compare the whole file's SHA-256 and say which case it is:

- another game (Chaos Bleeds is named specifically),
- another release of this game (region and version are shown),
- the right release but a changed file (patched, trained, or a bad dump).

`BTVS_ANY_XBE=1` makes the game warn and carry on (development only). With `BTVS_NO_WINDOW` set
the message goes to stderr only, with no dialog.

**Other releases exist and are not supported.** The game was also released in North America
(region `0x1`); that disc's `Default.xbe` is, as far as anyone here knows, a different build with
its code at other addresses (it has not been seen; the hash check settles it either way).
Supporting it needs its own regen and its own exe from that `Default.xbe` (and its `final.map`,
if that disc carries one), plus a second set of values in `btvs_release.h` — the Chaos Bleeds
port does this with a second exe (`buffy_chaos_bleeds_usa.exe`) and the launcher picking between
them. Nothing of that is done here; only the owner's disc has been seen. To identify any image or
folder:

```bash
"port/build/Release/Buffy Launcher.exe" --identify "<image, game folder or .xbe>"
```

After a regen from a different `Default.xbe`, put the printed values in `btvs_release.h`.

## Play

The Play button (and `--play`) starts `<game folder>\buffy_tvs.exe` with the game folder as its working
directory and waits for it; a non-zero exit code is shown with where to look. The launcher gives the game
`btvs_console.txt` in the game folder as its stdout and stderr (new at each start).

## Starting buffy_tvs.exe directly

A double-click on `buffy_tvs.exe` works as of the 21 Nov 03:25 build (checked hidden, below). The launcher
is still the way players are told to start it.

**What was wrong.** A window program started by Explorer (or by a plain `CreateProcess`) has no stdout or
stderr at all. The build of 21 Nov 02:17 and earlier ended itself about a second into the boot with exit
code `0xC0000409` when started that way: the last log line was `[boot] logo movies`, and the next thing
due was the first line of Audio's own log function, which wrote straight to `stderr`
(`fputs` / `vfprintf` / `fputc` / `fflush(stderr)` in `btvs_audio_dsound.c` and `btvs_audio.c`). Code
`0xC0000409` with no exception is how the C runtime ends a process it considers broken (an invalid
argument to a library function, or `abort()`); it does not pass through the crash handler, so nothing was
written. Every test run has stdout/stderr redirected to files, which is why no test run ever saw it.
Seen twice, both identical. **Which runtime call gave up was not pinned down**: before a diagnostic build
could catch it, Audio moved its log lines to the game log (`dae87b9`), and from that build on the exit no
longer happens with no console at all (checked with the workarounds below switched off). So the cause is
inferred from where it stopped and from the fault being gone after that change; other fixes landed on main
in the same hour and no call stack was captured, so it is the likely cause, not a proven one.

**What is in place now** (`port/src/btvs_console.c`, called first in `WinMain`):

- If the process has no usable stdout/stderr, both are pointed at `btvs_console.txt` beside the exe
  (written new by the process the player starts, appended by the game processes it starts for each
  level). The runtime's own `fprintf(stderr)` lines (file opens, heap, kernel calls), which never reached
  `btvs_log.txt` in a double-clicked run, are kept there. Handles given by the starter are left alone.
- The C runtime's invalid-argument handler and `abort()` now write a `[crash]` line and the call stack to
  `btvs_log.txt` before the process ends, so a silent `0xC0000409` cannot leave an empty log again.
- Testing switches: `BTVS_LAUNCHER_NO_CONSOLE=1` makes the launcher start the game with no handles, as
  Explorer does; `BTVS_NO_CONSOLE_FILE=1` makes the game leave them missing.

## The launcher without a window

For tests and scripts. Nothing is shown and no focus is taken.

| Command | Does | Exit code |
|---|---|---|
| `--install <image> <folder> [--quiet]` | the same install as the button | 0 installed; 2 game files installed but no `buffy_tvs.exe` beside the launcher; 1 failed (reason on stderr) |
| `--play [game folder]` | what the Play button does (folder from `launcher.ini`, else the launcher's own), then waits; the game inherits the environment, so `BTVS_NO_WINDOW` / `BTVS_MUTE` reach it | the game's exit code; 1 if there is no installed game |
| `--identify <image \| folder \| xbe>` | which game and release | 0 supported, 1 not |
| `--list <image>` | `<bytes>\t<path>` for every file | 0 |
| `--capture <install\|busy\|error\|play> <out.bmp> [game folder]` | the window's picture, drawn off screen | 0 |
| `--version` | version and supported release | 0 |

## deploy.sh and package.sh

- `bash port/tools/deploy.sh` → `GAME/` in the main checkout (ignored by git; `BTVS_DEPLOY_DIR`
  overrides): the newest `buffy_tvs.exe`, `.pdb` and launcher (this checkout's build, else the
  main checkout's), `SDL3.dll`, the Read Me, a default `btvs_settings.ini` when there is none, and
  the disc's files **hard-linked** from `game_files/` (only missing ones, so reruns are instant).
  `install.dat` and `Sound\dsstdfx.bin` are **copied** instead: the game opens them unshared, and a
  linked copy is the same file as the one a test game from `game_files/` has open (seen: the copy
  itself failed while a test game ran). Save folders, settings and logs are never linked or touched.
  Exits 2 when a program is not built yet, 3 when one of the two copies could not be made because a
  running game held the file (run it again).
- `bash port/tools/package.sh` → `dist/Buffy the Vampire Slayer PC/` and
  `dist/Buffy-the-Vampire-Slayer-PC-v<version>.zip` (`BTVS_VERSION` in `port/CMakeLists.txt`):
  launcher, game exe, pdb, Read Me, and the VC++ runtime DLLs. The zip is then checked — only
  those file names, nothing with a disc file's name or type, nothing with the same content as a
  file in `game_files/` — and deleted if the check fails. `--allow-missing-game` packages without
  `buffy_tvs.exe` to test the script; that zip is not a release.

## Not done

- **Updates**: no update check or self-update yet (Chaos Bleeds' `launcher_update.inc` is the
  model, once there are releases to update from).
- **An icon** for `Buffy Launcher.exe` and `buffy_tvs.exe` in Explorer. The launcher's window
  and header use the game's own title image from the installed `Default.xbe`; no art is built in.
- **Other releases** of the disc (above).
- **Install-time conversions** (above): none known to be needed yet.

## The first release's zip, v0.0.1 (22 Nov 2026, commit 76b5d42)

`dist/Buffy-the-Vampire-Slayer-PC-v0.0.1-Windows-x64.zip` (105,728,746 bytes, SHA-256
`5cbb112c84310e07ea5dfde0145809591f5b652477dcdf19b0fc9d43b5578ffd`) and its `.sha256`, made by
`package.sh` from commit `76b5d42`; the check passed. Unzipped outside the repository and installed
hidden from the disc image: 8 min 34 s; level 1 and one level change inside the process; RecompLauncher's
prepare command (9 min 36 s) and start command in its folder layout. The whole record, and the list of
what is still unverified for a public release, is in `docs/AREAS.md` under "Ready to use".

For this release `Read Me.txt` was brought up to date (the build at install, today's keys, updates) and
SDL's licence text goes into the zip beside `SDL3.dll` (`SDL3-LICENSE.txt`, from SDL's own package).

## What was checked on 22 Nov 2026, 09:10 build (main at 373cabb): the launcher with the updater

`GAME/buffy_tvs.exe` reports commit `373cabb059`, built Nov 22 2026 09:10:50. No regen was needed; no
game was running from `GAME`. The owner's `btvs_settings.ini` and save files have the same checksums
before and after. The exe's icon is the generated one (nine images, same bytes).

- **The update check against GitHub itself**, from `GAME`'s launcher (`--check-update`, three times): the
  private repository answers 404, "treated as: no update", exit code 10, in 435, 157 and 182 ms. Nothing
  was written to `GAME` (no `btvs_update.ini`, no `update` folder). In the window that request runs on
  its own thread, so Play does not wait for it, and after a 404 at start the launcher shows nothing
  about updates (picture 6 of the sheet, drawn off screen). After a click on **Check for updates** it
  says "No newer version was found."
- Through the launcher's Play path and without it: main menu, `m00_spanishmission_1` loaded, one game
  process and one game window, exit code 0.
- The updater's views, drawn off screen by `GAME`'s launcher: `port/runs/shots/launcher_update_views.png`
  (and one file each, `launcher_update_*.png`, `launcher_game_*.png`).

Not seen: the launcher's window itself. It cannot be opened hidden, so "starts and reaches Play" stands
on the console form of the same check, the off-screen picture and `--play`.

## Updates from GitHub (22 Nov 2026)

`Buffy Launcher.exe` can bring an install up to the newest release of
`KaikoClanworth1/buffy-tvs-xbox-pc`. `port/launcher/btvs_update.inc`, modelled on the Chaos Bleeds
launcher's updater; the release conventions are the GitHub area's (`docs/github.md`, "Release
conventions": tag `v` + `BTVS_VERSION`, the zip ending in `-Windows-x64.zip`, its SHA-256, which release
counts), accepted as proposed.

**Needs the owner:** the repository is private, so GitHub answers 404 and the launcher finds nothing,
quietly. Updates start working when the repository is public and has a second release. Everything
below was run against a stand-in for GitHub on this PC, never against GitHub.

### What the player sees

- **The check.** When the launcher's window opens, in the background (Play never waits; switch it off
  with `CheckUpdates=0` under `[Launcher]` in `launcher.ini`), and from the link **Check for updates**
  at the bottom. One request, with nothing about the player or the PC in it (the only thing sent is the
  program's name and version, `BuffyTVS-Launcher/0.0.1`). No connection, a 404 or an unreadable answer
  show nothing at start; after a click on the link they show one grey line.
- **A newer version**: one line above the links, "Version 0.2.0 is available (you have 0.1.0)." with
  the first paragraph of the release's notes, and a button **Update...**. Nothing is downloaded yet.
- **Update...** asks first: the version, the notes, the download's size, what is kept, that a rebuild
  can take minutes and that a failure puts the old version back. Yes / No.
- **The update**: a bar ("Downloading version 0.2.0: 63 of 101 MB", Cancel while it downloads), then
  the new version's own launcher takes over with the same bar ("Putting version ... in place", then the
  build's lines as at install), then the launcher opens again with "Updated to version 0.2.0. Your saved
  games and settings are as they were." or, in red, "The update did not finish, and the version from
  before was put back: <why>".
- Pictures of the views, drawn off screen: `--capture update|updating|applying|updated|updatefailed <out.bmp>
  [game folder]`; a sheet of all of them is `port/runs/shots/launcher_update_views.png`.

### How it works

1. **Check**: `GET https://api.github.com/repos/KaikoClanworth1/buffy-tvs-xbox-pc/releases?per_page=20`.
   The newest version (numbers compared one by one: 0.10.0 is newer than 0.9.0) that is not a draft, not
   a pre-release and has a file ending in `-Windows-x64.zip`.
2. **Download** into `update\download.part` beside the launcher. A connection that drops is taken up
   again where it stopped (four tries in one go); a stopped download carries on when the same update is
   asked for again. The file must have the release's size and SHA-256: GitHub's own (`digest` in its
   answer) or, without one, the release's second file `<zip>.sha256`. No checksum, or a wrong one: nothing
   is used and the download is thrown away. Only `https` addresses are accepted (plain `http` only to
   this PC, for the tests).
3. **Unpack** into `update\unpack` (the launcher's own zip reader). The release must say it is the
   version that was asked for (`build\kit.ini`, `[Kit] Version`).
4. **Apply** is done by **the new release's own launcher**, started from `update\unpack` with
   `--apply-update <release folder> <game folder> <pid>`. It knows what its release holds and how its
   game is built; the old launcher only fetched it, so an old version never has to understand a new one.
   - the release folder (where the launcher and `build\` are): each file and folder the new release has
     is put in place, the one from before moved to `update\backup` (a move, also for the running launcher);
   - the game folder, when it is another folder: `buffy_tvs.exe`, its `.pdb`, `SDL3.dll`, the runtime
     DLLs, `Read Me.txt` and the launcher's copy;
   - **the game's code**: `btvs_game.dll` fits one exact `buffy_tvs.exe`. When the new release's kit has
     another Id than the one in `btvs_game.ok`, the DLL is built again. The translated C of the last
     build is now kept in the game folder (`translated\`, 177 MB) and is used again when the new kit's
     translate program and function list are the same (`[Kit] Translate` in `kit.ini`): then an update
     costs the compile and link, not the five minutes of translating. A release whose exe did not change
     (same kit Id) builds nothing;
   - the shaders are prepared again (`--prepare-shaders`) and the icon is made again (the exe is a new file).
5. **Undo.** Every move and copy is written to `update\apply.journal` before it is made. If any step
   fails, the journal is undone backwards and the install is the one from before, byte for byte. If the
   PC goes off half-way, the journal is still there: the next launcher start undoes it and hands over to
   the launcher that was put back.

**Never touched**, whatever a zip holds: `btvs_settings.ini`, `launcher.ini`, `XboxData\` (saved games),
`reports\`, `crashes\`, logs, `ShaderCache\`, the disc's files, `translated\`. Only names a release has
are replaced, and those names are refused.

**Who updates what.** An install made through RecompLauncher (`RECOMPLAUNCHER=1` in the environment at
`--install`; `btvs_install.ini` in the game folder then says `Owner=RecompLauncher`) is RecompLauncher's
to update: the launcher shows "Updates for this copy come through RecompLauncher." and checks, fetches
and replaces nothing. The same when the launcher itself runs with that variable. A developer's build
(the game's code inside the exe, as in the owner's `GAME\`) is checked like any install, so the line
shows there too, but a release cannot take its place: the line then ends "This is a developer's build:
it is updated by building, not from the release." and there is no **Update...** button (`--update`
ends with code 11).

**For the game's menu** (Menu area): after each check the launcher writes `btvs_update.ini` in the game
folder; `btvs_update_available()` (`port/src/btvs_update.h`) reads it. The game itself never goes online.

**Without the window**: `"Buffy Launcher.exe" --check-update` (exit code 0 a newer version exists, 10
nothing newer or no answer, 11 not this launcher's install to update, 1 failed) and `--update` (0 updated,
1 failed and undone). Test switches: `BTVS_UPDATE_API=<address>`, `BTVS_UPDATE_VERSION=<x.y.z>`,
`BTVS_UPDATE_FAIL_AT=swap|build|end|crash`, `BTVS_NO_UPDATE_CHECK=1`.

**`package.sh`** now makes `Buffy-the-Vampire-Slayer-PC-v<version>-Windows-x64.zip`, beside it
`<zip>.sha256` (`<hex>  <name>`, the release's second file), puts `recomplauncher.json` into the release
with the version filled in, and writes `Version=` and `Translate=` into `build\kit.ini`. Freeze
`btvs_translate.exe` again only when the translate tools change: a newly frozen one is a new `Translate`
value and costs every player the five minutes at their next update.

### Checked (hidden, this PC, a stand-in for GitHub on 127.0.0.1)

A release packaged from this build (0.0.1) was installed from the disc image into an empty folder, the
game run once to make saved games; the "newer release" was the same files with another kit Id and
`Version=0.0.2` (so the game's code had to be built again), zipped as
`Buffy-the-Vampire-Slayer-PC-v0.0.2-Windows-x64.zip` (109 MB). The list also held a draft 0.0.9 and a
pre-release 0.0.8.

| Case | Result |
|---|---|
| Developer's build (`port/build/Release`, `GAME`) | at first it made no check at all (exit 11); since 373cabb it checks like any install and only refuses to apply |
| Nothing listening (offline) | "No connection", treated as no update, exit 10 |
| The server answers 404 (the private repository today) | treated as no update, exit 10 |
| The list with 0.0.9 draft, 0.0.8 pre-release, 0.0.2, 0.0.1 | "version 0.0.2 is available (this is 0.0.1)", the zip picked by its ending, notes' first paragraph; `btvs_update.ini` written |
| This build pretending to be 0.0.2 | "nothing newer", exit 10 |
| A plain `http` address that is not this PC | refused ("Not a secure address") |
| What the server received | `GET /releases`, `User-Agent: BuffyTVS-Launcher/0.0.1`, no other header about the player |
| A wrong SHA-256 in the release | "The download is damaged ...", thrown away, nothing unpacked, exit 1 |
| No `digest` in the answer | the `.sha256` file is fetched and used |
| The connection cut after 30 MB | taken up in the same run with `Range: bytes=30000000-`, checksum right, unpacked |
| A `.part` of 50 MB left by an earlier run | carried on with `Range: bytes=50000000-`, checksum right, unpacked |
| Made to fail at the build | undone in 6 s; every checksum as before (settings, 44 save files, exe, DLL, `.ok`, icon, launcher, kit) |
| The applier ended half-way (files of both versions in place, journal left) | the next launcher start undid it; every checksum as before |
| Made to fail at the very end, after the game's code had been built again for the new exe (10 min 22 s in all, the compile slow that time: 598 s) | undone: every checksum as before, the old DLL back, `translated\` still there |
| **The update, nothing made to fail** | exit 0 in 3 min 28 s: download and check 4 s, files in place, "translate: not needed, the translated code of the last build is used", compile 197 s (4 at a time on 4 processors), link, shaders, icon. Settings and the 44 save files: same checksums. `btvs_game.ok` has the new kit's Id. The game then run hidden: main menu, level 1 loaded, exit code 0; the exe's icon is the generated one. The launcher's next start removed `update\backup` and `update\unpack` |
| Marked `Owner=RecompLauncher` | "Updates for this copy come through RecompLauncher.", exit 11, no request made |

**Not checked:**

- **GitHub itself** (the repository is private): the real answer's fields, the redirect of a real
  download address, GitHub's rate limit message. The fields used are the ones Chaos Bleeds' updater reads
  from the same API.
- **The window**: the update line, the Yes / No question and the bar were only drawn off screen
  (`--capture`); the hand-over between the old launcher's window and the new one's was run in the
  console form only.
- **A truly newer program**: the stand-in release was this build with another kit Id, so "new launcher
  applies itself" ran with the same launcher code on both sides, and afterwards the launcher still calls
  itself 0.0.1.
- A release whose translate program changed (the full five minutes) and one whose exe did not change
  (nothing built) were not run as updates; both are the install's own paths.
- An update while the disk is nearly full, in a protected folder, or with a virus scanner holding files.

## What was checked on 22 Nov 2026, 07:57 build (main at 67b4927): the B at small sizes

`GAME/buffy_tvs.exe` reports commit `67b4927455`, built Nov 22 2026 07:57:27. The icon is the disc's
title image from 40 px up and the save image's B at 16 to 32 px (`install_log.txt`: `icon:
btvs_icon.ico made from the disc's title image (40 px and up) and save image (16 to 32 px)`). No regen
was needed; no game was running from `GAME`; the owner's settings and saves have the same checksums
before and after.

- `check_icon.py GAME/buffy_tvs.exe --ico GAME/btvs_icon.ico`: nine images, the same bytes as the file's.
- Through the launcher's Play path and without it: main menu, `m00_spanishmission_1` loaded, one game
  process and one game window, both window classes with a 32 px and a 16 px icon, exit code 0.
- Sheet from the built file: `port/runs/shots/icon_real_built.png`.

## What was checked on 22 Nov 2026, 07:51 build (main at 72ba548): the game's real icon

`GAME/buffy_tvs.exe` reports commit `72ba548858`, built Nov 22 2026 07:51:43. No regen was needed; no
game was running from `GAME`. The owner's `btvs_settings.ini` and save files have the same checksums
before and after. `deploy.sh` now ends with the launcher's `--make-icon`: `GAME/btvs_icon.ico` made from
`GAME/Default.xbe`'s title image and written into `GAME/buffy_tvs.exe` (two lines in
`GAME/install_log.txt`).

- `check_icon.py GAME/buffy_tvs.exe --ico GAME/btvs_icon.ico`: nine images, the same bytes as the file's.
- Through the launcher's Play path and without it: main menu, `m00_spanishmission_1` loaded, one game
  process and one game window, both window classes with a 32 px and a 16 px icon, exit code 0.

`docs/icon.md` has the rest (the exe before and after, the release-shape exe with its DLL, what was not
seen). Sheet for the owner: `port/runs/shots/icon_real.png`.

## What was checked on 22 Nov 2026, 06:56 build (main at 817b25a): the icon

`GAME/buffy_tvs.exe` reports commit `817b25ab94`, built Nov 22 2026 06:56:54. No regen was needed; no
game was running from `GAME`. The owner's `btvs_settings.ini` and save files have the same checksums
before and after.

- `python port/icon/check_icon.py GAME/buffy_tvs.exe "GAME/Buffy Launcher.exe"`: icon group 1 with nine
  images (16 to 256 px) in each, the same bytes as `port/icon/btvs.ico`.
- In a hidden run, asked of Windows from outside: the classes of both game windows (`BuffySessionWindow`,
  `BuffyRecompGpu`) have a 32 x 32 and a 16 x 16 icon (they had none before: the exe had no resource 1).
- Through the launcher's Play path and without it: main menu, `m00_spanishmission_1` loaded (first frame
  3.4 s after the restart), one game process and one game window, exit code 0.

Not seen: the icon on a real screen, and the launcher's own window (not opened in a test). `docs/icon.md`.

## What was checked on 21 Nov 2026, 23:11 build (main at ff8d8b0)

`GAME/buffy_tvs.exe` reports commit `ff8d8b0dde`, built Nov 21 2026 23:11:31 (Graphics' fix for the slow
level load inside the process). No regen was needed; no game was running from `GAME`. The owner's
`btvs_settings.ini` and save files have the same checksums before and after.

Same check as the 22:47 build's, one round longer: main menu -> Start Game -> level 1 -> the cemetery
(`BTVS_TEST_RELAUNCH=40:m03_cemetery_1`) -> pause -> Quit -> main menu -> Start Game -> level 1: four
restarts. No `BTVS_REBOOT`; hidden, muted, movies skipped, input by script.

- **One process, one window**, by the log (`restarts: inside this process, same window`) and from outside
  (`winwatch.py`): through the launcher's Play path the supervisor and one game process (39920) with one
  game window (0329070C) from 1.3 s to the end; without the launcher the same (47276, 012E064A). Exit
  code 0 both times.
- **Load times** (restart to the first frame; the two runs): level 1 3.6 / 3.6 s, the cemetery 4.3 /
  4.3 s, back to the menu 0.4 / 0.4 s, level 1 again 3.4 / 3.7 s. (22:47 build: 23 and 27.5 s.)
- **Memory of the game process** (run without the launcher; working set from `tasklist` every 3 s,
  private bytes from `winwatch.py`):

  | Run | Working set | Private |
  |---|---|---|
  | main menu | 378 MB | 378 MB |
  | level 1 | 393-413 MB | 404-426 MB |
  | the cemetery | 408-424 MB | 406-416 MB |
  | main menu after Quit | 421-422 MB | 370-372 MB |
  | level 1 again | 417-427 MB, 420 at the end | 385-429 MB, 394 at the end |

  Private memory at the second menu is back under the first menu's; the second level 1 ends lower than
  the first peaked. No leak seen in two rounds. The working set does not come down at the menu (Windows
  leaves pages with a process until it wants them).

Not seen: a level change made by finishing a level, and more than two rounds.

## What was checked on 21 Nov 2026, 22:47 build (main at 9d86f9d)

`GAME/buffy_tvs.exe` reports commit `9d86f9dd6e`, built Nov 21 2026 22:47:58 (all four areas'
`btvs_<area>_reboot()` are in). No regen was needed; no game was running from `GAME`. The owner's
`btvs_settings.ini` and save files have the same checksums before and after.

**A level load now stays in one process and one window, by default.** No `BTVS_REBOOT` set; the log
says `restarts: inside this process, same window`. Hidden, muted, movies skipped, input by script;
the change to a second level asked for with `BTVS_TEST_RELAUNCH=50:m03_cemetery_1` (no script plays a
level to its end). Path: main menu -> Start Game -> level 1 -> the cemetery -> pause -> Quit -> title
screen: three restarts. Watched from outside with `port/tools/winwatch.py`:

- through the launcher's Play path: two `buffy_tvs.exe` processes from start to end (the supervisor and
  one game, 32632), one game window (`BuffyRecompGpu` 01650C30) and the session window, each made once
  at 2.0 s and gone at the end; exit code 0;
- without the launcher: the same (game 39044, window 011C01B4); exit code 0.

Private memory of the game process, every 5 s (the watcher reports private bytes, not the working set):
menu 371-378 MB, level 1 404-459, cemetery 438-448, title screen after Quit 441-449. Threads 69-73,
handles 710-720, no trend. The title screen after Quit holds about 70 MB more than the first menu did;
with one round only that is not told apart from caches that are kept (a leak would need several rounds).

**Loading a level takes much longer this way** (same build, same hidden conditions, restart to the
level's first frame): 22.7 and 23.0 s for level 1, 27.5 s twice for the cemetery, against 5.0 s for
level 1 with `BTVS_REBOOT=process` (a new process). The log has nothing between `CreateDevice` and the
level's first cutscene in those 21 s. Not looked into here; Graphics' note in `docs/AREAS.md` describes
the same size of slowdown from the game thread's clock source being left installed across a restart.

## What was checked on 21 Nov 2026, 22:09 build (main at aded248)

`GAME/buffy_tvs.exe` reports commit `aded248eb7`, built Nov 21 2026 22:09:14. No regen was needed; no
game was running from `GAME`. The owner's `btvs_settings.ini` and save files have the same checksums
before and after; the checks used a copy of the settings and their own save and log folders.

**The window still closes and a new one opens at a level load.** The restart inside the process
(f3ca64b) is in this build but off by default: the log says `restarts: a new process each time -- no
btvs_<area>_reboot() yet for: audio input menu logs (BTVS_REBOOT=inplace to try without)`. Watched from
outside with `port/tools/winwatch.py` (no `BTVS_REBOOT` set; hidden, muted, movies skipped, START
pressed by script), through the launcher's Play path, menu to level 1:

- three `buffy_tvs.exe` processes in the session: the supervisor, the game for the menu (ended at
  11.6 s), a second game for the level (started 11.8 s);
- the game's window (`BuffyRecompGpu`) gone with the first and a new one made 0.8 s later; the
  supervisor's session window stayed.

The same without the launcher: the same three processes and two game windows. Both runs: main menu and
`m00_spanishmission_1` reached, exit code 0. The level was loaded 11.3 s into its process in both
(5.7 and 8.9 s in the 20:47 checks; not looked into).

## What was checked on 21 Nov 2026, 20:47 build (main at 17cdffd)

`GAME/buffy_tvs.exe` reports commit `c5ad4f473c`, built Nov 21 2026 20:47:13 (main with Controls'
17cdffd). No regen was needed. A game was running from `GAME` when the build finished (started 20:18);
it was left alone and the deploy waited until it had ended. The owner's `btvs_settings.ini` and save
files have the same checksums before and after; the checks used a copy of the settings and their own
save and log folders.

- Through the launcher's Play path: main menu and `m00_spanishmission_1` reached, exit code 0.
- The same with no console: main menu at 1.9 s, level loaded at 8.9 s, exit code 0.
- The launcher deployed with it is newer than before (it can build the game's code for a release); with
  this prebuilt exe, which has the game code inside, that part does nothing.

## What was checked on 21 Nov 2026, 19:21 build (main at 9ee65f8)

`GAME/buffy_tvs.exe` reports commit `1912eafbe5`, built Nov 21 2026 19:21:53 (main at 9ee65f8 plus
Extras' prototype tools, which are not part of the exe). No regen was needed. No game was running in
`GAME\` at deploy time. The owner's `btvs_settings.ini` and six save files have the same checksums
before and after: the hidden checks used a copy of the settings and their own save and log folders.

- Through the launcher's Play path: main menu at 2.2 s, `m00_spanishmission_1` loaded 11.7 s into the
  second process, exit code 0. One session window for both runs of the game, from the supervisor's lines.
- The same with no console: level loaded at 11.9 s, exit code 0.
- Controls' move to the new default keys happened in the checks' **copy** of the settings: only `key_` lines and a new `button_pictures=auto`
  line differ from the owner's file. The owner's own file changes the same way at their next start.

## What was checked on 21 Nov 2026, 13:25 build (main at 628385a)

`GAME/buffy_tvs.exe`: **commit `628385aa02`, built Nov 21 2026 13:25:19**. No regen needed; no game was
running at deploy time; the owner's `btvs_settings.ini` and saves have the same checksums before and
after (the checks' saves, logs and settings went to a scratch folder, as for the 13:00 build). Hidden,
muted, CPUs 8-15, self-exit after 150 s, scripted Start button, started by the supervisor:

- **Through the launcher's Play path:** main menu 2.1 s, `m00_spanishmission_1` loaded at 8.8 s of the
  second process, exit code 0.
- **Started with no console:** main menu 1.8 s, level loaded at 9.0 s, exit code 0.
- **One session window across the restart** (the supervisor's lines, the same in both runs):
  `session window 0000000000820538 made by the supervisor, process 17320 (hidden: test run)`;
  `the game window 00000000002900AE is up, owned by the session window 0000000000820538`;
  `the game restarts itself (run 2)`;
  `the game window 0000000003D90678 is up, owned by the session window 0000000000820538`;
  `session window 0000000000820538 closed after 2 run(s) of the game`.
  So: one session window for the whole session, and each run of the game still has a game window of
  its own, owned by it. What that looks like on a screen was not checked (the runs are hidden).

## What was checked on 21 Nov 2026, 13:00 build (main at 2134d5e)

`GAME/buffy_tvs.exe`: **commit `2134d5e31c`, built Nov 21 2026 13:00:34**. No regen needed (same 90
hooks; recompiler unchanged). No game was running at deploy time. The owner has played from `GAME/`
since the last deploy, so this time the hidden checks kept their saves, logs and settings in a scratch
folder (`BTVS_SAVE_DIR`, `BTVS_LOG_DIR`, `BTVS_SETTINGS_INI` = a copy of the owner's file): the owner's
`btvs_settings.ini` and the six files under `XboxData/HardDisk` have the same checksums before and after.
The launcher's Play path still wrote `btvs_console.txt` in `GAME/`, and the game its `Bug_*.Log` and
`xbox_kernel.log` (they do not follow `BTVS_LOG_DIR`); the owner's earlier logs were copied aside first.
Hidden, muted, CPUs 8-15, self-exit after 150 s, scripted Start button:

- **Through the launcher's Play path:** **main menu 2.5 s**, restart, **`m00_spanishmission_1` loaded at
  9.1 s** of the second process, exit code 0.
- **Started with no console:** **main menu 1.6 s**, **level loaded at 9.1 s**, exit code 0.

## What was checked on 21 Nov 2026, 11:00 build (main at 2e73139)

`GAME/buffy_tvs.exe`: **commit `2e73139d93`, built Nov 21 2026 11:00:10** (`btvs_log.txt` line 1). No regen
was needed (same 90 hooks as the library; recompiler unchanged since it was generated). No game was running
from `GAME/` at deploy time; `btvs_settings.ini` is byte-identical before and after, and there were no saves.
Hidden, muted, CPUs 8-15, self-exit after 120 s, scripted Start button, no `BTVS_GAME_DIR`:

- **Through the launcher's Play path** (`--play` from another folder): title 9.3 s, **main menu 10.4 s**,
  Start Game, difficulty, restart, **`m00_spanishmission_1` loaded at 25.7 s** of the second process,
  positions logged in play, exit code 0.
- **Started with no console** (`BTVS_LAUNCHER_NO_CONSOLE=1`): the game made its own `btvs_console.txt`
  (191 KB), title 4.6 s, **main menu 5.7 s**, **level loaded at 32.1 s** of the second process, exit code 0.

The runs' saves and logs were removed from `GAME/` afterwards. New in this build: the game leaves
`btvs_frames.rec` and its own `Bug_<level>.Log` beside the exe.

## What was checked on 21 Nov 2026, 03:25 build (main at 6840c83 plus this change; direct start)

Same rules: hidden, muted, CPUs 8-15, self-exit, no `BTVS_GAME_DIR`, from `GAME/` in the main checkout.

- **No regen was needed**: `port/src/manual_functions.json` (90 entries) is the list the main checkout's
  library was generated from (`recomp/gen/manual_functions.applied.json`), and the library (20 Nov 23:09)
  is newer than the last change to the recompiler (23:00).
- **Started with no console and both workarounds off** (`BTVS_LAUNCHER_NO_CONSOLE=1
  BTVS_NO_CONSOLE_FILE=1`, 25 s): title at 4.7 s, exit code 0, and `btvs_console.txt` stayed empty (so there really were no handles). The old exit is gone.
- **Started with no console, as a double-click does** (`BTVS_LAUNCHER_NO_CONSOLE=1`, scripted Start button,
  90 s): the game made its own `btvs_console.txt` (182 KB, the runtime's lines in it), title 4.2 s, **main
  menu 5.3 s**, Start Game, difficulty, restart, **first level `m00_spanishmission_1` loaded at 34.1 s** of
  the second process, positions logged in play, exit code 0.
- **The final deployed build** (`btvs_log.txt` line 1: commit `f7488c3345`, built Nov 21 2026 03:28:59)
  through the normal Play path (`--play`, scripted Start button, 90 s): title 4.6 s, main menu 5.7 s, Start
  Game, difficulty, restart, first level loaded 45 s into the second process, exit code 0. The three saved
  games the test runs made were removed from `GAME\XboxData\HardDisk` afterwards.

Not checked: a real double-click in Explorer (it would show the window); the `[crash]` call-stack lines
of `btvs_console.c` (nothing has triggered them).

## What was checked on 21 Nov 2026 (the game boots: Play made real)

All with the window hidden, the sound muted and the test CPUs (`BTVS_NO_WINDOW=1 BTVS_MUTE=1
BTVS_AFFINITY=FF00 BTVS_EXIT_AFTER=<s>`, `BTVS_SKIP_MOVIES=1`), one test-game slot at a time, and
**no `BTVS_GAME_DIR`**: the game used only the folder its exe was in.

- **`deploy.sh` → `GAME/`** in the main checkout: launcher, `buffy_tvs.exe`, `.pdb`, `SDL3.dll`, Read Me,
  default `btvs_settings.ini`, 150 disc files hard-linked and 2 copied. The first try failed to copy
  `Sound\dsstdfx.bin` because another session's test game had it open unshared; the script now says so
  and exits 3, and a rerun after that game ended finished it.
- **The deployed exe started from `GAME/`** (first start, 90 s): it read `GAME\btvs_settings.ini`, logged
  `game folder: ...\GAME` and `save folder: ...\GAME\XboxData`, installed its cache to
  `GAME\XboxData\Cache` and reached the title screen in 8.5 s. Exit code 0.
- **A second start from `GAME/`** with a scripted Start button: title at 9 s, **main menu at 10 s**, then
  Start Game → difficulty → the game restarted itself for the first level and ran to the time limit.
  Exit code 0.
- **The launcher's Play path** (`"GAME\Buffy Launcher.exe" --play`, run from another working directory, no
  `launcher.ini`): it found the game folder as its own, started `GAME\buffy_tvs.exe` with `GAME` as the
  working directory (the game's log names that exe, settings file, game folder and save folder), waited
  and returned the game's exit code. The first two tries **ended after one second with `0xC0000409`**
  (see "Play"); with `btvs_console.txt` as the game's stdout/stderr it ran to the title screen (frame dump
  looked at: the title with "Press START") and exited 0.
- **The whole player path in a scratch folder**: `"GAME\Buffy Launcher.exe" --install <the real xiso>
  D:\_btvs_install_test\Buffy` → **exit code 0** in 44 s; all 152 disc files there at the right sizes
  (contents were compared by SHA-256 on 20 Nov), plus `buffy_tvs.exe`, `.pdb`, `SDL3.dll`, launcher, Read
  Me and the default `btvs_settings.ini`. Then `--play` from that folder: first-start cache install,
  title at 6.6 s, main menu at 7.8 s, Start Game, difficulty, restart into the first level, exit code 0.
- **Installing over an existing install**: with a hand-changed `btvs_settings.ini` and a marker file in
  `XboxData\HardDisk\UDATA`, a second `--install` into the same folder exited 0 and left both exactly as
  they were. With the settings file deleted, a third install wrote the default one again.
- **`package.sh`**: `dist/Buffy-the-Vampire-Slayer-PC-v0.0.1.zip`, 47 MB, 8 files (launcher, game exe,
  pdb, `SDL3.dll`, Read Me, three VC++ runtime DLLs); its check passed: no disc file name, type or content.

Not checked on 21 Nov, in addition to the list at the end:

- **Anything on a real screen or through real speakers.** The hidden runs log `display: 640x480,
  windowed`: with `BTVS_NO_WINDOW` the borderless-at-desktop-size default is not exercised at all. That
  the first visible start comes up borderless at the desktop's resolution with sound is what the settings
  say, not something seen.
- **The Play button itself** (the click, the "game is running" state, the message after a failed run):
  `--play` runs the same `start_game()` but not the window code around it.
- **A double-click on `buffy_tvs.exe`**: failed in this build; fixed and checked in the 03:25 build (above).
- The scratch folder `D:\_btvs_install_test` could not be deleted by the session (the tool refused the
  removal) and was left for the owner to delete.

## What was checked on 20 Nov 2026 (first round)

Checked, with the real image (`Iso/Buffy the Vampire Slayer.xiso.iso`, a bare xiso, 2,008,481,792
bytes), all without showing a window:

- `--install <image> D:\_btvs_install_test\Buffy`: all **152 files** installed; compared with
  `game_files/` (unpacked earlier by another tool) by path, size and **SHA-256: identical**,
  2,007,716,654 bytes. The launcher copied in. The image's size and
  modification time were unchanged afterwards. Exit code 2, as designed, because no
  `buffy_tvs.exe` existed beside the launcher yet. It took 6 min 38 s on a disk that other builds
  were using at the time. The scratch folder was deleted afterwards.
- `--identify` on the image and on `game_files/`: the supported release, with the values above.
- Refusals, each with exit code 1, a clear message and nothing created on disk: an image that is
  not there; a file that is not an Xbox image; the Chaos Bleeds disc image (named as the sequel).
- `--capture` of all four states (install, busy, wrong release, play): layout and text read
  correctly at 96 dpi; the header icon is decoded from `Default.xbe`'s `$$XTIMAGE`.
- The launcher builds with no warnings.
- `btvs_xbe_check` in the game exe (hidden, muted test runs): with `game_files/` the game goes on
  past the check; with a copy of `Default.xbe` that has one bit changed it prints "the right
  release ... changed or damaged" with both hashes and exits with code 1.
- `deploy.sh`: made `GAME/` in the main checkout with the main checkout's `buffy_tvs.exe`/`.pdb`,
  the launcher, the Read Me and all 152 disc files as hard links (link count 2); a
  second run linked 0. A test run's `UDATA\` in `game_files/` was correctly left out.
- `package.sh`: made `dist/Buffy-the-Vampire-Slayer-PC-v0.0.1.zip` (45 MB: launcher, game exe,
  pdb, Read Me, three runtime DLLs); its check passed ("7 files, no game data"). The check's
  failing side (a disc file slipped into the folder) was not exercised. **That zip is not a
  release**: the game in it does not boot yet.

Not checked:

- **The window with a real mouse and keyboard** (Browse dialogs, hover, Tab/Enter, Cancel during
  a copy, closing during a copy, a DPI change). Test runs must not take focus, so only the
  drawing and the install code under it were exercised.
- The "game closed with an error" message in the window. (Play starting the game, exit code 0 of
  `--install` and installing over an existing install were checked on 21 Nov, above.)
- Installing from an unpacked release zip (the three VC++ runtime DLLs copied along): the 21 Nov
  install ran from `GAME/`, which has no runtime DLLs beside the launcher.
- **A full disc image** (game partition at an offset, as redump images have): the offsets are the
  Chaos Bleeds launcher's, where they are proven; this game's only image here is a bare xiso.
- **Another release** of this game: the message was drawn from a made-up certificate
  (`--capture error`), not from a real North American disc.
- The `btvs_xbe_check` dialog itself (test runs suppress it; only the stderr text was seen).
- The not-enough-space and disk-full paths.
