//! vkx's window as the title's (`vkx.h` 0.10): its SDL3 events go to nativ64's own input path,
//! the one nativ64's Wayland and X11 windows feed ([`nativ64_gpu::wsi::external`]): the same key
//! map, bindings and mouse capture, and close and focus as the title window's `WM_CLOSE` and
//! `WM_ACTIVATE`. The capture is vkx's relative mouse mode. Start the device with
//! [`crate::device::Config::input`] and set [`backend`] as nativ64's window backend.

use nativ64_gpu::wsi::external::{self, Event, Owner};

/// `VkxWindowEvent` of `vkx.h`.
#[repr(C)]
#[derive(Clone, Copy, Debug, Default)]
pub struct RawEvent {
    kind: u32,
    down: i32,
    code: u32,
    repeat: i32,
    x: f32,
    y: f32,
    dx: f32,
    dy: f32,
    whole: i32,
    width: u32,
    height: u32,
    window_width: u32,
    window_height: u32,
}

const KEY: u32 = 1;
const BUTTON: u32 = 2;
const MOTION: u32 = 3;
const WHEEL: u32 = 4;
const FOCUS: u32 = 5;
const POINTER: u32 = 6;
const VIEWPORT: u32 = 7;
const RELATIVE: u32 = 8;

unsafe extern "C" {
    fn vkx_window_pump(wait_ms: i32) -> i32;
    fn vkx_window_set_relative_mouse(on: i32) -> i32;
}

/// vkx's event, as nativ64's; `None` for a kind this does not know.
fn translate(e: &RawEvent) -> Option<Event> {
    let at = [f64::from(e.x), f64::from(e.y)];
    Some(match e.kind {
        KEY => Event::Key {
            usage: e.code,
            down: e.down != 0,
            repeat: e.repeat != 0,
        },
        BUTTON => Event::Button {
            button: e.code,
            down: e.down != 0,
            at,
        },
        MOTION => Event::Motion {
            at,
            rel: [f64::from(e.dx), f64::from(e.dy)],
        },
        WHEEL => Event::Wheel {
            at,
            notches: f64::from(e.dy),
            whole: e.whole != 0,
        },
        FOCUS => Event::Focus(e.down != 0),
        POINTER => Event::Pointer(e.down != 0),
        VIEWPORT => Event::Viewport {
            content: (e.width, e.height),
            rect: [
                f64::from(e.x),
                f64::from(e.y),
                f64::from(e.dx),
                f64::from(e.dy),
            ],
        },
        RELATIVE => Event::Captured(e.down != 0),
        _ => return None,
    })
}

type MenuKey = fn(nativ64_gpu::wsi::KeyEvent) -> bool;
static MENU_KEY: std::sync::OnceLock<MenuKey> = std::sync::OnceLock::new();

pub fn set_menu_key(handler: MenuKey) -> bool { MENU_KEY.set(handler).is_ok() }

unsafe extern "C" {
    fn vkx_set_menu_text(text: *const u8, bytes: u32);
}

pub fn menu_text(text: &str) {
    // SAFETY: vkx copies the snapshot during this call. No borrowed text survives it.
    unsafe { vkx_set_menu_text(text.as_ptr(), text.len() as u32) };
}

unsafe extern "C" {
    fn vkx_notice_show(text: *const std::ffi::c_char, duration_ms: u32);
}

/// Lines over the game (newline between them) for `duration_ms` (vkx 0.52), in place of earlier
/// ones; an empty text takes them away. A NUL in `text` ends the line there.
pub fn notice_show(text: &str, duration_ms: u32) {
    let line = text.split('\0').next().unwrap_or("");
    let Ok(line) = std::ffi::CString::new(line) else { return };
    // SAFETY: vkx copies the text during the call.
    unsafe { vkx_notice_show(line.as_ptr(), duration_ms) };
}

type PageText = fn(&str) -> bool;
static PAGE_TEXT: std::sync::OnceLock<PageText> = std::sync::OnceLock::new();

unsafe extern "C" {
    fn vkx_menu_host_text(text: extern "C" fn(*const std::ffi::c_char, u32)) -> i32;
    fn vkx_menu_text_input(on: i32);
}

extern "C" fn page_text(text: *const std::ffi::c_char, bytes: u32) {
    let Some(f) = PAGE_TEXT.get() else { return };
    if text.is_null() {
        return;
    }
    // SAFETY: vkx passes `bytes` bytes of UTF-8 that live during the call.
    let raw = unsafe { std::slice::from_raw_parts(text.cast::<u8>(), bytes as usize) };
    if let Ok(text) = std::str::from_utf8(raw) {
        f(text);
    }
}

