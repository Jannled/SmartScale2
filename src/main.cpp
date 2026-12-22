/**
 *   ESP32 SvelteKit
 *
 *   A simple, secure and extensible framework for IoT projects for ESP32 platforms
 *   with responsive Sveltekit front-end built with TailwindCSS and DaisyUI.
 *   https://github.com/theelims/ESP32-sveltekit
 *
 *   Copyright (C) 2018 - 2023 rjwats
 *   Copyright (C) 2023 - 2025 theelims
 *
 *   All Rights Reserved. This software may be modified and distributed under
 *   the terms of the LGPL v3 license. See the LICENSE file for details.
 **/

#include <ESP32SvelteKit.h>
#include <PsychicHttpServer.h>

#ifdef ENABLE_DISPLAY
#include <U8g2lib.h>
#endif

#include "Service/ScaleService.hpp"
#include "Service/ScaleMqttSettingsService.hpp"

PsychicHttpServer server;

ESP32SvelteKit esp32sveltekit(&server, 70);

const int TOUCH_PIN = PIN_TOUCH;
const int BB_MODE_PIN = PIN_BUCK_BOOST_MODE;
const int BATTERY_SENSE_PIN = PIN_BATTERY_SENSE;
const int LOADCELL_DOUT_PIN = PIN_LOADCELL_DOUT;
const int LOADCELL_SCK_PIN = PIN_LOADCELL_SCK;
const long LOADCELL_OFFSET = 0;
const long LOADCELL_DIVIDER = 1000;
const uint8_t sampleCount = 4;
HX711 loadcell = HX711();

#ifdef ENABLE_DISPLAY
const int OLED_DISPLAY_SDA = PIN_I2C_SDA;
const int OLED_DISPLAY_SCL = PIN_I2C_SCL;
U8G2_SSD1306_128X64_NONAME_2_HW_I2C u8g2(
	U8G2_R0, 255, OLED_DISPLAY_SCL, OLED_DISPLAY_SDA // rotation, reset, scl, sda
);
#endif

ScaleMqttSettingsService scaleMqttSettingsService = ScaleMqttSettingsService(
	&server,
	&esp32sveltekit);

ScaleService scaleService = ScaleService(
	&server,
	&esp32sveltekit,
	&scaleMqttSettingsService,
	&loadcell);


// The touch ic emits a pulse that can be shorter than one loop iteration, so
// both pulse edges are latched in an interrupt and evaluated in the loop()
const unsigned long TOUCH_HOLD_TIME = 1000; // ms of continuous touch until a touch counts as held
const unsigned long TOUCH_SLEEP_GRACE_TIME = 5000; // ms after boot until a long press may power the scale off

volatile bool touchLatched = false; // a complete touch pulse was latched
volatile bool touchActive = false; // a touch pulse is currently running (level is HIGH)
volatile uint32_t touchStartMillis = 0; // timestamp of the pulse start (rising edge)
volatile uint32_t touchEndMillis = 0; // timestamp of the pulse end (falling edge)
bool touchHoldReported = false; // the hold event already fired for the current pulse
bool sleepPending = false; // a long press requested a deep sleep, entered once the pulse ends
unsigned long sleepGraceEnd = 0; // long presses starting before this time do not power the scale off, set at the end of setup()

void IRAM_ATTR onTouchChange()
{
	uint32_t now = millis();
	if(digitalRead(TOUCH_PIN))
	{
		touchStartMillis = now;
		touchActive = true;
	}
	else
	{
		touchEndMillis = now;
		touchActive = false;
		touchLatched = true;
	}
}

void power_down()
{
	// Shutdown the display
	#ifdef ENABLE_DISPLAY
	u8g2.setPowerSave(1); // https://github.com/olikraus/u8g2/discussions/2116
	#endif

	// Allow Buck Boost regulator to use PFM mode for better sleep efficiency
	digitalWrite(BB_MODE_PIN, LOW);

	// Disable loadcell bias voltage
	loadcell.power_down();
}

void power_up()
{
	// Boot the display
	#ifdef ENABLE_DISPLAY
	u8g2.setPowerSave(0);
	#endif

	// Put Buck Boost Regulator into PWM mode for lower supply noise
	digitalWrite(BB_MODE_PIN, HIGH);

	// Enable loadcell bias voltage. Loadcells take a couple of seconds to warm up and
	// settle
	loadcell.power_up();
}

