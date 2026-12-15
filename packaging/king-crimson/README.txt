King Crimson 1.0.0
==================

King Crimson is a performance-focused build of nativ64 for Linux 1.6.1 (vkx renderer), with its
own launcher, an in-game settings menu and a performance overlay. Like nativ64, it runs an Xbox
Series title's x86-64 code directly on Linux. You need your own unpacked game files. This package
contains no game files or instructions for obtaining or decrypting them.

Based on nativ64 for Linux 1.6.1: https://git.gtahub.st/Panzanella/linux-native
Source for this build:            https://github.com/dfmbrollins/king-crimson-nativ64

Requirements
  - Linux x86-64 with glibc 2.44 or later, Python 3 (for the launcher), Vulkan
  - Built and tested on a GeForce RTX 5070 (driver 620.85.02). The mixed shader pack and the
    tuning target GeForce RTX 50-series. On other cards the launcher uses Translated shaders,
    as nativ64 1.6.1 does. Nothing here has been tested on Radeon or RTX 30/40.

Start
  1. Unpack anywhere and run "King Crimson" in this folder (it creates "King Crimson.desktop"
     next to itself for double-clicking).
  2. On Play, click "Choose game folder..." and select the folder containing
     MicrosoftGame.config and the executable it names.
  3. Optional but recommended: open Prepare and click Prepare. The first start otherwise
     compiles shaders while you play; this can take a long time.
  4. Press Play.

Defaults: vkx, full screen, the King Crimson mixed shader pack, Menu and HUD scaling on, Reflex
off. Turn on DLSS (and frame generation, if you want it) under Graphics in the launcher.

In game
  F8     nativ64's host menu
  F9     performance overlay on / off: CPU, RAM, GPU, VRAM, GPU power, native FPS,
         frame generation FPS, 1% low
  F10    settings menu (DLSS mode, DLSS model preset, ray reconstruction, frame generation,
         the overlay). Up/Down choose, Left/Right change, Enter save, Esc or F10 close.
         The game does not see the keyboard or mouse while the menu is open.
         Frame generation switches on/off live when the game started with it on; the other
         DLSS choices take effect at the next launch (marked * in the menu).
  F11    full screen on / off
  F12    screenshot

What is different from nativ64 1.6.1
  - Split geometry for six heavy geometry-pass mesh programs (zero-cut, first-draw prologues,
    record arena), so more of them are in flight on the GPU.
  - Ray-tracing memory pool: selective un-aliasing and narrower async fix-ups.
  - DLSS on the compute queue with a one-frame overlap (only when frame generation is off;
    with frame generation on it stays on the graphics queue).
  - Mixed shader pack (lib/vkx-shaders): colour geometry is translated, compute, shadows and
    depth use the custom shader pack nativ64 1.5.x shipped (the donated renderer's built
    shaders), with one pack shader changed to use per-thread scratch.
  - King Crimson launcher, F9 overlay and F10 menu. Settings and state stay in this folder.

Folder
  King Crimson            the launcher
  bin/King Crimson        the game program
  config/                 created on first start: launcher settings and the in-game menu's
  state/                  created on first start: run logs, the pipeline store, shader caches
  lib/                    DLSS, the shader pack, and the libraries the game needs
  app/                    the launcher's program files

The game's saves stay in ~/.local/share/nativ64, shared with nativ64.

Licences: see LICENSE, LICENSES.md and licenses/. nativ64's own terms apply to everything taken
from it; NVIDIA's DLSS (NGX) libraries are under NVIDIA's terms.
