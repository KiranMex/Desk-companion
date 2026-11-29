# Desk Companion

An ESP32 desk companion with an animated OLED face. It reacts to the room: it falls asleep when nobody is around, wakes up 
surprised when you walk in, squints in bright light, yawns in the dark, sweats when it's hot, and reminds you to stand up if 
you've been sitting too long. A WiFi dashboard shows its mood and sensor readings.

![Demo](demo.gif)

## The build

![Breadboard build](build.jpeg)

## Features
- Animated eyes that blink and look around, with 8 moods: normal, happy, sleepy, surprised, asleep, squint, yawn and sad
- PIR motion sensor for presence: falls asleep when the room is empty and wakes up surprised when someone arrives
- LDR light sensor: squints in bright light and yawns when the room goes dark
- DHT11 temperature sensor: a sweat drop appears when the room is hot
- Mood score that rises when you pet it and fades when it's ignored, saved to flash so it survives power cuts
- Sitting reminder: shows "STAND UP!" with a chirp after an hour of continuous presence, and repeats every 10 minutes until
  you leave
- Buzzer chirps and short melodies for wake-up, petting, yawning, sleeping and sadness
- Button: single press to pet it, double press to show a large clock with the date and temperature for 10 seconds
- WiFi dashboard with mood, score, temperature, light level, time and minutes sitting, plus a Pet button
- Time from the internet (NTP), with a bedtime schedule: asleep from 23:00 to 07:00 by default

## Parts
- ESP32 DevKit (board: ESP32 Dev Module)
- 0.96" SSD1306 OLED, 128x64, I2C
- HC-SR501 PIR motion sensor
- LDR light sensor module with analog output (AO)
- DHT11 temperature and humidity sensor (i'd prefer using DHT22 cause its more relaible)
- Passive buzzer (Active also works)
- Push button
- Breadboard and jumper wires

## Wiring

![Wiring diagram](wiring.png)

Interactive circuit: [open in Wokwi](https://wokwi.com/projects/481914593875067905)

The Wokwi diagram uses a DHT22 because it has no DHT11 part. The real build uses a DHT11, which connects the same way (VCC,
GND, and data to D32)

Pin summary:
- OLED: SDA to D21, SCL to D22, VCC to 3V3, GND to GND
- PIR: OUT to D27, VCC to VIN (5V), GND to GND
- LDR module: AO to D34, VCC to 3V3, GND to GND
- DHT11: DATA to D32, VCC to 3V3, GND to GND
- Passive buzzer: + to D25, - to GND
- Button: one leg to D13, the other to GND

## Setup
1. Install the Arduino IDE.
2. Add ESP32 support: in Preferences, add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` to the
3. Additional boards manager URLs, then install "esp32 by Espressif Systems" in Boards Manager.
4. In Library Manager, install: Adafruit SSD1306, Adafruit GFX Library, DHT sensor library, and Adafruit Unified Sensor.
5. Open the sketch and replace `YOUR_WIFI_NAME` and `YOUR_WIFI_PASSWORD` near the top with your 2.4 GHz WiFi name and
6. password.
7. Select the board "ESP32 Dev Module", pick the port, and upload. On Linux you may need to add your user to the `dialout`
8. group first.
9. Open the Serial Monitor at 115200 baud. When WiFi connects, it prints the dashboard address (also shown on the OLED for
10. 10 seconds). Open it from a device on the same network.

## How to use it
- **Pet it:** press the button once, or tap Pet on the dashboard. It turns happy, chirps, and its mood score goes up.
- **Clock:** press the button twice quickly. A single press while the clock is showing closes it.
- **Sleep and wake:** it gets sleepy after 20 seconds without motion and falls asleep after 35 seconds. Movement wakes it
- up. At night (bedtime hours) it stays asleep.
- **Stand up reminder:** after 60 minutes of continuous presence the face shows "STAND UP!". Leaving for 5 minutes resets
- the timer.

## Tuning
The constants at the top of the sketch set the behaviour:
- `DARK_ABOVE`, `DARK_BELOW`, `BRIGHT_BELOW`, `BRIGHT_ABOVE`: light thresholds (the Serial Monitor prints the live reading,
   so you can adjust them to your room)
- `HOT_ABOVE`: temperature in degrees Celsius that makes it sweat
- `SIT_LIMIT_MS`, `BREAK_MS`, `NUDGE_REPEAT_MS`: how long before the stand-up reminder, how long without motion counts as
   leaving, and how often it repeats
- `BED_HOUR`, `WAKE_HOUR`: bedtime schedule
- `SOUND_ON`: set to `false` to silence the buzzer


## Known limitations
- The PIR only detects movement, so someone sitting very still can be counted as gone. 
- The DHT11 is only accurate to about 2 degrees Celsius and reads warm next to the ESP32 and WiFi radio.
- The sitting reminder is a rough estimate based on presence, and anyone else moving in view keeps the timer running.
- The ESP32 only supports 2.4 GHz WiFi.
- This is a breadboard build on a dev board, made as a learning project.

## Ideas for later
- Reminders and a Pomodoro focus timer
- Real weather data from the internet to change its mood
- Controlling a fan over IR when someone sits down and it is hot

## Licence
MIT
