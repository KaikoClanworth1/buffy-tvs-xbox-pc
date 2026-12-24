<p align="center">
  <img src="docs/media/logo.png" alt="Buffy the Vampire Slayer" width="420">
</p>

<h1 align="center">Buffy the Vampire Slayer — PC Port</h1>

<p align="center">
  The 2002 Xbox game, running natively on Windows. Not an emulator.<br>
  <b>By KaikoClanworth</b>
</p>

<p align="center">
  <img src="docs/media/fight.jpg" alt="Buffy fighting three skeletons in Sunnydale cemetery, beside a blue fire" width="100%">
</p>

> [!IMPORTANT]
> **There is no game in this repository.** You need your **own copy** of *Buffy the Vampire Slayer* for the original Xbox, the **European (PAL)** release, as a disc image (`.iso`). The launcher builds the PC version from it.

> [!TIP]
> **[Download the latest version](../../releases/latest)**. This is an early version: expect faults, and please report them.

---

## Pictures

<table>
  <tr>
    <td width="50%"><img src="docs/media/school.jpg" alt="Buffy and three others training in the Sunnydale High gym"><br><sub><b>Sunnydale High</b>, a cut-scene in widescreen</sub></td>
    <td width="50%"><img src="docs/media/level.jpg" alt="Buffy in the caves of the first level"><br><sub><b>The first level</b>, in widescreen</sub></td>
  </tr>
  <tr>
    <td><img src="docs/media/main-menu.jpg" alt="The main menu with Exit"><br><sub><b>The main menu</b>, with a new EXIT</sub></td>
    <td><img src="docs/media/graphics-options.jpg" alt="The Graphics page in Options"><br><sub><b>Options → Graphics</b>, new in the game's own menu</sub></td>
  </tr>
  <tr>
    <td><img src="docs/media/controls-keyboard.jpg" alt="The Controls page showing a keyboard and a mouse"><br><sub><b>Options → Controls</b>, with the keys you use</sub></td>
    <td><img src="docs/media/report.jpg" alt="The Report a Problem page with Send Report and Save Only"><br><sub><b>Options → Report a Problem</b>: send it, or only save it</sub></td>
  </tr>
</table>

All pictures are of this port running, taken by the game and the launcher themselves in test runs. Some use a raised brightness setting.

---

## Install in 3 steps

1. **[Download](../../releases/latest) and unzip.** Put the folder anywhere you like.
2. **Open `Buffy Launcher.exe`.** Choose your own disc image and where to install the game.
3. **Press INSTALL, then PLAY.**

<table>
  <tr>
    <td width="50%"><img src="docs/media/launcher-install.png" alt="The launcher: your disc image, where to install, INSTALL"></td>
    <td width="50%"><img src="docs/media/launcher-play.png" alt="The launcher after installing: PLAY, report or suggest, game folder, install again, check for updates"></td>
  </tr>
</table>

The launcher copies the game's files from your disc image and builds the game on your PC, once: about 8 to 10 minutes on the developer's PC. Everything it needs is in the download. Your disc image is only read, never changed. To uninstall, delete the game's folder: nothing is written anywhere else.

**You need**

- Your own *Buffy the Vampire Slayer* (2002) **Xbox** disc image, **European (PAL)** release. The launcher tells you if it is another release or another game.
- Windows 10 or 11, 64-bit.
- A graphics card with Direct3D 11.
- 2.4 GB of free space, and about 1 GB more while the game is being built.

---

## What works today

