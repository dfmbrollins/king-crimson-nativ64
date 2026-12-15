# Launcher

The launcher is a small window for picking the title's settings and starting a play run,
so you do not have to change a setting in game and restart. It runs vkx or larp.

## Starting it

```
nativ64/launcher/nativ64-launcher
```

It needs Python 3.11 or later and PySide6 (Qt 6). It takes the folder that holds the
`nativ64` checkout as the game folder. To use another folder, pass
`--game-dir DIR`, or write it in `~/.config/nativ64-launcher/config.toml`:

```toml
game_dir = "/games/title"
# vkd3d_root = "~/.local/state/nativ64-launcher/vkd3d-native"
# card_nvidia = "RTX 5090"    # part of each card's name (see "Graphics card")
# card_amd = "RX 9070"
# card_amd_pci = "0000:05:00.0"  # the AMD card's address, if the launcher does not find it
```

To add it to the desktop menu, run it once with `--install-desktop-entry`. That writes
`nativ64-launcher.desktop` into `~/.local/share/applications` (or
`$XDG_DATA_HOME/applications`). In a packaged installation, use
`./run.sh --install-desktop-entry` so the shortcut can use the same startup script.

The launcher and game windows both show `nativ64 launcher 1.7.0`. To rename only the game
window, set `NATIV64_WINDOW_TITLE="My window"` under "Extra variables".

The window has a sidebar on the left. Under Game are Play and Settings. Under
Maintenance are Prepare, History, Saves, and Files when a checksum list is installed.
Help, under About, shows the launcher version, licences and project link. The header
shows the page name and a pill with the run state: Stopped, Running, or Preparing.

The same actions work without the window:

| Option | What it does |
| --- | --- |
| `--version` | Prints the launcher name and version |
| `--print-env` | Prints the environment the next run gets (`-u VAR` lines are unset) |
| `--play` | Starts a run with the current settings and prints its folder |
| `--prepare` | Runs a prepare with the current settings, prints its lines and returns its exit code |
| `--stop` | Sends SIGTERM to a prepare if one is up, else to the title of the run the launcher started (`--stop --kill`: SIGKILL) |
| `--history` | Lists past runs |
| `--zip-logs [RUN]` | Zips the logs of the newest run, or of the run folder you name, and `settings.json` into `<run>-logs.zip` in the state folder. Your home folder becomes `~` and your user name `user`. Pictures and saves stay out. It lists each file it added |
| `--list-pads` | Lists input devices and shows which controller matches the current settings |
| `--check` | Runs `run-native.sh --check`, the import check, with the larp binary. It opens no window |
| `--card nvidia\|amd` | Saves the card for runs and prepares |
| `--presets` | Lists the presets, yours and the built-in profiles. Each built-in is marked, with whether it has been played |
| `--load-preset NAME` | Loads a preset or built-in profile, as "Load" does. Quote names with spaces, e.g. `--load-preset "AMD diagnostics"` |

## Settings page

Settings has seven sub-pages, picked from the row of buttons at the top: Graphics,
Display, Controls, Sound and game, Profiles, Advanced and Developer. Graphics shows the DLSS, FSR and ultrawide sections when they apply.
Each list marks its default with "(default)". Settings marked "experiment" have not been tried in the world yet, or are
being measured one run at a time. You can also type into "Screen" the connector name of a
screen. The launcher saves it when you press Enter or leave the box.

The launcher saves changes in `~/.config/nativ64-launcher/settings.json`. On first use it
imports known keys from the state folder's `victory-settings.txt` and renames the original to
`victory-settings.txt.imported`. Unknown lines stay in that archive. DSP now uses
`LARP_DSP_GAIN` and `LARP_DSP_CONVOLVE`; refresh checking uses `NATIV64_REFRESH_CHECK`.
The Win32 library overrides are `LARP_DXGI_LIBRARY` and `LARP_DXCOMPILER`.

Play opens first. Its top card holds **Play** and **Stop**. Below it come the profile
row and "Ready to play?", one line each for game files, graphics card, shaders and
controller. **Shader details** goes to Prepare. Under vkx the shaders line also says how
much its pipeline cache holds. The red card under them is for bug
reports. **Zip logs for a report** does what `--zip-logs` does for the latest run and
shows where it put the zip. Settings > Advanced also has the experimental ReBAR upload
switch. Leave it off unless you're testing.

"Extra variables" takes any `VAR=value` words, and `-u VAR` to unset one. The launcher applies
them last. It always unsets `NATIV64_INPUT_SCRIPT` and `NATIV64_INPUT_SOCKET`, so a run
takes manual input only.

Settings > Advanced lists what the next run will do differently from the defaults, and
where each difference comes from. "Back to defaults" on Profiles resets every setting the launcher
knows and empties the extra line.

Presets save the current settings under a name. "Load" puts them back. "Delete" removes
the preset. The launcher keeps presets in `~/.config/nativ64-launcher/presets.json`. The
list also holds the built-in profiles (see "Built-in profiles").

To add a setting, add one `[[switch]]` entry to `launcher/nativ64_launcher/switches.toml`
and record its reader in [the settings index](setting-readers.tsv). The index also covers
the launcher and runner CLI, runtime variables read by the host crates, and the settings
passed to larp in the built-in profiles. External source locations use `larp-native` at `a2c29b2d` and vkd3d-proton at `71cae09`.

## Mouse camera and prompts

**Settings > Controls > Direct mouse camera** is on by default for vkx. Restart the game
after changing it. Mouse movement goes straight to the camera instead of moving
a simulated right stick. The controller's right stick still works. F11 releases the mouse.
Click to capture it again. **On** sets `LARP_MNK=1` and **Off** sets `LARP_MNK=0`.
An explicit Off stays off. The larp default still follows its own settings file.

The same switch gives menus and the pause map a pointer. Click a menu item to pick it and
scroll to move through a list. On the map, drag to pan and scroll to zoom around the
pointer. On wide output only the centered 16:9 area takes clicks; the side bands ignore them.

