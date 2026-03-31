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
