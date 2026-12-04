#pragma once

#include <HalGPIO.h>

// A slide switch (Picco) owns the frontlight's on/off state, so the UI must not offer its own light toggle or
// switch the light on behind the switch.
inline bool slideSwitchOwnsLight() { return gpio.hasToggleSwitch(); }
