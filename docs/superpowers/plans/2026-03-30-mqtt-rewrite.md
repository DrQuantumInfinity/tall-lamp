# Tall Lamp MQTT Rewrite Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Replace the Matter SDK firmware on the ESP32 tall lamp with a standalone ESP-IDF project using native MQTT, preserving the existing LED driver and OTA functionality.

**Architecture:** New standalone ESP-IDF project with 3 new modules (LightController, MqttClient, main) and 1 modified module (WebServer). The existing LED hardware abstraction (LEDWidget, LEDCluster, ColorUtils) is kept unchanged. ColorFormat (HSV→RGB conversion) is copied from the Matter SDK since LEDWidget depends on it.

**Tech Stack:** ESP-IDF v5.1.1, esp_mqtt (built-in), LEDC PWM, led_strip (RMT), NVS flash, esp_http_server

**Build machine:** oldlaptop (192.168.0.218), toolchain at ~/esp/esp-idf, project at ~/projects/lamp-ota

**Target device:** ESP32 lamp at 192.168.0.212, OTA via POST /update

---

## File Structure

| File | Action | Responsibility |
|------|--------|----------------|
| `CMakeLists.txt` (root) | Create | ESP-IDF project definition |
| `main/CMakeLists.txt` | Rewrite | Component registration (no Matter deps) |
| `main/idf_component.yml` | Keep | led_strip dependency |
| `main/main.cpp` | Rewrite | WiFi init, boot sequence, wiring modules together |
| `main/LightController.cpp` | Create | Central state, NVS persistence, LED control |
| `main/include/LightController.h` | Create | LightController interface |
| `main/MqttClient.cpp` | Create | MQTT connection, subscribe, publish, HA discovery |
| `main/include/MqttClient.h` | Create | MqttClient interface |
| `main/WebServer.cpp` | Modify | Replace Matter attribute access with LightController calls |
| `main/include/WebServer.h` | Keep | No changes needed |
| `main/LEDWidget.cpp` | Keep | PWM driver (unchanged) |
| `main/include/LEDWidget.h` | Keep | (unchanged) |
| `main/LEDCluster.cpp` | Keep | Color temp mixing (unchanged) |
| `main/include/LEDCluster.h` | Keep | (unchanged) |
| `main/ColorUtils.cpp` | Keep | Interpolation math (unchanged) |
| `main/include/ColorUtils.h` | Keep | (unchanged) |
| `main/ColorFormat.cpp` | Create | Copied from Matter SDK lighting-common (HsvToRgb) |
| `main/include/ColorFormat.h` | Create | Copied from Matter SDK lighting-common (struct defs) |
| `sdkconfig.defaults` | Create | Minimal ESP32 config (WiFi, NVS, OTA partitions) |
| `partitions.csv` | Create | Partition table with two OTA slots |

**Files to delete** (after all tasks complete):
`AppTask.cpp/.h`, `DeviceCallbacks.cpp/.h`, `Button.cpp/.h`, `WiFiWidget.cpp/.h`, `Globals.cpp/.h`, `DeviceWithDisplay.cpp/.h`, `QRCodeScreen.cpp/.h`, `StatusScreen.cpp/.h`, `AttributeChangeEvent.h`, `CHIPProjectConfig.h`, `Kconfig.projbuild`, `lighting-app.matter`, `lighting-app.zap`

---

### Task 1: Create standalone ESP-IDF project skeleton

**Files:**
- Create: `CMakeLists.txt` (root)
- Rewrite: `main/CMakeLists.txt`
- Create: `sdkconfig.defaults`
- Create: `partitions.csv`
- Create: `main/ColorFormat.cpp`
- Create: `main/include/ColorFormat.h`

- [ ] **Step 1: Create root CMakeLists.txt**

```cmake
cmake_minimum_required(VERSION 3.16)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(lamp-ota)
```

Write this to `/home/paul/projects/lamp-ota/CMakeLists.txt`.

- [ ] **Step 2: Create partitions.csv**

```csv
# Name,   Type, SubType,  Offset,   Size,    Flags
nvs,      data, nvs,      0x9000,   0x6000,
phy_init, data, phy,      0xf000,   0x1000,
otadata,  data, ota,      0x10000,  0x2000,
ota_0,    app,  ota_0,    0x20000,  0x1E0000,
ota_1,    app,  ota_1,    0x200000, 0x1E0000,
```