#if FT_ENABLED(FT_BATTERY)
// Voltage divider from the schematic: R10 (1M) between +BATT and the sense
// net and R11 (3.3M) between the net and GND, C8 (100nF) smooths the node
const float BATTERY_DIVIDER_RATIO = 4.3f / 3.3f;
const uint8_t BATTERY_SAMPLES = 8; // ADC samples averaged per measurement
const unsigned long BATTERY_UPDATE_INTERVAL = 10000; // ms between measurements

// Typical open circuit voltages of a single LiPo cell in mV and the matching
// state of charge in percent
const float BATTERY_OCV[] = {3300, 3500, 3600, 3700, 3800, 3900, 4000, 4100, 4200};
const float BATTERY_SOC[] = {0, 3, 8, 16, 30, 48, 70, 88, 100};

#ifdef ENABLE_DISPLAY
// The siji font provides 10 battery icons from empty (0xE242) to full (0xE24B)
const char *BATTERY_ICONS[] = {
	"\uE242", "\uE243", "\uE244", "\uE245", "\uE246",
	"\uE247", "\uE248", "\uE249", "\uE24A", "\uE24B"
};
#endif

/** Maps the open circuit voltage of a LiPo cell onto its state of charge in percent */
float batterySOC(float voltage)
{
	const size_t points = sizeof(BATTERY_OCV) / sizeof(BATTERY_OCV[0]);
	if(voltage <= BATTERY_OCV[0])
		return 0;
	if(voltage >= BATTERY_OCV[points - 1])
		return 100;

	// Linear interpolation between the two surrounding curve points
	for(size_t i = 1; i < points; i++)
	{
		if(voltage < BATTERY_OCV[i])
			return BATTERY_SOC[i - 1] + (voltage - BATTERY_OCV[i - 1])
				* (BATTERY_SOC[i] - BATTERY_SOC[i - 1])
				/ (BATTERY_OCV[i] - BATTERY_OCV[i - 1]);
	}

	return 100;
}

/**
 * Measures the battery voltage over the voltage divider and pushes the
 * estimated state of charge to the battery service.
 */
void updateBattery()
{
	// Average a couple of calibrated ADC samples to smooth out noise
	uint32_t pinVoltage = 0;
	for(uint8_t i = 0; i < BATTERY_SAMPLES; i++)
	{
		pinVoltage += analogReadMilliVolts(BATTERY_SENSE_PIN);
	}

	// Undo the voltage divider and map the open circuit voltage onto the
	// state of charge
	float batteryVoltage = pinVoltage / (float) BATTERY_SAMPLES * BATTERY_DIVIDER_RATIO;
	float soc = batterySOC(batteryVoltage);

	ESP_LOGI("🔋", "Battery: %d mV, SoC: %d %%",
		(int) batteryVoltage, (int) soc);

	esp32sveltekit.getBatteryService()->updateSOC(soc);
}

/** Measures the battery every BATTERY_UPDATE_INTERVAL, the first call measures immediately */
void loop_battery()
{
	static unsigned long lastMeasurement = 0;
	if(lastMeasurement == 0 || millis() - lastMeasurement >= BATTERY_UPDATE_INTERVAL)
	{
		lastMeasurement = millis();
		updateBattery();
	}
}
#endif // FT_BATTERY

