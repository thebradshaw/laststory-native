# HDR (Windows, experimental)

SETUP, Settings, Picture, "HDR": HDR=2 (Soft) or 4 (Bright), 0 off (default). WIIKIT_HDR passes it on.

- **The game has no brightness above white to show.** Measured with a floating-point frame buffer in the town and the
  tavern: in the middle of a frame light adds up to 1.8 times white on 0.1 to 2.5% of the picture, but the game's
  last passes (glow, colour grading) go through 8-bit textures, and what reaches the screen ends at 1.0. So the
  bright parts of the finished picture are made brighter (`wiikit/runtime/hdr.h`), large patches more than small
  ones, so that white letters don't glare.
- **How it gets to the screen.** The window asks the driver for 16-bit floating-point colours
  (WGL_TYPE_RGBA_FLOAT_ARB, through SDL). Windows takes such a window as scRGB: linear light, 1.0 is 80 cd/m2. The
  desktop's white and the screen's headroom come from SDL, once a second. SDL can't say whether the window really got
  such pixels, so the driver is asked; where it did not, there is an ordinary window and no HDR.
- Only where a screen has HDR switched on in Windows when the game starts. log.txt has the lines "video: HDR".
- Other way, if this one fails on real drivers: a DXGI swap chain shared with OpenGL (WGL_NV_DX_interop2).

Testing without such a screen: WIIKIT_HDR_PRETEND=0.25,4 (white, headroom) with WIIKIT_HDR=4 draws it on an ordinary
window, all four times darker; WIIKIT_HDR_ANYWAY=1 asks for the window whatever the screen says.
**Not yet seen on a real HDR screen.**
