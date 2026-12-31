#pragma once
#include "video.h"

// Only remap the physical pad, before adding any touch input.
void tls_set_controller_swaps(bool ab, bool xy);
uint32_t tls_controller_buttons(uint32_t buttons);

// The UI publishes a complete Classic Controller state, with positive Y up.
// Only a successful KPADRead on channel zero may advance the button latch.
void tls_touch_input(uint32_t buttons, float lx, float ly, float rx, float ry, bool clear);
ClassicState tls_touch_state(bool kpad_read);
ClassicState tls_player_one(ClassicState physical, bool kpad_read);
