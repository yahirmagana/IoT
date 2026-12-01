# AI-Powered Smart Pet Feeding and Health Monitoring

This starter project implements the assignment's core path:

ESP8266 + HX711 + IR sensor + OLED + refill button + red empty-bowl LED
→ PHP event endpoint → MySQL → dashboard and Gemini feeding summary.

The ESP sends only the event values duration_s, ATE_g, and code in its JSON body. The event idempotency key and device token are HTTP headers. PHP adds the server timestamp. Gemini is called only by PHP; its key is never sent to the browser or ESP8266.

## Hardware assumptions

- ESP8266 ESP-12E/NodeMCU development board
- Four-wire bridge load cell already connected to HX711
- 128×64 SSD1306 I2C OLED at address 0x3C
- Digital IR proximity sensor with a 3.3 V-safe output
- Refill pushbutton
- Red LED and 220–330 ohm series resistor
- Physical on/off switch in series with the battery supply

Change pin constants in firmware/src/main.cpp if your board or modules differ.

| Device | ESP8266 connection |
|---|---|
| HX711 VCC | 3V3 |
| HX711 GND | GND |
| HX711 DT/DOUT | GPIO4 (often D2) |
| HX711 SCK/CLK | GPIO5 (often D1) |
| OLED SDA | GPIO12 (often D6) |
| OLED SCL | GPIO13 (often D7) |
| IR OUT | GPIO14 (often D5) |
| Refill button | GPIO16 (often D0) to GND; add external 10k pull-up from GPIO16 to 3V3 |
| Red LED | GPIO15 (often D8) through 220–330 ohms to LED anode; LED cathode to GND |

Power the HX711 and OLED from 3.3 V. Verify the IR module output is no higher than 3.3 V; ESP8266 GPIO is not 5 V tolerant. The physical power switch should disconnect the system's battery/regulator supply. Do not try to use a GPIO as the main power switch.

## HX711 tare and calibration

The firmware saves the tare offset and calibration factor in ESP8266 EEPROM.

1. Copy firmware/include/user_config.example.h to firmware/include/user_config.h and fill in Wi-Fi, API URL, and device token.
2. Upload the firmware and open the Serial Monitor at 115200 baud.
3. Put the empty food bowl on the platform in its final position. Send tare. This records the empty bowl as zero, so subsequent readings represent food.
4. Put a known mass on the bowl and send cal MASS_IN_GRAMS.
5. The factor is saved across restarts. Remove the calibration object and confirm the reading returns close to zero.

For the bottle supplied with this project, the empty bottle is 8.3 g. A full bottle containing about 500 mL of water is therefore approximately 508.3 g gross. With the empty bowl already tared, put the full bottle on the bowl and send cal 508.3. This assumes the bottle actually contains 500 mL; a calibrated mass is more precise.

Serial commands:

~~~text
help
tare
cal 508.3
status
~~~

Tare should be done only with the empty bowl and no food on the scale. Do not tare at every boot while food may already be in the bowl.

## Firmware build

Open firmware in VS Code with PlatformIO. The HX711 and Adafruit SSD1306/GFX libraries are listed in platformio.ini. Build and upload the esp12e environment. Set the PlatformIO Serial Monitor speed to 115200.

Update IR_ACTIVE_LEVEL in main.cpp if your proximity module goes HIGH when it detects the pet. The code assumes LOW is active.

The red LED turns on at or below 10 g and turns off at or above 15 g. This hysteresis avoids flicker. An ATE record is generated only after an IR session ends and the measured weight drop is at least 2 g. Presence without a sufficient decrease displays NO EATING locally and creates no database row.

Pressing the refill button waits for a stable measurement and sends a refill record with duration -1, current food weight in ATE_g, and code -1. ATE records use code 1, feeding duration in seconds, and consumed grams. A weight change without an IR session does not create an ATE record. Refill is logged only when the refill button is pressed.

Pending events and their idempotency keys are queued in EEPROM and reused on retries, so a lost HTTP response does not create a duplicate database record. The device does not send a timestamp; MySQL supplies it on receipt.

