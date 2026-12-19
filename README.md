<a href="https://opentricky.com"><img width="1280" height="320" alt="OpenTricky" src="https://github.com/user-attachments/assets/eb23ea38-f97d-43a1-b22c-e58a80f90aa7" /></a>

<h1 align="center">OpenTricky</h1>

<p align="center">
  <b>The PC port SSX Tricky never got.</b><br>
  Built from the original game, with its features restored, and everything a modern PC release would have: current controllers, new visual options, ultrawide, high frame rates and a real launcher.
</p>

<p align="center">
  <a href="https://opentricky.com"><img alt="Website: opentricky.com" src="https://img.shields.io/badge/website-opentricky.com-0b5cd5"></a>
  <a href="https://github.com/GiZcesi/OpenTricky/releases/latest"><img alt="Release" src="https://img.shields.io/github/v/release/GiZcesi/OpenTricky?label=release&color=green"></a>
  <a href="https://discord.gg/r38sThsqnj"><img alt="Discord" src="https://img.shields.io/badge/Discord-join%20the%20server-5865F2?logo=discord&logoColor=white"></a>
  <a href="https://ko-fi.com/giz_music/"><img alt="Ko-fi" src="https://img.shields.io/badge/Ko--fi-buy%20me%20a%20coffee-FF5E5B?logo=ko-fi&logoColor=white"></a>
</p>

<p align="center">
  <img width="49%" alt="Screenshot: a Showoff at sunset" src="https://github.com/user-attachments/assets/730af3cb-192e-4383-9518-7ed4474719bb" />
  <img width="49%" alt="Screenshot: Tokyo Megaplex" src="https://github.com/user-attachments/assets/c170d174-e8dd-491a-9ad1-54dc1adf8032" />
</p>

> [!IMPORTANT]
> **You need your own game.** No disc image, music or video from the game is distributed: you need a disc image (`.iso` or `.xiso`) of ***SSX Tricky* for the original Xbox, USA release**.

## What is this?

