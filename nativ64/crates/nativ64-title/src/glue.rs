//! The title's build check and the single-player Cheats page's keys under vkx's F10 settings
//! menu. From larp's glue (GPL-3.0-or-later).

use nativ64::image_patch::Patcher;

/// The build every offset of this base names (larp's tables and the heartbeat below): the
/// title's PE `TimeDateStamp` and `SizeOfImage` of 1.0.2.1, as the earlier integration's
/// `ultrawide::BUILD`.
pub const BUILD: (u32, u32) = (0x6AF7_83D4, 0x0B06_D000);

/// The build of the image `patcher` holds: (PE `TimeDateStamp`, `SizeOfImage`) from its mapped
/// headers.
pub fn build_of(patcher: &Patcher) -> Option<(u32, u32)> {
    let u32_at = |rva: u32| patcher.bytes(rva, 4).map(|b| u32::from_le_bytes(b.try_into().unwrap()));
    let pe = u32_at(0x3c)?;
    (patcher.bytes(pe, 4)? == b"PE\0\0").then_some(())?;
    Some((u32_at(pe + 8)?, u32_at(pe + 0x50)?))
}

/// Whether the image `patcher` holds is [`BUILD`]; why not otherwise.
pub fn check_build(patcher: &Patcher) -> Result<(), String> {
    match build_of(patcher) {
        Some(BUILD) => Ok(()),
        Some((stamp, image)) => Err(format!(
            "the title's build (stamp {stamp:#x}, image {image:#x}) is not 1.0.2.1 (stamp {:#x}, image {:#x})",
            BUILD.0, BUILD.1
        )),
        None => Err("the image has no PE headers to tell its build".into()),
    }
}

/// The settings menu's keys as evdev codes, and the menu's action of each (larp-hle's
/// keyboard, `LH/modules/gameinput.rs` `menu_input`, less F7: that is the capture key here).
pub const MENU_KEYS: [(u32, u32); 11] = {
    use crate::hle::settings as m;
    [
        (68, m::TOGGLE),     // F10
        (103, m::UP),        // Up
        (108, m::DOWN),      // Down
        (105, m::LEFT),      // Left
        (106, m::RIGHT),     // Right
        (28, m::CONFIRM),    // Enter
        (96, m::CONFIRM),    // keypad Enter
        (1, m::BACK),        // Escape
        (15, m::NEXT_PAGE),  // Tab
        (104, m::PREV_PAGE), // Page Up
        (109, m::NEXT_PAGE), // Page Down
    ]
};

#[derive(Default)]
struct MenuKeyboard {
    down: u32,
    /// Keys already down when focus entered. None can start a menu action until released.
    wait_release: u32,
    unfocused: bool,
}

impl MenuKeyboard {
    fn held(&mut self, event: nativ64_gpu::wsi::KeyEvent) -> Option<u32> {
        use nativ64_gpu::wsi::KeyEvent;
        match event {
            KeyEvent::Focus(front) => {
                self.down = 0;
                self.wait_release = 0;
                self.unfocused = !front;
                return Some(0);
            }
            KeyEvent::Held(code) => {
                let i = MENU_KEYS.iter().position(|&(c, _)| c == code)?;
                self.wait_release |= 1 << i;
                return None;
            }
            KeyEvent::Key { code, down } => {
                let i = MENU_KEYS.iter().position(|&(c, _)| c == code)?;
                let bit = 1 << i;
                if !down {
                    self.down &= !bit;
                    self.wait_release &= !bit;
                } else if !self.unfocused && self.wait_release & bit == 0 {
                    self.down |= bit;
                }
            }
        }
        Some(MENU_KEYS.iter().enumerate().filter(|&(i, _)| self.down & (1 << i) != 0)
            .fold(0, |all, (_, &(_, a))| all | a))
    }
}

/// Install the vkx-only view of the existing single-player cheat page.
pub fn start_vkx_menu(send: fn(&str)) -> bool {
    if !crate::hle::cheats::active() || !nativ64::gameinput::set_keyboard_taken(crate::hle::settings::is_open) {
        return false;
    }
    crate::hle::settings::init_vkx_menu(send);
    true
}

/// The cheats' keys under vkx, with the larp menu's edge tracking. vkx's F10 settings menu opens and
/// closes the page ([`vkx_cheats_open`]); F11, the mouse release, always goes on. Swallow key presses
/// while open, including the closing press, but allow releases to clear gameplay keys that were
/// already held on entry.
pub fn vkx_menu_key(event: nativ64_gpu::wsi::KeyEvent) -> bool {
    use nativ64_gpu::wsi::KeyEvent;
    use crate::hle::settings;
    static MENU: std::sync::LazyLock<std::sync::Mutex<MenuKeyboard>> = std::sync::LazyLock::new(Default::default);
    let was_open = settings::is_open();
    let menu_event = match event {
        KeyEvent::Key { code: 87, .. } | KeyEvent::Held(87) => return false,
        other => other,
    };
    let held = MENU.lock().unwrap_or_else(|e| e.into_inner()).held(menu_event);
    if let Some(held) = held { settings::input(held, held != 0); }
    matches!(event, KeyEvent::Key { down: true, .. }) && (was_open || settings::is_open())
}

/// vkx's F10 menu showed (`true`) or left its Cheats page: the cheats open or close to match.
pub fn vkx_cheats_open(open: bool) {
    use crate::hle::settings;
    if open != settings::is_open() {
        settings::input(settings::TOGGLE, true);
        settings::input(0, false);
    }
}

/// A key on vkx's Cheats page ([`vkx_menu_key`]); whether the page is still open (Escape on its
/// first level closes it, and vkx's menu with it).
pub fn vkx_cheats_key(event: nativ64_gpu::wsi::KeyEvent) -> bool {
    vkx_menu_key(event);
    crate::hle::settings::is_open()
}