Write this to `/home/paul/projects/lamp-ota/partitions.csv`.

- [ ] **Step 3: Create sdkconfig.defaults**

```
CONFIG_IDF_TARGET="esp32"
CONFIG_PARTITION_TABLE_CUSTOM=y
CONFIG_PARTITION_TABLE_CUSTOM_FILENAME="partitions.csv"
CONFIG_ESPTOOLPY_FLASHSIZE_4MB=y
CONFIG_ESP_WIFI_SSID="TELUS5102-2.4G"
CONFIG_ESP_WIFI_PASSWORD="cerbandtarot"
```

Write this to `/home/paul/projects/lamp-ota/sdkconfig.defaults`.

- [ ] **Step 4: Copy ColorFormat.h from Matter SDK**

Copy the file from `/home/paul/projects/matter/examples/lighting-app-data-mode-no-unique-id/lighting-common/include/ColorFormat.h` to `/home/paul/projects/lamp-ota/main/include/ColorFormat.h`. Keep it unchanged — it defines `HsvColor_t`, `RgbColor_t`, and `HsvToRgb()` which `LEDWidget.cpp` depends on.

- [ ] **Step 5: Copy ColorFormat.cpp from Matter SDK**

Copy from `/home/paul/projects/matter/examples/lighting-app-data-mode-no-unique-id/lighting-common/src/ColorFormat.cpp` to `/home/paul/projects/lamp-ota/main/ColorFormat.cpp`. Keep unchanged.

- [ ] **Step 6: Rewrite main/CMakeLists.txt**

```cmake
idf_component_register(
    SRC_DIRS "."
    INCLUDE_DIRS "include"
)
```

Replace the entire contents of `/home/paul/projects/lamp-ota/main/CMakeLists.txt` with the above. This registers all `.cpp` files in `main/` and adds `main/include/` to the include path. No Matter SDK references.

- [ ] **Step 7: Commit**

```bash
git add CMakeLists.txt partitions.csv sdkconfig.defaults main/CMakeLists.txt main/ColorFormat.cpp main/include/ColorFormat.h
git commit -m "feat: create standalone ESP-IDF project skeleton"
```

---

### Task 2: Create LightController module

**Files:**
- Create: `main/include/LightController.h`
- Create: `main/LightController.cpp`

- [ ] **Step 1: Create LightController.h**

Write to `/home/paul/projects/lamp-ota/main/include/LightController.h`:

```cpp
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
```

- [ ] **Step 2: Create LightController.cpp**

Write to `/home/paul/projects/lamp-ota/main/LightController.cpp`:

```cpp
#include "LightController.h"
#include "LEDCluster.h"

#include <nvs_flash.h>
#include <nvs.h>
#include <esp_log.h>
#include <esp_timer.h>

static const char *TAG = "light-ctrl";
static const char *NVS_NAMESPACE = "light";

static LEDCluster sLedCluster;
static LightState sState = { false, 200, 300 };
static light_state_change_cb_t sChangeCb = nullptr;
static esp_timer_handle_t sNvsSaveTimer = nullptr;

static void apply_to_leds(void)
{
    sLedCluster.Set(sState.on);
    sLedCluster.SetBrightness(sState.brightness);
    sLedCluster.SetColorTemp(sState.color_temp);
}

static void nvs_save_callback(void *arg)
{
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) == ESP_OK) {
        nvs_set_u8(handle, "on", sState.on ? 1 : 0);
        nvs_set_u8(handle, "brightness", sState.brightness);
        nvs_set_u16(handle, "color_temp", sState.color_temp);
        nvs_commit(handle);
        nvs_close(handle);
        ESP_LOGI(TAG, "State saved to NVS");
    }
}

static void schedule_nvs_save(void)
{
    // Debounce: restart 1-second timer on each change
    esp_timer_stop(sNvsSaveTimer);  // OK if not running
    esp_timer_start_once(sNvsSaveTimer, 1000000);  // 1 second
}

void light_controller_init(void)
{
    // Init LED hardware: 3 white channels + 1 color LED
    uint8_t gpios[3] = { 17, 18, 19 };
    float temps[3] = { 2600.0f, 3000.0f, 5000.0f };
    sLedCluster.Init(gpios, temps, 3, 5);

    // Create NVS save timer
    esp_timer_create_args_t timer_args = {};
    timer_args.callback = nvs_save_callback;
    timer_args.name = "nvs_save";
    esp_timer_create(&timer_args, &sNvsSaveTimer);

    // Load saved state from NVS
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {
        uint8_t on_val = 0;
        if (nvs_get_u8(handle, "on", &on_val) == ESP_OK)
            sState.on = (on_val != 0);
        nvs_get_u8(handle, "brightness", &sState.brightness);
        nvs_get_u16(handle, "color_temp", &sState.color_temp);
        nvs_close(handle);
        ESP_LOGI(TAG, "Loaded state: on=%d bright=%d ct=%d",
                 sState.on, sState.brightness, sState.color_temp);
    } else {
        ESP_LOGI(TAG, "No saved state, using defaults");
    }

    apply_to_leds();
}

void light_controller_set(const LightState &state)
{
    sState = state;
    apply_to_leds();
    schedule_nvs_save();

    if (sChangeCb) {
        sChangeCb(sState);
    }
}

LightState light_controller_get_state(void)
{
    return sState;
}

void light_controller_on_change(light_state_change_cb_t cb)
{
    sChangeCb = cb;
}
```

