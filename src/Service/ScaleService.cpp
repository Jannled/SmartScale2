/**
 * @author Jannik Schmöle (@Jannled)
 * @date 2026-05-08
 */

#include "ScaleService.hpp"
#include "Constants.hpp"

#include <SettingValue.h>


ScaleService::ScaleService(
	PsychicHttpServer* server,
	ESP32SvelteKit* svelteKit,
	ScaleMqttSettingsService* scaleMqttSettingsService,
	HX711* loadcell
) :
	httpEndpoint(
		ScaleState::read,
		ScaleState::update,
		this,
		server,
		SCALE_SETTINGS_ENDPOINT_PATH,
		svelteKit->getSecurityManager(),
		AuthenticationPredicates::NONE_REQUIRED
	),
	eventEndpoint(
		ScaleState::read,
		ScaleState::update,
		this,
		svelteKit->getSocket(),
		SCALE_SETTINGS_EVENT
	),
	mqttEndpoint(
		ScaleState::mqttRead,
		ScaleState::mqttUpdate,
		this,
		svelteKit->getMqttClient()
	),
	webSocketServer(
		ScaleState::read,
		ScaleState::update,
		this,
		server,
		SCALE_SETTINGS_SOCKET_PATH,
		svelteKit->getSecurityManager(),
		AuthenticationPredicates::IS_AUTHENTICATED
	),
	mqttClient(svelteKit->getMqttClient()),
	scaleMqttSettingsService(scaleMqttSettingsService),
	mqttSettingsService(svelteKit->getMqttSettingsService()),
	server(server),
	securityManager(svelteKit->getSecurityManager()),
	loadcell(loadcell)
{
	// configure MQTT callbacks
	mqttClient->onConnect(std::bind(&ScaleService::registerConfig, this));
	mqttClient->onMessage(std::bind(&ScaleService::onMqttCommand, this, std::placeholders::_1,
		std::placeholders::_2, std::placeholders::_3,
		std::placeholders::_4, std::placeholders::_5));

	// configure update handler for when the scale settings change
	scaleMqttSettingsService->addUpdateHandler([&](const String &originId) {
		registerConfig();
	}, false);

	// configure settings service update handler to update scale state
	addUpdateHandler([&](const String &originId) {
		onConfigUpdated();
	}, false);
}

void ScaleService::begin()
{
	httpEndpoint.begin();
	eventEndpoint.begin();

	// Register the tare command endpoint, the tare itself is executed by the
	// main loop which solely owns the loadcell hardware
	server->on(SCALE_TARE_ENDPOINT_PATH, HTTP_POST,
		securityManager->wrapRequest(
			std::bind(&ScaleService::tareCommand, this, std::placeholders::_1),
			AuthenticationPredicates::IS_AUTHENTICATED));

	initHardware();

	onConfigUpdated();
}

void ScaleService::requestTare()
{
	// Normal set, since no race condition occurs (we don't care if somebody set this to
	// true earlier)
	tareRequested = true;
}

bool ScaleService::takeTareRequest()
{
	// We have to check and set here, so a window for lost updates would be open here, so
	// we use .exchange()
	return tareRequested.exchange(false);
}

int ScaleService::tareCommand(PsychicRequest* request)
{
	requestTare();
	ESP_LOGI("ScaleService", "Tare requested over the webinterface");
	return request->reply(200);
}

void ScaleService::onConfigUpdated()
{
	// TODO
}

