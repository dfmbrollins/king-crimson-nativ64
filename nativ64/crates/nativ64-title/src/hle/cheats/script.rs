//! Runs synchronously inside a title VM handler, before forwarding. Nothing
//! here installs title TLS or retains a script pointer across calls.
mod moves;
pub(crate) mod god;
pub(crate) mod weather;
use super::*;
use crate::tables::cheats::script::{DISPLACED, HANDLERS, Native};
use std::collections::{BTreeMap, VecDeque};
use std::sync::atomic::{AtomicU64, AtomicUsize};

#[repr(C)]
struct Context {
    args: *mut u64,
    ret: *mut u64,
    argc: i32,
    retc: i32,
}

type Handler = unsafe extern "win64" fn(*mut Context);
#[repr(align(16))]
struct Cells<const N: usize>([u64; N]);

struct Bindings { base: usize, mask: u32 }
static BINDINGS: OnceLock<Bindings> = OnceLock::new();
/// The image's base once both weather handlers matched ([`weather`]).
static WEATHER: OnceLock<usize> = OnceLock::new();
/// The weather to start each world with (`NATIV64_WEATHER`), read at install.
static START_WEATHER: OnceLock<Option<usize>> = OnceLock::new();
/// A weather picked on the Cheats page, for the world it was picked in.
static WEATHER_PICK: Mutex<Option<(u64, weather::Weather)>> = Mutex::new(None);
/// The rain held while the player's Rain is forced, across loads ([`weather::RainHold`]).
static RAIN: Mutex<weather::RainHold> = Mutex::new(weather::RainHold { held: None, report: None });
/// Script ticks of a world, with its player, before the start weather is set: the world has
/// finished loading and its first scripts have run.
const START_AFTER: u32 = 150;
/// Script ticks after the start weather when the log says whether the world kept it.
const CHECK_AFTER: u32 = 1800;
static ORIGINAL: AtomicUsize = AtomicUsize::new(0);

impl Bindings {
    fn has(&self, n: Native) -> bool { self.mask & (1 << n as usize) != 0 }

    /// Only typed feature wrappers in this module can construct a call. Even
    /// void handlers get fresh writable result space. Entities occupy two cells.
    fn call(&self, n: Native, input: &[u64]) -> [u64; 4] {
        let binding = &HANDLERS[n as usize];
        assert!(self.has(n) && input.len() == binding.argc);
        let mut args = Cells([0; 9]);
        args.0[..input.len()].copy_from_slice(input);
        let mut ret = Cells([0; 4]);
        let mut ctx = Context { args: args.0.as_mut_ptr(), ret: ret.0.as_mut_ptr(),
            argc: input.len() as i32, retc: if matches!(n, Native::Frame | Native::Thread) { 1 } else { 4 } };
        let addr = if n == Native::Ped { ORIGINAL.load(Ordering::Acquire) } else { self.base + binding.entry };
        unsafe { std::mem::transmute::<usize, Handler>(addr)(&mut ctx) };
        ret.0
    }
}

/// DISPATCH holds the session stable for this tick, not the player or their seat.
struct Turn<'a> { bindings: &'a Bindings, hooked: &'a Hooked, expected: Player }

impl Turn<'_> {
    fn check(&self, mover: moves::Entity) -> Result<(), &'static str> {
        let current = || self.hooked.player() == Some(self.expected);
        if !current() { return Err("Pick cancelled: player changed."); }
        if self.bindings.mover() != Some(mover) { return Err("Pick cancelled: mover changed."); }
        // Resolving the occupied vehicle itself calls into the title.
        if !current() { return Err("Pick cancelled: player changed."); }
        Ok(())
    }

    fn mutate(&self, mover: moves::Entity, n: Native, args: &[u64]) -> Result<(), &'static str> {
        self.check(mover)?;
        self.bindings.call(n, args);
        Ok(())
    }

    fn repair(&self) -> Result<Outcome, &'static str> {
        let b = self.bindings;
        let Some(vehicle) = b.ped().and_then(|ped| b.vehicle(ped)) else {
            return Ok(note("Get in a vehicle first"));
        };
        let [a,b] = vehicle.0;
        self.mutate(vehicle, Native::Fixed, &[a,b])?;
        for setter in [Native::Engine, Native::Body, Native::Tank] {
            self.mutate(vehicle, setter, &[a,b,u64::from(1000f32.to_bits())])?;
        }
        self.mutate(vehicle, Native::Dirt, &[a,b,0])?;
        Ok(note("Vehicle repaired."))
    }
}