- [ ] **Step 3: Commit**

```bash
git add main/LightController.cpp main/include/LightController.h
git commit -m "feat: add LightController module with NVS persistence"
```

---

### Task 3: Create MqttClient module

**Files:**
- Create: `main/include/MqttClient.h`
- Create: `main/MqttClient.cpp`

- [ ] **Step 1: Create MqttClient.h**

Write to `/home/paul/projects/lamp-ota/main/include/MqttClient.h`:

```cpp
#pragma once

// Initialize MQTT client. Connects to broker, subscribes to command topic,
// publishes HA discovery and availability.
// Must be called after WiFi is connected and light_controller is initialized.
void mqtt_client_init(void);

// Publish current light state to MQTT. Called by LightController on change.
void mqtt_publish_state(void);
```

- [ ] **Step 2: Create MqttClient.cpp**

Write to `/home/paul/projects/lamp-ota/main/MqttClient.cpp`:

```cpp
#include "MqttClient.h"
#include "LightController.h"

#include <mqtt_client.h>
#include <esp_log.h>
#include <cstring>
#include <cstdio>
#include <cstdlib>

static const char *TAG = "mqtt";

static const char *BROKER_URI     = "mqtt://homeassistant:qqqqqqqqqq@192.168.0.218:1883";
static const char *STATE_TOPIC    = "TallLamp/state";
static const char *CMD_TOPIC      = "TallLamp/set";
static const char *AVAIL_TOPIC    = "TallLamp/available";
static const char *DISCOVERY_TOPIC = "homeassistant/light/tall_lamp/config";

static esp_mqtt_client_handle_t sClient = nullptr;

// Simple JSON value parsers (no library dependency)
static bool json_get_string(const char *json, const char *key, char *out, size_t out_len)
{
    char search[64];
    snprintf(search, sizeof(search), "\"%s\":\"", key);
    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);
    const char *end = strchr(p, '"');
    if (!end || (size_t)(end - p) >= out_len) return false;
    memcpy(out, p, end - p);
    out[end - p] = '\0';
    return true;
}

static bool json_get_int(const char *json, const char *key, int *out)
{
    char search[64];
    snprintf(search, sizeof(search), "\"%s\":", key);
    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);
    while (*p == ' ') p++;
    *out = atoi(p);
    return true;
}

void mqtt_publish_state(void)
{
    if (!sClient) return;

    LightState st = light_controller_get_state();
    char buf[128];
    snprintf(buf, sizeof(buf),
        "{\"state\":\"%s\",\"brightness\":%d,\"color_temp\":%d}",
        st.on ? "ON" : "OFF", st.brightness, st.color_temp);

    esp_mqtt_client_publish(sClient, STATE_TOPIC, buf, 0, 1, 1);  // QoS 1, retained
}

static void publish_discovery(void)
{
    const char *payload =
        "{"
        "\"name\":null,"
        "\"unique_id\":\"tall_lamp_esp32\","
        "\"schema\":\"json\","
        "\"state_topic\":\"TallLamp/state\","
        "\"command_topic\":\"TallLamp/set\","
        "\"brightness\":true,"
        "\"brightness_scale\":255,"
        "\"color_temp\":true,"
        "\"min_mireds\":153,"
        "\"max_mireds\":500,"
        "\"availability_topic\":\"TallLamp/available\","
        "\"payload_available\":\"online\","
        "\"payload_not_available\":\"offline\","
        "\"device\":{"
            "\"identifiers\":[\"tall_lamp_esp32\"],"
            "\"name\":\"Tall Lamp\","
            "\"manufacturer\":\"Custom\","
            "\"model\":\"ESP32 MQTT Lamp\""
        "}"
        "}";

    esp_mqtt_client_publish(sClient, DISCOVERY_TOPIC, payload, 0, 1, 1);
    ESP_LOGI(TAG, "Published HA discovery");
}

static void handle_command(const char *data, int len)
{
    char buf[256];
    if (len >= (int)sizeof(buf)) len = sizeof(buf) - 1;
    memcpy(buf, data, len);
    buf[len] = '\0';

    ESP_LOGI(TAG, "Command: %s", buf);

    LightState st = light_controller_get_state();

    char state_str[8];
    if (json_get_string(buf, "state", state_str, sizeof(state_str))) {
        st.on = (strcmp(state_str, "ON") == 0);
    }

    int val;
    if (json_get_int(buf, "brightness", &val))
        st.brightness = (uint8_t)val;

    if (json_get_int(buf, "color_temp", &val))
        st.color_temp = (uint16_t)val;

    light_controller_set(st);
}

static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_handle_t event = (esp_mqtt_event_handle_t)event_data;

    switch (event->event_id) {
    case MQTT_EVENT_CONNECTED:
        ESP_LOGI(TAG, "Connected to MQTT broker");
        publish_discovery();
        esp_mqtt_client_publish(sClient, AVAIL_TOPIC, "online", 0, 1, 1);
        esp_mqtt_client_subscribe(sClient, CMD_TOPIC, 1);
        mqtt_publish_state();
        break;

    case MQTT_EVENT_DATA:
        if (strncmp(event->topic, CMD_TOPIC, event->topic_len) == 0) {
            handle_command(event->data, event->data_len);
        }
        break;

    case MQTT_EVENT_DISCONNECTED:
        ESP_LOGW(TAG, "Disconnected from MQTT broker");
        break;

    default:
        break;
    }
}

static void on_light_change(const LightState &state)
{
    mqtt_publish_state();
}

void mqtt_client_init(void)
{
    esp_mqtt_client_config_t cfg = {};
    cfg.broker.address.uri = BROKER_URI;
    cfg.session.last_will.topic = AVAIL_TOPIC;
    cfg.session.last_will.msg = "offline";
    cfg.session.last_will.msg_len = 7;
    cfg.session.last_will.qos = 1;
    cfg.session.last_will.retain = 1;

    sClient = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(sClient, (esp_mqtt_event_id_t)ESP_EVENT_ANY_ID,
                                   mqtt_event_handler, nullptr);
    esp_mqtt_client_start(sClient);

    light_controller_on_change(on_light_change);

    ESP_LOGI(TAG, "MQTT client started");
}
```

