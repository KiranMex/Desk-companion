#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <time.h>

const char* WIFI_SSID = "YOUR_WIFI_NAME"; //put your own wifi details (2.4G band)
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

const int BED_HOUR = 23, WAKE_HOUR = 7;

const unsigned long SIT_LIMIT_MS    = 60UL * 60UL * 1000UL;  // nudge after 60 min
const unsigned long BREAK_MS        = 5UL * 60UL * 1000UL;   // no motion aftre this long = you left
const unsigned long NUDGE_REPEAT_MS = 10UL * 60UL * 1000UL;  // nag again every 10 min

// clock
const unsigned long CLOCK_MS  = 10000;   // how long the clock stays up
const unsigned long DOUBLE_MS = 350;     // max gap between the two presses

Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHT dht(32, DHT11);
Preferences prefs;
WebServer server(80);

enum Mood { NORMAL, HAPPY, SLEEPY, SURPRISED, ASLEEP, SQUINT, YAWN, SAD, NUDGE };
const char* MOOD_NAMES[] = {"normal", "happy", "sleepy", "surprised",
                            "asleep", "squint", "yawn", "sad", "stand up"};

const int PIR_PIN = 27, BTN_PIN = 13, LDR_PIN = 34, BUZZER = 25;
const bool SOUND_ON = true;

const int DARK_ABOVE = 3300, DARK_BELOW = 3000;
const int BRIGHT_BELOW = 500, BRIGHT_ABOVE = 800;
const float HOT_ABOVE = 34.0;

const unsigned long WARMUP_MS    = 60000;
const unsigned long SLEEPY_AFTER = 20000;
const unsigned long SLEEP_AFTER  = 35000;
const unsigned long YAWN_MS      = 2500;

//  sounds 
struct Tone { int f; int ms; };
const Tone S_WAKE[]  = {{880,70},{0,30},{1175,130}};
const Tone S_PET[]   = {{659,80},{0,20},{880,80},{0,20},{1047,180}};
const Tone S_YAWN[]  = {{440,220},{392,220},{349,260},{294,380}};
const Tone S_SLEEP[] = {{392,220},{330,220},{262,420}};
const Tone S_SAD[]   = {{330,250},{0,40},{294,400}};
const Tone S_NUDGE[] = {{523,120},{0,60},{523,120},{0,60},{784,320}};
const Tone S_TICK[]  = {{1800,40}};
#define PLAY(s) playSeq(s, sizeof(s) / sizeof(Tone))
const Tone* seq = nullptr;
int seqLen = 0, seqIdx = 0;
unsigned long seqNext = 0;
void playSeq(const Tone* s, int n) {
  if (!SOUND_ON) return;
  seq = s; seqLen = n; seqIdx = 0; seqNext = 0;
}

void updateSound(unsigned long now) {
  if (!seq || now < seqNext) return;
  if (seqIdx >= seqLen) {
    ledcWriteTone(BUZZER, 0);
    seq = nullptr;
    return;
  }
  ledcWriteTone(BUZZER, seq[seqIdx].f);
  seqNext = now + seq[seqIdx].ms;
  seqIdx++;
}

const int BLINK[] = {100, 70, 35, 10, 35, 70, 100};
const int BLINK_N = sizeof(BLINK) / sizeof(BLINK[0]);

Mood mood = NORMAL, lastPrinted = ASLEEP, overrideMood = NORMAL;
unsigned long overrideUntil = 0, overrideStart = 0, lastMotion = 0;
unsigned long lastFrame = 0, lastDht = 0, lastLog = 0;
unsigned long lastScore = 0, lastSave = 0, lastTime = 0, lastWifi = 0;
unsigned long ipShowUntil = 0, clockUntil = 0;
unsigned long lastPress = 0, pressTime = 0;
unsigned long sittingSince = 0, nextNudge = 0, sitMin = 0;
unsigned long nextBlink = 3000, nextLook = 2000;
bool asleep = false, blinking = false, lastBtn = HIGH, pendingPress = false;
bool isDark = false, isBright = false, hot = false;
bool timeOk = false, bedtime = false, lastBedtime = false, wasConnected = false;
int blinkIdx = 0, lookX = 0, targetLook = 0;
float smoothed = 2300, temp = NAN;
float score = 60, savedScore = 60;
struct tm tmNow;

void startOverride(Mood m, unsigned long ms) {
  overrideMood = m;
  overrideStart = millis();
  overrideUntil = overrideStart + ms;
}