void ScaleService::registerConfig()
{
	if (!mqttClient->connected())
		return;

	String deviceName;
	String deviceUniqueId;
	String mqttPath;
	scaleMqttSettingsService->read([&](ScaleMqttSettings &settings) {
		deviceName = settings.name;
		deviceUniqueId = settings.uniqueId;
		mqttPath = settings.mqttPath;
	});

	String availabilityTopic = mqttSettingsService->getStatusTopic();
	String stateTopic = mqttPath + HAS_TOPIC_STATE;
	String commandTopic = mqttPath + HAS_TOPIC_SET;

	// If the unique id changed, clear the discovery payloads of the entities
	// that were registered with the previous one, so no ghost entities remain
	if (previousUniqueId.length() > 0 && previousUniqueId != deviceUniqueId)
	{
		clearEntityDiscovery(previousUniqueId);
	}

	previousUniqueId = deviceUniqueId;

	// Register the weight sensor entity for the Home Assistant auto discovery,
	// https://www.home-assistant.io/integrations/sensor.mqtt/
	// The object_id in the discovery topic should equal the unique_id, see
	// https://www.home-assistant.io/integrations/mqtt/#discovery-topic
	String sensorConfigTopic = String(HA_DISCOVERY_PREFIX) + "/" + HA_ENTITY_SENSOR
		+ "/" + deviceUniqueId + HAS_ENTITY_WEIGHT_SUFFIX + HAS_TOPIC_CONFIG;
	JsonDocument sensorDoc;
	JsonObject sensorEntity = sensorDoc.to<JsonObject>();
	setEntityMetadata(sensorEntity, deviceName, deviceUniqueId, availabilityTopic);
	sensorEntity["uniq_id"] = deviceUniqueId + HAS_ENTITY_WEIGHT_SUFFIX;
	sensorEntity["name"] = HA_ENTITY_NAME_WEIGHT;
	sensorEntity["stat_t"] = stateTopic;
	sensorEntity["val_tpl"] = "{{ value_json.weight }}";
	sensorEntity["dev_cla"] = "weight"; // see https://www.home-assistant.io/integrations/sensor/#list-of-available-device-classes
	sensorEntity["unit_of_meas"] = "g";
	sensorEntity["stat_cla"] = "measurement";

	String sensorPayload;
	serializeJson(sensorDoc, sensorPayload);
	mqttClient->publish(sensorConfigTopic.c_str(), 0, true, sensorPayload.c_str());

	// Register the tare button entity for the Home Assistant auto discovery,
	// https://www.home-assistant.io/integrations/button.mqtt/
	String buttonConfigTopic = String(HA_DISCOVERY_PREFIX) + "/" + HA_ENTITY_BUTTON
		+ "/" + deviceUniqueId + HAS_ENTITY_TARE_SUFFIX + HAS_TOPIC_CONFIG;
	JsonDocument buttonDoc;
	JsonObject buttonEntity = buttonDoc.to<JsonObject>();
	setEntityMetadata(buttonEntity, deviceName, deviceUniqueId, availabilityTopic);
	buttonEntity["uniq_id"] = deviceUniqueId + HAS_ENTITY_TARE_SUFFIX;
	buttonEntity["name"] = HA_ENTITY_NAME_TARE;
	buttonEntity["cmd_t"] = commandTopic;
	buttonEntity["pl_prs"] = HA_PAYLOAD_TARE;
	buttonEntity["ic"] = "mdi:scale";

	String buttonPayload;
	serializeJson(buttonDoc, buttonPayload);
	mqttClient->publish(buttonConfigTopic.c_str(), 0, true, buttonPayload.c_str());

	// The MqttEndpoint only publishes the scale state, commands are consumed
	// by onMqttCommand instead
	mqttEndpoint.configureTopics(stateTopic, String(""));

	// Subscribe to the command topic the Home Assistant button publishes its
	// payload to, repeat on every reconnect since the session is dropped
	if (!commandTopic.equals(this->commandTopic) && this->commandTopic.length() > 0)
	{
		mqttClient->unsubscribe(this->commandTopic.c_str());
	}
	this->commandTopic = commandTopic;
	mqttClient->subscribe(this->commandTopic.c_str(), 0);
}

void ScaleService::onMqttCommand(char* topic, char* payload, int retain, int qos, bool dup)
{
	if (commandTopic.length() == 0 || commandTopic != topic)
		return;

	if (strcmp(payload, HA_PAYLOAD_TARE) == 0)
	{
		requestTare();
		ESP_LOGI("ScaleService", "Tare requested over MQTT");
	}
}

void ScaleService::setEntityMetadata(JsonObject &entity, const String &deviceName, const String &deviceUniqueId, const String &availabilityTopic)
{
	// Device info groups all entities of the scale into one device in the
	// Home Assistant device registry,
	// https://www.home-assistant.io/integrations/mqtt/#mqtt-device-configuration
	JsonObject device = entity["dev"].to<JsonObject>();
	device["ids"] = deviceUniqueId;
	device["name"] = deviceName;
	device["mf"] = HA_DEVICE_MANUFACTURER;
	device["mdl"] = HA_DEVICE_MODEL;
	device["sn"] = deviceUniqueId;
	device["sw"] = APP_VERSION;

	JsonObject origin = entity["o"].to<JsonObject>();
	origin["name"] = APP_NAME;
	origin["sw"] = APP_VERSION;

	// Availability is derived from the framework status topic that gets the
	// retained birth and last will messages,
	// https://www.home-assistant.io/integrations/mqtt/#using-availability-topics
	entity["avty_t"] = availabilityTopic;
}

void ScaleService::clearEntityDiscovery(const String &deviceUniqueId)
{
	// Publishing an empty retained payload removes a discovered entity,
	// https://www.home-assistant.io/integrations/mqtt/#discovery-messages
	mqttClient->publish(
		(String(HA_DISCOVERY_PREFIX) + "/" + HA_ENTITY_SENSOR + "/"
			+ deviceUniqueId + HAS_ENTITY_WEIGHT_SUFFIX + HAS_TOPIC_CONFIG).c_str(),
		0, true, "", 0);
	mqttClient->publish(
		(String(HA_DISCOVERY_PREFIX) + "/" + HA_ENTITY_BUTTON + "/"
			+ deviceUniqueId + HAS_ENTITY_TARE_SUFFIX + HAS_TOPIC_CONFIG).c_str(),
		0, true, "", 0);
}

void ScaleService::initHardware()
{

}
