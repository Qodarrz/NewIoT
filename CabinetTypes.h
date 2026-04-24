#pragma once

#include <Arduino.h>

// Shared small types used across modules.

// Drawer action coming from MQTT / control logic.
enum class DrawerAction : uint8_t {
  Open  = 1,
  Close = 2,
  Stop  = 3,
};