/// The typed text of the host's page (`vkx_menu_host_text`, vkx 0.53): `text` gets it in the
/// keyboard's layout while [`menu_text_input`] is on. False with an older vkx or a text set already.
pub fn set_menu_text(text: PageText) -> bool {
    if crate::abi_version().1 < 53 || PAGE_TEXT.set(text).is_err() {
        return false;
    }
    // SAFETY: `page_text` lives for the whole run.
    unsafe { vkx_menu_host_text(page_text) == 0 }
}

/// Asks vkx's window for typed text (`true`) or ends it. vkx turns it on only while its menu
/// shows the host's page.
pub fn menu_text_input(on: bool) {
    // SAFETY: a plain flag; any thread.
    unsafe { vkx_menu_text_input(i32::from(on)) };
}

type PageOpen = fn(bool);
type PageKey = fn(nativ64_gpu::wsi::KeyEvent) -> bool;
static PAGE: std::sync::OnceLock<(PageOpen, PageKey)> = std::sync::OnceLock::new();

unsafe extern "C" {
    fn vkx_menu_host_page(
        title: *const std::ffi::c_char,
        open: extern "C" fn(i32),
        key: extern "C" fn(u32, i32) -> i32,
    ) -> i32;
}

extern "C" fn page_open(open: i32) {
    if let Some((f, _)) = PAGE.get() {
        f(open != 0);
    }
}

extern "C" fn page_key(usage: u32, down: i32) -> i32 {
    let Some((_, f)) = PAGE.get() else { return 0 };
    let code = external::evdev_of_usage(usage);
    i32::from(f(nativ64_gpu::wsi::KeyEvent::Key { code, down: down != 0 }))
}

/// A page of vkx's F10 settings menu that the host draws ([`menu_text`]) and drives
/// (`vkx_menu_host_page`, vkx 0.47): `open` when the page is shown or left, `key` with each of
/// its keys as nativ64's, returning whether the page is still open. False with an older vkx, a
/// page set already, or a refusal.
pub fn set_menu_page(title: &str, open: PageOpen, key: PageKey) -> bool {
    if crate::abi_version().1 < 47 || PAGE.set((open, key)).is_err() {
        return false;
    }
    let Ok(title) = std::ffi::CString::new(title) else { return false };
    // SAFETY: vkx copies the title during the call; the callbacks are plain functions.
    unsafe { vkx_menu_host_page(title.as_ptr(), page_open, page_key) == 0 }
}

unsafe extern "C" {
    fn vkx_menu_pad_key(usage: u32, down: i32, repeat: i32) -> i32;
    fn vkx_menu_is_open() -> i32;
}

fn pad_menu_open() -> bool {
    // SAFETY: no arguments.
    unsafe { vkx_menu_is_open() != 0 }
}

fn pad_menu_key(usage: u32, down: bool, repeat: bool) {
    // SAFETY: plain values; vkx queues the key for its window thread.
    unsafe { vkx_menu_pad_key(usage, i32::from(down), i32::from(repeat)) };
}

/// The gamepad drives the F10 settings menu (`vkx_menu_pad_key`, vkx 0.48): Start and View
/// together open and close it ([`nativ64::gameinput::set_pad_menu`]). False with an older vkx or
/// a menu set already.
pub fn set_pad_menu() -> bool {
    crate::abi_version().1 >= 48 && nativ64::gameinput::set_pad_menu(pad_menu_open, pad_menu_key)
}

/// vkx's `on_window_event`.
pub(crate) unsafe extern "C" fn on_event(e: *const RawEvent) {
    // SAFETY: vkx passes a valid event for the call.
    let Some(e) = (unsafe { e.as_ref() }) else {
        return;
    };
    if let Some(handler) = MENU_KEY.get() {
        use nativ64_gpu::wsi::KeyEvent;
        if e.kind == FOCUS {
            handler(KeyEvent::Focus(e.down != 0));
        } else if e.kind == KEY && e.repeat == 0 {
            let code = external::evdev_of_usage(e.code);
            if handler(KeyEvent::Key { code, down: e.down != 0 }) { return; }
        }
    }
    if let Some(ev) = translate(e) {
        external::event(ev, (e.window_width, e.window_height));
    }
}