The HTTPS prototype currently calls setInsecure() so it can be pointed at a hosting URL without first knowing the host's CA. This encrypts the connection but does not validate the server certificate. Before using the device outside a controlled class demo, replace it with BearSSL trust-anchor validation for your host.

## PHP and MySQL setup

Requirements: PHP with PDO MySQL and cURL enabled, plus MySQL/MariaDB.

1. Import server/database/schema.sql into the database account you will use. If the host will not let you create databases, create one in the hosting panel and run the CREATE TABLE statement inside it.
2. Copy server/private/config.example.php to server/private/config.php.
3. Fill in the database host/name/user/password, a long random device_token, and a Gemini API key. Keep config.php outside the public web root and do not commit it.
4. Put the contents of server/public in your site's web root. The PHP bootstrap expects private/config.php in a private directory beside that web root. For example:

~~~text
account/
  private/config.php
  public_html/
    index.php
    api/
    assets/
~~~

5. Set the same device token in firmware/include/user_config.h and set DEVICE_API_URL to the public URL ending in /api/record_event.php.
6. Serve the site over HTTPS. The dashboard uses same-origin PHP endpoints.

record_event.php accepts only codes -1 and 1, validates event values, and inserts with CURRENT_TIMESTAMP. A unique event key prevents duplicate records. events.php returns the last 7 or 30 days of records. Database credentials, device token, and Gemini API key are never included in JavaScript.

## Dashboard calculations

- Food and duration bar charts include only ATE events (code = 1) and use the same time axis.
- Total consumption today is the sum of today's ATE grams.
- Consumption speed today is today's total grams divided by total feeding seconds.
- Seven-day daily average includes all seven calendar days, including days with zero consumption.
- Selected-period speed is total ATE grams divided by total feeding seconds in the selected 7- or 30-day interval.
- Refill records are shown in the event table but excluded from the charts and feeding statistics.

## Gemini API report details

server/public/api/analyze.php retrieves the last 20 valid ATE records (code = 1) and sends them from PHP to Gemini. The ESP8266 never contacts Gemini. The API key is sent only in the server-side x-goog-api-key header. Gemini responses are displayed on the webpage and are not stored in MySQL.

- Model: gemini-3.8-flash, configurable in server/private/config.php.
- API: Gemini Interactions REST endpoint.
- Input: latest ATE event, up to 19 earlier ATE events, and calculated prior averages for duration, food grams, and speed.
- System instruction: “You summarize a pet feeding log for an educational project. Use only the supplied measurements. Compare the latest feeding event with the previous-event averages for duration, food consumed, and eating speed. Mention trends only when supported by the records. Do not diagnose illness. If there are fewer than three previous events, say the baseline is limited. Return exactly two lines: Status: NORMAL or UNUSUAL; and Analysis: one to three concise sentences.”
- User prompt template: “Analyze the latest feeding event against the previous feeding records. Flag a substantial change as UNUSUAL; otherwise use NORMAL. Explain the comparison in plain language. Feeding data follows as JSON: [the measured data object].”
- Generation settings: max_output_tokens is 512 and thinking_level is low, keeping responses brief. Gemini 3's recommended default temperature is left unchanged. The response uses plain text, the API's default output format.
- Error handling: if the request fails or returns no usable response, the page displays “AI analysis is currently unavailable. Please try again.”

The model ID and Gemini API wire format can change; check Google's current Gemini API docs if the endpoint or configured model stops working.

## Manual demonstration checklist

Use the assignment's evaluation sheet and record only tests actually performed. Demonstrate scale tare/accuracy; refill button logging; empty-bowl LED and OLED; IR without consumption creates no database row; weight change without IR creates no ATE row; chart/statistics consistency; Gemini analysis; multiple events; duration measurement; duplicate retries; restart behavior; consumption-speed calculation; and a full end-to-end feeding cycle. The optional yellow LED challenge is not included in this core implementation.

