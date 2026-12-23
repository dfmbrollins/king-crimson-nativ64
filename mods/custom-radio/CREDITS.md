# Credits and licences

Custom Radio for Nativ64 is a Linux port of parts of
[GTA6 Custom Radio](https://github.com/kunaiss/GTA-6-Custom-Radio-Station) by **kunaiss** and its contributors, version
1.9.3 (commit 88ea006). That mod is built on [GTA6-FM](https://github.com/mastersword64/GTA6-FM) by **mastersword64**,
and that on [VI-Patch](https://github.com/ZiZc3/VI-Patch) by **ZiZc3**. The idea, the way stations are added to the radio
wheel and the way music reaches the game's sound are theirs.

- **This port's code and the files from GTA6 Custom Radio** (`upstream/src`): GPL-3.0-or-later, as the rest of this
  repository. `port.py` makes the Linux copies of the upstream files.
- **`custom-index.lsix`, `dj-index.lsix` and `upstream/src/station_table.inc`**: from GTA6 Custom Radio 1.9.3. They hold
  fingerprints and positions used to recognise the game's radio songs. They contain no audio. They were made from the
  game's data, so GTA6 Custom Radio's licence does not cover them.
- **dr_mp3, dr_flac, dr_wav** by David Reid and **stb_vorbis, stb_image** by Sean Barrett: public domain or MIT, see each
  file.
- **VISE** by letilav0 (MIT) loads the plugin.

No music or other recordings are included.
