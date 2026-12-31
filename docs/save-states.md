# Save states

F5 keeps the game where it is, F8 goes back there, Shift+F8 to the state before. `states/quick.state` and
`states/before.state` (TLS_STATES names the folder; without it there are none). Buttons on the pad only where the player
chose some in SETUP (SAVE_PAD, LOAD_PAD; WIIKIT_STATE_SAVE_PAD and _LOAD_PAD, SDL's names joined by +).

## Why it is possible

In recompiled code a thread's place is in the PC's own call stack, which can't be written to a file. But at the end of
every frame all four of the game's threads wait at the same few places, and everything else they know is in the game's
registers and memory. So a state is taken only then, and holds:

- the game's memory and each thread's registers (`PPCContext`);
- what the replacement for the Wii's hardware keeps: `State` parts in os, ios, hw, wpad, ax, rso, gx (the two register
  sets and the copies of the screen the game draws with), and the port's own in `tools/tls.cpp` (`port_state`).

To load, the old threads end and new ones start at the return addresses that were in the registers and in the game's
own stack. The recompiler makes a function of its own for each such address: `tools/tls-resume.txt`, given with
`--resume`. If a thread waits anywhere else, the state is refused, and asked for again for up to 150 frames;
WIIKIT_STATELOG=1 lists places that are not in the file. A thread in the middle of an interrupt or a disc request also
means waiting for a later frame.

## The file

`wiikit/runtime/state.cpp`: a head with the version of the layout (`kLayout`), the port's own version (`state_set_port`)
and a sum over the disc's file table, then the parts, packed in blocks of 1 MB, each with a sum of its own: a damaged file is refused. **Raise `kLayout`, or the port's version,
whenever a part writes something else**; an older state is then refused with a message. A state made with the undub patch
needs it on again. Taking one stops the game for about 0.3 s; packing and writing go on beside it.

A state holds the game's memory: never put one in the repository or a package.

## Not in a state

The save files (`nand/`): going back does not undo saves made since. Pictures in between two frames: the first picture
after loading is one of the game's own.

## Trying it

WIIKIT_PADFILE scripts know S (save), O (load) and P (load the one before).
