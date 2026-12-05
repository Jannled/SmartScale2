/**
 * @author Jannik Schmöle (@Jannled)
 * @date 2026-05-08
 */

#ifndef WEIGHT_SERVICE_H
#define WEIGHT_SERVICE_H

#include <EventEndpoint.h>
#include <StatefulService.h>
#include <SecurityManager.h>
#include <WebSocketServer.h>

#include <atomic>

#include <HX711.h>

#include "Entity/ScaleState.hpp"
#include "Service/ScaleMqttSettingsService.hpp"

#define SCALE_SETTINGS_ENDPOINT_PATH "/rest/scaleState"
#define SCALE_SETTINGS_SOCKET_PATH "/ws/scaleState"
#define SCALE_SETTINGS_EVENT "scale"
#define SCALE_TARE_ENDPOINT_PATH "/rest/scale/tare"

class ScaleService : public StatefulService<ScaleState>
{
public:
	/**
	 * Init the core service of the SmartScale
	 *
	 * Long running inits and things that could go wrong like hardware
	 * access should be kept out of constructors.
	 */
    ScaleService(
		PsychicHttpServer* server,
        ESP32SvelteKit* sveltekit,
        ScaleMqttSettingsService* scaleMqttSettingsService,
		HX711* loadcell
	);

    void begin();

	/**
	 * Request a tare of the loadcell, the tare itself is executed by the
	 * main loop as it solely owns the hardware
	 */
	void requestTare();

	/**
	 * Consume a pending tare request, true if a request was pending
	 */
	bool takeTareRequest();

private:
    HttpEndpoint<ScaleState> httpEndpoint;
    EventEndpoint<ScaleState> eventEndpoint;
    MqttEndpoint<ScaleState> mqttEndpoint;
    WebSocketServer<ScaleState> webSocketServer;
    PsychicMqttClient* mqttClient;
    ScaleMqttSettingsService* scaleMqttSettingsService;
    MqttSettingsService* mqttSettingsService;

	PsychicHttpServer* server;
	SecurityManager* securityManager;

	HX711* loadcell;

	/** Pending tare request from the webinterface, consumed by the main loop */
	std::atomic<bool> tareRequested;

	/** Topic the Home Assistant button publishes the tare command to */
	String commandTopic;

	/** Unique id the discovery entities were last published with */
	String previousUniqueId;

    void registerConfig();
    void onConfigUpdated();
	void initHardware();
	int tareCommand(PsychicRequest* request);
	void onMqttCommand(char* topic, char* payload, int retain, int qos, bool dup);
	void setEntityMetadata(JsonObject &entity, const String &deviceName, const String &deviceUniqueId, const String &availabilityTopic);
	void clearEntityDiscovery(const String &deviceUniqueId);
};

#endif // WEIGHT_SERVICE_H
