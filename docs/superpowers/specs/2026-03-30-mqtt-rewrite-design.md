# Tall Lamp Firmware Rewrite: Matter → MQTT

## Goal

Replace the Matter SDK with native MQTT on the ESP32 tall lamp. The result is a simple ESP-IDF project with WiFi, MQTT, LED control (brightness + color temperature), HTTP REST API, and OTA updates. No Matter, no bridge script, instant HA state updates.

## Architecture

```
┌─────────────────────────────────────┐
│           ESP32 Firmware            │
│                                     │
│  ┌───────────┐    ┌──────────────┐  │
│  │ MQTT      │───▶│ Light        │  │
│  │ Client    │◀───│ Controller   │  │
│  └───────────┘    └──────┬───────┘  │
│  ┌───────────┐           │          │
│  │ WebServer │───────────┘          │
│  │ (REST+OTA)│                      │
│  └───────────┘    ┌──────────────┐  │
│                   │ LEDCluster   │  │
│                   │ (PWM driver) │  │
│                   └──────────────┘  │
└─────────────────────────────────────┘
         │                    │
    MQTT broker          3x PWM LEDs
  192.168.0.218         GPIO 17/18/19
```

## Components

### 1. Files to keep unchanged

| File | Purpose |
|------|---------|
| `LEDWidget.cpp/.h` | Single LED PWM driver (LEDC, 5kHz, 8-bit) |
| `LEDCluster.cpp/.h` | 3-channel color temp mixing (2600K/3000K/5000K on GPIO 17/18/19) |
| `ColorUtils.cpp/.h` | Multi-point interpolation math |

These have zero Matter dependencies and work as-is.

### 2. Files to remove

| File | Reason |
|------|--------|
| `AppTask.cpp/.h` | Matter attribute event loop — replaced by LightController |
| `DeviceCallbacks.cpp/.h` | Matter callback bridge |
| `Button.cpp/.h` | Dead code, no button wired |
| `WiFiWidget.cpp/.h` | WiFi status LED on GPIO 2 — lamp doesn't need it |
| `Globals.cpp/.h` | Just held WiFiWidget instance |
| `DeviceWithDisplay.cpp/.h` | Display support, not used |
| `QRCodeScreen.cpp/.h` | Matter QR code, not used |
| `StatusScreen.cpp/.h` | Display screen, not used |
| `AttributeChangeEvent.h` | Matter event struct |
| `CHIPProjectConfig.h` | Matter config |
| `lighting-app.matter` | Matter data model |
| `lighting-app.zap` | Matter data model |
| `Kconfig.projbuild` | Matter Kconfig options |

### 3. New: `main.cpp` (rewrite)

Firmware entry point. Initialization order:

```
nvs_flash_init()
esp_event_loop_create_default()
wifi_init_sta()           // Connect to WiFi with hardcoded creds
light_controller_init()   // Init LEDCluster, load state from NVS
webserver_start()         // Start HTTP server
mqtt_client_init()        // Connect to broker, subscribe, publish discovery
```

WiFi credentials:
- SSID: `TELUS5102-2.4G`
- Password: `cerbandtarot`
- Auto-reconnect on disconnect

### 4. New: `LightController.cpp/.h`

Central state manager. Owns the state and the LEDCluster.

**State variables:**
```c
static bool g_on = false;
static uint8_t g_brightness = 200;     // 0-255
static uint16_t g_color_temp = 300;    // mireds, 153-500
```

**Functions:**
- `light_controller_init()` — Init LEDCluster (GPIO 17/18/19, temps 2600/3000/5000K), load last state from NVS
- `light_controller_set(bool on, uint8_t brightness, uint16_t color_temp)` — Update state, apply to LEDs, save to NVS, publish MQTT state
- `light_controller_get_state()` — Return current state struct
- `light_controller_apply()` — Internal: call `LEDCluster::Set()`, `SetBrightness()`, `SetColorTemp()`

On any state change (from MQTT or REST):
1. Update state variables
2. Apply to LEDCluster
3. Save to NVS (debounced, not on every brightness slider tick — 1 second delay)
4. Publish state to MQTT

### 5. New: `MqttClient.cpp/.h`

