# Custom Radio

Listen to your own music on the game's radio. Your stations show up on the radio wheel next to the
game's own, with your name and picture. You can have up to 6.

No music is included. Use your own files: `.mp3`, `.flac`, `.ogg` or `.wav`.

## Set it up

**1. Install it.** Close King Crimson. Open a terminal in the King Crimson folder and run:

```sh
./"Custom Radio/Install Custom Radio"
```

This also turns on **Mods** in the launcher.

**2. Add your music.** Open this folder:

```
~/.local/share/nativ64-custom-radio/stations
```

(In your file manager, press Ctrl+H to see hidden folders like `.local`.)

Every folder in there is one radio station:

```
stations/
├── My Station/
│   ├── logo.png
│   ├── first song.mp3
│   └── second song.flac
└── Road Trip/
    ├── logo.png
    └── another song.ogg
```

- **The folder's name** is the station's name in the game. Rename "My Station" to anything you like.
- **Songs** go inside the folder.
- **`logo.png`** is the picture on the radio wheel. A square one looks best. It is optional.

**3. Play.** Start the game, get in a car, open the radio wheel and pick your station.

After adding a station or changing a name or picture, restart the game.

## Controls

| Key | What it does |
|---|---|
| Page Down | Next song |
| Page Up | Previous song |

## Settings

After the first start with the mod there is a file `~/.local/share/nativ64-custom-radio/radio.ini`.
Open it with a text editor to change:

- `shuffle`: `1` plays songs in random order, `0` by file name
- `volume`: loudness in percent
- `boost_db`: makes quiet songs louder. Try 3 to 6
- `next_key` and `previous_key`: the two keys above

## If something is wrong

- **My station isn't on the wheel.** Check that the launcher's **Mods** page is on and lists
  `libcustom-radio.so`. Get out of the car and back in.
- **It's on the wheel but silent.** Check that the songs are inside the station's folder and are one of
  the four file types. Also check the game's own music volume.
- **A mod menu opens when I press buttons on my controller.** That is VISE, the mod loader. Close the
  game, open `~/.local/share/VISE/vise-menu-settings.json` and set `gamepad_enabled` to `false`. The
  menu still opens with the Insert key.
- **Anything else.** The mod writes what it does to `~/.local/share/nativ64-custom-radio/radio.log`.
  Add that file when you report a problem.

**To remove it,** untick `libcustom-radio.so` on the launcher's **Mods** page.

It needs version 1.0.2.1 of the game.
