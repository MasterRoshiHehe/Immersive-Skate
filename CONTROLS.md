# vise-skate controls

How to ride, find your way around and build with vise-skate (Skate 3 skating in Leonida). Everything here works with a
controller. Button names are the ones printed on an Xbox pad: **LB / RB** (bumpers), **LT / RT** (triggers),
**A B X Y**, **D-pad**, **L3 / R3** (click a stick), **Back** (the View button). Skating itself has no keyboard
controls; keyboard keys are listed only where they exist.

Almost everything starts from **LB**. Hold it while the board is out and the buttons you can use are listed at the bottom right of the screen.

## Contents

- [Cheat sheet](#cheat-sheet)
- [Your first ride (1 minute)](#your-first-ride-1-minute)
- [The LB key list](#the-lb-key-list)
- [The skate menu](#the-skate-menu)
- [Riding](#riding)
- [I want to...](#i-want-to)
  - [get somewhere fast](#get-somewhere-fast)
  - [change how forgiving falls are](#change-how-forgiving-falls-are)
  - [use a gun while skating](#use-a-gun-while-skating)
  - [go faster or jump higher](#go-faster-or-jump-higher)
  - [change the camera or my stance](#change-the-camera-or-my-stance)
  - [pick a different board](#pick-a-different-board)
  - [build a skate park](#build-a-skate-park)
  - [label things in the world (and add them to the park editor)](#label-things-in-the-world-and-add-them-to-the-park-editor)
- [VISE Menu pages](#vise-menu-pages)
- [Keyboard keys](#keyboard-keys)
- [Traps and fixes](#traps-and-fixes)
- [Settings (vise-skate.ini)](#settings-vise-skateini)

## Cheat sheet

| Press | Does |
|---|---|
| **LB** + **D-pad left** | Start skating / stop skating |
| **Y** | Get on / off the board |
| **A** (or **X**) | Push |
| **Right stick** flick | Ollie and flip tricks (Skate 3's flick-it) |
| **LT / RT** in the air | Grab |
| **B** | Brake |
| Hold **LB** | Show the key list |
| **LB** + **D-pad right** | Open the skate menu while skating, or back to the key list from it (boards, teleports, settings, park editor, debug) |
| **LB** + **A** / **LB** + **X** | Speed / jump boost |
| **LB** + **B** | Aim gun: gun mode on / off (not while **RB** is held: **LB** + **RB** + **B** is the emergency stop) |

## Your first ride (1 minute)

1. Stand somewhere flat, on foot, out of a car.
2. Hold **LB** and press **D-pad left**. You now stand with the board in your hand.
3. Press **Y** to step on the board.
4. Press **A** to push. Push a few times to pick up speed. Steer with the **left stick**.
5. Pull the **right stick** down, then flick it up: an ollie.
6. Press **B** to slow down.
7. To finish, hold **LB** and press **D-pad left** again. The board is put away.

## The LB key list

With the board out (skating, or standing with the board in hand), hold **LB** and the buttons you can use are listed as plain text at the bottom right of the screen (no card, no
background; description on the left, the button icon on the right); let go to hide it. It is the same list on foot and while riding. A line is **white** when it works right
now and **grey** when it doesn't (for example **Speed** and **Jump** are grey on foot, **Aim gun** is white only while
gun mode is on, **Start / stop skating** is white while you skate).

| Press (while holding LB) | Does |
|---|---|
| **A** | Speed boost (riding) |
| **X** | Jump boost (riding) |
| **B** | Aim gun: gun mode on / off (riding) |
| **L3** | Camera high / low (riding) |
| **R3** | Stance regular / goofy (riding) |
| **D-pad up** (tap) | Go to the marker (riding) |
| **D-pad down** | Place a marker (riding) |
| **D-pad left** | Start or stop skating |
| **D-pad right** | Open the skate menu (below) |

Without the board out (before you start skating, or after you put it away), LB shows the game's usual weapon wheel with only a small skate slot, as before.

The list needs the game in **borderless or windowed** mode. In exclusive fullscreen it is invisible.

## The skate menu

**LB** + **D-pad right** opens the skate menu. The menu is only drawn while you hold **LB**. While you are skating, letting go of LB hides it and the game remembers where you were (the list, and the highlighted row): hold LB again and the same place is back, not the key list. Off the board, letting go of LB closes it.
It is a list about half the screen wide, to the right of the minimap.

| Press | Does |
|---|---|
| **D-pad up / down** | Move through the list (hold to scroll) |
| **A** | Open / choose / toggle the highlighted row |
| **B** | Back one list. On the first list: leave the menu (LB shows the key list again) |
| **LB** + **D-pad right** (while skating) | From any list: back to the key list and forget the place. From the key list: open the menu again |

The remembered place is forgotten when you stop skating, after **B** on the first list, and after a pick that takes you somewhere (teleport, park editor, free camera); LB then shows the key list. Without the board, LB keeps the game's weapon wheel.

While the menu is open your D-pad and face buttons go to the menu, not to the skater. On foot, the game's own
controls pause while it is open. It also closes when you pause. The menu opened from VISE Menu (no LB held) stays open until **B**.

| List | What it is for | Buttons |
|---|---|---|
| **Board** | Pick the board model | **A** opens a group (Boards, Jokes, Weapons), **A** picks a board (saved for next time) |
| **Teleport** | Jump to saved spots | **A**: go there. **X**: save where you stand. **Y**: delete a saved spot (built-in spots can't be deleted) |
| **Settings** | Fall mode, **Speed boost** / **Jump boost** strength, Skate 3 sounds, world collision, hit reactions, hide hat / props, **Card position** (move the menu, save to the ini) | **A** toggles. On a boost row **D-pad left / right** changes it (speed 1 m/s, jump 5 m/s a step, up to 30 / 40), at once and saved to the ini |
| **Skater** | Stance, posture, style, trucks, wheels and board of the character you play | **D-pad left / right** or **A** changes a row. Lucia and Jason each keep their own, in `plugins\skate\skater_setup.ini` |
| **Park editor (free camera)** | Opens the park editor (ramps are in its palette) | See [build a skate park](#build-a-skate-park) |
| **Debug** | Collision checks, logs, the world label camera and the rails editor | See below |

**Debug** has: three collision rows (Skater body, Leonida ped, Board deck: **A** shows it, **X** / **B** / **Y** change
whether it collides while skating / walking / falling; on these three rows **B** does not go back), "Show Skate
collision" and layer checkboxes (world, static objects, dynamic objects, rails, cars and NPCs), "Mark aimed" (aim at
an object; **A** = solid, right shape, **X** = solid, wrong shape, **Y** = not solid; the verdict is saved as a note
and A/X make that model solid), "Show directions", "World cache: exact map collision",
**Free camera (World Labels)** (starts / stops the world label camera; needs the `world_labels.luau` script, see
[label things](#label-things-in-the-world-and-add-them-to-the-park-editor)), **Rails editor** (add your own rails, hide
park rails; **A** runs the row), and two more lists:
**A/B switches** (legend window, wall rays, fine ground probes, rails, rail prop scan, cars / peds bodies, ped body
shapes, skating pose, use baked cells) and **Logs and tools** (perf profile, runtime verbose log, log panel, status,
world stats, character report, rail logs, test board). You can ignore all of these for normal riding.

In exclusive fullscreen the menu can't draw; **LB** + **D-pad right** then opens the game's own small list menu instead
(Board, Teleport: skate park, Ramps, Mark aimed object, Start skating). It closes when you let go of **LB** (no remembered place there).

## Riding

Riding uses Skate 3's own controls; vise-skate passes your pad straight to Skate 3.

| Press | Does |
|---|---|
| **A** | Push (right foot) |
| **X** | Push (left foot) |
| **Left stick** | Steer and turn. Push it all the way to the side to powerslide |
| **Right stick** | Flick-it tricks (pull down, flick up = ollie), manuals, board adjust in the air |
| **LT / RT** | Crouch; in the air, grab the board |
| **RB** | Grab the world (coping, hand plants) |
| **B** | Brake. In the air: bail out of a trick |
| **Y** | Step off / back on the board |
| **D-pad** (without LB) | Leonida's own D-pad, as on foot: phone, player menu, talk / context, HUD and minimap. With her phone out she rolls on and the pad is the phone's |
| Hold **LB** | Leonida's wheel (inventory), beside the skate key list; Skate slows down with the game |
| Hold **L3 + R3 + LT + RT** | Bail on purpose |
| **A** or **X** after a fall | Get back up |
| Off the board, board in hand: **X** | Jump as in Skate 3; Leonida still vaults, climbs and grabs ledges |
| Off the board: **LT** | Leonida's: she targets people, and while she does every button is Leonida's (**Y** robs, **X** talks, **RT** attacks). The board stays in her hand |
| Off the board, board in hand: hold **LT**, press **X** | Throw the board ahead, when she targets no one (Leonida's closer look at things with **LT** does not count) |
| Off the board: **RT** | Leonida's while the board is in her hand. With the board out it is Skate 3's force pull: her arm goes up and the board flies into her hand. While she holds something else (a drink, food) it is Leonida's |
| In the air with the board in hand: **Y** | Straight onto the board, keeping her speed |
| Off the board, the board lies next to you: **Y** | Kick it up into her hand (further away or running: the force pull). **Y** again gets on |
| Off the board: run at the board and jump (**X**) | She lands on it, as in Skate 3 |
| Off the board, board in hand: **Y** | Tap: on the board. Hold: the board goes away and Y is for the car, door or whatever you stand at |

If you fall through the map, vise-skate puts you back at the last safe spot you rode and restarts skating by itself.

## I want to...

### get somewhere fast

| Do this | Result |
|---|---|
| Skate menu > **Teleport**, highlight a spot, **A** | Teleport there. "Skate park" is always first |
| Skate menu > **Teleport**, **X** | Save where you stand ("Saved 1", "Saved 2", ...) |
| Skate menu > **Teleport**, highlight a saved spot, **Y** | Delete it |
| **LB** + **D-pad down** while riding | Place a marker (refused if you are in the air or the ground isn't flat enough) |
| **LB** + tap **D-pad up** | Go back to the marker |

Saved spots live in `teleports_user.txt` in the plugin's `skate` folder.

### change how forgiving falls are

Three fall modes, switched live:

| Mode | Falls |
|---|---|
| **normal** | Like Skate 3 |
| **forgiving** | No falls from: board twisted off your feet, bad landing angle, hard landing, landing a grind too fast, losing balance at low speed, leaning into a wall |
| **off** | None of Skate 3's fall reasons knock you down (a fall the engine forces can still happen) |

When you do fall, Leonida takes over: ragdoll, get-up, and a little health lost (2 to 8 % by speed, never below half). The board
rolls on and stays where it lies; get it with **RT**, with **Y** next to it, or by jumping on it
(`gta_falls_board_stays=0` = straight back in her hand). Falls in the first 3 seconds after you start stay Skate 3's own.
ini: `gta_falls=0` for Skate 3's falls, `gta_falls_health=0` for no health loss of our own,
`gta_falls_cap=0` for Leonida's full damage in every fall. Otherwise only a crash at 8 m/s (29 km/h) or faster keeps it
(`gta_falls_hard_mps`), and an ordinary fall is held to the same 2 to 8 %.

She is thrown with the speed from just before the impact, not with what the obstacle left of it: over a curb in full,
over something hip-high a bit less and up, into a wall only a little (`gta_falls_carry=0` = as before,
`gta_falls_spin=0` = without the tumble).

She also falls when a wall, a curb or a small object stops the board dead, from 4.5 m/s (16 km/h) on:
`gta_falls_from_mps`, or `gta_falls_uncalled=0` for only Skate's own falls. A bail Skate lets her run out on her feet plays
Skate's run-out to the end (1.4 to 2.6 seconds), then she is Leonida's; `gta_falls_run_out=1` makes it a ragdoll fall instead.

### pushing, stamina and sweat

Pushing uses Leonida's stamina: a calm push costs about 1 %, hammering the button twice that, a trick about 1 % (manuals,
powerslides and reverts are free). On the board it comes back only while she rolls: 4 seconds after her last push and 2
after her last trick, about 5 % a second. Off the board Leonida fills it up as usual. Below a quarter of it the pushes come
slower. It never goes below a tenth, so she can still run.
Pushing hard also makes her sweat, the game's own way. ini: `skate_stamina` and `skate_sweat`, 1 = normal, 0 = off,
0.5 = half as much.

Other ini keys of the board on foot: `jump_to_board=0` (no landing on it), `kick_up_ms` (when in the kick the board
jumps up, default 420), `kick_pop` (how loud the ollie pop of the kick-up is, default 0.5, 0 = silent), `walk_lt_targets=0` (LT drops the board and pulls it back, as before), `walk_throw_lt_x=0` (**RT**
alone throws).

### switch the fall mode

Switch with the skate menu > **Settings**, first row **Fall mode**, press **A**. The mode you start with is set in
the ini (`wipeouts`).

### use a gun while skating

1. On foot, before you start skating, equip a gun.
2. Start skating.
3. **LB** + **B**: gun mode on (the key list shows "Aim gun: On").
4. Hold **LT** to aim (the game's camera and crosshair take over; the right stick aims, so no tricks while aiming).
5. Pull **RT** to fire. An empty clip reloads by itself; **B** while holding LT reloads early.
6. **LB** + **B** again: gun mode off.

Aiming while standing with the board in hand drops the board.

Getting on the board puts a gun in her hand away. Outside gun mode, drawing a weapon from Leonida's wheel (hold **LB**) puts the board away. A mission that starts does the
same; you can take the board out again during the mission. Being wanted never does. ini: `stow_on_weapon`, `stow_on_mission`.

### go faster or jump higher

While riding, on the board, with wheels on the ground:

| Press | Does |
|---|---|
| **LB** + **A** | Speed boost (adds speed in the direction you're rolling) |
| **LB** + **X** | Jump boost (pops you upward) |

Both work on the ground, in the air and on a rail: in the air the jump boost adds height and the speed boost adds
speed the way you're going; on a rail the speed boost speeds the grind up along the rail and the jump boost pops you
off it upward. They're refused off the board or while bailing; the key list says why.

Pushing also tops out a little higher the fitter the character is (Leonida's cardio), up to `cardio_speed_percent` (8). It is
never lower than Skate 3's own speed.

### change the camera or my stance

| Press | Does |
|---|---|
| **LB** + **L3** | Camera high / low |
| **LB** + **R3** | Stance regular / goofy |

The camera resets to the ini value the next time the game starts. The stance is remembered per character (skate menu >
**Skater**).

#### first person

Switch it on with the Native First Person mod (Leonida's camera menu, **Y**), best before you get on. While Leonida is in first
person you ride through her eyes: the view looks where the board goes and stays level, so spins and flip tricks do not
turn it over. Upside down (handplants, body flips) it is Skate's camera for that moment. A fall and walking are Leonida's own
first person. ini: `skate_first_person=0` = always Skate's camera, `skate_first_person_flips=1` = her eyes upside down too,
`skate_first_person_fov` = degrees across (0 = the same as Native First Person's `fov_on_foot`).

### pick a different board

Skate menu > **Board**: **A** opens a group (Boards, Jokes, Weapons), **A** on a board picks it. It is applied at
once and remembered, for Lucia and Jason separately.

### review a ride

Press **View** (PlayStation **Create / Share**) or **PgDn** while riding to review up to 15 seconds.
**PgDn** or **View** again leaves it. Use **1** / **3** to jump between camera keys.
Use **LT / RT** to scrub backward or forward, release to pause, and tap **LB / RB** to step frames.
Playback supports 1×, 0.5× and 0.25× with matching Skate audio. Traffic and pedestrians remain live.

Choose the recorded camera, free camera, tripod or keyframed path. Press **R3** or **Tab** for
keyframe editing and use the D-pad prompts to manage up to 32 keys. Finish editing before
ending the ride. Clips and camera keys are temporary.

### build a skate park

Use **R3 + X** or **F** to toggle ground snapping and **R3 + Y** or **M** to place a session
marker at the camera target. A saved layout keeps the scale of each ramp. While riding,
use **LB + D-pad up** or **PgUp** to return to the marker. **RB + R3** toggles free flight.
Resuming from flight or returning to an editor marker resets momentum and clears replay history.


The park editor is a free camera with a palette (ramps, rails, ledges, bowls, park pieces and more).

**The palette is empty for now.** The Leonida props it used to hold were removed (they were not good enough); Skate 3
pieces will come later. Layouts that mention a removed piece still load: that piece is skipped (one line in the log).
Pieces you add yourself from the world (see the label editor below) still appear. After updating, run `setup.ps1 -From gen-ramps`
once so the old pieces leave the palette.

**Park editor.** Open it from the skate menu (**Park editor (free camera)**) or press **F3**. If you were
skating, skating stops first and starts again when you leave. You are frozen and can't
be hurt while editing. The card at the bottom always shows the buttons for what you're doing.

Flying and choosing:

| Press | Does |
|---|---|
| **Left stick** | Fly |
| **Right stick** | Look |
| **RT / LT** | Up / down |
| Hold **L3** | Fly faster |
| **D-pad left / right** | Palette category |
| **D-pad up / down** | Palette item |
| **R3** | Grid: off / 0.25 / 0.5 / 1 m |
| **Back** | Editor menu (see below) |
| Hold **B** | Leave the editor |

Nothing held:

| Press | Does |
|---|---|
| **A** | Spawn the selected piece where you aim (you then hold it) |
| **X** | Grab the piece you aim at |
| **Y** | Delete the piece you aim at |
| **LB / RB** | Turn the aimed piece by one step (15 degrees by default) |

Holding a piece (it follows your aim):

| Press | Does |
|---|---|
| **Left stick** | Nudge it |
| **RT / LT** | Lift / lower it |
| **LB / RB** | Turn it by one step |
| **L3** | Switch which way LB / RB turn: yaw, pitch, roll |
| **X** | Let go (place it) |
| **A** | Place a copy and keep holding |
| **B** | Put it back where you picked it up |
| **Y** | Delete it |

Editor menu (**Back**; **D-pad up / down** to pick, **A** to use, **B** to close): Snap to ground, Grid, Rotate
step (5 / 15 / 45 / 90 degrees), Layout slot (1-4), Save layout to slot, Load layout slot, Clear all pieces (press A
twice), Exit editor.

Your pieces are saved automatically and come back next time. The 4 layout slots are separate saved parks you can
switch between.

### label things in the world (and add them to the park editor)

The world label editor is a separate free-camera tool (a VISE Luau script, `tools/luau/world_labels.luau`). Copy it
into `<VISE folder>\scripts\` by hand (the folder holding `vise_core.dll`); Setup doesn't install it. Labels are notes only: they don't change
collision or skating. One use is to add real objects from the city (benches, barriers, ...) to the park editor's
palette. *(Park picks: not yet tested in game.)*

| Press | Does |
|---|---|
| **F8**, or **RB** + **D-pad up** | Free camera on / off |
| **Left stick** / **Right stick** | Fly / look |
| **RT / LT** | Up / down |
| Hold **L3** | Fly faster |
| **A** | Label what you aim at (opens the label menu) |
| Hold **B** | Leave |

It is also in the skate menu: **LB** + **D-pad right** > **Debug** > **Free camera (World Labels)** (vise-skate presses the script's F8
for you). The script no longer adds a Mods page (F10 / LB + RB) or a VISE Menu entry.

The label menu (**A**):

| Row | Does |
|---|---|
| **Type** | What it is: Static map, Entity (object), Mover, Fixed prop, Rail / grind edge, Floor / deck, Wall, Ignore, Other |
| **Descriptor** | **D-pad left / right** through presets: deck, rail, ledge, fence, barrier, bridge, ramp, stairs, curb, bench, pole, sign |
| **Type Descriptor...** | Type your own on the on-screen keyboard |
| **Park editor** | Add this object to a park editor section (No, Ramps, Rails, Ledges & blocks, Bowls / pipes, Park pieces, Misc). Greyed out for map geometry and things that aren't objects |
| **Save Label** / **Delete Label** | Save, or delete an existing label |

To put your park picks into the palette, close the game and run this in the vise-skate folder:

```
.\setup.ps1 -From gen-ramps -Force -Install
```

Then start the game. Each section holds at most 12 pieces (64 in all). Picks that don't fit are skipped with a
"section is full" message.

## VISE Menu pages

Open VISE Menu with **F4** or **Insert**, or **RB** + **D-pad left** on the pad (VISE's default; changeable in VISE
Menu settings). vise-skate no longer uses F4 or Insert, and while VISE Menu is open the park editor and the review
ignore the keyboard. Keep VISE's pad combo on **RB** + **D-pad left** or **RB** + **A** (not **LB** + **D-pad left**:
that starts and stops skating). D-pad moves, **A** picks, **B** goes back. vise-skate adds one small page, **Skate**, as a fallback;
everything else is in the [skate menu](#the-skate-menu):

| Row | Does |
|---|---|
| Start skating / Stop skating | Same as **LB** + **D-pad left** |
| Open skate menu | Same as **LB** + **D-pad right** (close VISE Menu to use it) |
| Status (logged) | Writes the status to the log |

## Keyboard keys

Skating has no keyboard keys. These few exist for starting, the park editor and the review. They sit off VISE's and
vodka's own keys (VISE Menu F4 / Insert, VISE freecam / noclip F5 / F6 if you turned them on, vodka F5 to F10, `[` `]`).
Change them in the `[keys]` block of `vise-skate.ini` (a key name such as `F11`, `PgUp`, `Pause`, `Q`, or a number such as
`122`; `0` or `off` = no key; restart the game after a change; the keys in use are written to `vise.log` as `keys: ...`).

| Key (`vise-skate.ini`) | Default | Does |
|---|---|---|
| `key_start_stop` | **F11** | Start / stop skating (same as **LB** + **D-pad left**) |
| `key_editor` | **F3** | Open the park editor |
| `key_marker` | **PgUp** | Return to the marker while riding (same as **LB** + **D-pad up**) |
| `key_replay` | **PgDn** | Start / end the review (same as **View**; also resumes it after photo mode) |
| `key_rescue` | **Pause** | Rescue: stop skating and recover from a stuck phone or pose |

The old stop key **F10**, the park editor's **Insert** and the review's **[** **]** are gone (use **F11** to stop and **1** / **3**
for camera keys). The pad chords are fixed.

## Traps and fixes

| Problem | Fix |
|---|---|
| Stuck frozen, or walking through things, after you stop skating | Start skating and stop again (**LB** + **D-pad left** twice) |
| The phone won't open | It is blocked while **LB** is held, while the key list is up, and for a moment after you stop skating. Let go of LB and of **D-pad up**, wait, try again |
| Can't find the Boards / Teleport lists | They are in the skate menu: **LB** + **D-pad right** |
| The LB key list or the skate menu doesn't show | Switch the game to borderless or windowed (exclusive fullscreen hides them) |
| LB + D-pad left does nothing | Get out of the car, finish the cutscene, or wait until you can move freely |
| Pressing A/X/B with LB held doesn't push/brake | With LB held, face buttons are boosts and gun mode. Let go of LB |
| Gun mode: LT does nothing | Equip a gun on foot before you start skating |
| Boost refused | Be on the board, not bailing |
| Park editor won't open | Get out of the car / cutscene; if you were skating, it waits for skating to stop |
| Park pick missing from the palette | Run the `setup.ps1 -From gen-ramps` step above and restart the game; check that its section wasn't full |
| Changed `vise-skate.ini`, nothing happened | The plugin reads it at game start: restart the game. Luau scripts (like the label editor) reload by themselves |

## Settings (vise-skate.ini)

`vise-skate.ini` sits in `<VISE folder>\plugins\` (the folder holding `vise_core.dll`). Changes take effect the next time the game starts. Reinstalling keeps
your edits; to get a newer version's keys and defaults, delete it (or run `install.ps1 -All`) and install again. The ones
worth changing:

| Key | Default | What it does |
|---|---|---|
| `wipeouts` | `forgiving` | Fall mode at start: `normal`, `forgiving` or `off` |
| `wipeouts_forgiving` | `3,5,6,8,11,19` | Which fall reasons `forgiving` ignores |
| `carry_arm_out_deg` | `14` | Walking with the board under the arm (left for regular, right for goofy): how far that arm stays off the side |
| `carry_tuck` | `1` | While she needs her hands (phone, food, drink, a door) the board goes up under her arm, nose up. `0`: it stays in the hand |
| `carry_tuck_nose_deg`, `carry_tuck_out_cm`, `carry_tuck_arm_deg` | `28`, `0`, `26` | Up there: how far the nose points up, further out from her ribs, how far the arm stays off them |
| `skate_throw` | `1` | Walking: dropping and throwing the board plays Skate 3's own move on the upper body, Leonida keeps the legs. `0`: the older clips |
| `skate_jump` | `1` | Jumping with the board in hand takes off as high and fast as Skate 3's jump; vaults, climbs and ledges stay Leonida's. `0`: Leonida's jump |
| `skate_jump_height` | `0` | Height of that jump in metres; `0`: Skate 3's own |
| `skate_jump_stretch` | `1` | Leonida's jump animation is slowed to last as long as that jump. `0`: at its own speed |
| `step_on` | `1` | Y on the ground puts the board down and steps on, also from a run; then she is back at her running speed. In the air it is Skate 3's caveman. `0`: the running leap on the ground too |
| `mount_gaits` | `1` | Y on the ground plays Skate 3's mount for the way she moves: standing, off her first step, walking, jogging / running, sprinting. `0`: always off a first step, as before |
| `dpad_game` | `1` | On the board the D-pad (without LB) is Leonida's. `0`: only down (HUD) |
| `gta_walk` | `1` | `1`: off the board you walk as in Leonida, board in hand. `0`: Skate 3's own walking |
| `lifecycle` | `1` | `1`: start on foot with the board in hand (press Y). `0`: start on the board |
| `camera_type` | `high` | Start camera: `high` or `low` |
| `presentation_flags` | `1` | Add `8` (so `9`) to start in goofy stance, for a character without a saved **Skater** setup |
| `camera` | `1` | `0` uses Leonida's camera instead of Skate 3's |
| `board_model` | `skateboard` | Start board (the Boards page choice overrides it) |
| `board_on_stop` | `ground` | When skating ends by itself, leave the board on the ground or `delete` it |
| `pad_menu_start_dpad` | `left` | `right` swaps the start/stop and next-page D-pad directions |
| `audio`, `audio_volume` | `1`, `1.0` | Skate 3 sounds on / off, volume |
| `react_peds`, `react_cars`, `react_rumble` | `1` | Hit reactions for people, cars, controller rumble |
| `boost_speed_mps`, `boost_jump_mps` | `6`, `25` | Strength of the speed and jump boosts (also skate menu > Settings) |
| `boost_speed_cooldown_ms`, `boost_jump_cooldown_ms` | `0` | Wait between boosts |
| `gun_damage`, `gun_interval_ms`, `gun_reload_ms` | `40`, `160`, `1500` | Gun mode damage, time between shots, reload time |
| `gun_drop_board` | `1` | Aiming while standing drops the board |
| `tricks` | `on` | Skate 3 trick names on screen |
| `gesture_up` / `_down` / `_left` / `_right` | `23` / `7` / `24` / `22` | Which Skate 3 gesture each D-pad direction plays (37 or more = off) |
| `deck_coll_skating` | `1` | Board deck collision while skating |
| `live_static_bounds` | `on` | Use the game's own loaded map collision (experimental) |
| `live_prop_shapes` | `on` | Read prop and moving-object collision from the game (drawbridges, gates, broken objects) |
| `bnd_props_all` | `cover` | Solid street objects near you (poles, signs, benches, tables, trees off) block the board: `off`, `cover` or `all` |
| `wcache` | `1` | Use the world-cache tiles together with the game's live map collision |
| `ramps`, `forge` | `1` | Ramp models in the park editor, and the park editor, on / off |
| `key_start_stop`, `key_editor`, `key_marker`, `key_replay`, `key_rescue` (block `[keys]`) | `F11`, `F3`, `PgUp`, `PgDn`, `Pause` | Keyboard keys, see [Keyboard keys](#keyboard-keys) |
| `forge_invert_y` | `0` | Invert look up/down in the park editor |
| `legend` | `overlay` | The LB key list and skate menu; `hint` uses the game's hint box, `off` hides it |
| `fall_guard` | `1` | Put you back on a safe spot if you fall through the map |
