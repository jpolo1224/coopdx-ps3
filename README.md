<p align="center">
  <img src="art/readme-banner.png" alt="SM64 CO-OP DX" width="640">
</p>

<h1 align="center">sm64coopdx for PlayStation 3</h1>

<p align="center">
  Super Mario 64 online, on your PS3
</p>

<p align="center">
  <a href="https://discord.gg/RJD3N5F3x9"><b>Join our Discord</b></a> for help, news and feedback
</p>

This is [sm64coopdx](https://github.com/coop-deluxe/sm64coopdx) v1.5.1, the online multiplayer version of the Super Mario 64 PC port, running natively on the PlayStation 3. Join a public lobby or host your own, bring your mods, and play with friends whatever they play on.

## Features

- **Public lobbies.** Browse, join and host through CoopNet, together with PC players.
- **Private games with friends.** Set a password on your lobby, or skip the lobby list and use a direct connection.
- **Great on your own, too.** Play the whole game solo, with your save, and with any mods you like: new characters, moves and levels.
- **Mods.** Lua mods run just like they do on PC: game modes, characters, custom levels, sounds and music. Mods a host has turned on are downloaded when you join.
- **DynOS packs.** Character models and texture packs, including big ones. The game can convert a pack to the PS3's own texture format right on the console, so it loads faster and uses less memory.
- **Add files from USB.** Plug in a drive and pick what you want from the menu. No file manager or FTP needed.
- **Built for the hardware.** A renderer written for the PS3's RSX graphics chip, with the SPUs helping out. Up to 60 FPS, with a 30 FPS option.
- **Made for a controller.** Text chat with the on-screen keyboard, and every setting within reach of the pad.
- **11 languages,** the new PS3 menus included.

## What you need

- A PlayStation 3 that can run homebrew, or [ARMSX3](https://github.com/ARMSX2/ARMSX3) on Android.
- Your own copy of Super Mario 64, unmodified US version, as a `.z64` file. **The game is not included, and we can't help you find it.**

## Installation

1. Install `coopdx.pkg` like any other package.
2. Copy your `.z64` file to a USB drive, either directly on it or in a folder named `coopdx`. The file name doesn't matter.
3. Plug the drive in and start the game. It finds the file and keeps a copy on the console, so you only need the drive once.

You can also copy the file yourself to `dev_hdd0/game/COOPDX001/USRDIR/user/`.

## Adding mods and packs

1. On a USB drive, make a folder named `coopdx`.
2. Put your mods, DynOS packs and palettes in it, as zip files or folders. You can find plenty at [mods.sm64coopdx.com](https://mods.sm64coopdx.com).
3. In the game, choose **Add Mods** in the host menu's mod list, or **Add Packs** in the DynOS menu. Pick what you want and press **Add**.
4. Turn them on in the list.

To make room again, choose **Delete Mods** in the mods menu: pick mods of your own, or delete everything that was downloaded from lobbies.

When you turn on a pack with its own textures, the game offers to prepare it for PS3. This is only needed once per pack. You can keep the original pictures, or delete them to save space.

## Controls

| Button | Action |
| --- | --- |
| Left stick | Move |
| Right stick | Camera |
| Cross | Jump (A) |
| Circle | Punch, grab, dive (B) |
| L2 | Crouch, ground pound (Z) |
| R1 / R2 | Camera mode (R) |
| L1 | L button, used by some mods |
| Start | Pause |
| Select | Player list |
| R3 | Chat |

You can change all of these in the options.

## Good to know

- Your save, settings, mods and packs are in `dev_hdd0/game/COOPDX001/USRDIR/user/`. Copy that folder to back everything up.
- Very detailed packs are a lot of work for a console from 2006. If the picture gets less smooth, set the frame limit to 30 in the display options.
- If something goes wrong, please open an issue and say what you were doing, which mods and packs were on, and what you were playing on.

## Building

Every push is built by GitHub Actions, and the finished package is attached to the run. The [workflow](.github/workflows/game.yml) is also the best guide to building it yourself. It gets the original sources, applies this port's changes and compiles everything with [PSL1GHT](https://github.com/ps3dev/PSL1GHT). No game file is needed to build, and none is ever part of the package.

| Folder | What's in it |
| --- | --- |
| `game/ps3` | The renderer, sound, controller, menus and texture converter |
| `spu` | The programs that run on the SPUs |
| `ps3` | What the PS3 lacks for CoopNet and the network code |
| `tools` | The scripts that prepare and patch the original sources |
| `test`, `gfxtest`, `textest` | Tests that compare the results with a PC |

## Credits

This port exists because of the people whose work it's built on:

- **[sm64coopdx](https://github.com/coop-deluxe/sm64coopdx)** by the Coop Deluxe Team: the game itself. If you enjoy this, thank them first.
- **[sm64ex-coop](https://github.com/djoslin0/sm64ex-coop)** by djoslin0, where online co-op began.
- **[CoopNet](https://github.com/coop-deluxe/coopnet)** by djoslin0 and the Coop Deluxe Team: the lobbies and connections between players.
- **[sm64ex](https://github.com/sm64pc/sm64ex)** and sm64-port: the PC port.
- **[The Super Mario 64 decompilation](https://github.com/n64decomp/sm64)** by the n64decomp contributors.
- **[libjuice](https://github.com/paullouisageneau/libjuice)** by Paul-Louis Ageneau: connections through routers.
- **[PSL1GHT and ps3toolchain](https://github.com/ps3dev)** by the PS3 homebrew community.
- **[Lua](https://www.lua.org)**, **miniaudio** and **miniz**, which the game uses for mods, sound and zip files.
- Everyone who makes mods, packs and characters for sm64coopdx.

PS3 port by [jpolo1224](https://github.com/jpolo1224).

## Licenses

The code of this port is licensed under [AGPL-3.0](LICENSE), the same license as CoopNet. libjuice is licensed under MPL-2.0. Every other project above keeps its own license and copyright.

This is a free fan project. It is not affiliated with or endorsed by Nintendo, Sony or the Coop Deluxe Team.