/// vkx's `on_window_close`: the title's window gets `WM_CLOSE`.
pub(crate) unsafe extern "C" fn on_close() {
    external::event(Event::Close, (0, 0));
}

/// Hands out the window's pending events (on the thread that started the device; elsewhere
/// nothing, as SDL wants).
pub fn pump() {
    static ELSEWHERE: std::sync::Once = std::sync::Once::new();
    // SAFETY: no arguments to hold.
    if unsafe { vkx_window_pump(0) } == 0 {
        ELSEWHERE.call_once(|| {
            eprintln!(
                "nativ64-vkx: the title reads its window messages on another thread than the one that \
                 started vkx: the window's events are not pumped there (SDL wants its own thread)"
            )
        });
    }
}

fn set_relative(on: bool) {
    // SAFETY: a plain value.
    unsafe { vkx_window_set_relative_mouse(i32::from(on)) };
}

/// nativ64's window backend for vkx's window (`nativ64::windowing::set_backend`).
pub fn backend() -> Box<dyn nativ64::windowing::WindowBackend> {
    external::install(Owner { pump, set_relative })
}

#[cfg(test)]
pub(crate) mod tests {
    unsafe extern "C" {
        fn vkx_window_test_cursor_visible() -> i32;
        fn vkx_window_test_push(
            kind: u32,
            down: i32,
            code: u32,
            x: f32,
            y: f32,
            dx: f32,
            dy: f32,
        ) -> i32;
    }

    pub(crate) fn cursor_visible() -> bool {
        // SAFETY: no arguments.
        unsafe { vkx_window_test_cursor_visible() != 0 }
    }
    pub(crate) fn push(kind: u32, down: bool, code: u32, at: [f32; 2], d: [f32; 2]) -> i32 {
        // SAFETY: plain values.
        unsafe { vkx_window_test_push(kind, i32::from(down), code, at[0], at[1], d[0], d[1]) }
    }
    pub(crate) const CLOSE: u32 = 100;
    pub(crate) const K_KEY: u32 = super::KEY;
    pub(crate) const K_BUTTON: u32 = super::BUTTON;
    pub(crate) const K_MOTION: u32 = super::MOTION;
    pub(crate) const K_FOCUS: u32 = super::FOCUS;
}

#[cfg(test)]
mod window_tests {
    use super::tests::*;
    use nativ64::gameinput;
    use nativ64::windowing::{WM_ACTIVATE, WM_CLOSE};

    #[test]
    fn direct_camera_drains_relative_motion_without_a_stick_tail() {
        use super::{external, Owner, RawEvent};
        use gameinput::mnk::{self, Seat, Title};
        // Enabling direct input is process-wide and permanent.
        const CHILD: &str = "NATIV64_VKX_DIRECT_MOUSE_CHILD";
        if std::env::var_os(CHILD).is_none() {
            let out = std::process::Command::new(std::env::current_exe().unwrap())
                .args(["--exact", "window::window_tests::direct_camera_drains_relative_motion_without_a_stick_tail"])
                .env(CHILD, "1").output().unwrap();
            assert!(out.status.success() && String::from_utf8_lossy(&out.stdout).contains("1 passed"), "{out:?}");
            return;
        }
        let owner = Owner { pump: || {}, set_relative: |_| {} };
        let mut b = external::install_with(owner, true, None);
        b.on_create(0x1_0000, 1280, 720, "test");
        let send = |kind, down, code, dx, dy| {
            let e = RawEvent { kind, down, code, dx, dy, window_width: 1280, window_height: 720, ..Default::default() };
            // SAFETY: the event is live for the callback.
            unsafe { super::on_event(&e) };
        };
        assert!(mnk::enable(mnk::Config::default()));
        let pull = || mnk::camera_pull(Title::Playing { seat: Seat::None, wheel: false }, 1);
        send(K_FOCUS, 1, 0, 0., 0.);
        pull();
        send(K_BUTTON, 1, 1, 0., 0.);
        send(super::RELATIVE, 1, 0, 0., 0.);
        assert!(gameinput::keyboard_mouse().mouse_captured);
        for dx in [17., -17., 0.] {
            send(K_MOTION, 0, 0, dx, 0.);
            assert_eq!(pull(), (f64::from(dx), 0.));
            assert_eq!(gameinput::keyboard_mouse().mouse_speed, (0., 0.));
        }
        send(K_MOTION, 0, 0, 10., 4.);
        send(K_FOCUS, 0, 0, 0., 0.);
        assert_eq!(pull(), (0., 0.));
        assert!(!gameinput::keyboard_mouse().mouse_captured);
        b.on_destroy(0x1_0000);
    }