OpenTricky runs *SSX Tricky* (2001) natively on Windows. It is not an emulator: the game's own Xbox code is translated to C with
[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) and compiled into an ordinary Windows program, and the Xbox's graphics, sound and input chips
are reimplemented on Direct3D 11, XAudio2 and XInput. OpenTricky continues [**SSX Tricky PC**](https://github.com/MatiasRiveraC/SSX-Tricky-PC) by MatiasRiveraC.

- **Feature complete**: built from the original game, with all its features restored (fog, lens flares, colours, 5.1 sound).
- **A modern PC release**: Xbox, PlayStation and other controllers, the original PS2 controls, Xbox, PlayStation and PS2 button styles, full remapping, any resolution, ultrawide and high frame rates, all set up in one launcher.
- **New options on top**: smoother edges, soft shadows, longer draw distance, HD HUD. The *Original Xbox* preset turns them all off at once.

## Latest: 0.1.9

- **Fixes**: the other riders' Uber tricks are the right ones, a Showoff's snowflakes no longer vanish without anyone having them, legs no longer vanish behind the start gate's glass and any controller the launcher reads works in the game.
- **New**: the host has a *START* button, you can watch the runs of the leaderboards and the Workshop has normal maps and gloss for your designs.
- **Needed to play online**: 0.1.8 can no longer join. The offline game's races play out exactly as in 0.1.8; the start gate's glass and the controllers are fixed there too.
- **New in 0.1.7**: online play in public beta (see [Online (public beta)](#online-public-beta)), and the Workshop, where you choose each rider's outfit, board and colours, or wear your own designs.

## Install and play

**You need** Windows 10 or 11 (64-bit), or Linux / Steam Deck with Proton, a Direct3D 11 graphics card, and a disc image of your own ***SSX Tricky* Xbox disc, USA release**
(the PS2, GameCube, PAL and Japanese versions won't work).

1. Download `OpenTricky-<version>-win64.zip` from [**Releases**](https://github.com/GiZcesi/OpenTricky/releases/latest) and extract it into a new, empty folder.
2. Start **`OpenTricky.exe`**, the launcher, and choose your disc image.
3. Pick a preset or your own settings, then press **PLAY**.

**Updating:** the launcher installs new versions for you, only if you say so, and keeps your saves, settings and disc image. Coming from 0.1.1, or no update showing up: see the [install guide](https://opentricky.com/install#upgrade).

> [!NOTE]
> Windows SmartScreen may warn you because the program isn't code-signed. If you trust the download, choose **More info → Run anyway**.

## Online (public beta)

Online play is in **public beta**: the launcher's *Online* switch carries a *Beta* label, so expect rough edges.

- **You need** Windows 10 or 11, your own disc image, an internet connection and the latest version of OpenTricky: only the latest version is accepted, and a room opened by another version can't be joined. A Discord account signs you in, or a friend's room code lets you join as a guest, with no account.
- **To get in**, switch the launcher from *Offline* to *Online*, then choose *Continue with Discord* (your browser opens, then you come back to the launcher) or enter a room code and a name. You stay signed in for 7 days. OpenTricky asks Discord only for your basic identity, never your e-mail, servers or friends.
- **What is there**: a hub of public rooms with their ping, private rooms by code, up to 6 riders, World Circuit with elimination (or for fun), single races and Showoff, a track vote, watching without racing, results, podium and REMATCH vote in the launcher (then the room comes back by itself), a host who starts the event and can remove a player, the Workshop (outfit, board and colours for each rider, and your own designs), Time Challenge and Showoff leaderboards for each track, friends and rivalries, and your Discord status with *Ask to Join*.
- **The beta's leaderboards will be reset when online leaves beta.**
- **Privacy**: what is kept about you, and how to have it deleted, is on [opentricky.com/privacy](https://opentricky.com/privacy). What the launcher sends, online and offline: [opentricky.com/faq](https://opentricky.com/faq).
- **Reporting a problem**: *Report a problem* in the launcher shows you the whole report before anything is sent.

## Controls and settings

The game uses the **original PS2 layout**. Everything can be remapped in the launcher's **Controls** tab.

| PS2 button | Controller | Keyboard |
|---|---|---|
| Cross / Circle / Square / Triangle | A / B / X / Y | `Space` / `Esc` / `C` / `V` |
| L1 / R1 | LB / RB | `F` / `R` |
| L2 / R2 | LT / RT | `Q` / `E` |
| Start / Select | Start / Back | `Enter` / `Tab` |
| L3 (press the left stick) | Left stick press | `X` |
| Left stick and D-pad | Left stick and D-pad | Arrow keys |

In the game window: `Alt+Enter` or `F11` for window / fullscreen, `F12` for a screenshot, `Alt+F4` to quit.

Three presets set the main ones at once: **Recommended** (the default), *Original Xbox* (60 FPS, every *Graphics* option at its original value) and *Steam Deck* (1280×800, 60 FPS).
Every setting is explained in the [**Settings guide**](https://opentricky.com/settings).

## Known issues

| Problem | What to do |
|---|---|
| **Online has not been tested on Linux, the Steam Deck or AMD graphics cards.** | The offline game runs there as before. Reports are welcome. |
| **Online, other riders are shown where they are predicted to be**: after a sudden change (a jump, a fall, a hard hit), a rider can look a little off its real path for a moment. | Nothing to do. |
| **Online, the place shown can stay put for a few seconds** where the game's own progress measure doesn't advance (a stretch of Garibaldi), as in the original game. | Nothing to do. |
| **Online, another rider can look slightly turned for a moment** while it gets up from a fall and, at one place of Tokyo Megaplex, look as if it began to fall. | Nothing to do. |
| **Without VSync, above 60 FPS, motion is less even** than with *VSync* on, even at a higher frame rate (most of all with *Frame rate limit* at *Unlimited*). | Keep *VSync* on (the default): it adds very little input delay. |
| **Above 60 FPS, the controls respond one game step later** (about 17 ms). | Set *Frame rate limit* to *60 (Xbox)* for the original game's exact timing. |

The full list, with the details: [opentricky.com/known-issues](https://opentricky.com/known-issues).

## Help

- **Questions** about disc images, saves, updates, frame rates, controllers or the Steam Deck: the [**FAQ**](https://opentricky.com/faq).
- **A bug?** Open an [issue](https://github.com/GiZcesi/OpenTricky/issues/new/choose) or post in #bug-reports on the [Discord](https://discord.gg/r38sThsqnj), with the zip from *Settings → Advanced → Bug report → Prepare…* (also offered after a crash). Nothing is ever sent by itself.

## Building from source

What is in this repository is the offline game and its launcher. The online part (in the game, in the launcher, and the service behind it) is not, so a build from source plays offline only.

<details>
<summary>The game code is translated <b>on your own PC, from your own disc image</b>. It is never in this repository.</summary>

1. Install [MSYS2](https://www.msys2.org/), then run this in its **UCRT64** shell:
   ```bash
   pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake make \
     mingw-w64-ucrt-x86_64-python mingw-w64-ucrt-x86_64-python-capstone \
     mingw-w64-ucrt-x86_64-python-numpy mingw-w64-ucrt-x86_64-python-pillow
   ```
2. Build from a Windows command prompt:
   ```bat
   build.bat "C:\path\to\SSX Tricky (USA).iso"
   ```
   Or from the UCRT64 shell: `./build.sh "/c/path/to/SSX Tricky (USA).iso"`.
3. When the build is done, start `dist/OpenTricky/OpenTricky.exe` (the launcher) and choose the same disc image.

The script reads `default.xbe` from your disc image, translates it to C, applies the port's fix-up passes, then compiles the game and the launcher into `dist/OpenTricky/`.
No other tool is needed. [docs/building.md](docs/building.md) has the details.

</details>

> [!CAUTION]
> Please don't share your build: point people to the releases here instead.

## Credits

| Who | What |
|---|---|
| [**MatiasRiveraC**](https://github.com/MatiasRiveraC) | Creator of [SSX Tricky PC](https://github.com/MatiasRiveraC/SSX-Tricky-PC), the port OpenTricky continues: the recompilation, runtime, renderer, launcher and the reverse-engineering work. |
| [**sp00nznet**](https://github.com/sp00nznet) | [xboxrecomp](https://github.com/sp00nznet/xboxrecomp), the static recompiler and Xbox runtime everything is built on (MIT). |
| [**xemu**](https://xemu.app) | The GPU and audio emulation that parts of the renderer and the audio are adapted from (LGPL-2.1-or-later), and the accuracy reference. |
| **Jorge Jimenez et al.** | [SMAA](https://www.iryoku.com/smaa/) (MIT). |
| [**Archy (GlitcherOG)**](https://github.com/GlitcherOG) and the [SSX-Library](https://github.com/GlitcherOG/SSX-Library) contributors (Erickson400, swax, 8bitgentleman) | SSX research and file formats, a reference for understanding the game's code and data. |
| **Bl4ckH4nd** | HUD art (the *HD HUD* setting) and HD textures (not included). |
| [RmlUi](https://github.com/mikke89/RmlUi), [SDL](https://www.libsdl.org/), [FreeType](https://freetype.org/) | The launcher's interface, window and input, and text (MIT, zlib, FreeType License). |
| [Capstone](https://www.capstone-engine.org/), [Ghidra](https://ghidra-sre.org/) | Disassembly and reverse engineering. |
| **GiZcesi** | OpenTricky: direction, testing and playing. |

See [CONTRIBUTORS.md](CONTRIBUTORS.md).

## Legal

- OpenTricky is an unofficial fan project, not affiliated with or endorsed by Electronic Arts, EA Canada or Microsoft. *SSX* and *SSX Tricky* are trademarks of Electronic Arts, and Xbox is a trademark of Microsoft. **No disc image, music or video from the game is distributed.**
- OpenTricky's code is under the **GNU General Public License v3.0 only** (`GPL-3.0-only`, see [LICENSE](LICENSE)), unless a file says otherwise: `xboxrecomp/` keeps its MIT licence, files adapted from xemu stay under LGPL-2.1-or-later, and SMAA is MIT.
  The other licences (RmlUi, SDL 3, FreeType, and the fonts Inter and Exo 2) are in `port/third_party/`, `port/launcher/app/ui/fonts/` and the release's `THIRD-PARTY-LICENSES.txt`; the Bullet font (House Industries) has its own licence (`port/launcher/app/licenses-head.txt`).
  Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.
- Contributions are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) first.