MQTT client using `esp_mqtt` (built into ESP-IDF).

**Broker:** `192.168.0.218:1883`
**Credentials:** user `homeassistant`, password from existing broker config

**Topics:**

| Topic | Direction | Retained | Purpose |
|-------|-----------|----------|---------|
| `TallLamp/state` | Publish | Yes | Current state JSON |
| `TallLamp/set` | Subscribe | No | Incoming commands |
| `TallLamp/available` | Publish (LWT) | Yes | Online/offline |
| `homeassistant/light/tall_lamp/config` | Publish | Yes | HA auto-discovery |

**State JSON** (published on every change):
```json
{"state":"ON","brightness":200,"color_temp":300}
```

**Command JSON** (subscribe, any subset of fields):
```json
{"state":"ON","brightness":128,"color_temp":400}
```

**HA Discovery payload** (published once on connect, retained):
```json
{
  "name": null,
  "unique_id": "tall_lamp_esp32",
  "schema": "json",
  "state_topic": "TallLamp/state",
  "command_topic": "TallLamp/set",
  "brightness": true,
  "brightness_scale": 255,
  "color_temp": true,
  "min_mireds": 153,
  "max_mireds": 500,
  "availability_topic": "TallLamp/available",
  "payload_available": "online",
  "payload_not_available": "offline",
  "device": {
    "identifiers": ["tall_lamp_esp32"],
    "name": "Tall Lamp",
    "manufacturer": "Custom",
    "model": "ESP32 MQTT Lamp"
  }
}
```

**On connect:**
1. Publish discovery payload (retained)
2. Publish `online` to availability topic (retained)
3. Subscribe to command topic
4. Publish current state

**LWT:** Broker publishes `offline` to `TallLamp/available` when connection drops.

### 6. Modified: `WebServer.cpp/.h`

Keep the existing structure but replace Matter attribute access with `light_controller_get/set()`.

**Endpoints kept:**

| Method | Path | Change |
|--------|------|--------|
| GET | `/` | Status page — remove Matter info, keep firmware version/uptime/heap/RSSI |
| GET | `/update` | OTA upload form — unchanged |
| POST | `/update` | OTA flash — unchanged |
| POST | `/reboot` | Reboot — unchanged |
| GET | `/api/light` | Read from LightController instead of Matter attributes |
| PUT | `/api/light` | Write to LightController instead of Matter attributes |

**Removed endpoints:**
- `POST /factory-reset` (was Matter-specific)

**API JSON format** (simplified, no hue/saturation/color_mode):
```json
{"on": true, "brightness": 200, "color_temp": 300}
```

## Build changes

- Remove all CHIP/connectedhomeip references from `CMakeLists.txt`
- Standard ESP-IDF project structure
- Only dependency: `espressif/led_strip` (already in `idf_component.yml`)
- Build on oldlaptop: `cd ~/projects/lamp-ota && idf.py build`
- Target: ESP32 (not ESP32-S3 or C3)

## NVS state persistence

Store last-known light state in NVS namespace `light`:
- `on` (uint8)
- `brightness` (uint8)
- `color_temp` (uint16)

Load on boot so the lamp resumes its previous state. Save debounced (1 second after last change) to avoid flash wear from slider drags.

## Deployment

1. Build on oldlaptop
2. OTA flash via `http://192.168.0.212/update`
3. Verify: WiFi connects, MQTT connects, HA discovers lamp, on/off/brightness/color_temp work
4. Remove the `lamp-mqtt-bridge` systemd service on oldlaptop (no longer needed)
5. Rollback: OTA the old Matter firmware back if needed (dual OTA partitions)

## Test checklist

- [ ] Lamp connects to WiFi on boot
- [ ] Lamp connects to MQTT broker
- [ ] HA auto-discovers lamp via MQTT
- [ ] On/off works from HA (instant, no 10s delay)
- [ ] Brightness slider works
- [ ] Color temperature slider works
- [ ] REST API works (`GET/PUT /api/light`)
- [ ] HTTP OTA works
- [ ] Status page shows correct info
- [ ] Lamp reconnects after WiFi/MQTT drop
- [ ] State persists across reboots (NVS)
- [ ] Lamp works in HA scenes
