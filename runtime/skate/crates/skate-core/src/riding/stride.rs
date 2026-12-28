//! Where the feet are against the deck, told once per physics step, so that the host can see her pushing foot come down.
use super::push_behaviors::PushFootFrame;
use std::sync::atomic::{AtomicU32, Ordering};

static FEET: [AtomicU32; 4] = [const { AtomicU32::new(0) }; 4];
static STEPS: AtomicU32 = AtomicU32::new(0);
static PACE: AtomicU32 = AtomicU32::new(0x3f80_0000);
static UNTIL: AtomicU32 = AtomicU32::new(0);
/// So many steps a pace holds; the host says it anew each frame while she keeps the rhythm.
const HOLDS: u32 = 15;

pub fn tell(frame: &PushFootFrame) {
    let feet = [frame.out_distance(false), frame.out_distance(true)];
    for (to, v) in FEET.iter().zip(feet.as_flattened()) {
        to.store(v.to_bits(), Ordering::Relaxed);
    }
    STEPS.fetch_add(1, Ordering::Release);
}
/// Left foot along the deck's z and y, right foot the same, metres; and how many steps were told so far.
pub fn feet() -> ([f32; 4], u32) {
    let steps = STEPS.load(Ordering::Acquire);
    (FEET.each_ref().map(|v| f32::from_bits(v.load(Ordering::Relaxed))), steps)
}

/// How much faster her stride goes for the next moment, 1..=2. Her pushes always take the same time in Skate; pushing in rhythm speeds
/// the whole movement up instead of cutting it short.
pub fn set_pace(pace: f32) -> bool {
    if !(1.0..=2.0).contains(&pace) {
        return false;
    }
    PACE.store(pace.to_bits(), Ordering::Relaxed);
    UNTIL.store(STEPS.load(Ordering::Relaxed).wrapping_add(HOLDS), Ordering::Release);
    true
}
/// The time her movement takes this step. Without a pace exactly `dt`.
pub fn time(dt: f32) -> f32 {
    let left = UNTIL.load(Ordering::Acquire).wrapping_sub(STEPS.load(Ordering::Relaxed));
    let pace = f32::from_bits(PACE.load(Ordering::Relaxed));
    if pace == 1.0 || left == 0 || left > HOLDS { dt } else { dt * pace }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_pace_ends_by_itself() {
        let dt = f32::from_bits(0x3c88_8889);
        let frame = PushFootFrame {
            left_foot: [1.0, 2.0, 3.0, 0.0],
            right_foot: [4.0, 5.0, 6.0, 0.0],
            deck_position: [0.0; 4],
            deck_y: [0.0, 1.0, 0.0, 0.0],
            deck_z: [0.0, 0.0, 1.0, 0.0],
            skateboard_flipped: false,
        };
        assert_eq!(time(dt).to_bits(), dt.to_bits());
        assert!(!set_pace(0.9) && !set_pace(2.1) && !set_pace(f32::NAN));
        assert_eq!(time(dt).to_bits(), dt.to_bits());
        assert!(set_pace(1.5));
        for _ in 0..HOLDS {
            assert_eq!(time(dt), dt * 1.5);
            tell(&frame);
        }
        assert_eq!(time(dt).to_bits(), dt.to_bits());
        let (feet, steps) = feet();
        assert_eq!((feet, steps), ([3.0, 2.0, 6.0, 5.0], HOLDS));
        assert!(set_pace(1.5) && set_pace(1.0));
        assert_eq!(time(dt).to_bits(), dt.to_bits());
    }
}