    /// SDL events pushed at vkx's hidden window (`SDL_PushEvent`) reach gameinput's state
    /// through nativ64's own input path, and a close request reaches the title's window as
    /// `WM_CLOSE`. Needs a display (a hidden SDL window) and the GPU:
    /// `NATIV64_VKX_WINDOW_TEST=1 cargo test -p nativ64-vkx window_events -- --ignored`, alone
    /// (one device per process).
    #[test]
    #[ignore = "needs a display and the GPU; run alone"]
    fn window_events_reach_gameinput_through_nativ64s_input() {
        if std::env::var_os("NATIV64_VKX_WINDOW_TEST").is_none() {
            eprintln!("skipped: set NATIV64_VKX_WINDOW_TEST=1");
            return;
        }
        let _lock = crate::TEST_LOCK.lock().unwrap_or_else(|e| e.into_inner());
        crate::memory::start(&crate::memory::Config {
            title_budget: "stock".into(),
            trace_vm: false,
        })
        .unwrap();
        crate::device::start(&crate::device::Config {
            window: crate::device::Window::Hidden,
            title: "vkx window test".into(),
            input: true,
            ..crate::device::Config::default()
        })
        .unwrap();
        let mut b = super::backend();
        b.on_create(0x1_0000, 1280, 720, "title");
        let msgs = |b: &mut Box<dyn nativ64::windowing::WindowBackend>| -> Vec<u32> {
            b.poll_events().iter().map(|m| m.message).collect()
        };
        // Focus, then W and Enter (SDL scancodes, which are HID usages).
        assert_eq!(push(K_FOCUS, true, 0, [0.; 2], [0.; 2]), 1, "SDL_PushEvent");
        assert_eq!(msgs(&mut b), [WM_ACTIVATE]);
        push(K_KEY, true, 26, [0.; 2], [0.; 2]);
        push(K_KEY, true, 40, [0.; 2], [0.; 2]);
        msgs(&mut b);
        let st = gameinput::keyboard_mouse();
        eprintln!("after W and Enter: {st:?}");
        assert_eq!(st.axes.left_y, 1.0, "W: the left stick up");
        assert_eq!(st.buttons & gameinput::A, gameinput::A, "Enter: A");
        push(K_KEY, false, 40, [0.; 2], [0.; 2]);
        push(K_KEY, false, 26, [0.; 2], [0.; 2]);
        msgs(&mut b);
        assert_eq!(gameinput::keyboard_mouse().axes.left_y, 0.0);
        // A left click asks for the capture; vkx applies the relative mouse mode at the next pump
        // and says whether it holds (a hidden window may refuse it).
        push(K_BUTTON, true, 1, [100., 100.], [0.; 2]);
        push(K_BUTTON, false, 1, [100., 100.], [0.; 2]);
        msgs(&mut b);
        msgs(&mut b);
        let captured = gameinput::keyboard_mouse().mouse_captured;
        eprintln!("relative mouse mode on a hidden window: {captured}");
        if captured {
            push(K_MOTION, false, 0, [100., 100.], [30., 0.]);
            msgs(&mut b);
            assert!(
                gameinput::keyboard_mouse().mouse_speed.0 > 0.0,
                "relative motion turns the stick"
            );
            push(K_KEY, true, 68, [0.; 2], [0.; 2]); // F11
            msgs(&mut b);
            assert!(
                !gameinput::keyboard_mouse().mouse_captured,
                "F11 lets the mouse go"
            );
            push(K_KEY, false, 68, [0.; 2], [0.; 2]);
        }
        // nativ64's cursor rule (NATIV64_CURSOR unset: hidden over the game), outside the relative mode.
        msgs(&mut b);
        if !gameinput::keyboard_mouse().mouse_captured {
            assert_eq!(cursor_visible(), !nativ64_gpu::wsi::hide_cursor_over_game());
        }
        // The user closes the window: WM_CLOSE to the title's window.
        assert_eq!(push(CLOSE, true, 0, [0.; 2], [0.; 2]), 1);
        assert!(msgs(&mut b).contains(&WM_CLOSE));
        b.on_destroy(0x1_0000);
    }
}