With the default direct bindings, hold Shift and move to sprint. In a bindings file,
`Sprint` names the key. `SprintMode` takes `TapA`, `HoldA`, `Click` or `HoldLs`.
See [Direct mouse and keyboard prompts](library.md#direct-mouse-and-keyboard-prompts)
for the button each mode sends. A PC bindings file still takes precedence.

Under **Button prompts**, choose **Keyboard** for the keys bound at startup or **PlayStation**
for PlayStation symbols. **Stock** keeps the Xbox icons. **Automatic**, the default, shows
PlayStation symbols when a PlayStation pad is connected at startup and stock icons otherwise.
Both engines use this setting for static icons only. Switching controllers while playing does
not change the icons.

## Owned products

Select **Owned products** on the left to enter Store product IDs for add-ons you own.
Use one per line or separate them with commas, then click **Save product IDs**. The list
starts empty and stays on this computer. It does not install content or contact the store.
Turn off **Use my owned add-ons** to play the base game without removing the list.

## Controllers

**Gamepad rumble** defaults to **On**. On a DualSense or DualSense Edge, **DualSense adaptive
triggers** and **DualSense light bar** default to **Game controlled**. Change each separately
under Settings > Controls. A fixed light bar colour overrides game colours. Game-controlled
lighting resets to dim blue on a normal exit.

The triggers and light bar need write access to the selected pad's `hidraw` device.
They work independently of rumble and button prompts. If Steam Input's virtual pad is the
selected controller, the effects go to the first DualSense, a USB one first.

Pressing the touchpad presses View, the button the PlayStation prompts show as the touchpad.
It needs read access to the touchpad's own input device or to the pad's `hidraw` device.
Without either, the log says so and Create stays View.

**DualSense haptics** defaults to **On**. With a DualSense or DualSense Edge on a USB cable, the
game's haptic effects play on the pad's actuators, as on a PS5. The pad's sound card must use a
4-channel profile: in your desktop's sound settings, set the controller's profile to
**Analog Surround 4.0** (or `pactl set-card-profile` to its 4-channel output). Over Bluetooth the
pad gets rumble only. **DualSense speaker** (experimental, off by default) also sends the sounds
the PS5 version plays on the controller, such as the police scanner, to the pad's speaker.
**DualSense throttle notch** (experimental, off by default) adds the PS5 version's point of
resistance on R2 while driving. It needs the adaptive triggers.

Most distributions only let a user read a pad's input device. For the effects and the touchpad,
install the udev rule shipped as `udev/70-nativ64-dualsense.rules`, as root:

```sh
install -m 644 70-nativ64-dualsense.rules /etc/udev/rules.d/
udevadm control --reload-rules
udevadm trigger
```

Then reconnect the pad. `nativ64-run --list-pads` ends with one line per PlayStation pad saying
whether its effects can be written and its touchpad read.

Click **Detect controllers** on Play or under Settings > Controls. The list shows each
pad's name, vendor and product IDs, and input backend. It marks the pad Automatic would try first. Choose a pad to save it for Play.
If that pad is asleep or unplugged, Play tries other pads that match your filters. It keeps your
saved choice. Choose Automatic to clear it.

**Show all devices** lists alternate backends and devices that Automatic skips. You can select a
flight stick marked `explicit-only`. A keyboard with no pad mapping is for diagnostics only.
You cannot select it or a device that shares its saved key with another row. Keyboard and mouse
controls still work without selecting a pad.

From the launcher CLI, `--detect-controllers` prints the same choices and their keys. Add
`--show-all-devices` for the full list. Use `--controller 'KEY'` to save a choice or
`--controller auto` to clear it.

For the raw diagnostic, click Controllers or run `nativ64-run --list-pads`. Each row shows the backend, the pad name,
its vendor and product IDs, and why it was picked or skipped. SDL rows say `would choose`
because the check does not open the SDL pad. The check does not start the game.

`NATIV64_PAD=auto` is the default. It tries SDL3, or SDL2 if SDL3 is unavailable. SDL maps
8BitDo, Steam, Switch, PlayStation and Xbox pads to Xbox controls. For another layout, put
`gamecontrollerdb.txt` in `~/.config/nativ64-launcher/` (or `$XDG_CONFIG_HOME/nativ64-launcher/`).
SDL also reads `SDL_GAMECONTROLLERCONFIG` and `SDL_GAMECONTROLLERCONFIG_FILE`.
DualSense pads use the Linux driver by default. Set `NATIV64_PAD_PS5_HIDAPI=1` if your
DualSense is accessible only through hidraw.

If no SDL pad matches, auto scans Linux joystick nodes, then event nodes. It skips motion
sensors and touchpads. `NATIV64_PAD=sdl` uses only SDL. `js` reads `/dev/input/js0` with the
old map. `off` or `0` ignores the controller and leaves keyboard and mouse input on.

Auto and SDL prefer Steam's virtual pad when choosing between mapped pads. Set `NATIV64_PAD_INDEX=1` for the second pad on a
backend, or `NATIV64_PAD_NAME=8bitdo` to match part of its name. Case does not matter.
Linux joysticks with flight-stick buttons need an explicit name or index.
Once a pad is in use, plugging in another one does not switch pads. Unplug the current pad first.

If a Steam Controller moves the pointer instead of the gamepad sticks, start the launcher
from Steam as a non-Steam game with a gamepad layout. Or set Steam's Desktop Layout to a
gamepad layout. To use SDL directly with a physical Steam Controller instead, set
`NATIV64_PAD_STEAM_HIDAPI=1`. Otherwise SDL keeps its own Steam HIDAPI default.

## Graphics engine

Choose the engine on the Play page, above the profile list. It can't change while a run is up.

- **larp (legacy)** draws Direct3D 12 through vkd3d-proton. It still works but gets no new
  features. New work goes into vkx.
- **vkx** draws directly through Vulkan. The launcher offers it on AMD and NVIDIA
  when the runner lists vkx in `nativ64-run --check --engines`. A card name in `card_amd` or
  `card_nvidia` in `config.toml` also counts if detection misses the card. The driver still
  needs to support vkx's Vulkan extensions, including `VK_EXT_descriptor_heap`.

The launcher defaults to **vkx** for every detected or configured AMD or NVIDIA card.
Choose **larp** on Play to use it instead. The launcher remembers your choice across
launches and profile changes. If no supported card is found or the runner lacks vkx,
the launcher uses larp for that session without overwriting your choice.

Closing the game's window ends the game. The game gets two seconds to quit by itself, then
nativ64 ends it.

Each setting applies to larp, to vkx or to both. Settings shows only the current engine's
settings. A value of the other engine stays saved and comes back when you switch back. A run
gets only its engine's variables. The launcher sets `NATIV64_D3D12` from the choice and ignores
an assignment of it in the extra line, with a warning. History shows old runs as recorded.

Choose **Graphics card** before loading a profile. Play and Settings list profiles for the
current engine and card vendor. A saved preset that restores Automatic appears under the vendor
Automatic selects. Switching cards changes
the list without loading a profile. On Radeon, vkx suggests `vkx AMD 1080p` the first time.
An exported profile file names its engine, and the launcher refuses to import another engine's
profile.
The first launcher that knows engines copies `settings.json` and `presets.json` to
`backup-before-engines/` in the config folder, then keeps `presets.json` as larp's list. vkx's
list is `presets-vkx.json`.

### vkx

The launcher owns a vkx run's settings. vkx reads none of its own `GFX_*` variables. The runner
turns the launcher's settings into vkx's device setup and its rule switches.

| Setting | Under vkx |
| --- | --- |
| Upscaler: DLSS, with Upscaler scale | DLSS super resolution. Scale 1 is DLAA, 2/3 quality, 0.58 balanced, 0.5 performance, 1/3 ultra performance; another scale takes the nearest mode; no scale is quality |
| Upscaler: FSR 4 (experimental), FSR 3.1 | FidelityFX on Vulkan. Scale 0.33 to 1, default Quality. FSR 4 (experimental) falls back to 3.1 when unavailable. |
| DLSS preset | The same render preset |
| DLSS model folders | The same NGX model folders |
| Output resolution | vkx's display size. A wide size also turns on its ultrawide layout, with the HUD centred in 16:9 |
| Menu and HUD scaling (`NATIV64_VKX_INTERFACE_PLANE`) | **Off: unscaled** can make the 4K interface look too large at 1080p or 1440p. Choose **On: fit to screen** and restart to scale menus, the map and HUD without changing the game resolution. At 3840x2160, On separates the interface during frame generation. Without frame generation, both choices look the same at 4K. |
| HUD placement (`NATIV64_VKX_HUD_PLACEMENT`) | Ultrawide output with Menu and HUD scaling on. **Automatic**, the default, lays the interface out at the screen's shape at an ultrawide resolution, so the radar sits in the bottom-left corner and the top-right info at the right edge, and centers it at any other resolution. **Centered 16:9 area** keeps the HUD, radar and menus in the middle. **Screen edges** asks for the edge layout explicitly. Restart to apply. Full-screen art in menus and loading screens stays 16:9 |
| Split geometry (`NATIV64_VKX_SPLIT_GEOMETRY`), Split geometry lists (`NATIV64_VKX_SPLIT_LISTS`) | Experimental, Auto by default. Runs six heavy geometry-pass programs in two parts so more of their work is in flight on the GPU. vkx learns which programs are safe to split from the shaders it runs and keeps that in the pipeline cache, so the first run after a Prepare splits little and later runs split most. Auto and On are the same. Program lists (`storefree.txt`, `nobufwrite.txt`) are optional and only make it stricter: they come from the lists folder, or a `split-geometry` folder beside a custom shader folder. The run log says which it used |
| Ray tracing pool overlap (`NATIV64_VKX_RT_POOL_UNALIAS`) | Experimental, Auto by default. Ray-tracing buffers the GPU may use at the same time stop sharing memory, so the graphics and compute queues wait on each other less. It only takes sharing away, never adds it, and costs video memory: about 300 MB at 3440x1440. Auto turns it on for cards with 16 GB of video memory or more and off for 12 GB and smaller cards, which are already short of memory. The run log records the choice (`kind=pool_overlap`) |
| Hold frames at scene cuts (`NATIV64_VKX_FG_CUT_HOLD`) | Experimental, on by default. With ANR frame generation, ANR marks a frame it judges a scene cut, and the rendered frame is shown in place of the generated ones, so no frame blends two shots. The check and the copy run on the GPU |
| In game: F9, F10, F11 | F9 steps the performance overlay through Off, FPS, Frame timing and Full, as Performance overlay does. F10 opens the settings menu described below, and Esc or F10 closes it. F11 releases the mouse, and Alt+Enter switches fullscreen |
| Frame-rate cap | The game's frame-rate limit, paced through Reflex. Above 30 it also turns on the shared port's high frame-rate fixes: the game clock keeps its carried milliseconds, and motion, AI, rope, water and lighting steps follow time |
| Window, Window size, Screen | Fullscreen, or the window's size. A named screen means full screen on it |
| DSP sound level, DSP sound computed | The same. vkx runs use larp's XMA decoder and DSP convolutions for nativ64's sound, as larp runs do |
| Processors | The same, since nativ64 applies them |

#### In-game settings menu (F10)

F10 opens one menu with five pages: Upscaling, Frame generation, Display, Game settings and
Performance (Ray tracing pool overlap). With Cheats on, a sixth page holds the single-player cheats. Tab and Shift+Tab,
or Page Down and Page Up, change the page. Up and Down pick a row, and Left and Right change it.
Game settings is long, so the list scrolls.

The rows are the launcher's own switches, with the same names and choices, and each starts at
the value the game started with. Rows marked "now" change at once: the overlay level, corner and
background, and switching the running frame generator off and back on. Every other row says
"next launch". Enter applies your changes. Esc or F10 with changes you haven't applied shows a
warning first, and pressing it again closes the menu and drops them, putting any "now" rows
back as they were. Only the rows you applied go into `ingame.conf` beside the launcher's
`settings.json`, and the launcher takes them at its next start when the file is newer.

On Play, **Graphics card** selects the Vulkan device for both Prepare and Play. With AMD selected,
vkx offers native rendering, FSR 3.1, FSR 4 (experimental) and installed XeSS or Radeon DLSS providers.
It hides the NVIDIA NGX controls, Smooth Motion and NVIDIA checkpoints. Switching cards without loading a profile preserves your NVIDIA settings.
Native render, Upscaler sharpening, Radar placement, Radar scale, larp's frame generation, larp's
title hooks (speedometer, frame-rate fixes, water steps, GI cadence, fence wake, cache
flush, title fixes), the vkd3d-proton settings, captures and larp's
diagnostics are larp's only. vkx uses Reflex only on NVIDIA.

Graphics > vkx holds vkx's own settings: the game's graphics preset, DLSS frame
generation, DLSS ray reconstruction (it needs Upscaler set to DLSS), and DLSS neural rendering
with its file. "DLSS sees smoke and glass separately" hands DLSS the picture from before the
game draws smoke, dust and glass, with a mask of what they changed. It is off by default while
it is being compared; it needs Upscaler set to DLSS. Graphics > vkx game settings holds the camera's field of view and its scale, and
the game's own settings on top of the preset: global illumination, shadows, ray-traced shadows,
reflections, hair, tessellation, volumetric lighting, ray-tracing detail, texture streaming,
terrain, trees, grass, water, particles, population density, AI, physics, motion blur,
sharpening and level of detail.

In **Settings > Graphics > Effects**, turn off **Vignette** to remove the dark edges and screen
colour gradient, **Depth of field** to remove focus blur, or **Heat haze** to remove hot-air
distortion. Each defaults to On. Restart the game to apply changes. No Prepare is needed.

Under **Settings > Graphics > vkx**:

- **Shaders** is Translated: vkx translates the game's shaders. On GeForce RTX 50-series cards you can
  type the full path of a custom shader folder instead. No custom shaders ship with nativ64.
- **Custom shader stages** applies only with a custom shader folder. With one selected,
  **Mixed (compute only)** keeps custom compute shaders and translates the graphics stages
  together. Run Prepare after switching.
- **Safe Vulkan Paths** sends work to the GPU the way vkd3d-proton does where vkx can: state
  resent before compute shaders, no NVIDIA-only loads and simpler shader control flow. It is
  always on for GeForce RTX 30 and 40 series and off elsewhere by default. Run Prepare again
  after changing it. It no longer brings the graphics state refresh or the indirect dispatch
  guard. Those slow every frame, so on RTX 30 and 40 series only the **vkx RTX 30/40
  diagnostics** profile turns them on.
- **NVIDIA Reflex** defaults to On. Off can increase input lag. On + Boost requests higher GPU clocks.
- **Space generated frames** is an experiment for uneven motion with DLSS frame generation.
  It spreads generated and real frames over a measured frame interval. It defaults to Off and
  has no effect when the game produces only real frames.

The options below are on the Developer page. They are for troubleshooting and cost performance,
so leave them off for play.

- **Graphics state refresh** defaults to Auto, which is off. Compatibility resends graphics state
  before draws. Full also refreshes shader parameters before the current draw.
- **Indirect dispatch validation** skips and logs indirect draws and dispatches with excessive
  work counts. It prevents some batching. Leave it off unless troubleshooting.
- **Guard indirect dispatches** defaults to Auto, which is off. It adds a pass before each
  indirect dispatch and skips compute work if a group count exceeds 65,535 on any
  axis. It keeps batching available. For a comparison with validation, turn validation off first.
- **Guard descriptor indices** redirects out-of-range indices to slot zero. **Check heap reads**
  compares offsets and buffer lengths when custom shaders read the descriptor heap. The log
  records the first mismatch and a count for each category. Either option can trigger a rebuild.
- **Skip compaction for dynamic geometry** can increase video memory use. It leaves static
  geometry alone.
- With **Translated** shaders, **Stop on long shader loops** and **Stop on unwritten samplers**
  identify the program and instruction in the log. They can interrupt play. Leave them off
  unless you are troubleshooting.
- **DLSS on the compute queue** (`NATIV64_VKX_DLSS_COMPUTE`, NVIDIA only, off) runs DLSS on the
  compute queue while the next frame starts. It is for testing only: with Ray Reconstruction it
  flashes and draws squares, and it was slower on an RTX 5090. With frame generation on, DLSS
  stays on the graphics queue.
- **Texture LOD bias** (`NATIV64_VKX_TEXTURE_LOD_BIAS`, off) samples textures that have mipmaps
  sharper than the game asks for. Auto uses the upscaler's render scale, about -0.58 at 67% and -1
  at 50%, and adds nothing without an upscaler. It is for testing foliage that flickers below full
  render resolution. Sharper textures can shimmer more on their own.

To exclude one compute shader from batching, set `NATIV64_VKX_NO_BATCH_SHADER` in Extra variables
to the 16-digit hexadecimal program hash. Keep batching enabled and turn indirect validation off.
Look for `type=compute_batch_excluded` in the log to confirm the renderer reached that program.
A module's `code_hash` identifies its compiled shader input, not the program hash for this setting.

For distorted sound, enable **Sound and game > Audio clipping diagnostics** and restart.
Every five seconds the log reports the peak before the final clamp, how many samples
exceeded full scale and how many 10 ms periods were affected. No sound is recorded.

For missing geometry pages, enable **Developer > GPU resource history** before playing.
A failed meshlet read then includes the last bind and clear sequences for the page.
Both diagnostics are off by default and included in the vkx diagnostic profiles.

Under Developer, **GPU resource history** and **GPU checkpoints** help locate a crash. Both pause
compute batching while on, so leave them off when measuring performance.

Under Developer > vkx, **GPU breadcrumbs** (`NATIV64_VKX_BREADCRUMBS`) controls what
vkx records for a GPU hang. List, the default, marks segment ends. Choose Full to see which operation
the GPU last reached, or Off to disable breadcrumbs. Full can slow the game down. **GPU memory checking**
(`NATIV64_VKX_CHECKING`) turns on write guards and checks for bad render data. Leave it off for play.
The render checks log warnings or errors when they find a problem.

HDR (Graphics > vkx) is Auto by default: the game draws HDR when the system has HDR turned on for its screen.
On asks for HDR whenever the driver offers it, Off keeps SDR. The game's own HDR option still applies.

VSync (Graphics > vkx) is Auto by default: vkx paces frames itself and waits for the refresh only when the
compositor reports present timing. On always waits for the display's refresh. Try it when frame times look uneven
on a screen without VRR, or when 60 fps doesn't divide the refresh rate. It adds a little input lag. Off never waits
for the refresh. VRR, where the screen has it, usually works better than On.
Each defaults to what vkx does without it.

The camera hook that applies the field of view also turns on with an ultrawide output size,
DLSS ray reconstruction or DLSS frame generation, as the shared port does.

Display > Window and overlays has vkx's performance overlay, drawn over the game in the corner
set by Overlay corner. F9 in the game steps it through Off, FPS, Frame timing and Full, the same
key as larp's performance panel. Performance overlay picks the level a run starts at.
**Perf HUD background transparency** ranges from 0% (opaque) to 100% (no background or
border). The default is 10%. Text and graphs stay visible at every setting. Full shows
card memory by use, draw calls, dispatches and the shaders built. Its game, render and GPU time
split and its streaming rate stay blank under vkx, which keeps no frame ledger and does not do
the package reads. While vkx builds shaders, a line in that corner reads "Building shaders: N in
progress, M done" and goes 2 seconds after the last build finishes. It shows even with the
overlay off; Shader building line turns it off. Both are drawn on the game's own frames, so
neither shows during the black screen at the start, when the game draws nothing yet. The run log
says which level and corner a run started with.

At the start of a vkx run with DLSS on, the run log has one `nativ64-vkx: DLSS started [...],
created at WxH [...]` line: the features the card started, each created once before the game
runs, with NGX's error for any that failed.

Neural rendering needs NVIDIA's Windows DLSS 5 file `nvngx_dlssnr.dll`, from a game you own that
includes DLSS 5. With no path set, the runner looks in `lib/dlss-nr/` of its package, then in
`~/.local/share/nativ64/dlss-nr/`, or `$XDG_DATA_HOME/nativ64/dlss-nr/` when that is set. The
launcher asks the runner where it found the file and shows it as the setting's first choice
(Found: ...). With neural rendering on and no file found, the Play page says where it looked. nativ64 loads only a
build whose SHA-256 it knows. It refuses any other file and logs that file's hash.

vkx translates every shader by default, and nativ64 ships no custom shaders. On a GeForce
RTX 50-series card you can type the full path of a custom shader folder in Shaders: one `.spv`
and `.desc` pair per program. A program with no file in the folder goes through vkx's own
translator, and so do the two car-glass shaders. The run log names the folder in use. Other
cards use Translated for Play and Prepare, even if a saved profile or Extra variables name a
folder. A generic device filter such as `NVIDIA` also uses Translated. Switching cards keeps
your saved shader folder.

`--check` on a vkx runner prints the values in effect as `vkx setting:` lines, with a
`vkx note:` line for each setting that has no counterpart.

The larp binary is `nativ64/target/larp/release/nativ64-run`.
Build it from the repository root with this command:

```
./build.sh
```

If the binary is missing, neither the run, the prepare nor the check starts, and the message
gives this command. A `NATIV64_RUN` in the extra line overrides the binary for that run.

Its caches are in
`~/.local/state/nativ64-launcher/larp-cache/`. The translated shaders, the pipelines,
vkd3d-proton's cache and the driver's cache (`nvidia-glcache`, or `mesa-cache` with the
AMD card) all go there. See "Prepare page" below.

The shader cache's key holds the card (`NATIV64_GPU`) and the translator's `LARP_*`
switches. The prepare gets the same values as the run. If you change one of them after a
prepare, the next run translates its shaders again.

The launcher unsets `NATIV64_XG_CONSOLE_DEFAULTS` for larp so XG and the renderer use the same texture layout.

In the Engine group, Upscaler defaults to Off. Off leaves
`LARP_UPSCALER` alone. Without an override the game uses its own upscaler. DLSS sets
`LARP_UPSCALER=dlss` and needs an NVIDIA card. FSR 4 (experimental) sets `LARP_UPSCALER=fsr4`.
If its files are missing or it cannot run on your card, it falls back to FSR 3.1.
FSR 3.1 (`LARP_UPSCALER=fsr`) skips FSR 4 (experimental).
DLSS is experimental too. None of these choices enables frame generation.
The launcher adds `no_descriptor_heap` to `VKD3D_CONFIG` on both cards, even with Upscaler Off.
It keeps any other flags. For experiments, turn on **Allow Vulkan descriptor heap** on the Developer page
or set `NATIV64_VKD3D_DESCRIPTOR_HEAP=1`. This skips the addition without removing an explicit flag.

Under **Render scale (upscaler off)**, choose **Native (full resolution)**
(`LARP_NATIVE_RENDER=1`) to keep TAA2 for anti-aliasing only. At 4K with Upscaler off,
stock TAA2 draws 2560x1440 and native draws 3840x2160. Ultrawide already uses native TAA2 scale.
DLSS, FSR and DittoSR ignore this switch. Restart after changing it.

**Resolution** sets the game's output size (`LARP_RESOLUTION`). Choose 1920x1080,
2560x1440 or 3840x2160 for 16:9. For native ultrawide, choose 2560x1080, 3440x1440
or 5120x1440. The scene fills the wide screen and the HUD stays in a centered 16:9 area
at 100%. The wide modes keep the 3840x2160 UI layout. vkx also lists 3:2 and 16:10 sizes,
from 1280x800 to 3840x2400. At those the picture uses the screen's own shape and the menus
and HUD keep a 16:9 area across the full width. Restart after changing resolution.
**No launcher override** leaves `LARP_RESOLUTION` unchanged. If it is unset, larp reads
`resolution` from `larp-settings.ini`. Window size is separate.

**Radar placement** and **Radar scale** apply only to native wide output and default to
**Centered 16:9 area** and **100%**. **Screen edges** is experimental. It moves the radar
and other HUD pieces to the screen edges, and now and then a piece of the HUD comes out
stretched for a frame. Neither layout has been checked in play on either console profile.

**Frame-rate cap** limits the game's own frames to 30, 40, 60, 120 or 240 per second.
Game default leaves `LARP_FRAME_RATE` alone. Without an override the game uses 30.
All play profiles use 60. The 120 and 240 fps caps shorten the game clock's smallest
step and have not been tried. If an older preset still has `LARP_FRAME_RATE=60` in
Extra variables, remove that word to use the cap you choose here.

The Engine settings below Frame-rate cap apply only to DLSS and FSR. Default leaves the
variable alone. Render scale sets the input size as a fraction
of the output. At 3840x2160, Performance renders at half size on each side before rounding
to the 16-pixel grid. Native keeps the output size on that grid. You can also type a scale
from 0.33 to 1. Sharpening takes a strength from 0 to 1. Without a saved larp setting or
an environment override, the scale is 0.5 and sharpening is off. Leave sharpening off
for FSR 4 (experimental).

DLSS accepts model presets A through O. On Default, larp asks for M. Vkx asks for E when
DLSS renders below 100%, because the newer models make swaying leaves flash there, and lets
the driver pick at DLAA. NGX default lets the driver pick in both. DLSS jitter can reverse the game's sampling offsets.
To use other model folders, type their paths separated by colons in DLSS model search path.

FSR uses the game's exposure settings unless you change them. You can turn off automatic
exposure or set pre-exposure to a positive number. The Vulkan log records graphics commands
and resources for either upscaler. Leave it off unless you need to diagnose a rendering problem.

For frame generation on Linux, select DLSS or FSR, choose MVFG under Frame generator,
and pick a multiplier. At 2x, larp generates one picture between game frames. At 6x it
generates five. The game still handles input at its own rate. MVFG needs camera data and
motion vectors from the upscaler. Neither NVIDIA DLSS Frame Generation nor AMD FSR Frame
Generation is available in this build. NVIDIA Smooth Motion is a separate driver setting,
an On/Off switch in Graphics. It limits the game to 30 fps and the driver adds a frame
between rendered frames.

With MVFG active, you can turn off the copy larp makes before the HUD is drawn. MVFG
uses the picture with the HUD either way. Generated frame timing normally starts when
the first generated frame is ready. Choose When the game presents to time from the game's
frame instead. Leave MVFG rule overrides at Default unless you are comparing how MVFG
handles motion. To combine flags, type their names with commas, for example `noedge,mvflip`.

Use the extra line for other larp switches such as `LARP_LOG`. The engine keeps its own
settings in `~/.local/state/nativ64-launcher/larp-settings.ini` and writes that file with
its defaults at its first run. The launcher does not change that file.

The built-in profiles leave the performance overlay off. Press F9 in the game window to show
or hide it. F10 opens larp's settings menu. The arrows, Enter, Escape and Tab drive it.
The gamepad does not.

**Settings > Sound and game > Cheats** is off by default. Turn it on and restart to use
single-player cheats. In vkx they are the last page of the F10 settings menu: move with the
arrows, press Enter to select a row and Escape to go back. F11 releases the mouse. In larp,
use the last page of the F10 menu. It restores health, moves the wanted level up or down, changes the weather, moves the
clock forward, spawns five vehicles and adds $10,000 or $1,000,000. Each row runs once when
you press Enter on it. With Cheats off there is no such page and the game's code stays as it is.
The menu does not mark the save as cheated. The money rows add real cash to the player's
inventory, and a save keeps it.

**Settings > Sound and game > Starting weather** holds one weather from the start of each
game you load: Sunny, Clear, Cloudy, Overcast, Rain or Fog. The default, Live, leaves the
weather to the game's forecast. The weather is set a few seconds after the world appears,
through the game's own weather call, and stays until something hands it back. Missions can
still change it. With Cheats on, the Cheats page has a **Weather** row: Left and Right choose,
Enter sets it, and Live hands the weather back to the forecast. Both work in vkx and larp.

The Cheats page also has **God mode** and **Vehicle god mode**. Enter switches each one on or
off, and it stays that way until the game closes. God mode keeps you from taking damage, and
comes back by itself after a death or a character switch. Vehicle god mode protects the
vehicle you are in. When you change vehicles, the one you left can be damaged again.

With Cheats on, **Vehicle speed** adds a speedometer to both sizes of larp's F9 panel.
Choose km/h or mph in Gameplay; the default is Off. A dash means there is no checked
reading, including on foot or when the vehicle's motion disagrees with its velocity.

The larp base loads the vkd3d-proton build chosen on the Settings page, `prefix-player` by
default. That build has the same patches as `prefix-diag2` without trace logging or assertions;
the diagnostics profiles switch to `prefix-diag2`. The run's `run.env` names the engine and the binary in its header, and the run
folder starts with `nativ64-run-`. History still lists older `victory-world-*` folders.

If the vkd3d folder name contains a space or colon, the launcher preloads the two libraries
through a symlink under `vkd3d-links` in its state folder. In that case the state path itself
cannot contain a space or colon. Set `XDG_STATE_HOME` to another directory if needed.
`--print-env` creates the same link so you can use the `LD_PRELOAD` value it prints.

## Graphics card

**Graphics card** selects the vendor for both engines. Run Prepare after switching cards.
With no saved choice, only AMD and NVIDIA count. An Intel iGPU does not change an AMD default.
An AMD iGPU on its own selects AMD. If the launcher also finds a discrete NVIDIA card, it
prefers NVIDIA. With both discrete vendors it defaults to NVIDIA. With no detected cards it
uses NVIDIA unless you configured only an AMD name.

The launcher uses the NVIDIA driver name or the Radeon RX model listed by libdrm for
the device ID and revision. If those names are unavailable, it uses the first bracketed
model in `pci.ids`, then the vendor name. Settings shows the filter that Prepare and Play
get in `NATIV64_GPU`.

To override a name, set `card_nvidia` or `card_amd` in `config.toml`. A nonblank config value
wins over `NATIV64_CARD_NVIDIA` or `NATIV64_CARD_AMD` in the environment. A nonblank
environment value wins over detection. Use text common to the Vulkan and `pci.ids` names.
`NATIV64_GPU` on the extra line still overrides the chosen name.

Each card's driver keeps its shader cache in a folder of the title's own, inside `larp-cache`.
NVIDIA's driver uses `nvidia-glcache`. The launcher names it in `__GL_SHADER_DISK_CACHE_PATH`, sets
`__GL_SHADER_DISK_CACHE_SIZE` to 16 GiB and `__GL_SHADER_DISK_CACHE_SKIP_CLEANUP=1`. Mesa's
driver uses `mesa-cache`. The launcher names it in `MESA_SHADER_CACHE_DIR` and sets
`MESA_SHADER_CACHE_MAX_SIZE=16G`. Mesa's own limit is 1 GB, and NVIDIA's cache of this
title already holds 1.2 GB.

With NVIDIA chosen, the run's environment is the same as before this setting existed. With
AMD the run gets what the runs of 2026-12-01 used:

- `NATIV64_GPU` names the card.
- `VK_DRIVER_FILES` and `VK_ICD_FILENAMES` name Mesa's radv manifest in
  `/usr/share/vulkan/icd.d`, so the run sees no other Vulkan driver.
- `VK_LOADER_LAYERS_DISABLE` turns NVIDIA's Vulkan layers off.
- `DRI_PRIME` points Mesa at the matching AMD render node. The launcher prefers discrete
  graphics, then the largest `mem_info_vram_total`. It recognizes integrated graphics by the
  PCI device description or firmware label, not by which card drives the boot display.
  To specify the address yourself, set `card_amd_pci = "0000:05:00.0"` in `config.toml`.
- The `NVPRESENT_*` and `__GL_*` variables the settings would set are unset, such as Smooth
  Motion. A note in the box of differences names each one.

If the launcher finds no radv manifest, or no unique preferred AMD card of that name, it leaves
that variable out. The Play page shows the reason under Graphics card. The extra line
wins over these settings.

The Play page also warns when the chosen card is reached at less than full speed. It reads two
things from sysfs. Resizable BAR counts as off when the processor's window onto the card's memory
is under 4 GiB and smaller than the card's memory, for example 256 MiB on a 16 GiB card. Turn on
Resizable BAR and Above 4G Decoding in the firmware settings. A PCIe link counts as narrowed when
it runs on fewer lanes than the card can use, for example x4 in a slot wired for fewer lanes. The
link speed is not checked, because cards lower it while idle. The issue report lists both for
every card.

Each card needs its own prepare. The translated shaders of both cards stay side by side.
The pipeline library and vkd3d-proton's cache are one file each, and their owners start
them again when the card changes. So the first run after a switch of card is slower, even
after a prepare. When a prepare the launcher started ends with everything done, the
launcher writes the card it was for into `prepare-card.txt` in the engine's cache folder.
If that card is not the chosen one, the Play page says the last prepare was for another
card. With no such file, the last prepare counts as NVIDIA's, because every prepare before
this setting was for the RTX 5090. The larp base's own stamp also names the card, and the
launcher checks it too.

Under vkx the prepare's stamp also records the runner's shader translator. A rebuild with
the same translator can still use the cache, so the Play page stays ready. A build with a
different translator can't, so the Play page asks you to prepare again.
Until you do, the first runs freeze while their shaders compile. Stamps and runners from
before this check fall back to comparing the runner's size and date.

`--card nvidia` or `--card amd` saves the choice from the command line.

All built-in profiles use the older descriptor path by default.
On the older path the stock builds take at most 1,000,000 views in a
heap, which is what the larp base asks for. Under "vkd3d-proton build", `prefix-bigheap` and
`prefix-v32-bigheap` take 2^22 views.

## Built-in profiles

Choose your card and output size. A name without a suffix leaves Upscaler
at Off: the title uses its own upscaler unless you override it in the environment.
For full resolution with the title's anti-aliasing, choose the matching `native` profile:
NVIDIA 1080p native, NVIDIA 1440p native, AMD 1080p native or AMD 1440p native.
Each changes only `LARP_NATIVE_RENDER` from the plain profile. The GPU draws 2.25 times
as many scene pixels. There is no 4K native profile. With the TAA2 scale patched to 1.0,
any render larger than 2560x1440 smears textures across the screen: 4K native at
3840x2160 does, with or without Smooth Motion, and so does 3440x1440 ultrawide. Stock 4K
renders 2560x1440 and is clean, as are 4K DLSS and 4K FSR. The cause is not found yet;
something in the title probably stays sized for a 2560x1440 render.
To help find it, **Pool check** (`LARP_POOL_CHECK=1`, Advanced, Diagnostics) logs reads of
shared render targets that nothing wrote this frame or that another target on the same
memory overwrote. Turn it on for a 4K native test run only.
The three AMD FSR profiles select FSR 4 (experimental) and fall back to FSR 3.1 if the FSR 4 (experimental) files are not installed.

| Output | Title's upscaler | DLSS or FSR | DLSS or FSR render size |
| --- | --- | --- | --- |
| 1920x1080 | NVIDIA 1080p, AMD 1080p | NVIDIA 1080p DLSS, AMD 1080p FSR | Native, 1920x1072 on the 16-pixel grid |
| 2560x1440 | NVIDIA 1440p, AMD 1440p | NVIDIA 1440p DLSS, AMD 1440p FSR | Quality, 1712x960 |
| 3840x2160 | NVIDIA 4K, AMD 4K | NVIDIA 4K DLSS, AMD 4K FSR | Quality, 2560x1440 |

All eighteen open fullscreen with a 60 fps cap and the same audio settings. AMD selects Mesa
and its shader cache. NVIDIA selects the NVIDIA driver cache. Smooth Motion stays off.
Sharpening, the DLSS model and frame generation keep their defaults. None of the eighteen
has been played. The DLSS and FSR scale choices come from a CPU-bound 1080p run on the
RTX 5090. At about 50 fps, the GPU needed only 2 ms per frame.

Frame captures, write-watch history, vkd3d-proton fault reports and the hang watcher are
off by default, including in all play profiles.

Linux chooses which CPUs run the title's threads. To use the CPU masks the title asks for,
turn on **Apply the title's thread affinity** (`NATIV64_THREAD_AFFINITY=1`). This does not
change thread priorities.

**Processors the game sees** (`NATIV64_CPU_LIMIT`) sets how many processors the game is told
about. The default is all of this PC's processors but one, at most 31, the most the game's
processor mask can take; 16 ran about a fifth slower at 1440p. Pick another count or type one
from 1 to 31.

**Fixes from the shared port** on the Sound and game page: frame-rate fixes, water steps at
30 Hz, GI probe budgets that follow frame time, a render thread that wakes on the GPU's
signal and a skipped per-frame cache flush are on unless you turn them off. **Game bug fixes**
(19 fixes for bugs the console version also has) is off in a fresh launcher and on in every
larp built-in profile. Each larp profile writes all six out, so loading one turns them back on.
In vkx, Game bug fixes is the only one of the six, and it stays off until you turn it on. Six of
the fixes are for weather that stands still for days of the game's clock, or turns over at
once, after a mission hands it back to the forecast, and for weather values that jumped to the
next weather instead of blending.

The four `native` profiles also hold up to 6 GB of released textures
(`LARP_HOLD_RELEASED_MB=6144`, default 2 GB). In a 1440p native run with texture flashing,
larp turned down 36,718 holds at the 2 GB cap. A cap you give is not scaled to the card, but
the hold still lets textures go when the card runs short of memory. The diagnostics profiles
turn on **Pool check**.

A built-in profile cannot be deleted or changed from the launcher. If you save a preset
under a built-in's name, your preset takes its place in the list. Delete yours and the
built-in comes back.

The profiles are in `launcher/nativ64_launcher/profiles.toml`. A profile can start from another
profile or from a preset of yours. It overrides individual settings and can append extra
variables. A comment above each value or group of values says where it comes
from and how sure it is. A test checks every name and value against the settings table.

### vkx profiles

On Radeon, select **vkx** on Play. Choose `vkx AMD 1080p`, `vkx AMD 1440p`
or `vkx AMD 4K`, click **Load**, then **Prepare**. These profiles select AMD, use Translated
shaders at native resolution, and cap the frame rate at 60. Compute batching stays on, as on
every card. Start at 1080p. We tested the Radeon path on an RX 9070 XT
with Mesa RADV 26.3.2. For detailed logs, use `vkx AMD diagnostics` at 1440p.

With vkx, choose **FSR 3.1** or **FSR 4 (experimental)** under **Graphics > Upscaler**.
Both work with Translated shaders. FSR 4 (experimental) falls back to FSR 3.1 if the model files or required
driver features are missing. Leave **Upscaler render scale** at Default for Quality.

**Intel XeSS** appears when the runner recognizes `libxess.dll` in `lib/xess/` or
`$XDG_DATA_HOME/nativ64/xess/`. If XeSS cannot process a frame, vkx falls back to
FSR 3.1. The performance overlay shows the selected upscaler as pending until the first
frame uses it. After that it shows the upscaler that processed the frame.

Under **Frame interpolation**, **Motion 2x** uses depth and motion vectors.
**AMD FSR 2x** adds optical flow and requires a build with GPUOpen frame generation.
**Intel XeFG 2x** needs both `libxess_fg.dll` and `xefg-vulkan.bin` in `lib/xefg/`
or `$XDG_DATA_HOME/nativ64/xefg/`. The runner checks both files. If `XDG_DATA_HOME`
is unset, the default is `~/.local/share`.

**ANR FG (beta)** adds 2x through 6x interpolation on Radeon RX 5000 or newer and
GeForce RTX 30, 40 and 50 cards. It is off by default. RTX 30 and 40 support remains
alpha. Leave Safe Vulkan Paths on. ANR FG V.B20 from Apex Neural Rendering is part of
the package, in `lib/anr-fg/` beside the runner, so there is nothing to download.
Choose vkx, select FSR, XeSS, Radeon preset M or DLSS upscaling, then pick
**ANR FG 2x (beta)** under **Frame interpolation**. At 2x, vkx adds one frame per
rendered frame. At 6x it adds five. If the option is missing, check the selected card
and upscaler.

ANR runs without OptiScaler, Wine or a Radeon DLSS-G layer. It replaces DLSS-G for
that run. The frame-rate cap applies to rendered frames. **Space generated frames**
is off by default for ANR and DLSS-G. Try it if frames arrive in bursts. It can add
latency. The runner checks the DLL and every data file against
V.B20 and refuses anything else. To try another copy of V.B20, set `NATIV64_VKX_ANR_DIR`
to the absolute path of its `dlssg` folder before opening the launcher.

On Radeon, **DLSS preset M** and **DLSS-G 2x** require separate native components.
The launcher looks for `lib/d4r/` and `lib/radeon-fg/` beside the runner, each with a
`SHA256SUMS` file. Only use installations you trust. The launcher loads the Radeon
frame generation layer for Play only. A missing component hides its option.

Motion, AMD FSR, XeFG and Radeon DLSS-G use software pacing. XeFG also accepts DLSS upscaling.
Choosing XeFG switches off DLSS frame generation for that run. When vkx generates frames,
the launcher disables NVIDIA Smooth Motion without changing your saved choice. If controls
feel delayed, turn off both generators and check the rendered frame rate in History.
On supported Radeon drivers, AMD Anti-Lag 2 defaults to On when interpolation is off.

For a 3:2 or 16:10 display, choose a matching output under **Resolution**. **Minimap zoom**
changes the map inside the radar in 10% steps. Level 5 keeps the original zoom. Restart after
changing either. Keys you hold when the vkx window gets the keyboard, such as the Alt of
Alt+Tab, reach the game only after you release and press them again.

Press **Shift+F7** in vkx to start or stop recording frame times. Recording stops after 30 seconds.
Open **History > Performance** to compare rendered and total presented FPS, check for stutters
or export the intervals as CSV or JSON. These times measure submissions to the display queue, not monitor
scanout. **F7** alone still captures two frames of rendering details when Frame capture is on.

**Developer > Performance history** saves the last minute of presentation timings.
The recorder checkpoints about once a second. After 16 saved runs, move older histories
out of the performance folder to resume automatic recording. Manual recording still works.
Simulation-to-GPU timing does not measure the whole delay from input to the screen.

In **Help**, choose **Check for updates** to check stable releases. Select **Include
prereleases** to see those too. Downloads and installation are manual. On **Play**,
**Preview issue report** shows the report before you copy it. Opening the issue form sends
no log data. Review the log archive before attaching it yourself.

The vkx play profiles decode Opus audio on a worker thread. **Sound and game > Audio buffer**
defaults to 40 ms. Try 60 ms if sound crackles, or 30 ms to reduce audio delay.

Choose a native profile for 1080p, 1440p or 4K to compare image quality and input response
without an external upscaler. On Radeon the native profiles are `vkx AMD 1080p`,
`vkx AMD 1440p` and `vkx AMD 4K`. The launcher shows built-ins for your selected GPU
and filters out profiles that need unavailable XeSS, XeFG, GPUOpen or Radeon DLSS components.

| Goal | GeForce | Radeon |
| --- | --- | --- |
| Lower GPU load at 1080p | vkx 1080p DLSS | vkx AMD 1080p FSR 3.1 |
| 1440p Quality | vkx 1440p DLSS | vkx AMD 1440p FSR 4 (experimental) or XeSS |
| 4K from a 1080p scene | vkx 4K DLSS | vkx AMD 4K FSR 4 (experimental) |
| 4K from a 1440p scene | vkx 4K DLSS Quality | vkx AMD 4K XeSS |

Start without frame generation. If controls feel responsive, try a matching **FG 2x** profile.
NVIDIA frame generation requires RTX 40 or 50 series, so the DLSS FG profiles are listed only for
those cards, and the 4K 3x profile only for RTX 50.
RTX 30 cards can use the DLSS + XeFG or FSR 3.1 + FG profiles instead. Radeon also offers
XeSS + XeFG and experimental DLSS M + DLSS-G. Only one generator runs at a time.

The cap is 60 rendered frames per second, not a guaranteed frame rate. Profiles use Medium
except **vkx 4K DLSS Quality**, which uses High. **Menu and HUD scaling** defaults to On
for both AMD and NVIDIA at every resolution. Older saved presets can still select Off.
**vkx 1440p DLAA** runs at native scale with ray reconstruction. **vkx 1440p DLSS 5** also
needs the neural rendering file.

DLSS needs NVIDIA's DLSS libraries: `libnvidia-ngx-dlss.so` for upscaling, `libnvidia-ngx-dlssd.so` for ray
reconstruction and `libnvidia-ngx-dlssg.so` for frame generation. The NVIDIA driver does not include them. They
come with NVIDIA's DLSS SDK (github.com/NVIDIA/DLSS, folder `lib/Linux_x86_64/rel`). Copy them to
`/usr/share/nvidia/ngx`, or to a folder of your own and type that folder into **DLSS model search path**.
Without them vkx turns DLSS off for the run, says so in the log, and the game's own upscaler runs.

**GeForce RTX 30 and 40 series support is alpha in 1.5.6.** We reached gameplay on an
RTX 3060, but that test was not stable throughout. We need more reports from both generations.
Use the normal GeForce play profiles. With the automatic settings,
vkx uses Translated shaders, Safe Vulkan Paths and SDR. Safe Vulkan Paths stays on for these
cards. The checks that slow the game, such as the graphics state refresh, the indirect dispatch
guard and full breadcrumbs, come only with the **vkx RTX 30/40 diagnostics** profile, so use it
when you report a problem and a play profile otherwise. No special play profile is needed.

Keep Resizable BAR enabled if available. On GeForce RTX 30 and 40 series, vkx can use
system RAM for bulk uploads when the driver exposes only a small BAR. That can cost
performance and memory. Cards with full ReBAR keep the normal VRAM path. You do not need
to delete your shader cache.

For general troubleshooting use **vkx diagnostics** on NVIDIA or **vkx AMD diagnostics**
on Radeon. Both collect full breadcrumbs, resource and frame history, hardware probes,
memory checks and hang reports. The NVIDIA profile also enables GPU checkpoints.

Select **vkx** and **NVIDIA** to see both RTX 30/40 diagnostics profiles, even on a 50-series
card. For crashes, freezes, black screens or missing graphics, use **vkx RTX 30/40 diagnostics**
first. Reproduce the problem once and zip the logs on Play. This profile uses native 1080p
SDR without frame generation. It records full GPU breadcrumbs, NVIDIA checkpoints,
resource history, hardware probes and frame history. It also enables memory checks, indirect
validation, hang detection and optional F7 capture. No manual Extra variables are needed.

Use **vkx RTX 30/40 shader diagnostics** only if the first log is inconclusive or someone
asks for a shader trace. Run Prepare first, then repeat the same scene.
It adds descriptor, loop and sampler checks and requests Vulkan synchronization validation
where available. These checks can change the symptom, recompile shaders and use much more
RAM. If memory is tight, try Full breadcrumbs alone with your normal play settings.
Return to a play profile after collecting logs.

### Reporting a problem

Under larp, load `NVIDIA diagnostics` or `AMD diagnostics`
for your card and reproduce the problem. Both use the matching 1440p play settings.
They select the `prefix-diag2` build, turn on captures, write-watch history, the hang watcher
and extra logging.
Expect slower play and bigger logs. Send the run's `title.log`, or run
`nativ64-launcher --zip-logs` to package the latest run's logs without screenshots or saves.

The regular runner saves PNG frames. For render-target and operation dumps, build with
`--features larp-diagnostics --target-dir target/larp-diag` and set `NATIV64_RUN`
in the extra line to that runner's full path.

## Play, Stop and Check

The launcher opens on Play. The first row checks `MicrosoftGame.config` and the executable
it names. If a drive was disconnected, mount it and click **Check folder again**.
To change folders, use `--game-dir DIR` or edit `game_dir` in `config.toml` and reopen
the launcher. In the simple view, Play and Prepare stay off until the files are readable.

Graphics card offers Automatic or a saved vendor. Shaders tells you whether Prepare
has run for this card and runner. **Shader details** opens the Prepare page. Controller
shows the saved pad or Automatic. Detection runs only when you ask for it.

Play and Stop work from every page.

**Play** refuses to start while a run or a prepare is up. Otherwise it:

1. makes a run folder `~/.local/state/nativ64-launcher/nativ64-run-XXXXXX/`,
2. writes `run.env` there (what differs from the defaults, then the full environment),
3. starts the hang watcher, if it is on,
4. starts `run-native.sh` in the game folder, with its output in `title.log`.

The run keeps going if you close the launcher. When you open the launcher again, it finds
the run again.

The Play page shows the run time and the latest frame rate. **Show log** opens the
last lines of output.

**Stop** asks the game to close. If it does not, press **Force stop** to send SIGKILL.

**Check** runs the import check without opening a game window. Find it under
Settings > Advanced. It leaves you on the
same page and puts the output in the Play log.

The hang watcher starts checking for progress at vkx device startup or when larp starts
loading. After 20 seconds without progress, it records thread states and asks `gdb` for
stacks. If the system denies debugger access, the thread states are still useful. Look for
`stacks-1.txt` and `stacks-2.txt` in the run folder. The watcher's messages go to `watch.log`.

## Prepare page

Each engine has its own prepare, and the page follows the engine picked on the Play page.

### Under vkx

vkx's prepare builds the game's shaders into vkx's pipeline cache without starting the
game. It reads the game's own list of the shaders it builds at start (in `shaders.rpf`,
19,481 of them) and compiles each one on all processors but two. The game then loads them
from the cache instead of compiling them behind a black screen. On this PC a start with an
empty cache spent about 8 minutes loading, and a start with the cache a run had filled was in
the world after about 40 seconds.

