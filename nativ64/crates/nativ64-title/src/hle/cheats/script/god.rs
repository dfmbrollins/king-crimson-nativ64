//! God mode and vehicle god mode, two switches of the Cheats page. On the script tick the title's
//! own `SET_ENTITY_INVINCIBLE` (handler +0x3c14370: the entity's two cells and a flag) makes the
//! player, or the vehicle the player is using, invincible, again every few ticks so that a new
//! player (a death, a switch) or another vehicle gets it too. Turning a switch off makes what it
//! held mortal again. The idea and the cadence are PengVIn's mod menu (GPL-3.0); the handler's
//! bytes, id and unwind entry were read again in the title.

use super::moves::Entity;
use super::weather::{Native, call};
use super::{Bindings, Native as Bound};
use std::sync::OnceLock;
use std::sync::atomic::{AtomicBool, Ordering};

pub(crate) const SET_ENTITY_INVINCIBLE: Native = Native {
    name: "SET_ENTITY_INVINCIBLE", entry: 0x3c1_4370, argc: 3,
    prefix: b"\x56\x57\x48\x83\xec\x38\x83\x79\x10\x00\x48\x89\xce\x78\x39",
    id_offset: 0x4d, id: 0x3bd9_0347_5a3c_78c9, pdata: 0xadb_b168, end: 0x3c1_43ca,
};

/// Script ticks between two calls for the player, and for the vehicle.
const PLAYER_TICKS: u32 = 60;
const VEHICLE_TICKS: u32 = 10;

/// The image's base once the handler matched.
static BASE: OnceLock<usize> = OnceLock::new();
pub(crate) static GOD: AtomicBool = AtomicBool::new(false);
pub(crate) static VEHICLE_GOD: AtomicBool = AtomicBool::new(false);

/// Binds the handler if it is the expected one.
pub(super) fn bind(base: usize, holds: impl FnMut(usize, &[u8]) -> bool) {
    if SET_ENTITY_INVINCIBLE.matches(holds) {
        let _ = BASE.set(base);
        eprintln!("nativ64-title: cheats: god mode and vehicle god mode available");
    } else {
        eprintln!("nativ64-title: cheats: god mode not available, the title's SET_ENTITY_INVINCIBLE is not the expected code");
    }
}

pub(super) fn bound() -> bool {
    BASE.get().is_some()
}

/// Flips a switch; whether it is on now.
pub(crate) fn toggle(switch: &AtomicBool) -> bool {
    !switch.fetch_xor(true, Ordering::AcqRel)
}

/// What one tick asks of the title: entities to make invincible (true) or mortal (false).
#[derive(Default)]
pub(super) struct Keeper {
    ticks: u32,
    /// The player was made invincible and not let go since.
    player: bool,
    /// The vehicle held invincible.
    car: Option<Entity>,
}

/// What the keeper needs from the world, so the cadence can be tested without the title.
pub(super) trait World {
    fn player(&self) -> Option<Entity>;
    fn vehicle(&self, player: Entity) -> Option<Entity>;
    fn exists(&self, e: Entity) -> bool;
    fn invincible(&self, e: Entity, on: bool);
}

impl Keeper {
    pub(super) fn tick(&mut self, w: &impl World, god: bool, vehicle_god: bool) {
        self.ticks = self.ticks.wrapping_add(1);
        if god {
            if !self.player || self.ticks % PLAYER_TICKS == 0 {
                if let Some(p) = w.player() {
                    w.invincible(p, true);
                    self.player = true;
                }
            }
        } else if self.player {
            if let Some(p) = w.player() { w.invincible(p, false); }
            self.player = false;
        }
        if vehicle_god {
            if self.car.is_none() || self.ticks % VEHICLE_TICKS == 0 {
                let car = w.player().and_then(|p| w.vehicle(p));
                if let Some(car) = car {
                    if let Some(old) = self.car.replace(car).filter(|&old| old != car) {
                        self.release(w, old);
                    }
                    w.invincible(car, true);
                }
            }
        } else if let Some(old) = self.car.take() {
            self.release(w, old);
        }
    }

    fn release(&self, w: &impl World, car: Entity) {
        if w.exists(car) { w.invincible(car, false); }
    }
}

/// The world through the bound handlers, on the script tick.
pub(super) struct Title<'a> {
    pub(super) base: usize,
    pub(super) bindings: &'a Bindings,
}

