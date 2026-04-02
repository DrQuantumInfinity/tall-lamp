# Tall Lamp MQTT Rewrite (2026-03-30)

Rewrote the ESP32 tall lamp firmware from Matter SDK to standalone ESP-IDF with native MQTT.
This eliminated the ~10-second poll lag and fixed scene support in Home Assistant.

## Hardware

- 3 PWM channels (GPIO 17/18/19) at 2600K/3000K/5000K
- Unused RGB on GPIO 5
- Brightness + color temp only (no RGB for now)

## MQTT

- **Lamp IP:** 192.168.0.212
- **Broker:** 192.168.0.218:1883 (oldlaptop)
- **State topic:** TallLamp/state (retained)
- **Command topic:** TallLamp/set
- **Availability:** TallLamp/available (LWT)
- **HA discovery:** homeassistant/light/tall_lamp/config

## Features

- NVS state persistence with 1-second debounced saves
- OTA via POST /update
- REST API at /api/light
- Old lamp-mqtt-bridge service removed from oldlaptop

## Build gotchas

- C++20 `std::lerp` conflicts with custom `lerp()` in ColorUtils — renamed to `color_lerp()`
- Need `#include <cstring>` for `strncpy` in main.cpp
- HA needs `supported_color_modes: ["color_temp"]` not legacy `color_temp: true`
- LWT `offline` can stick after OTA reboot — lamp publishes `online` on reconnect but race possible
