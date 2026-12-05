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

// The entity topics append a suffix to the device's unique id; according to
// HA's docs the discovery topic's object_id should equal the entity's
// unique_id, see
// https://www.home-assistant.io/integrations/mqtt/#discovery-topic
#define HAS_ENTITY_WEIGHT_SUFFIX "_weight"
#define HAS_ENTITY_TARE_SUFFIX "_tare"

// Display names of the entities, Home Assistant prefixes them with the
// device name (SmartScale Weight, SmartScale Tare)
#define HA_ENTITY_NAME_WEIGHT "Weight"
#define HA_ENTITY_NAME_TARE "Tare"

// Home Assistant MQTT device, see
// https://www.home-assistant.io/integrations/mqtt/#mqtt-discovery
#define HA_DEVICE_MANUFACTURER "42nibbles"
#define HA_DEVICE_MODEL "SmartScale 2"

// Payload the Home Assistant button entity publishes to the set topic
#define HA_PAYLOAD_TARE "tare"

#endif // SMARTSCALE_CONSTANTS_H
