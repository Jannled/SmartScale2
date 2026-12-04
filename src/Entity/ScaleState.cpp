#include "ScaleState.hpp"

void ScaleState::read(ScaleState &state, JsonObject &root)
{
	root["weight"] = state.weight;
}

StateUpdateResult ScaleState::update(JsonObject &root, ScaleState &state,
	const String& originID)
{
	// The weight is hardware owned and periodically written by the main loop,
	// clients may therefore never write weights over the network. Commands
	// belong into dedicated endpoints, e.g. SCALE_TARE_ENDPOINT_PATH
	if(root["weight"].is<float>())
		return StateUpdateResult::ERROR;

	return StateUpdateResult::UNCHANGED;
}

void ScaleState::mqttRead(ScaleState &state, JsonObject &root)
{
	// TODO
	return read(state, root);
}

StateUpdateResult ScaleState::mqttUpdate(JsonObject &root, ScaleState &state,
	const String& originID)
{
	// Same policy as update for now, MQTT commands are not yet implemented
	return update(root, state, originID);
}