- ✅ **The game starts and plays**: logos, intro movie, menus and levels. No level has been played through to its end yet.
- ✅ **Sharp picture**: any resolution up to 4K, drawn through Direct3D 11. Windowed, borderless or fullscreen.
- ✅ **Widescreen** in the levels. Menus, the on-screen display and movies keep their 4:3 shape.
- ✅ **60 fps and above**, with a limit you choose (30 to 240, or none).
- ✅ **Sound**: music, effects, speech and movies, each with its own volume.
- ✅ **Controllers, keyboard and mouse**: Xbox, PlayStation and Switch pads.
- ✅ **Every button can be changed**, and the button pictures in the game follow the device you use.
- ✅ **PC options in the game's own menu**: *Options → Graphics*, *PC Audio*, *PC Controls*, *Memory* and *Report a Problem*, and *Exit* on the main menu.
- ✅ **A launcher** that installs, builds and updates the game, and keeps your saves and settings.
- 🔧 **In [RecompLauncher](https://recomplauncher.com/game/buffy-tvs-xbox-pc)**: one-click setup, save backups, settings on the game's page and **achievements**. New in version 0.0.4 and not yet tried inside RecompLauncher.

**Updates.** When a newer version is out, the launcher says so and shows **Update...**. Nothing is downloaded until you press it and agree. Your saves and settings stay.

**Known faults.** Levels look dark until you raise the brightness (*Options → Display*), and some objects jump about. Only the European disc works.

**Not tested yet.** Most of this was checked in automated test runs with a hidden window and the sound off. The first levels have also been played on a real screen. Still to be tried by the developer: a whole level, real controllers while playing, Windows 10, and a second PC. The full list is in the [state of the port](docs/STATUS.md).

---

## Controls

An Xbox controller works as on the console; on other pads the buttons are in the same places. Every key and button can be changed in **Options → PC Controls**.

| Xbox pad | What it does | Keyboard / mouse |
|---|---|---|
| **A** | Kick | Right mouse button, Enter |
| **B** | Jump | Space, Backspace |
| **X** | Punch | Left mouse button, Q |
| **Y** | Use | E |
| **Black** / **White** (the bumpers) | Ammo swap / inventory | R / Tab |
| **Left trigger** | Look and aim | Left Ctrl, F |
| **Right trigger** | Target | Left Shift, middle mouse button |
| **Start** | Pause, skip a cut-scene | Escape |
| **D-pad** | Choose a weapon | Arrow keys |
| **Left stick** / **Right stick** | Move / camera | W A S D / the mouse, I J K L |

The port adds these keys:

| Key | What it does |
|---|---|
| **F11**, or **Alt+Enter** | Fullscreen on / off |
| **F12**, or a click of the left stick | Make a problem report |

Picture, sound and control settings are in the game's **Options**.

---

## Something wrong?

1. In the game, choose **Options → Report a Problem** (it is in the pause menu too) and press **Send Report**. If the game won't start, open the launcher and press **Report / suggest**.
2. Look under **Report / suggest** later: answers and questions appear there.

**Suggestions** work the same way. Nothing is sent before you press Send. Your saved games are never sent, and your Windows user name and PC name are taken out ([what is sent](docs/reports-online.md)). Please write in English.

Would you rather do it by hand? **Save Only**, or **F12** while playing, keeps the report on your PC. Open an [issue](../../issues/new/choose) and attach the files the form asks for. Please don't attach the report's `.zip` or its `save` folder: they hold your saved games.

---

## Credits

- **KaikoClanworth**: project lead, direction and testing.
- **[Claude Code](https://claude.com/claude-code)** (Anthropic's AI coding assistant) wrote most of the port's code, tools and docs.
- **[xboxrecomp](https://github.com/sp00nznet/xboxrecomp)** by sp00nz: the recompiler and Xbox runtime the port is built on. Parts of its sound and graphics code derive from **[xemu](https://github.com/xemu-project/xemu)**.
- **[Recomp Achievements](https://github.com/elripalda/RecompAchievements)** by Ripalda, for achievements in RecompLauncher.
- **[SDL](https://github.com/libsdl-org/SDL)** for controllers, and **[LLVM](https://llvm.org)** (clang and lld), which builds the game on your PC.
- **The Collective**, **Electronic Arts** and **Fox Interactive** made and published the original game.

## Legal

This is an unofficial fan project, not affiliated with or endorsed by The Collective, Electronic Arts, Fox Interactive or Microsoft. *Buffy the Vampire Slayer*, its logo and all related names, characters and trademarks belong to their owners.

No disc image, game data or game code is in this repository or in the [releases](../../releases), original or translated. The logo and pictures above identify the game and show the port running; what they show belongs to the game's owners and is not licensed here.

The port's own work is under the [MIT licence](LICENSE). The recompiler toolkit in `xboxrecomp/` keeps its own MIT licence, with the parts named in its `NOTICE` under LGPL-2.1-or-later. Recomp Achievements keeps [its own licence](port/third_party/rl_achievements/LICENSE).

**For developers:** [building from source](docs/BUILDING.md), and notes on [graphics](docs/graphics.md), [audio](docs/audio.md), [controls](docs/controls.md), [menus](docs/menu.md), [reports and logs](docs/logs.md) and [install](docs/install.md).