- [ ] **Step 3: Commit**

```bash
git add main/MqttClient.cpp main/include/MqttClient.h
git commit -m "feat: add MQTT client with HA discovery and LWT"
```

---

### Task 4: Rewrite WebServer.cpp (remove Matter dependencies)

**Files:**
- Modify: `main/WebServer.cpp`

- [ ] **Step 1: Rewrite WebServer.cpp**

Replace the entire contents of `/home/paul/projects/lamp-ota/main/WebServer.cpp` with:

```cpp
/*
 * Web server for lamp management, HTTP OTA updates, and light control.
 *
 * Endpoints:
 *   GET  /           - Status page (HTML)
 *   GET  /update     - Firmware upload form (HTML)
 *   POST /update     - Receive firmware binary and flash via OTA
 *   POST /reboot     - Reboot the device
 *   GET  /api/light  - Get light state (JSON)
 *   PUT  /api/light  - Set light state (JSON)
 */

#include "WebServer.h"
#include "LightController.h"
#include "MqttClient.h"

#include <esp_http_server.h>
#include <esp_log.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <esp_timer.h>
#include <cstring>
#include <cstdio>

static const char *TAG = "web-server";
static httpd_handle_t sServer = nullptr;

// ---------------------------------------------------------------------------
// HTML pages
// ---------------------------------------------------------------------------

static const char STATUS_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Tall Lamp</title>
<style>
body{font-family:sans-serif;max-width:500px;margin:40px auto;padding:0 20px;background:#1a1a2e;color:#eee}
h1{color:#e94560}a{color:#0f3460}
.card{background:#16213e;padding:20px;border-radius:10px;margin:15px 0}
.btn{display:inline-block;padding:10px 20px;margin:5px;border:none;border-radius:5px;cursor:pointer;font-size:16px;color:#fff}
.btn-blue{background:#0f3460}.btn-green{background:#2d6a4f}
table{width:100%%}td{padding:4px 8px}td:first-child{color:#999}
</style></head><body>
<h1>Tall Lamp</h1>
<div class="card"><table>
<tr><td>Version</td><td>%s</td></tr>
<tr><td>Uptime</td><td>%d min</td></tr>
<tr><td>Free heap</td><td>%d KB</td></tr>
<tr><td>WiFi RSSI</td><td>%d dBm</td></tr>
<tr><td>IP</td><td>%s</td></tr>
</table></div>
<div class="card">
<a class="btn btn-green" href="/update">Update Firmware</a>
<form style="display:inline" method="POST" action="/reboot">
<button class="btn btn-blue" type="submit">Reboot</button></form>
</div>
<div class="card"><h3 style="margin-top:0">API</h3>
<pre style="color:#999;font-size:13px">GET  /api/light
PUT  /api/light  {"on":true,"brightness":200,"color_temp":400}</pre>
</div></body></html>
)rawliteral";

static const char UPDATE_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html><head><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Firmware Update</title>
<style>
body{font-family:sans-serif;max-width:500px;margin:40px auto;padding:0 20px;background:#1a1a2e;color:#eee}
h1{color:#e94560}.card{background:#16213e;padding:20px;border-radius:10px;margin:15px 0}
.btn{padding:12px 24px;border:none;border-radius:5px;cursor:pointer;font-size:16px;color:#fff;background:#2d6a4f}
input[type=file]{margin:10px 0;color:#eee}
#progress{display:none;margin:10px 0}
</style></head><body>
<h1>Firmware Update</h1>
<div class="card">
<form method="POST" action="/update" enctype="multipart/form-data" id="form">
<input type="file" name="firmware" accept=".bin" required><br>
<button class="btn" type="submit">Upload & Flash</button>
</form>
<div id="progress">Uploading... please wait</div>
</div>
<script>
document.getElementById('form').onsubmit=function(){
document.getElementById('progress').style.display='block';
};
</script>
<p><a href="/" style="color:#999">&larr; Back</a></p>
</body></html>
)rawliteral";

// ---------------------------------------------------------------------------
// Light control API
// ---------------------------------------------------------------------------

static bool json_get_bool(const char *json, const char *key, bool *out)
{
    char search[64];
    snprintf(search, sizeof(search), "\"%s\":", key);
    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);
    while (*p == ' ') p++;
    *out = (*p == 't');
    return true;
}

static bool json_get_int(const char *json, const char *key, int *out)
{
    char search[64];
    snprintf(search, sizeof(search), "\"%s\":", key);
    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);
    while (*p == ' ') p++;
    *out = atoi(p);
    return true;
}

static esp_err_t api_light_get_handler(httpd_req_t *req)
{
    LightState st = light_controller_get_state();

    char buf[128];
    snprintf(buf, sizeof(buf),
        "{\"on\":%s,\"brightness\":%d,\"color_temp\":%d}",
        st.on ? "true" : "false", st.brightness, st.color_temp);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t api_light_put_handler(httpd_req_t *req)
{
    char buf[256] = {};
    int len = httpd_req_recv(req, buf, sizeof(buf) - 1);
    if (len <= 0) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "No body");
        return ESP_FAIL;
    }
    buf[len] = '\0';

    LightState st = light_controller_get_state();

    bool on;
    int val;

    if (json_get_bool(buf, "on", &on))
        st.on = on;
    if (json_get_int(buf, "brightness", &val))
        st.brightness = (uint8_t)val;
    if (json_get_int(buf, "color_temp", &val))
        st.color_temp = (uint16_t)val;

    light_controller_set(st);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    return httpd_resp_send(req, "{\"ok\":true}", 11);
}

// ---------------------------------------------------------------------------
// Management handlers
// ---------------------------------------------------------------------------

static esp_err_t status_handler(httpd_req_t *req)
{
    char buf[sizeof(STATUS_HTML) + 200];
    const esp_app_desc_t *app = esp_app_get_description();

    wifi_ap_record_t ap;
    int rssi = 0;
    if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK)
        rssi = ap.rssi;

    esp_netif_ip_info_t ip_info;
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    char ip_str[16] = "unknown";
    if (netif && esp_netif_get_ip_info(netif, &ip_info) == ESP_OK)
        snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&ip_info.ip));

    int uptime_min = (int)(esp_timer_get_time() / 1000000 / 60);

    snprintf(buf, sizeof(buf), STATUS_HTML,
             app->version,
             uptime_min,
             (int)(esp_get_free_heap_size() / 1024),
             rssi,
             ip_str);

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, buf, strlen(buf));
}

static esp_err_t update_page_handler(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html");
    return httpd_resp_send(req, UPDATE_HTML, strlen(UPDATE_HTML));
}

static esp_err_t update_handler(httpd_req_t *req)
{
    esp_ota_handle_t ota_handle;
    const esp_partition_t *update_partition = esp_ota_get_next_update_partition(nullptr);
    if (!update_partition) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "No OTA partition");
        return ESP_FAIL;
    }

    esp_err_t err = esp_ota_begin(update_partition, OTA_WITH_SEQUENTIAL_WRITES, &ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_begin failed: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA begin failed");
        return ESP_FAIL;
    }

    char buf[1024];
    int remaining = req->content_len;
    bool header_skipped = false;
    ESP_LOGI(TAG, "OTA upload starting, size: %d", remaining);

    while (remaining > 0) {
        int received = httpd_req_recv(req, buf, sizeof(buf) < remaining ? sizeof(buf) : remaining);
        if (received <= 0) {
            esp_ota_abort(ota_handle);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Receive error");
            return ESP_FAIL;
        }

        if (!header_skipped) {
            char *body = strstr(buf, "\r\n\r\n");
            if (body) {
                body += 4;
                int header_len = body - buf;
                err = esp_ota_write(ota_handle, body, received - header_len);
                header_skipped = true;
            }
        } else {
            err = esp_ota_write(ota_handle, buf, received);
        }

        if (err != ESP_OK) {
            esp_ota_abort(ota_handle);
            httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA write failed");
            return ESP_FAIL;
        }

        remaining -= received;
    }

    err = esp_ota_end(ota_handle);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_ota_end failed: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OTA validation failed");
        return ESP_FAIL;
    }

    err = esp_ota_set_boot_partition(update_partition);
    if (err != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Set boot partition failed");
        return ESP_FAIL;
    }

    ESP_LOGI(TAG, "OTA update successful, rebooting in 2s...");
    const char *resp = "<html><body style='background:#1a1a2e;color:#eee;font-family:sans-serif;text-align:center;padding:60px'>"
                       "<h1 style='color:#2d6a4f'>Update successful!</h1><p>Rebooting in 2 seconds...</p></body></html>";
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, resp, strlen(resp));

    vTaskDelay(pdMS_TO_TICKS(2000));
    esp_restart();

    return ESP_OK;
}

static esp_err_t reboot_handler(httpd_req_t *req)
{
    const char *resp = "<html><body style='background:#1a1a2e;color:#eee;font-family:sans-serif;text-align:center;padding:60px'>"
                       "<h1>Rebooting...</h1></body></html>";
    httpd_resp_set_type(req, "text/html");
    httpd_resp_send(req, resp, strlen(resp));

    vTaskDelay(pdMS_TO_TICKS(500));
    esp_restart();

    return ESP_OK;
}

// ---------------------------------------------------------------------------
// Server init
// ---------------------------------------------------------------------------

void WebServerStart(void)
{
    if (sServer)
        return;

    httpd_config_t config = HTTPD_DEFAULT_CONFIG();
    config.stack_size = 8192;
    config.max_uri_handlers = 10;

    if (httpd_start(&sServer, &config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start web server");
        return;
    }

    httpd_uri_t status_uri      = { .uri = "/",          .method = HTTP_GET,  .handler = status_handler };
    httpd_uri_t update_page_uri = { .uri = "/update",    .method = HTTP_GET,  .handler = update_page_handler };
    httpd_uri_t update_uri      = { .uri = "/update",    .method = HTTP_POST, .handler = update_handler };
    httpd_uri_t reboot_uri      = { .uri = "/reboot",    .method = HTTP_POST, .handler = reboot_handler };
    httpd_uri_t api_get_uri     = { .uri = "/api/light", .method = HTTP_GET,  .handler = api_light_get_handler };
    httpd_uri_t api_put_uri     = { .uri = "/api/light", .method = HTTP_PUT,  .handler = api_light_put_handler };

    httpd_register_uri_handler(sServer, &status_uri);
    httpd_register_uri_handler(sServer, &update_page_uri);
    httpd_register_uri_handler(sServer, &update_uri);
    httpd_register_uri_handler(sServer, &reboot_uri);
    httpd_register_uri_handler(sServer, &api_get_uri);
    httpd_register_uri_handler(sServer, &api_put_uri);

    ESP_LOGI(TAG, "Web server started on port %d", config.server_port);
}
```