impl Bindings {
    fn cash(&self) -> Option<u32> {
        let ped = self.ped()?;
        let inv = self.call(Native::Inventory, &ped.0)[0] as u32;
        if inv == u32::MAX { return None; }
        let mut zero = Cells([0u64; 8]);
        let mut guid = Cells([0u64; 8]);
        let mut record = Cells([0u64; 16]);
        let inv = u64::from(inv);
        if self.call(Native::Guid, &[inv, zero.0.as_mut_ptr() as u64, 0x7c407083, 0xf8248dc6, guid.0.as_mut_ptr() as u64])[0] == 0 { return None; }
        if self.call(Native::Item, &[inv, guid.0.as_mut_ptr() as u64, record.0.as_mut_ptr() as u64, 0])[0] == 0 { return None; }
        Some(record.0[0x30 / 8] as u32)
    }
}

/// Only called during loading, for the digest-checked mapped image, after
/// the session and reader hooks have succeeded. Feature subsets fail closed.
pub(crate) unsafe fn install(base: usize) {
    if !HOOKED.get().is_some_and(|h| h.verified_slot && h.transitions) { return; }
    let mask = HANDLERS.iter().filter(|b| b.matches(|r, bytes| unsafe { holds(base, r, bytes) }))
        .fold(0, |mask, b| mask | (1 << b.native as usize));
    let bindings = Bindings { base, mask };
    if ![Native::Ped, Native::Frame, Native::Thread].into_iter().all(|n| bindings.has(n)) { return; }
    bind_weather(base);
    god::bind(base, |r, bytes| unsafe { holds(base, r, bytes) });
    let addr = base + HANDLERS[Native::Ped as usize].entry;
    match unsafe { crate::loader::detour(addr, DISPLACED, &[], hook as *const () as usize, &ORIGINAL) } {
        Ok(()) => { let _ = BINDINGS.set(bindings); }
        Err(e) => tracing::warn!("cheats: script-context hook not placed: {e}"),
    }
}

/// Binds the weather handlers if both are the expected ones, and reads `NATIV64_WEATHER`.
fn bind_weather(base: usize) {
    let start = match weather::start_setting(std::env::var("NATIV64_WEATHER").ok().as_deref()) {
        Ok(start) => start,
        Err(why) => { eprintln!("nativ64-title: weather: {why}; the game's weather is left alone"); None }
    };
    let _ = START_WEATHER.set(start);
    let missing: Vec<&str> = [&weather::SET_WEATHER_TYPE, &weather::CLEAR_WEATHER_TYPE_PERSIST].into_iter()
        .filter(|n| !n.matches(|r, bytes| unsafe { holds(base, r, bytes) })).map(|n| n.name).collect();
    if missing.is_empty() {
        let _ = WEATHER.set(base);
        match start {
            Some(i) => eprintln!("nativ64-title: weather: each world starts with {} (NATIV64_WEATHER)", weather::CHOICES[i].0),
            None => eprintln!("nativ64-title: weather: the Cheats page can pick it; the game's own until then"),
        }
    } else {
        eprintln!("nativ64-title: weather: not available, the title's {} is not the expected code", missing.join(" and "));
    }
}

/// Whether a weather can be picked in this process.
pub(crate) fn weather_available() -> bool { WEATHER.get().is_some() && BINDINGS.get().is_some() }