void setup()
{
	// start serial and filesystem
	Serial.begin(SERIAL_BAUD_RATE);

	// Initialize the touch button, latch its pulse edges with an interrupt
	pinMode(TOUCH_PIN, INPUT);
	attachInterrupt(TOUCH_PIN, onTouchChange, CHANGE);

#if FT_ENABLED(FT_SLEEP)
	// Wake up from deep sleep on a new touch pulse. The deep sleep itself is
	// triggered by a long press of the touch button, see loop_touch()
	esp32sveltekit.getSleepService()->setWakeUpPin(TOUCH_PIN, true);

	// Turn off the display, disable the loadcell bias voltage and let the
	// buck boost converter run in PFM mode while in deep sleep
	esp32sveltekit.getSleepService()->attachOnSleepCallback(power_down);
#endif

	// Control PFM/PWM mode of TPS631000
	pinMode(BB_MODE_PIN, OUTPUT);

#if FT_ENABLED(FT_BATTERY)
	// Initialize the battery measurement
	analogSetPinAttenuation(BATTERY_SENSE_PIN, ADC_11db);

	// Take the first measurement, so the display shows the actual battery level
	loop_battery();
#endif

	power_up();

	// Initialize the load cell hardware
	loadcell.begin(LOADCELL_DOUT_PIN, LOADCELL_SCK_PIN);
	loadcell.set_scale(LOADCELL_DIVIDER);
	loadcell.set_offset(LOADCELL_OFFSET);

	Serial.print("Weight: ");
	Serial.println(loadcell.get_units(10), 2);

	// Init the display
	#ifdef ENABLE_DISPLAY
	u8g2.begin();
	u8g2.firstPage();
	do
	{
		u8g2.setFont(u8g2_font_littlemissloudonbold_tr); // 8px
		u8g2.drawStr(12+4, u8g2.getMaxCharHeight(), "42nibbles");
	} while (u8g2.nextPage());
	#endif

	// start ESP32-SvelteKit
	esp32sveltekit.begin();

#if FT_ENABLED(FT_BATTERY)
	// Send the current battery state to clients when they subscribe to the
	// battery event. The BatteryService only broadcasts on the next periodic
	// measurement, so a freshly loaded page would otherwise keep showing the
	// frontend default until then.
	esp32sveltekit.getSocket()->onSubscribe(EVENT_BATTERY, [&](const String &originId)
	{
		JsonDocument doc;
		doc["soc"] = esp32sveltekit.getBatteryService()->getSOC();
		doc["charging"] = esp32sveltekit.getBatteryService()->isCharging();
		JsonObject jsonObject = doc.as<JsonObject>();
		esp32sveltekit.getSocket()->emitEvent(EVENT_BATTERY, jsonObject, originId.c_str(), true);
	});
#endif

	// Launch the Scale Service
	scaleService.begin();
	scaleMqttSettingsService.begin();

	delay(1000);
	loadcell.tare(sampleCount);

	// Begin the boot grace period, after which a long press may power the
	// scale off, see TOUCH_SLEEP_GRACE_TIME
	sleepGraceEnd = millis() + TOUCH_SLEEP_GRACE_TIME;
}

#ifdef ENABLE_DISPLAY
void updateOLED(float reading)
{
	u8g2.firstPage();
	do
	{
		// Print the weight in gram/kilogram
		static char text[8];
		if(reading < 10000)
			snprintf(text, sizeof(text), "%ldg", (int) reading);
		else
			snprintf(text, sizeof(text), "%.1fk", (float) reading/1000);

		// https://github.com/olikraus/u8g2/wiki/fnticons#siji-pixel-icons
		u8g2.setFont(u8g2_font_siji_t_6x10); // 11px

		// Draw signal strength
		if(WiFi.getMode() == WIFI_MODE_STA || WiFi.getMode() == WIFI_MODE_APSTA)
		{
			if(WiFi.status() == WL_CONNECTED)
			{
				if(WiFi.RSSI() > -2) // implausible signal
					u8g2.drawUTF8(0, DISPLAY_HEADER_HEIGHT, "\uE21B");
				else if(WiFi.RSSI() > -55) // > -55dBm strong signal
					u8g2.drawUTF8(0, DISPLAY_HEADER_HEIGHT, "\uE218");
				else if(WiFi.RSSI() > -70) // > -70dBm medium signal
					u8g2.drawUTF8(0, DISPLAY_HEADER_HEIGHT, "\uE219");
				else // < -70 weak signal
					u8g2.drawUTF8(0, DISPLAY_HEADER_HEIGHT, "\uE21A");
			}
			else
				u8g2.drawUTF8(0, DISPLAY_HEADER_HEIGHT, "\uE217"); // Not connected icon
		}
		else
		{
			u8g2.drawUTF8(0, DISPLAY_HEADER_HEIGHT, "\uE02D"); // "\uE0AC"
		}

		// Draw battery icon
#if FT_ENABLED(FT_BATTERY)
		// With an active battery measurement the icon matches the current
		// state of charge
		int soc = esp32sveltekit.getBatteryService()->getSOC();
		u8g2.drawUTF8(u8g2.getDisplayWidth() - 12, DISPLAY_HEADER_HEIGHT,
			BATTERY_ICONS[constrain((soc - 5) / 10, 0, 9)]);
#else
		u8g2.drawUTF8(u8g2.getDisplayWidth() - 12, DISPLAY_HEADER_HEIGHT, "\uE24B"); // \ue242 - \ue24B
#endif

		// Draw IP-address
		u8g2.setFont(u8g2_font_littlemissloudonbold_tr); // 8px
		if(WiFi.getMode() == WIFI_MODE_STA || WiFi.getMode() == WIFI_MODE_APSTA)
		{
			u8g2.drawStr(
				12 + 4,
				u8g2.getMaxCharHeight(),
				WiFi.localIP().toString().c_str() // client ip
			);
		}
		else
		{
			u8g2.drawStr(
				12 + 4,
				u8g2.getMaxCharHeight(),
				WiFi.softAPIP().toString().c_str() // access point ip
			);
		}

		// Draw current measured weight
		u8g2.setFont(u8g2_font_t0_40b_tr); // 23px
		u8g2.drawStr(
			u8g2.getDisplayWidth() - u8g2.getStrWidth(text), // x
			DISPLAY_HEADER_HEIGHT + 1 + u8g2.getMaxCharHeight(), // y
			text
		);
	} while (u8g2.nextPage());
}

