# Achievements in RecompLauncher

Since v0.0.4 (24 Dec 2026).

Started from [RecompLauncher](https://recomplauncher.com/game/buffy-tvs-xbox-pc), the game tells it what the player
has done, and RecompLauncher shows the achievements and keeps them. Started any other way, the library does
nothing and nothing is sent anywhere. The code is `port/src/btvs_achievements.c`; the library is Recomp
Achievements, copied as it comes into `port/third_party/rl_achievements` (its own licence).

## What the game reports

| Event | When | From |
|---|---|---|
| `mission_00` to `mission_11` | a map of that mission was finished and the next map belongs elsewhere | the game's `Map_Completed` and `Map_Loaded`, which the trail already hooks |
| `game_done` | the ending (`m12_bronze-ending`) begins after a map of mission 12 | the same |
| `secret_found` | a secret is counted | a hook on `ISecretCounter::Trigger` |
| `secrets_map` | every secret of the map being played | `ISecretCounter::GetCount` |
| `map_no_death` | a mission map played from its start to its end without dying | `DieAsPlayer` |

Also sent: where the player is ("Cemetery"), that a saved game or checkpoint was loaded, and that a cheat is on
(the game's cheat flags or god mode) or a test switch is set. Unlocks are then kept as casual, not ranked.

## The list

`docs/achievements.json`, 16 achievements, 225 points: one for each of the twelve missions, one for finishing the
game, and three for secrets and for a level without dying. The list that counts is the one on recomplauncher.com:
RecompLauncher's team looks at every list. It was entered in the developer hub on 24 Dec 2026 and is live for testers.

The mission names in it come from the map files' names (`m05_sunken_1` is "Sunken Church"), not from the game's
own text, and need a look by someone who has played the game.

## Checked, and not

Hidden runs on 24 Dec with the library's test mode (`RL_ACH_TEST=1`, which writes every message to a file):

- Starting in `m00_spanishmission_3`, the game finished the map and loaded `m01_highschool_1` by itself:
  `mission_00` was sent, and the place changed to "Sunnydale High". With the list loaded, the library answered
  `Unlocked #1 "Slayer Before Slayers" from event "mission_00"`.
- In `m03_cemetery_1` the game's own secret counter answered "0 of 3", and the game ran on.

Not checked: a secret really found (whether the hook on `Trigger` is reached), `map_no_death`, `game_done`, the
cheat flags, and everything inside RecompLauncher itself. The order of the missions is taken from the map names
and from one player's log, which shows `m00` 1, 2, 3 and then `m01`.

```bash
bash port/tools/run.sh ach 70 BTVS_SKIP_MOVIES=2 BTVS_MAP=m00_spanishmission_3 RL_ACH_TEST=1 "RL_ACH_TEST_LOG=<file>"
```

`BTVS_TEST_ACH_SECRET=<seconds>` pretends a secret that long into a level, through the port's own code.

## The rest of the RecompLauncher page

`recomplauncher.json` now also has: the repository's name, a check that the disc image is an Xbox one
(`default.xbe` in it), the game's settings for RecompLauncher's own page (window, resolution, picture, VSync,
frame limit, overlay, invert look, rumble; they are written into `btvs_settings.ini`), what the PC needs, and the
game folder. Started from RecompLauncher's Big Picture mode, a windowed game opens borderless.

None of it has been tried in RecompLauncher. No checksum of the disc is given: the developer's image is a trimmed
one, so its checksum would not match a full copy.
