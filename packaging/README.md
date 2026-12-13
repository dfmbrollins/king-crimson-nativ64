# nativ64 for Linux

**Version 1.5.6** runs an Xbox Series title directly on Linux. You supply the unpacked
game files. You don't need Wine, Proton, a VM or a source build.

**vkx is the default renderer on AMD Radeon and NVIDIA GeForce**. The launcher
keeps any engine you already chose. **GeForce RTX 30 and 40 series support is alpha.**
Please send [diagnostic logs](#reporting-a-problem), even if your run succeeds.

## Requirements

Use an x86-64-v3 CPU, a current graphics driver, Wayland or Xorg, and PipeWire or PulseAudio.
For vkx, check for Vulkan 1.4 and `VK_EXT_descriptor_heap`. Use Mesa RADV on Radeon.
We recommend 16 GB of VRAM and 32 GB of system RAM.

- **AppImage:** includes glibc, Python, PySide6, Qt and the Vulkan loader. Use FUSE 3 or
  launch with `--appimage-extract-and-run`.
- **Tarball:** needs glibc 2.44 or newer, a current Vulkan loader, Python 3.11 or newer and
  PySide6 for the launcher window. `ldd --version` shows your glibc version. The command
  line works without PySide6.

If the window won't open, run `./run.sh --self-check` from the unpacked folder. With the
AppImage, use `./nativ64-linux-1.5.6-x86_64.AppImage --self-check` instead. This checks
dependencies and lists detected graphics cards without reading game files.

## Quick start

1. Open the AppImage or run `./run.sh` in the unpacked folder. On **Play**, click
   **Choose game folder…** and select the folder containing `MicrosoftGame.config`.
2. Select **vkx (experimental)** and your **Graphics card**. Choose a profile and click **Load**.
   Start with `vkx AMD 1080p` on Radeon, `vkx 1440p DLSS` on RTX 50, or `vkx 1080p native`
   on RTX 30/40. If vkx doesn't work on your system, select **larp** and load a larp profile.
3. Open **Prepare** in the sidebar and click **Prepare** to build the shader cache. This is
   optional for normal play. Repeat after changing cards, drivers or shader sources.
4. Return to **Play** and click **Play**. The first launch can take several minutes while
   shaders and pipelines build.

The [profile guide](GUIDE.md#choosing-settings-for-your-hardware) compares native rendering,
upscaling and experimental frame generation. Custom shaders are available on RTX 50 only.
All other cards use Translated shaders. The release includes the upscaling and generation
runtimes except for the [DLSS 5 neural rendering file](GUIDE.md#dlss-5-neural-rendering-drop-in).

## Controls and settings

**Menu and HUD scaling** now defaults to **On: fit to screen** in every vkx profile.
This was called **4K interface** in 1.5.5. To get larger menus at 1080p or 1440p, choose
**Off: unscaled** under **Settings > Graphics > vkx (experimental)** and restart the game.
You don't need to rebuild the shader cache. See [Menu and HUD scaling](GUIDE.md#menu-and-hud-scaling).

- **F9** cycles the vkx performance overlay. **Shift+F7** records up to 30 seconds of frame
  timings. Open **History > Performance** to review or export the recording.
- Direct mouse camera defaults to On in vkx. Press **F10** to release the mouse. In larp,
  F10 opens the settings menu. Controller detection and feedback are under **Settings > Controls**.
- **Saves** imports saves from a Wine prefix. Preview the destination before replacing a save.
- **Owned products** starts empty. Enter only IDs for add-ons you own. The list stays local.
- **Help > Check for updates** checks stable releases by default. Installation is manual.
  Settings, saves and caches live [outside the installation](GUIDE.md#settings-caches-and-updates).

## Reporting a problem

**RTX 30/40:** select **vkx** and **NVIDIA** on Play, load `vkx RTX 30/40 diagnostics`,
run **Prepare**, then **Play**. Keep your shader cache. Try the same save or scene.
Use `vkx RTX 30/40 shader diagnostics` only for a follow-up and run Prepare again first.

For other vkx reports, load `vkx AMD diagnostics` on Radeon or `vkx diagnostics` on NVIDIA.
For larp, use `AMD diagnostics` or `NVIDIA diagnostics`.

Before starting another run, click **Zip logs for a report** on Play. Review the ZIP before
attaching it to an issue. Include the GPU model, driver, RAM, ReBAR status, time played and
what happened. The launcher doesn't upload logs. Return to a normal play profile afterwards.

See the [full guide](GUIDE.md), [known issues](GUIDE.md#known-issues),
[release notes](RELEASE-NOTES.md) and [licences](LICENSES.md). Run `./run.sh --help` for
command-line options.