- [ ] **Step 2: Commit**

```bash
git add main/WebServer.cpp
git commit -m "refactor: remove Matter dependencies from WebServer, use LightController"
```

---

### Task 5: Rewrite main.cpp (WiFi + boot sequence)

**Files:**
- Rewrite: `main/main.cpp`

- [ ] **Step 1: Rewrite main.cpp**

Replace the entire contents of `/home/paul/projects/lamp-ota/main/main.cpp` with:

```cpp
#include "LightController.h"
#include "MqttClient.h"
#include "WebServer.h"

#include <esp_log.h>
#include <esp_wifi.h>
#include <esp_event.h>
#include <esp_netif.h>
#include <nvs_flash.h>
#include <freertos/FreeRTOS.h>
#include <freertos/event_groups.h>

static const char *TAG = "main";

#define WIFI_SSID     "TELUS5102-2.4G"
#define WIFI_PASSWORD "cerbandtarot"

static EventGroupHandle_t sWifiEventGroup;
#define WIFI_CONNECTED_BIT BIT0

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && event_id == WIFI_EVENT_STA_DISCONNECTED) {
        ESP_LOGW(TAG, "WiFi disconnected, reconnecting...");
        esp_wifi_connect();
    } else if (base == IP_EVENT && event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(sWifiEventGroup, WIFI_CONNECTED_BIT);
    }
}

static void wifi_init_sta(void)
{
    sWifiEventGroup = xEventGroupCreate();

    esp_netif_init();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, wifi_event_handler, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, wifi_event_handler, nullptr);

    wifi_config_t wifi_config = {};
    strncpy((char *)wifi_config.sta.ssid, WIFI_SSID, sizeof(wifi_config.sta.ssid));
    strncpy((char *)wifi_config.sta.password, WIFI_PASSWORD, sizeof(wifi_config.sta.password));

    esp_wifi_set_mode(WIFI_MODE_STA);
    esp_wifi_set_config(WIFI_IF_STA, &wifi_config);
    esp_wifi_start();

    ESP_LOGI(TAG, "WiFi STA init, connecting to %s...", WIFI_SSID);

    // Wait for connection
    xEventGroupWaitBits(sWifiEventGroup, WIFI_CONNECTED_BIT,
                        pdFALSE, pdTRUE, portMAX_DELAY);

    // Disable power save for reliable MQTT
    esp_wifi_set_ps(WIFI_PS_NONE);
}

extern "C" void app_main()
{
    ESP_LOGI(TAG, "========================================");
    ESP_LOGI(TAG, "Tall Lamp MQTT starting");
    ESP_LOGI(TAG, "========================================");

    // Initialize NVS
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        err = nvs_flash_init();
    }
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "nvs_flash_init failed: %s", esp_err_to_name(err));
        return;
    }

    esp_event_loop_create_default();

    // 1. Connect to WiFi (blocks until connected)
    wifi_init_sta();

    // 2. Initialize light hardware + load saved state
    light_controller_init();

    // 3. Start web server (REST API + OTA)
    WebServerStart();

    // 4. Start MQTT client (discovery + state sync)
    mqtt_client_init();

    ESP_LOGI(TAG, "All systems up");
}
```

