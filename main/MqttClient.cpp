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
        "{\"state\":\"%s\",\"brightness\":%d,\"color_temp\":%d,\"color_mode\":\"color_temp\"}",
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
        "\"supported_color_modes\":[\"color_temp\"],"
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