void pet() {
  unsigned long now = millis();
  lastMotion = now;
  if (!bedtime) asleep = false;
  score = min(100.0f, score + 12);
  startOverride(HAPPY, 4000);
  PLAY(S_PET);
}

void toggleClock(unsigned long now) {
  clockUntil = (now < clockUntil) ? 0 : now + CLOCK_MS;
  PLAY(S_TICK);
}

// dashboard(Wifi)
const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width, initial-scale=1">
<style>
body{font-family:sans-serif;text-align:center;margin:20px;background:#111;color:#eee}
.card{background:#222;border-radius:14px;padding:14px;margin:10px auto;max-width:340px}
.big{font-size:2em}
.bar{background:#444;border-radius:8px;height:14px;overflow:hidden}
#fill{background:#4caf50;height:14px;width:0}
button{font-size:1.4em;padding:14px 30px;border:0;border-radius:12px;
background:#2a7de1;color:#fff;margin-top:8px}
</style></head><body>
<h2>Desk Companion</h2>
<div class="card"><div class="big" id="mood">...</div>
<div id="note"></div></div>
<div class="card">Mood score<div class="bar"><div id="fill"></div></div>
<div id="score"></div></div>
<div class="card">Temp <b id="temp">-</b> &deg;C &nbsp; Light <b id="light">-</b><br>
Time <b id="time">-</b><br>Sitting <b id="sit">0</b> min</div>
<button onclick="fetch('/pet')">Pet</button>
<script>
function upd(){
 fetch('/status').then(r=>r.json()).then(d=>{
  document.getElementById('mood').textContent=d.mood;
  document.getElementById('note').textContent=d.bedtime?'bedtime':'';
  document.getElementById('fill').style.width=d.score+'%';
  document.getElementById('score').textContent=d.score+' / 100';
  document.getElementById('temp').textContent=d.temp===null?'-':d.temp;
  document.getElementById('light').textContent=d.light;
  document.getElementById('time').textContent=d.time;
  document.getElementById('sit').textContent=d.sit;
 }).catch(()=>{});
}
upd(); setInterval(upd,2000);
</script></body></html>
)rawliteral";

void handleRoot() { server.send_P(200, "text/html", PAGE); }

void handleStatus() {
  String j = "{\"mood\":\"";
  j += MOOD_NAMES[mood];
  j += "\",\"score\":";
  j += (int)score;
  j += ",\"temp\":";
  j += isnan(temp) ? String("null") : String(temp, 1);
  j += ",\"light\":";
  j += (int)smoothed;
  j += ",\"sit\":";
  j += (int)sitMin;
  j += ",\"time\":\"";
  if (timeOk) {
    char buf[8];
    strftime(buf, sizeof(buf), "%H:%M", &tmNow);
    j += buf;
  } else {
    j += "--:--";
  }
  j += "\",\"bedtime\":";
  j += bedtime ? "true" : "false";
  j += "}";
  server.send(200, "application/json", j);
}

void handlePet() {
  pet();
  server.send(200, "text/plain", "ok");
}

// drawing
void drawEye(int x, int w, int fullH, int pct, bool left) {
  int h = fullH * pct / 100;
  if (h < 3) h = 3;
  int cy = 32;
  int y = cy - h / 2;
  int ex = x + lookX;
  display.fillRoundRect(ex, y, w, h, 10, SSD1306_WHITE);

  if (mood == HAPPY) {
    display.fillCircle(ex + w / 2, y + h + 4, w / 2 + 6, SSD1306_BLACK);
  } else if (mood == SLEEPY) {
    display.fillRect(ex - 1, y - 1, w + 2, h / 2 + 1, SSD1306_BLACK);
  } else if (mood == SURPRISED) {
    display.fillCircle(ex + w / 2, cy, 5, SSD1306_BLACK);
  } else if (mood == SAD) {
    if (left) {
      display.fillTriangle(ex - 1, y - 1, ex + w + 1, y - 1,
                           ex - 1, y + 16, SSD1306_BLACK);
    } else {
      display.fillTriangle(ex - 1, y - 1, ex + w + 1, y - 1,
                           ex + w + 1, y + 16, SSD1306_BLACK);
    }
  }
}

void drawSweat(unsigned long now) {
  int y = 8 + (now / 60) % 44;
  int x = 121;
  display.fillCircle(x, y + 3, 3, SSD1306_WHITE);
  display.fillTriangle(x - 3, y + 3, x + 3, y + 3, x, y - 4, SSD1306_WHITE);
}

void drawClock(unsigned long now) {
  display.setTextColor(SSD1306_WHITE);
  if (!timeOk) {
    display.setTextSize(1);
    display.setCursor(20, 28);
    display.print("Waiting for time...");
    return;
  }
  char buf[8];
  bool colon = (now / 500) % 2;
  snprintf(buf, sizeof(buf), "%02d%c%02d", tmNow.tm_hour, colon ? ':' : ' ', tmNow.tm_min);
  display.setTextSize(4);
  display.setCursor(4, 10);
  display.print(buf);

  char d[20];
  strftime(d, sizeof(d), "%a %d %b", &tmNow);
  display.setTextSize(1);
  display.setCursor(0, 52);
  display.print(d);
  if (!isnan(temp)) {
    display.setCursor(98, 52);
    display.print((int)temp);
    display.print("C");
  }
}

void drawFace(unsigned long now) {
  if (mood == ASLEEP) {
    display.fillRoundRect(22, 31, 34, 4, 2, SSD1306_WHITE);
    display.fillRoundRect(72, 31, 34, 4, 2, SSD1306_WHITE);
    int bob = (now / 500) % 2 ? 3 : 0;
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(2);
    display.setCursor(104, 4 + bob);
    display.print("z");
    display.setTextSize(1);
    display.setCursor(96, 20 + bob);
    display.print("z");
  } else if (mood == YAWN) {
    display.fillRoundRect(22, 20, 34, 4, 2, SSD1306_WHITE);
    display.fillRoundRect(72, 20, 34, 4, 2, SSD1306_WHITE);
    float p = (float)(now - overrideStart) / YAWN_MS;
    if (p > 1) p = 1;
    float open = 1 - fabs(2 * p - 1);
    int r = 3 + (int)(open * 10);
    display.fillCircle(64, 45, r, SSD1306_WHITE);
    if (r > 4) display.fillCircle(64, 45, r - 3, SSD1306_BLACK);
  } else {
    if (!blinking && now > nextBlink) {
      blinking = true;
      blinkIdx = 0;
    }
    int pct = 100;
    if (blinking) {
      pct = BLINK[blinkIdx++];
      if (blinkIdx >= BLINK_N) {
        blinking = false;
        nextBlink = now + random(2000, 6000);
      }
    }
    if (mood == SQUINT) pct = pct * 35 / 100;

    if (now > nextLook) {
      targetLook = random(-8, 9);
      nextLook = now + random(1500, 4000);
    }
    if (lookX < targetLook) lookX++;
    else if (lookX > targetLook) lookX--;

    int w = 34, fullH = 40;
    if (mood == SURPRISED) { w = 38; fullH = 50; }
    drawEye(22 - (w - 34) / 2, w, fullH, pct, true);
    drawEye(72 - (w - 34) / 2, w, fullH, pct, false);

    if (mood == NUDGE && (now / 400) % 2) {
      display.setTextColor(SSD1306_WHITE);
      display.setTextSize(1);
      display.setCursor(37, 54);
      display.print("STAND UP!");
    }
  }

  if (hot && mood != ASLEEP) drawSweat(now);
  if (mood != ASLEEP && mood != NUDGE) {
    display.fillRect(0, 62, (int)(score * 128 / 100), 2, SSD1306_WHITE);
  }
  if (now < ipShowUntil) {
    display.setTextColor(SSD1306_WHITE);
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.print(WiFi.localIP());
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(PIR_PIN, INPUT);
  pinMode(BTN_PIN, INPUT_PULLUP);
  ledcAttach(BUZZER, 2000, 8);
  dht.begin();
  randomSeed(esp_random());

  prefs.begin("pet", false);
  score = prefs.getFloat("score", 60);
  savedScore = score;

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED not found");
  }

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  configTime(19800, 0, "pool.ntp.org", "time.google.com");

  server.on("/", handleRoot);
  server.on("/status", handleStatus);
  server.on("/pet", handlePet);
  server.begin();
}

void loop() {
  unsigned long now = millis();
  server.handleClient();
  updateSound(now);
  if (now - lastFrame < 30) return;
  lastFrame = now;

  // WiFi watchdog
  bool connected = (WiFi.status() == WL_CONNECTED);
  if (connected && !wasConnected) {
    Serial.print("Dashboard: http://");
    Serial.println(WiFi.localIP());
    ipShowUntil = now + 10000;
  }
  wasConnected = connected;
  if (!connected && now - lastWifi > 15000) {
    lastWifi = now;
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASS);
  }

  // clock and bedtime
  if (now - lastTime > 1000) {
    lastTime = now;
    timeOk = getLocalTime(&tmNow, 0);
    if (timeOk) {
      bedtime = (tmNow.tm_hour >= BED_HOUR || tmNow.tm_hour < WAKE_HOUR);
    }
    if (bedtime && !lastBedtime) {
      asleep = true;
      PLAY(S_SLEEP);
    } else if (!bedtime && lastBedtime) {
      asleep = false;
      lastMotion = now;
      startOverride(YAWN, YAWN_MS);
      PLAY(S_YAWN);
    }
    lastBedtime = bedtime;
  }

  // PIR
  if (now <= WARMUP_MS) {
    lastMotion = now;
  } else if (digitalRead(PIR_PIN) == HIGH) {
    lastMotion = now;
    if (asleep && !bedtime) {
      asleep = false;
      startOverride(SURPRISED, 1500);
      PLAY(S_WAKE);
    }
  }

  // posture tracking
  bool present = (now > WARMUP_MS) && (now - lastMotion < BREAK_MS);
  if (present) {
    if (sittingSince == 0) sittingSince = now;
  } else {
    sittingSince = 0;
    nextNudge = 0;
  }
  sitMin = sittingSince ? (now - sittingSince) / 60000 : 0;
  if (!bedtime && sittingSince && now - sittingSince > SIT_LIMIT_MS && now >= nextNudge) {
    nextNudge = now + NUDGE_REPEAT_MS;
    clockUntil = 0;
    startOverride(NUDGE, 10000);
    PLAY(S_NUDGE);
  }

  // button single press = pet (or close the clock), double press = clock
  bool b = digitalRead(BTN_PIN);
  if (b == LOW && lastBtn == HIGH && now - lastPress > 80) {
    lastPress = now;
    if (pendingPress) {
      pendingPress = false;
      toggleClock(now);
    } else {
      pendingPress = true;
      pressTime = now;
    }
  }
  lastBtn = b;
  if (pendingPress && now - pressTime > DOUBLE_MS) {
    pendingPress = false;
    if (now < clockUntil) clockUntil = 0;
    else pet();
  }

  // mood score
  float dt = (now - lastScore) / 1000.0;
  lastScore = now;
  score -= 0.02 * dt;
  if (now - lastMotion < SLEEPY_AFTER) score += 0.05 * dt;
  score = constrain(score, 0.0f, 100.0f);

  // light
  smoothed = smoothed * 0.9 + analogRead(LDR_PIN) * 0.1;
  if (!isDark && smoothed > DARK_ABOVE) {
    isDark = true;
    if (!asleep) {
      startOverride(YAWN, YAWN_MS);
      PLAY(S_YAWN);
    }
  } else if (isDark && smoothed < DARK_BELOW) {
    isDark = false;
  }
  if (!isBright && smoothed < BRIGHT_BELOW) isBright = true;
  else if (isBright && smoothed > BRIGHT_ABOVE) isBright = false;

  // temperature
  if (now - lastDht > 3000) {
    lastDht = now;
    float t = dht.readTemperature();
    if (!isnan(t)) temp = t;
    if (!hot && temp > HOT_ABOVE) hot = true;
    else if (hot && temp < HOT_ABOVE - 1) hot = false;
  }

  // save score every 5 minutes if it changed
  if (now - lastSave > 300000) {
    lastSave = now;
    if (fabs(score - savedScore) > 2) {
      prefs.putFloat("score", score);
      savedScore = score;
    }
  }

  if (now - lastLog > 1000) {
    lastLog = now;
    Serial.print("light=");
    Serial.print((int)smoothed);
    Serial.print("  temp=");
    Serial.print(temp);
    Serial.print("  score=");
    Serial.print((int)score);
    Serial.print("  sitting=");
    Serial.println(sitMin);
  }

  // sleep rules
  unsigned long idle = now - lastMotion;
  if (idle > SLEEP_AFTER && !asleep) {
    asleep = true;
    PLAY(S_SLEEP);
  }
  if (bedtime) asleep = true;

  // decide the mood
  Mood base;
  if (asleep)                    base = ASLEEP;
  else if (isDark)               base = SLEEPY;
  else if (isBright)             base = SQUINT;
  else if (idle > SLEEPY_AFTER)  base = SLEEPY;
  else if (score < 30)           base = SAD;
  else if (score > 85)           base = HAPPY;
  else                           base = NORMAL;
  mood = (now < overrideUntil) ? overrideMood : base;

  if (mood != lastPrinted) {
    Serial.println(MOOD_NAMES[mood]);
    if (mood == SAD) PLAY(S_SAD);
    lastPrinted = mood;
  }

  display.clearDisplay();
  if (now < clockUntil) drawClock(now);
  else drawFace(now);
  display.display();
}