- [ ] **Step 2: Commit**

```bash
git add main/main.cpp
git commit -m "refactor: rewrite main.cpp with standalone WiFi and MQTT init"
```

---

### Task 6: Delete Matter-specific files

**Files:**
- Delete: all files listed in "Files to delete" above

- [ ] **Step 1: Delete unused files**

```bash
cd /home/paul/projects/lamp-ota/main
rm -f AppTask.cpp DeviceCallbacks.cpp Button.cpp WiFiWidget.cpp Globals.cpp DeviceWithDisplay.cpp QRCodeScreen.cpp StatusScreen.cpp
rm -f include/AppTask.h include/DeviceCallbacks.h include/Button.h include/WiFiWidget.h include/Globals.h include/DeviceWithDisplay.h include/QRCodeScreen.h include/StatusScreen.h include/AttributeChangeEvent.h include/CHIPProjectConfig.h
rm -f Kconfig.projbuild lighting-app.matter lighting-app.zap
```

- [ ] **Step 2: Commit**

```bash
cd /home/paul/projects/lamp-ota
git add -A
git commit -m "chore: remove all Matter-specific files"
```

---

### Task 7: Build and deploy

This task is done on **oldlaptop** (192.168.0.218) where the ESP-IDF toolchain lives.

- [ ] **Step 1: Sync the project to oldlaptop**