impl World for Title<'_> {
    fn player(&self) -> Option<Entity> { self.bindings.ped() }
    fn vehicle(&self, player: Entity) -> Option<Entity> {
        if self.bindings.has(Bound::Vehicle) { self.bindings.vehicle(player) } else { None }
    }
    fn exists(&self, Entity([a, b]): Entity) -> bool {
        self.bindings.has(Bound::Exists) && self.bindings.call(Bound::Exists, &[a, b])[0] != 0
    }
    fn invincible(&self, Entity([a, b]): Entity, on: bool) {
        // SAFETY: the script tick; the handler matched at install.
        unsafe { call(self.base, &SET_ENTITY_INVINCIBLE, &[a, b, u64::from(on)]) };
    }
}

/// The base to call through, while bound.
pub(super) fn base() -> Option<usize> {
    BASE.get().copied()
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::cell::{Cell, RefCell};

    struct Fake {
        player: Cell<Option<Entity>>,
        car: Cell<Option<Entity>>,
        calls: RefCell<Vec<([u64; 2], bool)>>,
    }
    impl World for Fake {
        fn player(&self) -> Option<Entity> { self.player.get() }
        fn vehicle(&self, _: Entity) -> Option<Entity> { self.car.get() }
        fn exists(&self, _: Entity) -> bool { true }
        fn invincible(&self, e: Entity, on: bool) { self.calls.borrow_mut().push((e.0, on)); }
    }
    fn fake() -> Fake {
        Fake { player: Cell::new(Some(Entity([1, 0]))), car: Cell::new(None), calls: RefCell::new(Vec::new()) }
    }

    #[test]
    fn god_at_once_then_every_player_ticks_then_released() {
        let w = fake();
        let mut k = Keeper::default();
        k.tick(&w, true, false);
        assert_eq!(*w.calls.borrow(), [([1, 0], true)]);
        for _ in 1..PLAYER_TICKS { k.tick(&w, true, false); }
        assert_eq!(w.calls.borrow().len(), 2, "again at the cadence");
        w.player.set(Some(Entity([2, 0])));
        k.tick(&w, false, false);
        assert_eq!(w.calls.borrow().last(), Some(&([2, 0], false)));
        k.tick(&w, false, false);
        assert_eq!(w.calls.borrow().len(), 3, "let go once");
    }

    #[test]
    fn vehicle_god_follows_the_vehicle_and_lets_the_old_one_go() {
        let w = fake();
        let mut k = Keeper::default();
        k.tick(&w, false, true);
        assert!(w.calls.borrow().is_empty(), "on foot: nothing");
        w.car.set(Some(Entity([7, 0])));
        k.tick(&w, false, true);
        assert_eq!(*w.calls.borrow(), [([7, 0], true)]);
        w.car.set(Some(Entity([8, 0])));
        for _ in 0..VEHICLE_TICKS { k.tick(&w, false, true); }
        assert!(w.calls.borrow().contains(&([7, 0], false)));
        assert_eq!(w.calls.borrow().last(), Some(&([8, 0], true)));
        k.tick(&w, false, false);
        assert_eq!(w.calls.borrow().last(), Some(&([8, 0], false)));
    }

    #[test]
    fn toggle_says_the_new_state() {
        let s = AtomicBool::new(false);
        assert!(toggle(&s));
        assert!(!toggle(&s));
    }

    #[test]
    #[ignore = "reads the title's executable: cargo test -- --ignored"]
    fn handler_is_the_titles() {
        let path = std::env::var_os("NATIV64_TITLE_EXE").filter(|p| !p.is_empty()).unwrap_or_else(|| {
            std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../title.exe").into()
        });
        let data = std::fs::read(path).expect("the title's executable");
        let pe = nativ64_loader::Pe::parse(&data).unwrap();
        let holds = |rva: usize, bytes: &[u8]| {
            let rva = rva as u32;
            pe.sections.iter().find(|s| rva >= s.virtual_address && rva < s.virtual_address + s.raw_size).is_some_and(|s| {
                let o = (s.raw_offset + rva - s.virtual_address) as usize;
                data.get(o..o + bytes.len()) == Some(bytes)
            })
        };
        assert!(SET_ENTITY_INVINCIBLE.matches(holds));
    }

    #[test]
    fn handler_layout() {
        let n = &SET_ENTITY_INVINCIBLE;
        assert_eq!(n.prefix.len(), 15);
        assert!(n.end as usize > n.entry + n.id_offset + 8);
    }
}