// Renders the screen shown while a long press waits for the deep sleep
void drawSleepScreen()
{
	u8g2.firstPage();
	do
	{
		// Draw a big zZz at the top and a hint at the bottom
		u8g2.setFont(u8g2_font_t0_40b_tr); // 23px
		u8g2.drawStr(32, u8g2.getMaxCharHeight() + 2, "zZz");

		u8g2.setFont(u8g2_font_littlemissloudonbold_tr); // 8px
		u8g2.drawStr(12 + 4, u8g2.getDisplayHeight(), "Powering off");
	} while (u8g2.nextPage());
}
#endif

void loop_touch()
{
	// Handle a completed touch pulse, i.e. a short tap
	if(touchLatched)
	{
		touchHoldReported = false;
		touchLatched = false;
		if(touchEndMillis - touchStartMillis < TOUCH_HOLD_TIME)
		{
			ESP_LOGI("👆", "Tap: %d ms", touchEndMillis - touchStartMillis);
			scaleService.requestTare();
		}
		else if(touchStartMillis >= sleepGraceEnd)
		{
			// The pulse was at least as long as the hold time and started
			// after the boot grace period, so the deep sleep is triggered
			// once this pulse is over
			ESP_LOGI("👆", "Long press released");
			sleepPending = true;
		}
		else
		{
			ESP_LOGI("🤚", "Long press started during the boot grace period");
		}
	}

	// Handle a touch that is still running, i.e. touch & hold
	if(touchActive && !touchHoldReported && millis() - touchStartMillis >= TOUCH_HOLD_TIME)
	{
		touchHoldReported = true;
		if(touchStartMillis >= sleepGraceEnd)
		{
			// Schedule the deep sleep, it is entered once the touch is released
			sleepPending = true;
			ESP_LOGI("👆", "Touch & hold");
		}
		else
		{
			ESP_LOGI("🤚", "Hold started during the boot grace period");
		}
	}
}

void loop()
{
	static unsigned int counter = 0;

	loop_touch();

#if FT_ENABLED(FT_BATTERY)
	// Periodically measure the battery voltage and push the state of charge
	loop_battery();
#endif

#if FT_ENABLED(FT_SLEEP)
	// Enter the deep sleep requested by a long press once the touch is
	// released. Waiting for the release is required because the touch pin is
	// also the wakeup source: a still pressed button would wake the ESP32 up
	// again immediately.
	if(sleepPending)
	{
		// Show the power down screen as long as the pulse is still running,
		// also covering the iteration right before the sleep is entered
		#ifdef ENABLE_DISPLAY
		drawSleepScreen();
		#endif

		if(!touchActive)
		{
			// Shuts down WiFi and runs the power down callback before the
			// deep sleep, this call never returns
			esp32sveltekit.getSleepService()->sleepNow();
		}

		delay(50);
		return;
	}
#endif

	// Tare the loadcell if requested over the webinterface, must be executed
	// in the loop as it is the sole owner of the hx711 and tare blocks it
	if(scaleService.takeTareRequest())
	{
		loadcell.tare(sampleCount);
		ESP_LOGI("main", "Clearing tare flag, new offset: %ld", loadcell.get_offset());
	}

	// Read from HX711 ic
	float reading = loadcell.get_units(1);

	// Put it in JSON and push update to state manager
	scaleService.update([&](ScaleState &state) {
		if(state.weight != reading)
		{
			state.weight = reading;
			return StateUpdateResult::CHANGED;
		}

		return StateUpdateResult::UNCHANGED;
	}, "loop");

	// Update the OLED display
	#ifdef ENABLE_DISPLAY
	updateOLED(reading);
	#endif

	counter++;

	// In case an RTOS is active, give other tasks room to breathe
	delay(50);
}
