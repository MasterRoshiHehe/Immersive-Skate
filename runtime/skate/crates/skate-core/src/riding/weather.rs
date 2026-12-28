//! Host weather for the ride: how much of the wheels' sideways hold is left on wet ground, and what wind and water add to or take
//! from the rolling speed. Dry and calm (1, 0) leaves every value of the original arithmetic as it is.
use std::sync::atomic::{AtomicU32, Ordering};

static GRIP: AtomicU32 = AtomicU32::new(0x3f80_0000);
static ACCELERATION: AtomicU32 = AtomicU32::new(0);

/// `grip` 0.2..=1, `acceleration` along the way she rolls, m/s2, -4..=1.
pub fn set(grip: f32, acceleration: f32) -> bool {
    if !(0.2..=1.0).contains(&grip) || !(-4.0..=1.0).contains(&acceleration) {
        return false;
    }
    GRIP.store(grip.to_bits(), Ordering::Relaxed);
    ACCELERATION.store(acceleration.to_bits(), Ordering::Relaxed);
    true
}
/// The sideways force while riding (tag 1).
pub fn hold<const N: usize>(force: [f32; N]) -> [f32; N] {
    let grip = f32::from_bits(GRIP.load(Ordering::Relaxed));
    if grip == 1.0 { force } else { force.map(|v| v * grip) }
}
/// Friction of a contact with the ground.
pub fn friction(value: f32) -> f32 {
    hold([value])[0]
}
/// The speed the board wants to keep.
pub fn roll(target: f32, dt: f32) -> f32 {
    let a = f32::from_bits(ACCELERATION.load(Ordering::Relaxed));
    if a == 0.0 { target } else { a.mul_add(dt, target) }
}

#[test]
fn limits() {
    assert!(!set(0.1, 0.0) && !set(1.1, 0.0) && !set(f32::NAN, 0.0) && !set(1.0, 2.0) && !set(1.0, f32::NAN) && !set(1.0, -5.0));
    let f = [f32::from_bits(0x3f12_3456), -0.0, f32::NAN];
    assert_eq!(hold(f).map(f32::to_bits), f.map(f32::to_bits));
    assert_eq!(roll(-0.0, 0.016).to_bits(), (-0.0f32).to_bits());
}