/// Whether god mode can be switched on in this process, and vehicle god mode.
pub(crate) fn god_available() -> (bool, bool) {
    let god = god::bound() && BINDINGS.get().is_some();
    (god, god && BINDINGS.get().is_some_and(|b| b.has(Native::Vehicle)))
}

/// A weather picked on the Cheats page, set at the script tick of the same world.
pub(crate) fn request_weather(pick: weather::Weather) -> Result<(), Refusal> {
    if !weather_available() { return Err(Refusal::Unavailable); }
    let generation = world().ready()?;
    *WEATHER_PICK.lock().unwrap_or_else(|e| e.into_inner()) = Some((generation, pick));
    Ok(())
}

#[derive(Default)]
struct Election {
    last: Option<u32>, start: Option<u32>, votes: BTreeMap<i32, (u32, u32)>,
    elected: Option<(i32, u32)>, serviced: Option<u32>,
}

impl Election {
    fn discontinuity(&self, frame: u32) -> bool {
        self.last.is_some_and(|last| frame < last || frame - last > 90)
    }
    fn missing(&self, frame: u32) -> bool {
        self.elected.is_some_and(|(_, seen)| frame.saturating_sub(seen) > 90)
    }
    fn admits(&mut self, frame: u32, id: i32) -> bool {
        self.last = Some(frame);
        if id <= 0 || self.serviced == Some(frame) { return false; }
        if self.elected.is_none() {
            if frame - *self.start.get_or_insert(frame) < 60 {
                let vote = self.votes.entry(id).or_insert((0, frame));
                if vote.0 == 0 || vote.1 != frame { *vote = (vote.0 + 1, frame); }
                return false;
            }
            // Iteration is ascending by ID; preserve the first maximum.
            let (&winner, &(_, last)) = self.votes.iter().max_by_key(|&(id, (count, _))| (*count, std::cmp::Reverse(*id))).unwrap();
            self.elected = Some((winner, last));
            self.votes.clear();
        }
        if self.elected.map(|e| e.0) != Some(id) { return false; }
        self.elected = Some((id, frame));
        self.serviced = Some(frame);
        true
    }
}

#[derive(Clone, Copy)]
pub(crate) enum Move { Save, Saved(Position), Undo, Waypoint }
#[derive(Clone, Copy)]
pub(crate) enum Pick { Move(Move), Cash, Repair }
impl Pick {
    pub(super) fn catalog(action: Action) -> Option<Self> {
        match action { Action::SavePosition => Some(Self::Move(Move::Save)), Action::ReadCash => Some(Self::Cash), Action::RepairVehicle => Some(Self::Repair), _ => None }
    }
    pub(crate) fn verified(self) -> bool {
        BINDINGS.get().is_some_and(|b| match self {
            Self::Move(m) => moves::SAVED.iter().all(|&n| b.has(n)) && match m {
                Move::Undo => b.has(Native::Loaded), Move::Waypoint => moves::WAYPOINT.iter().all(|&n| b.has(n)), _ => true,
            },
            Self::Repair => [Native::Vehicle, Native::Fixed, Native::Engine, Native::Body, Native::Tank, Native::Dirt].into_iter().all(|n| b.has(n)),
            Self::Cash => [Native::Inventory, Native::Guid, Native::Item].into_iter().all(|n| b.has(n)),
        })
    }
}
pub(crate) fn request(pick: Pick) -> Result<(), Refusal> {
    if !PLACED.load(Ordering::Acquire) || !pick.verified() { return Err(Refusal::Unavailable); }
    let mut w = world();
    let generation = w.ready()?;
    if w.script.len() >= crate::tables::cheats::Queue::LIMIT { return Err(Refusal::Busy); }
    w.script.push_back((generation, pick));
    Ok(())
}

pub(crate) enum Outcome { Position(Option<Position>), Note(String) }
fn note(s: &str) -> Outcome { Outcome::Note(s.into()) }
type Queue = VecDeque<(u64, Pick)>;
pub(super) const fn queue() -> Queue { VecDeque::new() }

