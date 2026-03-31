#pragma once

#include <stdint.h>
#include <stdbool.h>

struct LightState {
    bool on;
    uint8_t brightness;   // 0-255
    uint16_t color_temp;  // mireds, 153-500
};

// Initialize LEDCluster hardware and load saved state from NVS.
void light_controller_init(void);

// Update light state. Applies to LEDs, debounce-saves to NVS,
// and calls the on_change callback if set.
void light_controller_set(const LightState &state);

// Get current state.
LightState light_controller_get_state(void);

// Register a callback invoked on every state change (for MQTT publish).
// The callback receives the new state.
typedef void (*light_state_change_cb_t)(const LightState &state);
void light_controller_on_change(light_state_change_cb_t cb);
