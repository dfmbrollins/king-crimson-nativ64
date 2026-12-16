//! The single-player Cheats page, shown as a page of vkx's F10 settings menu ([`init_vkx_menu`],
//! [`input`]). From larp-hle's settings menu (GPL-3.0-or-later), larp's settings pages and
//! settings file left out: under vkx the launcher and vkx's own menu own the settings.

mod bookmarks;
mod menu;

use std::path::PathBuf;
use std::sync::Mutex;

pub(crate) use menu::{clock_moved, clock_sampled, script_done, world_invalidated};
pub use menu::{BACK, CONFIRM, DOWN, LEFT, NEXT_PAGE, PREV_PAGE, RIGHT, TOGGLE, UP, input, is_open, menu_text};

struct State {
    /// Beside the bookmarks file (`cheats-bookmarks.ini` in the same folder).
    path: PathBuf,
    book: Option<Result<bookmarks::Book, String>>,
    last_position: Option<super::cheats::Position>,
    menu: menu::Menu,
}

static STATE: Mutex<Option<State>> = Mutex::new(None);

fn state() -> std::sync::MutexGuard<'static, Option<State>> {
    STATE.lock().unwrap_or_else(|e| e.into_inner())
}

/// The Cheats page, its lines published through `send` (vkx's menu text). The bookmarks file
/// is read only when its row is opened.
pub(crate) fn init_vkx_menu(send: fn(&str)) {
    init_vkx_menu_at(crate::state_dir().join("settings.ini"), send);
}

/// [`init_vkx_menu`] with the bookmarks file (`cheats-bookmarks.ini`) beside `path`: a fresh,
/// closed page (the tests' way to start over in a folder of their own).
pub fn init_vkx_menu_at(path: PathBuf, send: fn(&str)) {
    *state() = Some(State { path, book: None, last_position: None, menu: menu::cheats_only(send) });
}
