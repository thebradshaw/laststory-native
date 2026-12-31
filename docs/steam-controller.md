# Steam Controller

Valve's Steam Controller of 2026 (two sticks, two trackpads, four back grips L4 R4 L5 R5, gyro), and the first one of 2015.

**How it reaches the game.** SDL 3.4 has a driver of its own for the 2026 controller (`SDL_hidapi_steam_triton.c`, in SDL
since 3.4.0; 3.2, which the port used up to 1.2, has none). The game and SETUP set `SDL_JOYSTICK_HIDAPI_STEAM=1` before SDL
starts, so it is used by its receiver (the puck), a cable or Bluetooth. SDL switches the controller's own mouse emulation
("lizard mode") off while it has it. Its face buttons are in the Xbox places with the Xbox letters, so ICONS=xbox fits it.

Started from Steam (as a non-Steam game, or with Steam Input on), Steam has the controller and shows the game a virtual Xbox
pad instead; the trackpads then do what Steam's layout for the game says. With Steam open in the background and the game
started on its own, Steam's desktop layout can move the mouse at the same time: add the game to Steam, or close Steam.

On Linux SDL reads it through `/dev/hidraw*`, which needs Valve's udev rules (the `steam-devices` package, or Steam itself);
without them it is an ordinary pad, no trackpads.

**What it does here** (`trackpads` in wiikit's video.cpp; any pad with two trackpads):
- Right trackpad: the camera, as a mouse turns it. The finger's speed is the right stick's push (a swipe across the pad
  in a quarter of a second pushes it fully); a flick dies away over about 0.12 s after the finger lifts. The stick wins
  when it is pushed further. TRACKPAD (WIIKIT_TRACKPAD_SPEED) 1, 0.5, 2, or 0 for off.
- Left trackpad pressed down: the D-pad, four ways, by the side pressed (nothing within 0.12 of the middle).
- Back grips, Quick Access and the trackpads' clicks: free; SETUP can give them to save and load states, and names them
  R4 L4 R5 L5 (SDL's paddle1 to paddle4), Quick Access (misc1), Left and Right trackpad (touchpad, misc2).

**Tested** (2026-12-31) only with SDL's virtual joystick posing as one (Valve's vendor id, two trackpads): a swipe gives
the camera a 0.8 push that fades in about a quarter of a second, a slow drag a small one, the left pad pressed at its
top, right and bottom gives Up, Right and Down, and the middle nothing. Nobody has tried a real one: Chris has none.

**Not done:** gyro aiming with the crossbow (SDL gives the gyro); a picture of this controller in the tutorials' films.
