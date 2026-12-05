/**
 * @author Jannik Schmöle (@Jannled)
 * @date 2026-05-08
 */

#ifndef SMARTSCALE_CONSTANTS_H
#define SMARTSCALE_CONSTANTS_H

// Topic suffixes of the scale's own MQTT topics
#define HAS_TOPIC_CONFIG "/config"
#define HAS_TOPIC_SET "/set"
#define HAS_TOPIC_STATE "/state"

// Home Assistant MQTT discovery, see
// https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery
#define HA_DISCOVERY_PREFIX "homeassistant"
#define HA_ENTITY_SENSOR "sensor"
#define HA_ENTITY_BUTTON "button"
#define HA_DEVICE_MANUFACTURER "42nibbles"
#define HA_DEVICE_MODEL "SmartScale 2"

// Payload the Home Assistant button entity publishes to the set topic
#define HA_PAYLOAD_TARE "tare"

#endif // SMARTSCALE_CONSTANTS_H
