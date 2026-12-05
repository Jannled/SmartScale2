/**
 * @author Jannik Schmöle (@Jannled)
 * @date 2026-05-09
 */

#include "ScaleMqttSettings.hpp"

void ScaleMqttSettings::read(ScaleMqttSettings &settings, JsonObject &root)
{
	root["mqtt_path"] = settings.mqttPath;
	root["name"] = settings.name;
	root["unique_id"] = settings.uniqueId;
}

StateUpdateResult ScaleMqttSettings::update(JsonObject &root, ScaleMqttSettings &settings, const String& originID)
{
	settings.mqttPath = root["mqtt_path"] | SettingValue::format("smartscale/#{unique_id}");
	settings.name = root["name"] | SettingValue::format("SmartScale");
	settings.uniqueId = root["unique_id"] | SettingValue::format("smartscale-#{unique_id}");
	return StateUpdateResult::CHANGED;
}
