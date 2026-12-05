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

const int TOUCH_PIN = TOUCH_PIN_DEF;
const int LOADCELL_DOUT_PIN = LOADCELL_DOUT_PIN_DEF;
const int LOADCELL_SCK_PIN = LOADCELL_SCK_PIN_DEF;
const long LOADCELL_OFFSET = 570000;//50682624;
const long LOADCELL_DIVIDER = 1; //5895655;
const uint8_t sampleCount = 4;
HX711 loadcell = HX711();

#ifdef ENABLE_DISPLAY
const int OLED_DISPLAY_SDA = I2C_SDA_DEF;
const int OLED_DISPLAY_SCL = I2C_SCL_DEF;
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

volatile bool touchLatched = false; // a complete touch pulse was latched
volatile bool touchActive = false; // a touch pulse is currently running (level is HIGH)
volatile uint32_t touchStartMillis = 0; // timestamp of the pulse start (rising edge)
volatile uint32_t touchEndMillis = 0; // timestamp of the pulse end (falling edge)
bool touchHoldReported = false; // the hold event already fired for the current pulse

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
	#ifdef ENABLE_DISPLAY
	u8g2.setPowerSave(1);
	#endif

	loadcell.power_down();
}

void power_up()
{
	#ifdef ENABLE_DISPLAY
	u8g2.setPowerSave(0);
	#endif

	loadcell.power_up();
}

void setup()
{
	// start serial and filesystem
	Serial.begin(SERIAL_BAUD_RATE);

	// Initialize the touch button, latch its pulse edges with an interrupt
	pinMode(TOUCH_PIN, INPUT);
	attachInterrupt(TOUCH_PIN, onTouchChange, CHANGE);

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

	// Launch the Scale Service
	scaleService.begin();
	scaleMqttSettingsService.begin();

	delay(1000);
	loadcell.tare(sampleCount);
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
		u8g2.drawUTF8(u8g2.getDisplayWidth() - 12, DISPLAY_HEADER_HEIGHT, "\uE24B"); // \ue242 - \ue24B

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
	}

	// Handle a touch that is still running, i.e. touch & hold
	if(touchActive && !touchHoldReported && millis() - touchStartMillis >= TOUCH_HOLD_TIME)
	{
		touchHoldReported = true;
		// TODO handle the hold, e.g. reset the tare
		ESP_LOGI("👆", "Touch & hold");
	}
}

void loop()
{
	static unsigned int counter = 0;

	loop_touch();

	// Tare the loadcell if requested over the webinterface, must be executed
	// in the loop as it is the sole owner of the hx711 and tare blocks it
	if(scaleService.takeTareRequest())
	{
		loadcell.tare(sampleCount);
		ESP_LOGI("main", "Clearing tare flag, new offset: %ld", loadcell.get_offset());
	}

	// Read from HX711 ic
	float reading = loadcell.get_units(sampleCount);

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