The first prepare took 4 minutes 54 seconds and needed about 7 GB of memory. A prepare over a
full cache only checks and ends in a few seconds. Run it again after a driver update or after
clearing the cache folder (`~/.cache/nativ64/vkx-pipelines` unless
`NATIV64_VKX_PIPELINE_CACHE` names another).

Each vkx run records graphics pipeline descriptions in `pipelines.capture` beside the cache.
Run Prepare again after playing to reuse them. Prepare reads the executable name from
`MicrosoftGame.config` and checks that the capture matches. The log shows `captured_descriptions`
and `pipelines_guessed`. Stages the game hasn't used yet still need default settings.

The stamp is `prepare-stamp.txt` in the same folder. Under vkx, **Delete shader cache and
prepare again** deletes the compiled pipelines (`pipelines.bin.*`, including older builds'
copies), `vk_pipeline_cache.bin`, `samplers.bin`, the stamp and both drivers' shader caches,
then starts a Prepare. It keeps `pipelines.capture` and the lists of pipelines the game used, so
the Prepare rebuilds everything a run has seen. The confirmation lists each entry and its size.
It refuses while a run or a prepare holds the cache.

### Under larp

The larp prepare translates the title's shaders into the larp base's
shader cache ahead of a run and does not start the title, so the first run after a rebuild
translates nothing. It runs `nativ64-run --prepare` with the larp binary and the
environment the next run gets. It does not raise the frame rate, and it makes no pipelines.
The driver still builds them during the first run.

