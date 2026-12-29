# Immersive Skate changelog

All rounds are on top of [vise-skate](https://github.com/xdyujx/vise-skate) 0.15.1 by xdyujx. Each round is one commit, newest first.
The log file calls them `chain1` to `chain59`. All of it is vibecoded with Claude.

## In the wheel, inside buildings (54-59)

All of these have run in the game without errors, but have not been judged in play yet.

- **59**: Tap L1 next to the board on the ground to pick it up as a weapon or swap it for the melee weapon in her hand. The fix for the melee slot in 58 did not work, this one does by the log.
- **58**: The board stays in the weapon wheel's melee slot while she carries it (`board_in_wheel=0` turns that off). No skate button works while a shop, mirror, wardrobe, menu or the phone is open on foot.
- **57**: She passes the board from one hand to the other when it becomes the weapon.
- **56**: With Immersive Gym Training, skating trains her muscles a tiny bit (`small_gains=0` turns that off). Less strength from rough ground.
- **55**: Floors and walls inside buildings. Opening drawbridges and tree trunks can be solid, but the shapes for that come from the game's own files and are not included.
- **54**: RT makes the carried board the weapon. Every push is a whole one, also when she is tired. The board slides out sooner on a wet road.

## The board as a weapon, slippery roads (50-53)

- **53**: Wet roads are more slippery. In a powerslide on a road that is too wet the board can slide out. Not confirmed in play yet.
- **52**: "Skateboard as weapon" in the wheel. LB + D-pad left is gone. Not confirmed in play yet.
- **51**: The board in her inventory is carried under her arm.
- **50**: A dropped skateboard weapon becomes the real board. Cobbles, brick, dirt and gravel feel rougher and can catch the wheels.
- New beside the plugin: the script and pictures that make the skateboard a melee weapon (`weapon`).

## Weather, ground and pushing (36-49)

- **49**: Hold R3 on the board to look behind.
- **48**: A loose board slows down and stops.
- **47**: Lower road studs.
- **46**: Push rhythm costs more stamina, calmer legs.
- **45**: Easier push rhythm.
- **44**: Push in rhythm.
- **43**: Narrow board tracks.
- **42**: Slippery snow and tracks from the board.
- **41**: Wet roads, wind, and water ends the ride.
- **40**: Pushing over rough ground trains strength.
- **39**: Litter gets knocked away by the board.
- **38**: Rolling and landing sound per surface, soft or hard wheels.
- **37**: Sand stops the board, cobbles and dirt slow it more, calmer view.
- **36**: Surface sounds, grass and dirt slow the board.

## Phone, cameras and collision (28-35)

- **35**: Phone on the board uses only the arm, car cinematic camera.
- **34**: Phone view and cinematic camera on the board.
- **33**: Grind lines that follow a car's body.
- **32**: Phone view on the board, shorter stamina wait, marker on foot.
- **31**: Ear plug check, marker buttons while the wheel is open.
- **30**: Wheel opens on the board, tighter collision with cars and people.
- **29**: Hold menus, wheel and phone on the board, sound muffled by ear plugs.
- **28**: Skate settings as a phone app.

## First person, stamina and getting on (22-27)

- **27**: Stamina no longer refills while draining, L2 + Square throws, gun put away on mounting.
- **26**: Run out of a bail instead of a ragdoll.
- **25**: Mount fits how she moves: standing, walking, jogging, sprinting.
- **24**: Stamina rules, ragdoll when the board stops dead, pop sound on the kick-up.
- **23**: First person riding, L2 aims with the board in hand.
- **22**: Board stays where it falls, force pull, kick-up, stamina and sweat.

## Walking with the board (15-21)

- **21**: Board moves up under the arm when her hands are busy, falls keep their speed.
- **20**: Jump follows Skate's curve, Triangle in the air lands on the board.
- **19**: Skate 3's jump with the board in hand.
- **18**: Skate 3's own drop and throw moves.
- **17**: Board under the arm, faster getting on.
- **16**: Smoother minimap turning, tap or hold Triangle with the board in hand.
- **15**: Walk with the game's own walking and the board in hand.

## First additions (1-14)

- **14**: Ordinary falls cost little health, crashes keep the full damage.
- **13**: Fill missing ground at drawbridges.
- **12**: Smooth hand-over from getting up to standing.
- **11**: Run as a script when VISE has no free tick slot.
- **10**: Board goes away for weapons and missions, skater setup per character, falls use the game's ragdoll, cardio adds top speed.
- **9**: Skate's own LB list next to the wheel instead of around it.
- **8**: Get into a slow car with the board in hand.
- **7**: Skate's LB actions around the wheel, stutter fix in the skeleton check.
- **6**: The game's own GPS route on the minimap while skating.
- **5**: Log slow frames.
- **4**: Map button and the game's own wheel work on the board, stopping steps off first.
- **3**: Riding counts as cardio training.
- **2**: D-pad shows the game's HUD while riding, no emotes.
- **1**: Share the pose hook with other body mods instead of refusing to start.
