# Going Commando Magneboots

A native mod for [OpenRAC](https://github.com/OpenRAC/OpenRAC)'s port of Ratchet & Clank: Going
Commando's **Gravity Boots** in place of the **Magneboots**. On magnetic surfaces Ratchet walks,
runs, jumps and fights as on any ground, and a jump, a double jump or a step off an edge comes back
down onto the surface. The item keeps its name.

[![Going Commando Magneboots in game (video)](docs/video-thumbnail.jpg)](https://youtu.be/TKqdbXuQDlA)

*▶ [Watch it on YouTube](https://youtu.be/TKqdbXuQDlA) (14 s, with sound).*

In Ratchet & Clank the Magneboots have a slow magnet walk of their own (state 0x3F): about 3.5 units
a second, a stop to turn when the stick points more than 70 degrees away, X as a hop on the spot,
weapons and quick select locked, and the surface let go of 0.3 units off it. Going Commando has none
of that: its magnetic surfaces are plain ground with their own gravity.

**Needs OpenRAC with mod interface 1.22 or later**, for three hook points it uses
(`rac1.player.enter_move_state`, `rac1.player.resolve_gravity_mode`,
`rac1.player.update_equipped_items`); the edge assist uses the game's collision query (1.17), the
wider tracks the collision triangles (1.12), and both those and the stop dead use
`rac1.player.update_movement` where the game has it (without it the mod still loads, and puts his
rotation back on a wing as the tick began). Until a release has it, that is the launcher's
**Dev** update channel (Settings); the launcher holds the mod back on an older one rather than
install something that cannot load. It is built against the SDK's source at a commit of OpenRAC's
`develop` (`sdk.lock`), back to a released SDK once there is one.

## How it works

Everything that makes the magnet walk hangs on one flag, the hero's "held by the Magneboots"
(`Hero.unk308`). The mod:

- **turns the magnet walk and the hop into the run and the jump** as his state machine asks for
  them (`enter_move_state`, the flag hidden from the state change);
- **unlocks his items** (`update_equipped_items`, the flag hidden from it);
- **keeps the Magneboots on** through those state changes: with the flag hidden, the game would put
  back the foot item he wore before them (the Grindboots) at every step or shot on the surface, and
  at the first-person look with a gun in hand (the weapon's update, inside his item update, turns
  the look into its aiming state; the state change is told the flag as it was there);
- **gives his gravity Going Commando's rule** (`resolve_gravity_mode`): the surface's while a
  magnetic surface is within 2.5 units under him, and on through the air off it, with its normal
  remembered (and the ground probe looking along it), until he lands, 1.5 seconds have gone by, or
  he has been a third of a second with no magnetic surface under him: past the side of a track
  upside down, it lets go and he falls, instead of being pulled on up into the sky;
- **keeps that gravity on any ground tilted more than 45 degrees** he walks on while held, magnetic
  or not, as long as it goes on from the surface (no more than 0.3 behind its plane, no more than
  0.6 proud of it): the pad under the Oltanis elevator he rides upside down at the top of a
  magnetic track no longer drops him through it, and a jump onto a plain ledge on a track (the
  beams along Drek's Fleet's underside track) is no fall. Plain rock a raised track stands proud of
  (Orxon's ceiling track by 0.8) is not the track: off its edge he falls, as in Going Commando,
  instead of hanging on the rock below a ledge he could only jump back up;
- **moves his run as the magnet walk moved** where the game's run, written for the world's gravity,
  does not (`set_planar_velocity`): on a moving platform (Drek's Fleet's flipping magnet elevators)
  he is put on it every tick, as the magnet walk and his idle states do, instead of the platform
  turning out from under him; and a tick off the ground (a seam between two track pieces, the next
  a few hundredths deeper) keeps his speed along the surface instead of stopping him dead, the most
  likely reason he stuck at the joins until he jumped;
- leaves the flag to his collision, which uses it to let him walk from the floor up a magnetic wall.

**Edge assist.** The run makes a narrow magnetic track easy to run off, where the slow magnet walk
made it hard. Running on a magnetic surface, Ratchet looks a few steps ahead with the game's own
collision; where the ground runs out there, his velocity is turned along the edge to the nearest
direction that keeps ground under him, losing only the part that went out over it
(`set_planar_velocity`, before his movement and collision use it). Walls, ramps and the surface
wrapping over an edge are left to the game. Plain ground beside a wall or ceiling track counts as
ground only flush with it: the rock a raised track stands proud of is an edge (until 1.0.5 it was
taken for ground, so the assist let him run off the outer side of Orxon's sharp ceiling turn). Push straight out over the edge for about a third of a
second and he steps off. Jumps are never touched. It is the **Edge assist** setting in the
launcher's Mods tab, on by default.

Where the track turns under him rather than him turning off it (the stick held as it was when the
way ahead was last clear), he is held for about 0.4 s instead of 0.3, time to turn the stick: on
Batalia the wall strip on the side of a beam meets the curl up to the ceiling at a right angle, and
run into the beam's end the way on is 90 degrees up the wall.

**Wider tracks.** Going Commando's magnetic tracks are about twice as wide as Ratchet & Clank's
(by their collision, a median strip of 3.7 against 1.8; Batalia's is 1.5). A mod cannot change the
level's collision, so the mod keeps strips of its own: past each free edge of a magnetic face (no
face of any kind goes on from it) a "wing" in the face's plane, **Wider tracks: width** wide (0.2 by
default, tuned in play; 1.1 would match Going Commando), made at run time from the collision around
him (`collision_triangles`; the level's own faces, not a moving platform's) and made again as he
goes. That call reads the collision cell by cell, so a face that spans several 4-unit cells comes
once for each, and gives the corners in the game's winding, its normal pointing into the surface;
both are undone before the edges are looked at. The game's collision never sees a wing, so after
the ground probe (`update_motion_input`) the mod puts him on one as the probe puts him on ground it
found: where his move took him, on the wing's plane, with the probe's fields (ground type, point,
normal, distance, frames in the air) written as for magnetic ground, his movement along the
surface kept and his rotation as his turn left it before the tilt (`update_movement`; the tilt
toward the world's up that the empty probe starts would otherwise turn him on a tilted wing). Real
ground the probe finds facing within 60 degrees of the surface is the game's; the side face of the
strip itself (on Batalia's curl at 88 degrees to it) is not, and does not keep him off the wing. The
edge assist's look ahead sees the wings, so it turns him at their edge. It is the **Wider tracks**
setting, on by default.

**Stop dead.** The game's stop bleeds his run's speed off along the way he ran, in the plane his run
was in; on a curl or a slope that plane has turned by the time it has bled off, and the slide goes
somewhere unexpected. Held to a magnetic surface and on the ground, in the stop and the stand his
movement along the surface goes (his velocity and the stop's move impulse), and he stops where he
let go of the stick. It is the **Stop dead** setting, on by default.

## Build

```sh
python3 tools/fetch_sdk.py          # the SDK sdk.lock pins, into .sdk/
cmake -S . -B build -G Ninja
cmake --build build && ctest --test-dir build
python3 .sdk/openrac-mod-sdk-*/tools/package_mod.py build/package/gc_magneboots
```

## License

MIT.
