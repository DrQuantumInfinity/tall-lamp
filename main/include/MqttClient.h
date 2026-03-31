#pragma once

// Initialize MQTT client. Connects to broker, subscribes to command topic,
// publishes HA discovery and availability.
// Must be called after WiFi is connected and light_controller is initialized.
void mqtt_client_init(void);

// Publish current light state to MQTT. Called by LightController on change.
void mqtt_publish_state(void);
