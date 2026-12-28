//! A board without its rider (thrown, or left by a fall) loses speed while its wheels are on the ground. Skate itself lets it roll at the
//! speed it had. Off unless the host asks for it.
use std::sync::atomic::{AtomicU32, Ordering};

static BRAKE: AtomicU32 = AtomicU32::new(0);
static DRAG: AtomicU32 = AtomicU32::new(0);
static LEFT: AtomicU32 = AtomicU32::new(0);
/// So many ticks a request holds; the host says it anew each frame while the board is loose.
const HOLDS: u32 = 15;

/// `brake` m/s2 at any speed (0..=5) and `drag` more for each m/s (0..=2), for the next quarter second.
pub fn set(brake: f32, drag: f32) -> bool {
    if !(0.0..=5.0).contains(&brake) || !(0.0..=2.0).contains(&drag) {
        return false;
    }
    BRAKE.store(brake.to_bits(), Ordering::Relaxed);
    DRAG.store(drag.to_bits(), Ordering::Relaxed);
    LEFT.store(HOLDS, Ordering::Release);
    true
}

/// The share of its speed the board keeps in a step of `dt`.
fn keeps(speed: f32, brake: f32, drag: f32, dt: f32) -> f32 {
    if speed > 1e-4 { (1.0 - (brake / speed + drag) * dt).max(0.0) } else { 1.0 }
}

/// The same with what the host asked for; 1 = nothing asked.
pub fn share(speed: f32, dt: f32) -> f32 {
    if LEFT.load(Ordering::Acquire) == 0 {
        return 1.0;
    }
    let [brake, drag] = [&BRAKE, &DRAG].map(|v| f32::from_bits(v.load(Ordering::Relaxed)));
    keeps(speed, brake, drag, dt)
}
/// The speed the ride wants to keep: after some of Leonida's falls Skate has none of its own and rides on.
pub fn roll(target: f32, dt: f32) -> f32 {
    let share = share(target, dt);
    if share == 1.0 { target } else { target * share }
}
/// Once a physics step.
pub fn step() {
    let _ = LEFT.fetch_update(Ordering::AcqRel, Ordering::Relaxed, |v| v.checked_sub(1));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn slows_down_and_stops() {
        assert!(!set(-1.0, 0.0) && !set(f32::NAN, 0.0) && !set(1.0, 3.0) && !set(6.0, 0.0));
        assert_eq!(LEFT.load(Ordering::Relaxed), 0);
        assert_eq!(roll(-0.0, 0.016).to_bits(), (-0.0f32).to_bits());
        assert!(set(0.8, 0.35));
        assert_eq!(LEFT.load(Ordering::Relaxed), HOLDS);
        let (mut v, mut way, mut t) = (8.5f32, 0.0f32, 0.0f32);
        while v > 0.0 && t < 60.0 {
            v *= keeps(v, 0.8, 0.35, 1.0 / 60.0);
            way += v / 60.0;
            t += 1.0 / 60.0;
        }
        assert!((13.0..15.0).contains(&way) && (3.0..5.0).contains(&t), "{way} m, {t} s");
        assert!(roll(8.0, 0.016) < 8.0);
        for _ in 0..HOLDS + 1 {
            step();
        }
        assert_eq!(roll(8.0, 0.016), 8.0);
    }
}
