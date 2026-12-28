// xdyujx vise-skate, 2026-12-26: new file (Leonida port). Apache-2.0, see runtime/NOTICE.
//! A board without its rider slows down (skate-core riding/loose.rs): off the ground states here, right before the shared solve. While
//! Skate still rides, its own speed model does it.
use skate_core::{physics::board::BodyId, player::state::PhysicalStateId, riding::loose};

pub(crate) fn apply(physics: &mut super::super::GamePhysics, state: PhysicalStateId) {
    let v = physics.board.bodies()[BodyId::Deck.index()].rates.linear_velocity;
    let by = loose::share((v.x * v.x + v.y * v.y + v.z * v.z).sqrt(), physics.settings.step.simulation.time_step) - 1.0;
    loose::step();
    if !(by < 0.0) || physics.riding.ground.wheel_contact_count == 0 || super::boost::free_riding(state) {
        return;
    }
    let bodies = physics.board.bodies_mut().iter_mut().map(|b| &mut b.rates.linear_velocity);
    for to in bodies.chain(&mut physics.riding.ground.previous_velocities) {
        to.x += v.x * by;
        to.y += v.y * by;
        to.z += v.z * by;
    }
}