If the project isn't already shared (e.g. via git remote), copy it:

```bash
rsync -av --exclude='build/' /home/paul/projects/lamp-ota/ oldlaptop:~/projects/lamp-ota/
```

- [ ] **Step 2: Build on oldlaptop**

SSH to oldlaptop and build:

```bash
ssh oldlaptop
cd ~/projects/lamp-ota
source ~/esp/esp-idf/export.sh
rm -rf build sdkconfig  # clean start from sdkconfig.defaults
idf.py set-target esp32
idf.py build
```

Expected: Build completes in ~1 minute (vs ~30 min with Matter). Output binary at `build/lamp-ota.bin`.

- [ ] **Step 3: Fix any build errors**

If there are compilation errors, fix them on this machine and re-rsync + rebuild. Common issues to watch for:
- Missing includes (esp_netif.h, etc.)
- Type mismatches between `int` and `size_t` in comparisons
- `remaining` variable type in OTA handler (may need cast)

- [ ] **Step 4: OTA flash to the lamp**

From oldlaptop (or any machine on the network):

```bash
curl -F "firmware=@build/lamp-ota.bin" http://192.168.0.212/update
```

The lamp will flash and reboot. Wait ~10 seconds.

- [ ] **Step 5: Verify basic connectivity**

```bash
# Check status page
curl http://192.168.0.212/

# Check REST API
curl http://192.168.0.212/api/light

# Test on/off
curl -X PUT http://192.168.0.212/api/light -d '{"on":true,"brightness":200,"color_temp":300}'
curl -X PUT http://192.168.0.212/api/light -d '{"on":false}'
```

