# Immersive Skate

Skate 3 skateboarding in the story mode of **Leonida**. Immersive Skate is a changed version of
[xdyujx/vise-skate](https://github.com/xdyujx/vise-skate) 0.15.1, with 59 rounds of additions on top.

> **This is vibecoded.** Every change here was written by Claude (Anthropic's AI). MasterRoshiHehe decided what to build,
> played it and said what was wrong. No human has reviewed the code line by line. Back up your files and your save.

> **Not affiliated with the rightful copyright owners.** Unofficial, free fan project. The names and content of Leonida and
> Skate 3 belong to their owners, who reserve all rights to them. No game files are included: you need your own copies of
> both games. Offline story mode only.

## What Immersive Skate adds

**The board is a weapon too**
- The skateboard is a melee weapon with its own picture in the weapon wheel. She swings it like a bat.
- Drop it and it is the real board: it rolls, and you can ride it. While it is hers and not in her hands, she carries it under her arm.
- Carrying it with empty hands, **RT** makes it the weapon: she passes it from one hand to the other. It also stays in the wheel's melee slot.
- Next to the board on the ground, a tap of **L1** picks it up as a weapon, or swaps it for the melee weapon in her hand.
- A marker on the map shows where you left it.

**On foot**
- She walks the game's own way with the board in her hand, and tucks it under her arm when she needs her hands.
- Getting on fits how she moves: standing, walking, jogging, sprinting, or in the air.
- Skate 3's own jump, drop and throw. Pull the board back from a distance, kick it up from the ground, or jump onto it.

**Riding**
- The phone, the game's wheel, map, hold menus and minimap work on the board. First person and a cinematic camera too.
  Hold **R3** to look behind.
- The settings are an app on the phone instead of a menu on the screen.
- Pushing costs stamina and makes her sweat. Push in rhythm to go faster. Riding trains cardio, rough ground a little strength.
  With Immersive Gym Training it also trains her muscles a tiny bit.

**The world**
- Grass, dirt, cobbles and sand slow the board, each with its own sound. Rough ground can catch the wheels. Wind and snow matter. Water ends the ride.
- Wet roads are slippery. In a powerslide on a wet road the board can shoot out from under her.
- Litter is knocked away. Raised road reflectors no longer stop you.
- Tighter collision with cars and people. Floors and walls inside buildings.

**Falls**
- Falls are the game's own ragdoll and keep your speed. The board stays where it lands, and slows down on its own.

What changed in each round: [CHANGELOG.md](CHANGELOG.md). Every button and setting: [CONTROLS.md](CONTROLS.md).

## You need

| What | Version |
|---|---|
| Leonida, Xbox Series version, running on PC through a runtime | **1.0.2.1** |
| [VISE](https://github.com/letilav0/VISE) in that runtime | played on **1.0.0**, **1.2.0** and **1.2.1** |
| [vise-skate](https://github.com/xdyujx/vise-skate/releases/tag/v0.15.1), installed with its own setup | **0.15.1** |
| Skate 3 for Xbox 360, as an ISO of your own disc | for that setup |
| [phone-kit](https://github.com/dazacode/phone-kit) | **0.3.0**, for the Skate app |
| A controller | Xbox or PlayStation layout |

Optional: Native First Person (riding in first person), [Immersive Mod Wheel](https://github.com/MasterRoshiHehe/Immersive-Mod-Wheel) (marker buttons and
**Skateboard as weapon** in the wheel), [Immersive Gym Training](https://github.com/MasterRoshiHehe/Immersive-Gym-Training) **0.5.0** (muscles from skating),
[Dynamic Weather & Seasons](https://github.com/kGierek/dynamic-weather-seasons) (snow).

## Install

1. Install the original **vise-skate 0.15.1** with its own setup and check that you can ride.
2. Close the game. Back up `plugins\vise-skate.asi` and `plugins\skate\SkateVRuntime.dll` in your VISE folder (the folder
   with `vise_core.dll` in it).
3. Download the zip from this page's **Releases** and copy its `plugins`, `scripts` and `mods` folders into your VISE folder.
   Say yes to replacing the two files. They belong together: never swap only one.
4. The files keep their old names, and your `vise-skate.ini` can stay. New settings have built-in defaults.

To go back, put the two backups in place and delete `scripts\phone_kit\apps\skate`, `scripts\skateboard_melee_test.luau`, `scripts\skateboard`
and `mods\textures\weaponspec_melee_skateboard.dgtex`. To have the board without the weapon, delete only the last three.

## First ride

1. Stand somewhere flat, on foot.
2. Open the phone, **Skate**, **Take the board out**. Or press **Numpad 7** for the skateboard as a weapon.
3. Press **Y** to get on, **A** to push, **left stick** to steer.
4. Pull the **right stick** down and flick it up: an ollie.
5. **B** brakes, **Y** gets off. **Put the board away** is in the phone app.

**LB** + **D-pad left**, which took the board out before round 52, is gone. As a weapon, a tap of **Y** gets her onto it. **Numpad 7** takes the
weapon away again.

Everything else is in the phone's **Skate** app.

## State

Most of this has been played, but not every round was checked on its own. **Not confirmed in play yet:** everything new in rounds 52 to 59. It has
run in the game without errors.

Known gaps:

- The weapon script is still a test, as its name says: it needs a key on the numpad and writes a lot to `vise.log`. The damage is the bat's.
- Board tracks in snow do not look right. They also need a changed build of Dynamic Weather & Seasons that is not here.
- Grind lines that follow a car's body need extra data made from your own game files. The tool for that is not in here yet,
  so cars keep the simple lines of the original.
- Drawbridges and tree trunks need shapes made from the game's own files, which are not here. Without them the board goes through some of them.
- phone-kit 0.3.0 can leave buttons dead when a car knocks the phone out of her hand. The fix for its
  `phone_kit_runtime.luau` is [phone/phone-kit-0.3.0-dead-buttons.patch](phone/phone-kit-0.3.0-dead-buttons.patch) (Apache-2.0,
  as phone-kit).
- Force pull plays a sound only if you add your own `plugins\skate\sounds\force_pull.wav`.

## Build it yourself

As the original: [docs/building.md](docs/building.md) and [docs/setup.md](docs/setup.md). `install.ps1` does not copy the phone
app: put `phone\skate` in `scripts\phone_kit\apps\skate` yourself, and the
contents of `weapon` in your VISE folder.

## Settings for mods by others

The version is the one it is played with. Others may work too. Close the game before you change an `.ini`.

| Mod | What happens | Settings |
|---|---|---|
| [phone-kit](https://github.com/dazacode/phone-kit) (0.3.0) | It puts the Skate app on the phone. | At most 8 apps fit. Remove one if Skate does not show |
| [Native First Person](https://github.com/0xAuro/NativeFirstPerson) (0.7.0) | You ride through her eyes while it is in first person. | Nothing to change. `skate_first_person_fov` in `vise-skate.ini` sets another view angle than its `fov_on_foot` |
| [Dynamic Weather & Seasons](https://github.com/kGierek/dynamic-weather-seasons) (0.9.2) | Snow is very slippery. Rain and wind count too, with or without it. | In `vise-skate.ini`: `snow`, `wet_ground` and `wind`, each from 0 (off) to 2. 1 is normal, also when the line is missing |
| [OStimGTA](https://github.com/charleskleinman/OStimGTA) (5.8.0.1) | Its cloth fix works at a place in the game that this mod uses too. | In `OStimGTA.ini`: `hairClothFix=0` |

## Works together with

- **[Immersive Mod Wheel](https://github.com/MasterRoshiHehe/Immersive-Mod-Wheel)**: The marker buttons and **Skateboard as weapon** are in the MODS tab. Optional.
- **[Immersive Gym Training](https://github.com/MasterRoshiHehe/Immersive-Gym-Training)**: Skating trains her muscles a tiny bit, within the same daily limit as climbing and fighting. Optional.
- **[Immersive Needs](https://github.com/MasterRoshiHehe/Immersive-Needs)**: She does not stop for a hungry or tired pose while she is on the board. Optional.

## My other Leonida mods

- [Immersive Bodies](https://github.com/MasterRoshiHehe/Immersive-Bodies): CBBE bodies with physics, soft breasts, muscles that grow and body presets
- [Immersive Clothing](https://github.com/MasterRoshiHehe/Immersive-Clothing): keeps clothes out of her body and out of each other
- [Open RaceMenu Port](https://github.com/MasterRoshiHehe/Open-RaceMenu-Port): a character editor and outfit menu
- [More Outfit Slots](https://github.com/MasterRoshiHehe/More-Outfit-Slots): more places to save outfits, on the phone
- [Immersive Keep Outfit](https://github.com/MasterRoshiHehe/Immersive-Keep-Outfit): she keeps her outfit after loading and after missions
- [Immersive Hair Growth](https://github.com/MasterRoshiHehe/Immersive-Hair-Growth): hair that grows with time
- [Immersive Gym Training](https://github.com/MasterRoshiHehe/Immersive-Gym-Training): each exercise trains its own muscles
- [Immersive Needs](https://github.com/MasterRoshiHehe/Immersive-Needs): hunger and thirst
- [Immersive Showers](https://github.com/MasterRoshiHehe/Immersive-Showers): a free camera in the shower, her own spoken lines, and a towel afterwards
- [Immersive Undress](https://github.com/MasterRoshiHehe/Immersive-Undress): clothes off and on in layers from the wheel, with animations
- [Immersive Shop Hours](https://github.com/MasterRoshiHehe/Immersive-Shop-Hours): shops close at night
- [Immersive Mod Wheel](https://github.com/MasterRoshiHehe/Immersive-Mod-Wheel): a MODS tab in the game's own wheel
- [Immersive OStim](https://github.com/MasterRoshiHehe/Immersive-OStimLeonida): OStimGTA with the game's own look and controls (adults only)

## Credits

- **[xdyujx](https://github.com/xdyujx/vise-skate)**: vise-skate, the mod all of this stands on.
- **[becaring](https://github.com/becaring/SK8V)**: SK8V, the Skate runtime.
- **chasmlol**: the Skate engine, from the [2010 Rust Rewrite Mashup](https://github.com/chasmlol/2010-rust-rewrite-mashup), and
  the HUD modules and Skate 3 data tools from [skate-3-rust-engine](https://github.com/SK8-ENGINE/skate-3-rust-engine).
- **vladtrc**: IW4L, which that engine was forked from.
- **letilav0**: [VISE](https://github.com/letilav0/VISE), and the training record code in its menu plugin, which came from
  **ACDevkit**'s Kerosene.
- **dazacode**: [phone-kit](https://github.com/dazacode/phone-kit).
- **MasterRoshiHehe**: ideas, decisions, playtesting and the two skateboard pictures for Immersive Skate. **Claude**: its code and text.

Full list with licences: [NOTICE](NOTICE).

## Licence

MIT, see [LICENSE](LICENSE), **except `runtime/` and `tools/skate3/`**, which are Apache License 2.0
([runtime/LICENSE](runtime/LICENSE), changes listed in [runtime/NOTICE](runtime/NOTICE)). The licences cover the code here,
not the games.