#[derive(Default)]
struct Script { generation: Option<u64>, election: Election, moves: moves::Moves, god: god::Keeper }

/// The start weather's progress in one session (a load), not one player: a new player of the
/// same session (a death, a switch) keeps whatever weather the game or the player set.
struct WeatherTicks { session: u64, ticks: u32, started: bool, checked: bool }
static WEATHER_TICKS: Mutex<WeatherTicks> =
    Mutex::new(WeatherTicks { session: 0, ticks: 0, started: false, checked: false });
/// Sessions started (the session hook's loads).
static SESSIONS: AtomicU64 = AtomicU64::new(0);

/// A session starts loading (the session hook): the next world gets the start weather again.
pub(crate) fn session_started() { SESSIONS.fetch_add(1, Ordering::AcqRel); }
static SCRIPT: Mutex<Option<Script>> = Mutex::new(None);

/// Publish after releasing both dispatch locks; the menu never sees title storage.
enum Publication { Done(u64, Outcome), PlayerChanged(u64) }
impl Publication {
    fn publish(self) {
        use super::super::settings;
        match self {
            Self::Done(generation, outcome) => settings::script_done(generation, outcome),
            Self::PlayerChanged(old) => settings::world_invalidated(old, true),
        }
    }
}

impl Script {
    /// DISPATCH excludes session changes and the input reader's publication.
    /// It does not pin the player during native calls. Expire the same world
    /// as the reader would if a replacement is observed on either side.
    fn tick(&mut self, bindings: &Bindings, h: &Hooked) -> Option<Publication> {
        let (generation, expected) = { let w = world(); (w.generation, w.player?) };
        if self.generation != Some(generation) {
            *self = Self { generation: Some(generation), ..Self::default() };
        }
        let frame = bindings.call(Native::Frame, &[])[0] as u32;
        let id = bindings.call(Native::Thread, &[])[0] as i32;
        if self.election.discontinuity(frame) || self.election.missing(frame) {
            let dropped = { let mut w = world(); let dropped = !w.script.is_empty(); w.script.clear(); dropped };
            let cancelled = self.moves.cancel(); // completed undo points belong to the world, not the script
            self.election = Election::default();
            self.election.admits(frame, id);
            return (dropped || cancelled).then(|| Publication::Done(generation, note("Pick cancelled: script context changed.")));
        }
        if !self.election.admits(frame, id) { return None; }
        if h.player() == Some(expected) {
            let read = [Native::Inventory, Native::Guid, Native::Item].into_iter().all(|n| bindings.has(n));
            super::edit::script_tick(generation, super::edit_money_usable(),
                                     || if read { bindings.cash() } else { None });
        }
        if let Some(&base) = WEATHER.get() && let Some(done) = self.weather(base, generation) { return Some(done); }
        if let Some(base) = god::base() && h.player() == Some(expected) {
            let (on, car) = (god::GOD.load(Ordering::Acquire), god::VEHICLE_GOD.load(Ordering::Acquire));
            self.god.tick(&god::Title { base, bindings }, on, car);
        }
        let pick = if self.moves.active() { None } else {
            let (epoch, pick) = world().script.pop_front()?;
            if epoch != generation { return None; }
            Some(pick)
        };
        let changed = || Publication::PlayerChanged(world().invalidate().0);
        if h.player() != Some(expected) { return Some(changed()); }
        let now = std::time::Instant::now();
        let turn = Turn { bindings, hooked: h, expected };
        let outcome = match pick {
            None => self.moves.step(&turn, now),
            Some(Pick::Move(m)) => self.moves.start(m, &turn, now),
            Some(Pick::Repair) => turn.repair().map(Some),
            Some(Pick::Cash) => Ok(Some(Outcome::Note(bindings.cash().map_or_else(|| "Cash: n/a".into(), |q| format!("Cash: ${q}"))))),
        };
        if h.player() != Some(expected) { return Some(changed()); }
        outcome.unwrap_or_else(|reason| Some(note(reason))).map(|o| Publication::Done(generation, o))
    }
}

