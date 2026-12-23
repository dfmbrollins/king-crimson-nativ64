# King Crimson

**King Crimson 3.0.0 beta 1** is [Nativ64 for Linux](https://git.gtahub.st/Panzanella/linux-native) **1.8.6** with a custom
shader pack, tuned settings and its own launcher theme. It runs an Xbox Series title's x86-64 code directly on Linux.
You need your own unpacked game files: this repository contains no game files or instructions for obtaining or
decrypting them.

**Download:** see [Releases](../../releases).

> **This is a beta.** It has been tested on one PC (GeForce RTX 5070, Ryzen 5 7600X, Arch Linux), mostly in scripted
> flights with mods off. The last stable version is
> [2.1.0](https://github.com/dfmbrollins/king-crimson-nativ64/releases/tag/v2.1.0): keep its folder, so that you can
> go back. See [Help test the beta](#help-test-the-beta).

## What it adds to Nativ64 1.8.6

- **Shader pack** (`lib/vkx-shaders`), used for compute shaders only. Nativ64's own translator handles every graphics
  stage. It is the same pack as in King Crimson 1.0.2.
- **Settings** a first start gets on a GeForce RTX 50-series card (below).
- **King Crimson theme** and name in the launcher. Nativ64's three themes are still there: use the brush at the bottom
  of the sidebar.
- **Custom Radio:** your own music on the game's radio, as up to 6 stations with their own names and pictures. It is
  optional: see [how to use it](mods/custom-radio/HOW%20TO%20USE.md).
- **Its own folder:** the launcher keeps its settings and state in `config/` and `state/` beside it, so a regular
  Nativ64 is not affected. Saves, mods and the cached textures are shared with Nativ64.

New in 3.0:

- **Fewer hitches with mods on.** VISE's menu plugin checked the player's outfit twice a second with its menu closed,
  and each check made a frame late. The fix is VISE 0.9.1's own, brought to the 0.9.0 that Nativ64 1.8.6 includes. Custom
  Radio no longer freezes the game for a moment when the world loads.
- **Fewer hitches while the world loads.** Textures reach the graphics card in groups instead of one at a time, and
  textures the game has unpacked are kept on disk (up to 30 GB, with **Cached textures** on). In a scripted flight at
  250 km/h, hitches went from about 13 to 3 a minute.
- **No more freezes while the cached textures are tidied up.** The cache merged its files during play, up to 16 GB at a
  time. It now merges small files only, slowly, and gives way to the game.
- **No more stretches of slow motion with Reflex.** When NVIDIA's driver kept back the signal to start a frame, the game
  waited 100 ms for it, frame after frame. It now goes on as soon as the graphics card has nothing left to do.
- **Evenly spaced generated frames.** With frame generation, the generated and the real frame reached the screen almost
  together, so 80 frames a second looked like 40. They are now timed from when the card finishes them. In a scripted
  flight, uneven gaps went from 2,111 to 88 a minute at the same frame rate. It adds about half a frame of input delay;
  **Space generated frames** under Settings > Graphics turns it off.
- **Less input delay.** Each frame used to start as early as it could, and its finished work then waited about 20 ms for
  the graphics card. King Crimson now starts a frame just in time for the card, so it shows newer input. In a scripted
  flight on an RTX 5070 the time from a frame's start to the screen went from 79 to 58 ms, and from 66 ms before
  generated frames were spaced evenly. It works with **NVIDIA Reflex** on or on + Boost, and can cost about 1% of the
  frame rate.

The game program and its libraries are the ones from the official Nativ64 1.8.6 package, except for that menu plugin and
the game program (`nativ64-run`), which is built from this source for the last five. The renderer work of
King Crimson 1.0.x is not carried over as separate code: Nativ64 1.8.6 has its own split geometry and ray tracing pool
options, and King Crimson turns both on.

Everything else is Nativ64's: see [its README](NATIV64-README.md) for mods, scripting, controls and known issues, and
[its release notes](RELEASE-NOTES.md).

## Install

```sh
sha256sum -c king-crimson-3.0.0-beta.1-x86_64.tar.zst.sha256
tar --zstd -xf king-crimson-3.0.0-beta.1-x86_64.tar.zst
cd king-crimson-3.0.0-beta.1-x86_64
./"King Crimson"
```

1. On **Play**, click **Choose game folder…** and select the folder containing `MicrosoftGame.config`.
2. Open **Prepare** and start it. Without it, the first run compiles shaders while you play.
3. Press **Play**.

You need Linux x86-64 with glibc 2.44 or later, Python 3.11 or later with PySide6, and a Vulkan driver
(`./run.sh --self-check` checks them).

**Coming from 1.0.x?** Start fresh instead of copying your old `config/` and `state/` folders: the renderer is
newer, and the old shader cache does not fit it. Your saves are found by themselves.

**Coming from 2.x?** Copy your `config/` and `state/` folders into the new folder to keep your settings and shaders.
Then turn on **Space generated frames** under **Settings > Graphics** if you use frame generation: copied settings do
not have it, only a first start does.

## Help test the beta

Play as you normally do, and tell us how it runs compared with 2.1.0: hitches, how smooth frame generation looks, input
delay, and anything that crashes or looks wrong. Please try the same place with **mods off** when something is wrong.

To report a problem, [open an issue](https://github.com/dfmbrollins/king-crimson-nativ64/issues) with your graphics
card, driver version, processor and distribution. Attach the zip that **Zip logs for a report** on the **Play** page
makes. It holds no saves, and it masks your user name and home folder.

Known in this beta:

- In about 1 of 55 starts here, the game closed by itself a few seconds in. Start it again.
- With **Cached textures** on, the unpacked textures alone can take up to 30 GB of disk space, and the whole cache more.
  The launcher turns it on by itself on processors with 8 cores or fewer when the drive has 30 GB free. It also shows
  the cache's size, and can delete it.
- Evenly spaced frames add about half a frame of input delay; the earlier input makes up for more than that, but only
  with Reflex on.

## Settings

A first start on a GeForce RTX 50-series card uses these. They were tuned on a GeForce RTX 5070 12 GB (driver
620.85.02) with a Ryzen 5 7600X at 1080p.

| Setting | Value |
|---|---|
| Shaders | King Crimson pack |
| Custom shader stages | Mixed (compute only) |
| Split geometry | On |
| Ray tracing pool overlap | On |
| Resolution | 1920x1080 |
| Upscaler | DLSS, Quality (1280x720 internal) |
| Ray reconstruction | On |
| DLSS frame generation | 2x |
| Space generated frames | On |
| Reflex | On + Boost |
| Frame-rate cap | 60 |

Change any of them under **Settings**; the launcher never resets them. If your screen is not 1080p, set **Resolution**
first.

**Other cards** start with Nativ64's own **Settings: Auto** and translated shaders, because the pack is for the RTX 50
series only.

## Source

The history holds Nativ64's commits up to 1.8.6, the King Crimson 1.0.x work, and the 2.x and 3.x changes on top.
`packaging/king-crimson/assemble.sh` makes the release from the official Nativ64 package, this launcher and the pack.
To build the game program yourself, see [Build from source](NATIV64-README.md#build-from-source).

## Credits and licences

Nativ64 is by Panzanella and its contributors; see [its credits](NATIV64-README.md#credits). Custom Radio is a port of
GTA6 Custom Radio by kunaiss, built on GTA6-FM by mastersword64: see [its credits](mods/custom-radio/CREDITS.md). The code is
GPL-3.0-or-later with component terms, including NVIDIA's for the DLSS libraries: see [LICENSE](LICENSE) and
[LICENSES.md](LICENSES.md).