It reads the shaders from the game files (`shaders.rpf`, the executable and two DLLs). On
this PC that is about 26,000 containers. They took 73 seconds the first time, with the
files already in memory, and take under a second once they are translated. A shader that
fails is counted and named by its hash, and the prepare goes on.

Press **Prepare** to start. The bar follows the translation, the line under it gives the
counts, and the box shows the last lines of output. **Stop** lets the program finish the
item in hand and end. The cache stays usable, and the next prepare goes on from there.

Use **Delete shader cache and prepare again** only after a driver update or crash has damaged
the cache. Normal updates rebuild what changed. The confirmation lists the cache entries and
their size. Clearing them starts a fresh Prepare for the selected card.

Play is off while a prepare runs, and Prepare is off while a run is up. A line next to the
buttons says why. A prepare also stops by itself when a play run starts from elsewhere.

The program exits with 0 when it did everything, 3 when it failed, 4 when it was stopped
and 5 when it refused to start because a run or another prepare was up.

When a prepare ends with everything done, it writes `larp-cache/prepare-stamp.txt`. That
file names the binary by path, size and time, and the card it translated for. The Play page
shows a hint when the binary no longer matches the stamp, or when the last prepare was for
the other card (see "Graphics card").

To run it by hand from the game folder, give it a run's environment, for example the one
`--print-env` prints:

```
NATIV64_D3D12=larp NATIV64_GPU="RTX 5090" nativ64/target/larp/release/nativ64-run --prepare
```

## History page

Each run folder with a `title.log` is one row, newest first. The columns are: start time,
length, exit code, median frame rate in the front end and in the world, the world's
minimum and quartiles, whether a save was written, and what differed from the defaults.

A world frame is a frame-rate line with more than 500 draws. The front end is every
frame-rate line before the first world frame. "unknown" in the last column means the folder
has no `run.env`. Runs started by the old `play-run.sh` script have that script's older `run.env` format, which the page also reads.

The launcher reads the logs in the background. It caches each run's summary in
`~/.local/state/nativ64-launcher/launcher/history-cache.json` and reads a log again only
when its size or time changes. The run folders are in the run logs folder (see the
[Folders page](#folders-page)). "Open run folder" and "Open frames folder" open the run's
folders in the file manager.

## Saves page

The page reads from top to bottom: your saves, the editing tools, then backups. The folder
shown at the top is the one Play uses. If you set `XDG_DATA_HOME` in the extra environment
line, everything on this page uses that location. The usual folder is `~/.local/share/nativ64/`.
The page scrolls when the window is small.

### Your saves

The list shows the game's saves without changing any file. Gameplay saves are shown by
number (Save 1, Save 2 and so on), with the time they were written and their size. Settings
and anything else the game stores are grouped under Other data, folded by default. The list
never shows save names, labels or account folders, so a screenshot of it is safe to share.

The Status column gives the strongest thing the launcher can check:

- **Opens with your save key**: a save key is set up (see below) and this save decrypts with it.
- **Header checksum OK**: the file is complete, its header copies agree, and the checksum the
  game stores in the header matches.
- **Container consistent**: other data whose file and size fields agree.
- Anything else names the first problem found. Keep a backup before you try to load that save.

None of these proves the game will load a save: the game also checks a signature at the end
of each save that the launcher cannot check. The save number comes from the file and may not
match the slot's position in the game's load menu. If a run is up, the list can change while
the game saves.

The buttons beside the list:

- **Details** shows the chosen save's sizes and the checks that passed.
- **Edit…** opens the chosen gameplay save in the save editor (see Editing below). It needs a
  save key. Double-clicking a gameplay save does the same.
- **Back up now** copies the whole save folder to a dated folder under `backups/`.
- **Open save folder** and **Open photos folder** open them in your file manager.
- **Refresh** reads the folder again.

**Show every file in the save folder** unfolds the raw listing: every file and folder as
stored, including ones the list above does not recognise.

### Editing (alpha)

These tools are new and have not been tested much. Back up your saves before you use them.

**The save editor** (Edit… beside the list) opens a gameplay save with your save key. It
decrypts and unpacks the save in memory and shows what is inside:

- **Known fields**: when the save was made, and whether Character 1's and Character 2's inventories are
  in it. Cash is an item in those inventories, but its item code isn't mapped yet.
- **All values**: every value in the save with its path and type. Type part of a path in the
  search box to narrow the list; it shows up to 2,000 rows at a time.

**Compare with…** on the Differences tab finds which value is which. The values have numbers
for names, so the editor can't label them. Save, change one thing in game (for example spend
some cash), save to another slot, then compare the two. The editor opens the other save
read-only and lists every value that differs, with both values side by side. A value that is in
only one of the two saves is listed as only here or only there. The search box narrows this list
too. Double-click a difference to find it in All values, where you can edit it. Two saves made
far apart differ in thousands of places, so compare saves made a minute apart.

A changed save has to carry the game's signature. The runner makes it with the game's own
signing code: it loads the game file without starting the game and signs the edited save. When
the window opens, the runner signs the chosen save again, and editing is turned on only if the
result matches the signature already in it. **Save as copy…** backs up the whole save folder,
checks that the edited save reads back with a valid signature, and writes it to a new slot. The
original is never changed. If the runner is missing or too old to sign, the window only reads
and says why: rebuild the runner. Cash isn't mapped yet, so use Edit in game for cash.

**Edit in game** changes your game through the game itself, not by editing save files.
Type the cash your character should have, click **Play** and load your save. A few seconds
after the save has loaded, the runner raises your cash to that amount. Save in the game
before you quit: the game then writes the new amount into the save.

- Only raising works. If you already have more, nothing changes.
- The limit is $1,000,000,000. Large amounts arrive in steps of $10,000,000. The runner reads
  your cash again after each step and stops if it does not match.
- The value is used by the next Play only. It is cleared once that run starts and is never
  stored on disk, so a later Play never repeats it. **Clear** drops it before that.
- It runs once per Play, in the first save you load. Loading another save in the same run
  does not change that one.
- It works without the Cheats switch, on the reviewed game version only. The run log has a
  `save edit:` line that says what happened.

**Save keys** shows whether the game's save key is set up. The game builds its key object
while it runs, so it is not in the game files. To open a save, the launcher combines that key
object with tables it reads from your copy of the game's executable. **Set up…** walks you
through capturing it once:

1. It offers a backup of your saves.
2. **Start the game** starts one vkx run with the capture switched on. Load any save, make
   one manual save, then quit. You play as usual; the launcher presses nothing for you.
3. When the game has closed, the guide reads that run's log and opens each gameplay save
   with the captured key. If at least one opens, the key is kept and the guide says **Keys
   verified**. A key that opens nothing isn't used: it is set aside in `save-keys` with the
   reason, and a key you had before stays.

With a kept key the row reads "Verified: opens N of M gameplay saves", and the list shows
**Opens with your save key** for each of them. **Check again** opens them again, for example
after the game saved. If a game update changes the key, the row says the key opens none of
your saves: run **Set up again…**.

The key is written to `save-keys` in the save folder, readable only by you. It stays on this
PC: log zips, issue reports, backups, restores and exports never include it, and the launcher
never sends it anywhere. The capture works with the vkx engine and this game version only.
The save key only reads saves. The signature on each save comes from the runner, not from
the key.

### Photos

Under vkx, a photo taken in the game's photo mode is saved as a PNG in
`<title>.photos` inside the save folder, named after the date and time it was taken.
**Open photos folder** opens it. vkx converts an HDR picture to an ordinary SDR PNG.
Backup, restore, import and export leave this folder alone. Under larp, photo mode still
reports that the photo could not be saved.

### Backups

The Backups list shows the dated copies made by **Back up now**, by a restore and by an
import. **Restore…** replaces the current saves with the chosen copy. Close the game
first. Restore asks for confirmation. It backs up the current saves, then moves the
originals into `.restore-old-*` in the save folder. If restore puts all the originals back, it removes the empty folder.
Otherwise, keep that folder until you have checked your saves.
If restore stops halfway, don't start the game. If the save folder previously
contained saves, choose the `before-restore` backup to get them back. If the backup
is missing, the notice shows where to look.
A full restore clears old partial restore notices for this folder. It does not
remove retained originals. If restore succeeds but the notice cannot be cleared,
the chosen saves are already in place. If the launcher cannot confirm completion
when you reopen it, it shows the safety backup path only if that backup is still
there and passes the same check as Restore. Otherwise it reports no usable backup
at the recorded location.

**Import saves…** and **Export saves…** sit beside the Backups list. They are described next.

### Import from larp, Victory or VictoryX

Close the game in every build. Open **Saves** and click **Import saves…**.
The launcher checks known locations first, then searches your home folder and mounted
drives. The progress bar shows the scan is running. Below it you can see which folder
the launcher is checking, how many it has checked and how many save sets it has found.

Results appear as the launcher finds them, newest first. Each row shows the build,
location, number of readable saves and last save time. A folder without a build name
shows all compatible builds. For versioned saves, the time comes from the last complete
manifest. You don't need a save ID.

1. Select a source as soon as it appears. You can preview it while the scan continues.
   **Cancel** stops the scan and keeps the results. **Scan again** starts a fresh search.
   To check a specific location, click **Choose folder…**. You can pick a Wine prefix,
   a Proton app folder, a build folder, `data`, the game's numbered folder or `saves`.
   If the prefix has several users or builds, pick the right source from the list.
2. Click **Preview import**. Check what will be added, replaced or kept. By default,
   the launcher keeps matching saves. To replace them, check **Replace matching saves
   after backing up** and preview again.
3. Click **Import**. The launcher stops any remaining scan, backs up your current saves
   and leaves the source alone.
   To undo the import, select the `before-import` backup and click **Restore…**.

The launcher checks Steam libraries, Proton, Wine, Bottles, Lutris and Heroic. It includes
Flatpak Steam and Bottles, `WINEPREFIX` and `STEAM_COMPAT_DATA_PATH`. It looks under
each user's `AppData/Local`, beside the game, in `LOCALAPPDATA` and in both Linux cache
locations, `XDG_CACHE_HOME` and `~/.cache`. It checks these folders:

| Build | Data folder | Custom location |
| --- | --- | --- |
| larp, including larp-xmem | `larp/data` | `LARP_DATA_DIR` |
| Victory | `victory/data` | `VICTORY_DATA_DIR` or `VICTORY_HOME/data` |
| VictoryX | `VictoryX/game/data` or the standalone runtime's `VictoryX/data` | `VICTORYX_DATA_DIR` |

The drive scan also looks for exported folders. Inside `.cache` it checks only
these builds' save locations.

The launcher uses `MicrosoftGame.config` to match the game and its default save folder.
It reads other configuration names from the source. A link in a chosen source can lead
outside that folder. Keep source, native saves and backups separate. Don't move folders,
change links or change mounts during import. The launcher rejects files that also belong
to the native game folder. It stops on a manifest over 16 MiB rather than using an older save.

### If an import stops

Import switches the entire `<exe stem>.gamesave` folder in one rename. It keeps the old
folder in a dated backup alongside copies of the other saves. If another program has a
bind mount of the old folder, the mount still points to the original files. Writing
through it changes the backup only if import moved the original folder into the backup.
A rename cannot cross filesystems or separate subvolumes. In that case, import copies
the backup before the switch. Writes through the mount do not change that copy.
Import keeps the original title folder under
`.import-original-*` on the save drive. The report gives both paths. Import and restore
refuse to move saves that contain another mount. If the backup folder is not writable,
import stops before replacing the current saves.

You can cancel while files are being copied. Once the switch begins, wait for the
result. "Backup available to Restore" names a backup you can choose on the Saves page.
If the report says "New saves installed" and gives a workspace path instead, keep that
folder. The previous title may be under `next` or `prior/<exe stem>.gamesave` there.
The launcher also lists `.import-work-*` folders after an interruption. A workspace
is not a backup you can select in Restore.

Play in this launcher shares the save lock. A game started another way does not.

### Export saves

Both engines in this launcher share the same saves. You don't need to export to switch
between them. To copy saves elsewhere, close the game and click **Export saves…**.

- larp, Victory and VictoryX use the same versioned containers. To export to a Wine
  or Proton prefix with one user, select the build and choose the prefix. This picks
  the data folder under `AppData/Local`. For VictoryX it uses `VictoryX/game/data`.
  To export to a standalone runtime or a custom location, pick the data folder itself.
  The launcher creates `<TITLEID>/saves` there, regardless of the build selected.
  You can bring that copy back with **Import saves…**.
- To keep the native files, choose **Save native containers as a ZIP…**. The ZIP holds
  this game's `.sav` files and `manifest.json` with the game ID, relative paths, sizes,
  modification times and SHA-256 checksums. It excludes backups and logs. A ZIP is for
  storage or tools that read native saves. It isn't a Victory sharing ZIP or a Restore backup.

Export never replaces an existing `saves` folder or ZIP. Pick a fresh destination outside
the native save folder. If several Wine users share a prefix, choose the correct user's
data folder or a new folder instead. Only save containers transfer. Separate local
storage and loose files from other builds aren't included.

### Save commands

Use `--game-dir DIR` if the launcher doesn't know where the game is.

```sh
nativ64-launcher --import-saves [--scan-deep]
nativ64-launcher --import-saves SRC --dry-run [--overwrite]
nativ64-launcher --import-saves SRC [--overwrite]
nativ64-launcher --export-saves DIR [--save-family larp|victory|victoryx]
nativ64-launcher --export-zip FILE.zip
nativ64-launcher --backup-saves
nativ64-launcher --list-backups
nativ64-launcher --restore-saves NAME
```

The first command lists known sources. Add `--scan-deep` to include the drive scan
that the window runs automatically. Preview with `--dry-run`, then omit it to import.
Use `--overwrite` on both commands to replace matching saves. Restore takes a name
from `--list-backups`. It backs up current saves first and does not prompt.

For a prefix, `--export-saves` defaults to larp. Use `--save-family victory` or
`--save-family victoryx` to write to the other build's folder instead.

Only use `--config ID` if two native providers differ only in case and you need to
pick the exact spelling. Repeat it for more providers. For older setups, `--config ~none`
maps the source's `default` folder to a provider without an ID. If the launcher reports
an outdated converter, rebuild the [larp runner](#graphics-engine).

## Folders page

This page shows where four groups of files live. You can move the three cache and log groups to
another folder or drive, and choose which folder the game uses for its saves:

| Row | Default | What a run gets |
| --- | --- | --- |
| vkx pipeline cache | `~/.cache/nativ64/vkx-pipelines` | `NATIV64_VKX_PIPELINE_CACHE=<folder>` (vkx only) |
| Driver shader caches | `~/.local/state/nativ64-launcher/larp-cache` | `__GL_SHADER_DISK_CACHE_PATH=<folder>/nvidia-glcache` or `MESA_SHADER_CACHE_DIR=<folder>/mesa-cache` |
| Run logs | `~/.local/state/nativ64-launcher` | Nothing. The launcher makes the `nativ64-run-*` folders and log zips there |
| Saves | `~/.local/share/nativ64` | `NATIV64_SAVE_DIR=<folder>` (both engines) |

Each row shows the folder in use, whether it is the default, a folder you chose, or one set in
the extra variables, plus its size and the free space on that drive. A folder set in the extra
variables wins over this page. Remove the line there to choose a folder here.

**Choose…** asks for a folder, then shows a review before anything happens. If the folder you
pick already holds other files, the launcher uses a new folder inside it (`vkx-pipelines`,
`driver-caches` or `nativ64-runs`). The review offers:

- **Copy the files there, then switch.** The launcher copies the files, reads every copy back
  and compares it with the original (SHA-256), and only then switches to the new folder. Cancel
  or an error before the switch leaves the old folder in use and removes the partial copy.
- **Start empty there.** Nothing is copied. Prepare and the next runs fill the new folder.
- **Use what is already there**, when the folder already holds this kind of data.

The old files stay where they were. **Remove old copy…** deletes exactly the files that were
copied away, after asking. Lock files and anything else in that folder stay. **Use default**
moves the group back the same way; run logs that are already in the default folder are kept.

The **Saves** row works differently: saves are never copied, moved or deleted from this page.
The saves folder holds the game's saves and photos, the files the game writes for itself, your
save keys and the save backups. Choosing a folder only changes which one the game and the Saves
page use from the next run. The review offers **Use the saves already there** when the folder
has saves, or **Start with no saves there** when it has none. If you pick an empty folder while
your old one has saves, the review and the page say so: those saves stay where they were, and
the game won't see them until you choose that folder again or click **Use default**. To bring
saves along, close the game and copy the old folder's contents into the new one yourself before
you choose it; the backups live inside the saves folder, so they don't follow on their own. A
folder you can't write to is refused.

Close the game and wait for Prepare to finish first. The page refuses to move anything while
either is running. If a chosen folder is missing at Play time (for example an unplugged drive),
Play and Prepare stop with a message instead of writing somewhere else. The choices are kept in
`~/.config/nativ64-launcher/folders.json`. With no file, or a row left at its default, runs get
the same variables as before. **Delete shader cache and rebuild** on the Prepare page clears the
driver caches in the folder chosen here.

## Files page

This page checks the game files against a checksum list at
`~/.local/state/nativ64-launcher/checksums/xbox-1.0.2.1.txt`. Each line is
`<sha256> <bytes> <path>`, with the path relative to the game folder. Lines starting with
`#` are comments. The launcher reads backslashes in paths as `/`. If the list is missing,
the Files page is hidden. The list stays on your computer and is not part of the repository.

- **Quick check** compares names and sizes, and takes a moment.
- **Full check** computes the SHA-256 of every file. It runs in the background at idle I/O
  priority, shows its progress, and stops when you press Cancel. For the whole title
  (about 224 GB) it takes a long time.

## Your user name in paths

The window never shows your home folder's path. `/home/<name>/…` reads `~/…` in the log
lines, the run folder, the differences and every other label, so a screenshot or a pasted
log does not carry your name. Your name as a folder of another path, such as
`/run/media/<name>/disk`, reads `user`. The log lines and messages that `--prepare`,
`--play`, `--stop` and `--check` print are masked the same way.

The files are not changed: `title.log`, `run.env` and the prepare log on disk keep the real
paths, and so do `--print-env` and the run folder `--play` prints, because other programs
read those. Mask a log file yourself before you send it, for example with
`sed "s#$HOME#~#g" title.log`.

## Files the launcher uses

| Path | What it holds |
| --- | --- |
| `~/.local/state/nativ64-launcher/victory-settings.txt.imported` | Original settings file after import |
| `~/.config/nativ64-launcher/settings.json` | All launcher switch values and extra variables |
| `~/.config/nativ64-launcher/presets.json` | larp's presets |
| `~/.config/nativ64-launcher/presets-vkx.json` | vkx's presets |
| `~/.config/nativ64-launcher/backup-before-engines/` | `settings.json` and `presets.json` as they were before the engines' separate lists |
| `~/.config/nativ64-launcher/config.toml` | Optional: game folder, vkd3d-proton folder, card names, the AMD card's address |
| `~/.config/nativ64-launcher/folders.json` | Folders chosen on the Folders page |
| `~/.local/state/nativ64-launcher/nativ64-run-*/` | One folder per run (unless the Folders page chose another run logs folder) |
| `~/.local/state/nativ64-launcher/launcher/` | The current run, the current prepare and its log (`prepare.log`, the one before in `prepare.log.1`), and the history cache |
| `~/.local/state/nativ64-launcher/larp-cache/` | The larp base's caches, the driver's cache (`nvidia-glcache` or `mesa-cache`); `prepare.lock`, `prepare-stamp.txt` and `prepare-card.txt` |
| `~/.local/state/nativ64-launcher/larp-settings.ini` | The larp base's own settings |
| `~/.local/share/nativ64/backups/` | Save backups |

## Tests

```
cd nativ64/launcher
QT_QPA_PLATFORM=offscreen python3 -m unittest discover -s tests
```

The tests never start the title or a real prepare. They use a fake run command, a fake
prepare program, fake binaries and temporary home folders.
