# Taken over from JS-linger's Android port

[The Last Story Android port](https://github.com/JS-linger/last_story_android_port) by JS-linger is built on this port's
version 1.1 and is GPLv3 like it. The author offered their work for the PC version, with credit and a link. These were
written anew for this code after theirs (commit 8171b60); each place in `wiikit/runtime/video.cpp` says so.

## Fast movement (`rigid_turn`, `moves_on`; theirs: `continuity.patch`, `lights.patch`)

In pictures in between, a thing that lands far from its last place is taken for another thing and not drawn on its way.
One that set off faster than 3 units a frame was taken for such a leap in *every* frame. Now a second step of like length
and direction shows that it moves. Something put elsewhere once, or going to and fro, is still not smeared across the room.

Found on the way, ours: dust, glows and the sky go along with the camera, so when the camera itself flew more than 3 units a
frame they all counted as leaps and were drawn half a step off. They are now told by standing still before the eye. In a run
through the first dungeon, leaps fell from 463 to 270.

`WIIKIT_LEAP_OLD=1` is the old way, `WIIKIT_LEAPLOG=1` lists leaps and what was kept.

## Materials and samplers used again (`material_block`, `sampler_for`; theirs: `materials.inc`)

A draw's material goes to the graphics card once and is used again while it is there, by the picture in between too. A
sampler is made once for each way of reading a texture, where each change took up to twelve calls. Pictures are the same to
the last bit. In the town, of about 200 to 290 material changes a frame 100 to 175 still go to the card.

## Joined strips (`joined_strips`; theirs: `restart.inc`), off by default

*Testing, Join drawing calls* (`STRIPS=1`, `WIIKIT_STRIPS`). Strips that belong to one draw go out as one, with a
"start again" between them. The picture is the same to the last bit.

On a phone this took away 95% of the calls. On PC less is to be had: desktop OpenGL takes such a draw in one call already,
and most of the game's models are kept ready joined since build 74. In the town and the first dungeon 0 to 10 draws
a frame are left, with 0 to 1100 strips in them. Whether a graphics card is quicker with it has to be measured on one: `log.txt` has
a line with the counts (`draws of several parts`) beside the renderer's times.

Not taken over yet: their work on swords, hands and joints (`pose.patch`, `weapon.patch`, `pivot.patch` and others).