impl Script {
    /// On the script tick: the Cheats page's weather pick for this world, else the start weather
    /// once the world has run [`START_AFTER`] ticks.
    fn weather(&self, base: usize, generation: u64) -> Option<Publication> {
        let picked = {
            let mut p = WEATHER_PICK.lock().unwrap_or_else(|e| e.into_inner());
            match p.take() { Some((g, pick)) if g == generation => Some(pick), _ => None }
        };
        let mut rain = RAIN.lock().unwrap_or_else(|e| e.into_inner());
        rain.tick(base);
        let mut ticks = WEATHER_TICKS.lock().unwrap_or_else(|e| e.into_inner());
        let session = SESSIONS.load(Ordering::Acquire);
        if ticks.session != session { *ticks = WeatherTicks { session, ticks: 0, started: false, checked: false }; }
        if let Some(pick) = picked {
            ticks.started = true; // the player's pick stands over the start weather
            // SAFETY: the script tick, both handlers matched at install.
            let done = unsafe { weather::apply(base, pick) };
            eprintln!("nativ64-title: weather: picked {}: {done:?}", pick.label());
            rain.picked(base, pick, &done);
            return Some(Publication::Done(generation, note(&done.text())));
        }
        let start = START_WEATHER.get().copied().flatten()?;
        if ticks.started {
            // Once, a while after the start weather: whether the world's scripts kept it.
            if !ticks.checked {
                ticks.ticks += 1;
                if ticks.ticks >= START_AFTER + CHECK_AFTER {
                    ticks.checked = true;
                    let now = weather::forced(base);
                    let hash = now.and_then(|i| weather::known(base).and_then(|k| k.types.get(i).copied()));
                    eprintln!("nativ64-title: weather: {CHECK_AFTER} ticks later the forced type is {}",
                              match (now, hash) {
                                  (Some(i), Some(h)) => format!("index {i} ({h:#010x})"),
                                  (Some(i), None) => format!("index {i}"),
                                  (None, _) => "none: the schedule's weather runs".into(),
                              });
                }
            }
            return None;
        }
        ticks.ticks += 1;
        if ticks.ticks < START_AFTER { return None; }
        ticks.started = true;
        match weather::known(base) {
            Some(k) => eprintln!("nativ64-title: weather: the game has {}", weather::describe(&k)),
            None => eprintln!("nativ64-title: weather: the game's weather list is not readable"),
        }
        // SAFETY: as above.
        let done = unsafe { weather::apply(base, weather::Weather::Forced(start)) };
        eprintln!("nativ64-title: weather: start of the world: {done:?}");
        rain.picked(base, weather::Weather::Forced(start), &done);
        None
    }
}

unsafe extern "win64" fn hook(ctx: *mut Context) {
    let forward = || unsafe { std::mem::transmute::<usize, Handler>(ORIGINAL.load(Ordering::Acquire))(ctx) };
    if unsafe { (*ctx).argc } >= 0 && let Ok(mut state) = SCRIPT.try_lock() {
        let outcome = if let (Ok(_dispatch), Some(bindings), Some(h)) = (DISPATCH.try_lock(), BINDINGS.get(), HOOKED.get()) {
            state.get_or_insert_with(Script::default).tick(bindings, h)
        } else { None };
        // Keep the nonblocking reentrancy guard through the original handler.
        forward();
        drop(state);
        if let Some(result) = outcome { result.publish(); }
    } else { forward(); }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn elects_by_distinct_frame_then_smaller_id() {
        let mut e = Election::default();
        for frame in 0..60 {
            for id in [5, 5, 5, 3, 0, -1] { assert!(!e.admits(frame, id)); }
        }
        assert!(!e.admits(60, 5)); assert!(e.admits(60, 3)); assert!(!e.admits(60, 3));
        assert!(e.discontinuity(0)); assert!(e.missing(151));
    }
}
