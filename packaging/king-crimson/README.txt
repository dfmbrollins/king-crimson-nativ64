King Crimson
============

Start: double-click "King Crimson" (or "King Crimson.desktop"), set things up in the launcher, press Play.

In game
  F9     performance overlay on / off: CPU, RAM, GPU, VRAM, GPU power, native FPS,
         frame generation FPS, 1% low
  F10    settings menu (DLSS mode, DLSS model preset, ray reconstruction, frame generation,
         the overlay). In the menu: Up/Down choose, Left/Right change, Enter save, Esc or F10 close.
         The game does not see the keyboard or mouse while the menu is open.
         Frame generation switches on/off live when the game started with it on; the other
         DLSS choices take effect at the next launch (marked * in the menu).
  F11    full screen on / off
  F12    screenshot

Folder
  King Crimson            the launcher
  bin/King Crimson        the game program
  config/                 the launcher's settings (settings.json) and the in-game menu's (ingame.conf)
  state/                  run logs, the pipeline store (vkx-pipelines) and the driver's shader cache
  lib/                    DLSS, the shader pack, and the libraries the game needs
  app/                    the launcher's program files

The game's saves stay in ~/.local/share/nativ64 as before.