- [ ] **Step 6: Verify MQTT and HA**

Check MQTT broker for messages:

```bash
mosquitto_sub -h 192.168.0.218 -u homeassistant -P qqqqqqqqqq -t "TallLamp/#" -v
```

Expected output:
```
TallLamp/available online
TallLamp/state {"state":"OFF","brightness":200,"color_temp":300}
```

Then check Home Assistant — the "Tall Lamp" device should appear automatically via MQTT discovery. Test on/off, brightness slider, and color temperature slider from the HA app.

- [ ] **Step 7: Verify HA scenes work**

Add the Tall Lamp to a scene in HA and test that it responds instantly (no 10-second poll delay).

- [ ] **Step 8: Commit build success**

```bash
git add -A
git commit -m "chore: verified build and deployment"
```

---

### Task 8: Clean up old bridge service

- [ ] **Step 1: Stop and disable the old MQTT bridge**

On oldlaptop, the old `lamp-mqtt-bridge` systemd service is no longer needed:

```bash
ssh oldlaptop
sudo systemctl stop lamp-mqtt-bridge
sudo systemctl disable lamp-mqtt-bridge
```

- [ ] **Step 2: Verify lamp still works without bridge**

Confirm the lamp responds to HA commands after the bridge service is stopped. The lamp now talks MQTT directly — no bridge needed.
