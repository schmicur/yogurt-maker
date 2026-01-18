/*
 * ESP32-S3 Yogurt Maker with WiFi Web Interface
 *
 * Multi-stage temperature controller for yogurt making
 * Uses DS18B20 temperature sensor, 3.3V relay, SSD1306 OLED display,
 * and serves a mobile-friendly web interface for monitoring and control.
 *
 * Hardware:
 * - ESP32-S3 N16R8
 * - DS18B20 waterproof temperature probe
 * - 3.3V relay module (Teyleten or similar)
 * - 0.96" SSD1306 I2C OLED display
 * - Manual crockpot (~250W)
 */

#include <Arduino.h>
#include <WiFi.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ESPAsyncWebServer.h>
#include "webpage.h"

// ============== WIFI CONFIGURATION ==============
// TODO: Replace with your WiFi credentials
const char* WIFI_SSID = "GUEST_FI";
const char* WIFI_PASSWORD = "7335253943";

// ============== PIN CONFIGURATION ==============
const int TEMP_SENSOR_PIN = 4;   // DS18B20 data pin
const int RELAY_PIN = 16;        // Relay control pin
const int I2C_SDA = 21;          // OLED SDA (default ESP32 I2C)
const int I2C_SCL = 22;          // OLED SCL (default ESP32 I2C)
const int BUTTON_NEXT_PIN = 18;  // Next stage button
const int BUTTON_PREV_PIN = 13;  // Previous stage button

// ============== DISPLAY CONFIGURATION ==============
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// ============== SENSOR SETUP ==============
OneWire oneWire(TEMP_SENSOR_PIN);
DallasTemperature sensors(&oneWire);

// ============== WEB SERVER ==============
AsyncWebServer server(80);

// ============== RECIPE SYSTEM ==============
enum StageType {
  STAGE_HEAT_TO,      // Heat until target reached
  STAGE_COOL_TO,      // Wait for passive cooling to target
  STAGE_HOLD,         // Maintain temp for duration
  STAGE_WAIT,         // Wait for user input (press Next to continue)
  STAGE_DONE          // Process complete
};

struct Stage {
  const char* name;
  StageType type;
  float targetTemp;       // °F
  unsigned long duration; // milliseconds (0 = until temp reached)
  float tolerance;        // ± degrees for "at temp"
};

// ============== YOGURT RECIPE ==============
// Modify these values to customize your yogurt making process
Stage yogurtRecipe[] = {
  {"Heat to Scald",     STAGE_HEAT_TO, 180.0, 0,            2.0},  // Heat milk to 180°F
  {"Hold Scald",        STAGE_HOLD,    180.0, 20*60*1000,   3.0},  // Hold at 180°F for 20 min
  {"Cool for Culture",  STAGE_COOL_TO, 110.0, 0,            2.0},  // Cool to 110°F
  {"Add Culture",       STAGE_WAIT,    110.0, 0,            2.0},  // Wait for user to add culture
  {"Ferment",           STAGE_HOLD,    110.0, 8*60*60*1000, 2.0},  // Hold at 110°F for 8 hours
  {"Complete",          STAGE_DONE,    0.0,   0,            0.0}   // Done
};
const int RECIPE_STAGES = sizeof(yogurtRecipe) / sizeof(Stage);

// ============== STATE TRACKING ==============
int currentStage = 0;
unsigned long stageStartTime = 0;
bool stageInitialized = false;
bool processRunning = false;
bool heaterOn = false;
float currentTemp = 0.0;

// ============== TIMING ==============
unsigned long lastTempRequest = 0;
unsigned long lastDisplayUpdate = 0;
const unsigned long TEMP_READ_INTERVAL = 1000;    // Read temp every 1 second
const unsigned long DISPLAY_UPDATE_INTERVAL = 250; // Update display every 250ms (faster)
const unsigned long STAGE_START_DELAY = 5000;     // 5 second delay before stage logic starts
bool tempRequested = false;

// ============== BUTTON DEBOUNCE ==============
const unsigned long DEBOUNCE_DELAY = 30;  // 30ms debounce (faster response)
unsigned long lastNextButtonTime = 0;
unsigned long lastPrevButtonTime = 0;
bool lastNextButtonState = HIGH;
bool lastPrevButtonState = HIGH;

// ============== FUNCTION DECLARATIONS ==============
float readTemperature();
void runStage();
void advanceStage();
void previousStage();
void handleButtons();
void updateDisplay();
void handleSerialCommands();
void printStatus();
String formatTime(unsigned long ms);
void setupWiFi();
void setupWebServer();
String getStatusJson();

void setup() {
  Serial.begin(115200);
  delay(1000);  // Allow serial to initialize

  // Initialize pins
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);  // Start with heater off

  // Initialize button pins with internal pull-ups
  pinMode(BUTTON_NEXT_PIN, INPUT_PULLUP);
  pinMode(BUTTON_PREV_PIN, INPUT_PULLUP);

  // Initialize I2C for OLED (ESP32-S3 specific pins)
  Wire.begin(I2C_SDA, I2C_SCL);

  // Initialize OLED display
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("ERROR: SSD1306 display not found!");
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Yogurt Maker v2.0");
  display.println("Initializing...");
  display.display();

  // Initialize temperature sensor
  sensors.begin();
  sensors.setResolution(12);  // 12-bit resolution (0.0625°C)
  sensors.setWaitForConversion(false);  // Non-blocking mode

  // Check if sensor is connected
  if (sensors.getDeviceCount() == 0) {
    Serial.println("ERROR: No DS18B20 sensor found!");
    display.println("ERROR: No sensor!");
    display.display();
  } else {
    Serial.println("DS18B20 sensor found.");
  }

  // Connect to WiFi
  setupWiFi();

  // Setup web server
  setupWebServer();

  // Welcome message
  Serial.println("\n========================================");
  Serial.println("   ESP32-S3 Yogurt Maker v2.0 (WiFi)");
  Serial.println("========================================");
  Serial.println("\nSerial Commands:");
  Serial.println("  start  - Begin yogurt making process");
  Serial.println("  stop   - Stop process and turn off heater");
  Serial.println("  skip   - Skip to next stage");
  Serial.println("  status - Show current status");
  Serial.println("  temp   - Show current temperature");
  Serial.println("\nWeb interface available at IP above");
  Serial.println("Waiting for 'start' command...\n");

  delay(2000);
}

void loop() {
  unsigned long currentMillis = millis();

  // Handle physical buttons
  handleButtons();

  // Handle serial commands
  handleSerialCommands();

  // Non-blocking temperature reading
  if (!tempRequested && (currentMillis - lastTempRequest >= TEMP_READ_INTERVAL)) {
    sensors.requestTemperatures();  // Start conversion (non-blocking)
    tempRequested = true;
    lastTempRequest = currentMillis;
  }
  // Read result after conversion time (~750ms for 12-bit)
  if (tempRequested && (currentMillis - lastTempRequest >= 750)) {
    currentTemp = readTemperature();
    tempRequested = false;
  }

  // Run the current stage if process is active
  if (processRunning && currentStage < RECIPE_STAGES) {
    runStage();
  } else {
    heaterOn = false;
  }

  // Control relay
  digitalWrite(RELAY_PIN, heaterOn ? HIGH : LOW);

  // Update display at regular intervals
  if (currentMillis - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    updateDisplay();
    lastDisplayUpdate = currentMillis;
  }
}

void setupWiFi() {
  Serial.println("\nConnecting to WiFi...");
  display.println("Connecting WiFi...");
  display.display();

  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 30) {
    delay(500);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi connected!");
    Serial.print("IP Address: ");
    Serial.println(WiFi.localIP());

    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("WiFi Connected!");
    display.println();
    display.println("IP Address:");
    display.setTextSize(2);
    display.println(WiFi.localIP());
    display.setTextSize(1);
    display.display();
    delay(3000);
  } else {
    Serial.println("\nWiFi connection failed!");
    Serial.println("Continuing without WiFi...");
    display.println("WiFi FAILED");
    display.println("No web interface");
    display.display();
    delay(2000);
  }
}

void setupWebServer() {
  // Serve main page
  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send_P(200, "text/html", index_html);
  });

  // API: Get status
  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "application/json", getStatusJson());
  });

  // API: Start process
  server.on("/api/start", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!processRunning) {
      processRunning = true;
      currentStage = 0;
      stageInitialized = false;
      Serial.println("\n>>> STARTING YOGURT PROCESS (via web) <<<\n");
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Stop process
  server.on("/api/stop", HTTP_POST, [](AsyncWebServerRequest *request) {
    processRunning = false;
    heaterOn = false;
    digitalWrite(RELAY_PIN, LOW);
    Serial.println("\n>>> PROCESS STOPPED (via web) <<<\n");
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Skip stage (next)
  server.on("/api/skip", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (processRunning) {
      Serial.println(">>> SKIPPING TO NEXT STAGE (via web) <<<");
      advanceStage();
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Previous stage
  server.on("/api/prev", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (processRunning) {
      Serial.println(">>> GOING TO PREVIOUS STAGE (via web) <<<");
      previousStage();
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  server.begin();
  Serial.println("Web server started");
}

String getStatusJson() {
  String stageType = "unknown";
  Stage* stage = &yogurtRecipe[currentStage];

  if (stage->type == STAGE_HEAT_TO) stageType = "heat";
  else if (stage->type == STAGE_COOL_TO) stageType = "cool";
  else if (stage->type == STAGE_HOLD) stageType = "hold";
  else if (stage->type == STAGE_WAIT) stageType = "wait";
  else if (stage->type == STAGE_DONE) stageType = "done";

  unsigned long elapsed = processRunning ? (millis() - stageStartTime) : 0;

  String json = "{";
  json += "\"temp\":" + String(currentTemp, 1) + ",";
  json += "\"stage\":" + String(currentStage) + ",";
  json += "\"stageName\":\"" + String(stage->name) + "\",";
  json += "\"totalStages\":" + String(RECIPE_STAGES) + ",";
  json += "\"targetTemp\":" + String(stage->targetTemp, 1) + ",";
  json += "\"heaterOn\":" + String(heaterOn ? "true" : "false") + ",";
  json += "\"running\":" + String(processRunning ? "true" : "false") + ",";
  json += "\"duration\":" + String(stage->duration) + ",";
  json += "\"elapsed\":" + String(elapsed) + ",";
  json += "\"stageType\":\"" + stageType + "\"";
  json += "}";

  return json;
}

float readTemperature() {
  float tempC = sensors.getTempCByIndex(0);

  if (tempC == DEVICE_DISCONNECTED_C) {
    Serial.println("ERROR: Temperature sensor disconnected!");
    return -999.0;
  }

  // Convert to Fahrenheit
  return (tempC * 9.0 / 5.0) + 32.0;
}

void handleSerialCommands() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    cmd.toLowerCase();

    if (cmd == "start" && !processRunning) {
      processRunning = true;
      currentStage = 0;
      stageInitialized = false;
      Serial.println("\n>>> STARTING YOGURT PROCESS <<<\n");
    }
    else if (cmd == "stop") {
      processRunning = false;
      heaterOn = false;
      digitalWrite(RELAY_PIN, LOW);
      Serial.println("\n>>> PROCESS STOPPED <<<\n");
    }
    else if (cmd == "skip" && processRunning) {
      Serial.println(">>> SKIPPING TO NEXT STAGE <<<");
      advanceStage();
    }
    else if (cmd == "prev" && processRunning) {
      Serial.println(">>> GOING TO PREVIOUS STAGE <<<");
      previousStage();
    }
    else if (cmd == "status") {
      printStatus();
    }
    else if (cmd == "temp") {
      Serial.printf("Current temperature: %.1f°F (%.1f°C)\n",
                    currentTemp, (currentTemp - 32.0) * 5.0 / 9.0);
    }
    else if (cmd == "ip") {
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());
    }
    else if (cmd == "help") {
      Serial.println("\nCommands:");
      Serial.println("  start  - Begin yogurt making process");
      Serial.println("  stop   - Stop process and turn off heater");
      Serial.println("  skip   - Skip to next stage");
      Serial.println("  prev   - Go to previous stage");
      Serial.println("  status - Show current status");
      Serial.println("  temp   - Show current temperature");
      Serial.println("  ip     - Show IP address\n");
    }
  }
}

void runStage() {
  Stage* stage = &yogurtRecipe[currentStage];

  // Initialize stage on first entry
  if (!stageInitialized) {
    stageStartTime = millis();
    stageInitialized = true;

    Serial.println("\n----------------------------------------");
    Serial.printf("STAGE %d/%d: %s\n", currentStage + 1, RECIPE_STAGES, stage->name);
    Serial.printf("Target: %.1f°F", stage->targetTemp);
    if (stage->duration > 0) {
      Serial.printf(" for %s", formatTime(stage->duration).c_str());
    }
    Serial.println("\n----------------------------------------");

    // Special message for cooling stage
    if (stage->type == STAGE_COOL_TO) {
      Serial.println("\n*** COOLING - Heater is OFF ***");
      Serial.println("*** Remove lid to speed cooling ***\n");
    }
  }

  unsigned long elapsed = millis() - stageStartTime;

  // Wait for stage start delay before running logic (allows time for button input)
  if (elapsed < STAGE_START_DELAY) {
    heaterOn = false;  // Keep heater off during delay
    return;
  }

  switch (stage->type) {
    case STAGE_HEAT_TO:
      // Heat until target temperature reached
      heaterOn = (currentTemp < stage->targetTemp);
      if (currentTemp >= stage->targetTemp) {
        Serial.println("\n>>> Target temperature reached! <<<");
        advanceStage();
      }
      break;

    case STAGE_COOL_TO:
      // Passive cooling - heater always off
      heaterOn = false;
      if (currentTemp <= stage->targetTemp) {
        Serial.println("\n>>> Cooled to target temperature! <<<");
        Serial.println("\n***********************************");
        Serial.println("*   ADD YOUR YOGURT CULTURE NOW   *");
        Serial.println("*   Then press any key or wait    *");
        Serial.println("***********************************\n");
        advanceStage();
      }
      break;

    case STAGE_HOLD:
      // Maintain temperature with hysteresis
      if (currentTemp < (stage->targetTemp - stage->tolerance)) {
        heaterOn = true;
      } else if (currentTemp > (stage->targetTemp + stage->tolerance)) {
        heaterOn = false;
      }

      // Check if hold duration is complete
      if (elapsed >= stage->duration) {
        Serial.println("\n>>> Hold duration complete! <<<");
        advanceStage();
      }
      break;

    case STAGE_WAIT:
      // Wait for user input - heater off, no auto-advance
      heaterOn = false;
      // Only advances when user presses Next button
      break;

    case STAGE_DONE:
      heaterOn = false;
      processRunning = false;
      Serial.println("\n========================================");
      Serial.println("         YOGURT COMPLETE!");
      Serial.println("   Refrigerate your yogurt now.");
      Serial.println("========================================\n");
      break;
  }
}

void advanceStage() {
  if (currentStage < RECIPE_STAGES - 1) {
    currentStage++;
    stageInitialized = false;
  }
}

void previousStage() {
  if (currentStage > 0) {
    currentStage--;
    stageInitialized = false;
  }
}

void handleButtons() {
  unsigned long currentMillis = millis();

  // Read button states (LOW = pressed due to INPUT_PULLUP)
  bool nextButtonState = digitalRead(BUTTON_NEXT_PIN);
  bool prevButtonState = digitalRead(BUTTON_PREV_PIN);

  // Handle NEXT button (falling edge = button press)
  if (nextButtonState == LOW && lastNextButtonState == HIGH) {
    if (currentMillis - lastNextButtonTime > DEBOUNCE_DELAY) {
      lastNextButtonTime = currentMillis;
      if (processRunning) {
        Serial.println(">>> NEXT STAGE (button) <<<");
        advanceStage();
      } else {
        // Start process if not running
        processRunning = true;
        currentStage = 0;
        stageInitialized = false;
        Serial.println("\n>>> STARTING YOGURT PROCESS (button) <<<\n");
      }
    }
  }
  lastNextButtonState = nextButtonState;

  // Handle PREV button (falling edge = button press)
  if (prevButtonState == LOW && lastPrevButtonState == HIGH) {
    if (currentMillis - lastPrevButtonTime > DEBOUNCE_DELAY) {
      lastPrevButtonTime = currentMillis;
      if (processRunning) {
        Serial.println(">>> PREVIOUS STAGE (button) <<<");
        previousStage();
      }
    }
  }
  lastPrevButtonState = prevButtonState;
}

void printStatus() {
  Serial.println("\n--- Current Status ---");
  Serial.printf("Temperature: %.1f°F\n", currentTemp);
  Serial.printf("Heater: %s\n", heaterOn ? "ON" : "OFF");
  Serial.printf("WiFi: %s\n", WiFi.status() == WL_CONNECTED ? "Connected" : "Disconnected");
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("IP: ");
    Serial.println(WiFi.localIP());
  }

  if (!processRunning) {
    Serial.println("Process: IDLE");
  } else {
    Stage* stage = &yogurtRecipe[currentStage];
    Serial.printf("Stage: %d/%d - %s\n", currentStage + 1, RECIPE_STAGES, stage->name);
    Serial.printf("Target: %.1f°F\n", stage->targetTemp);

    if (stage->duration > 0) {
      unsigned long elapsed = millis() - stageStartTime;
      unsigned long remaining = (stage->duration > elapsed) ? stage->duration - elapsed : 0;
      Serial.printf("Time remaining: %s\n", formatTime(remaining).c_str());
    }
  }
  Serial.println("----------------------\n");
}

void updateDisplay() {
  display.clearDisplay();

  // Line 1: Current temperature (large)
  display.setTextSize(2);
  display.setCursor(0, 0);
  if (currentTemp > -900) {
    display.printf("%.1fF", currentTemp);
  } else {
    display.print("ERROR");
  }

  // Heater indicator
  display.setTextSize(1);
  display.setCursor(100, 4);
  display.print(heaterOn ? "[ON]" : "[--]");

  // Line 2: Status
  display.setTextSize(1);
  display.setCursor(0, 20);

  if (!processRunning) {
    display.println("Status: IDLE");
    display.println("");
    if (WiFi.status() == WL_CONNECTED) {
      display.print("http://");
      display.println(WiFi.localIP());
    } else {
      display.println("WiFi not connected");
    }
  } else {
    Stage* stage = &yogurtRecipe[currentStage];

    // Stage name
    display.printf("Stage %d/%d\n", currentStage + 1, RECIPE_STAGES);
    display.println(stage->name);

    // Target temperature
    display.printf("Target: %.0fF\n", stage->targetTemp);

    // Time remaining (if applicable)
    if (stage->duration > 0) {
      unsigned long elapsed = millis() - stageStartTime;
      unsigned long remaining = (stage->duration > elapsed) ? stage->duration - elapsed : 0;
      display.printf("Remaining: %s", formatTime(remaining).c_str());
    } else if (stage->type == STAGE_HEAT_TO) {
      display.print("Heating...");
    } else if (stage->type == STAGE_COOL_TO) {
      display.print("Cooling...");
    } else if (stage->type == STAGE_WAIT) {
      display.print("Press Next...");
    }
  }

  display.display();
}

String formatTime(unsigned long ms) {
  unsigned long totalSeconds = ms / 1000;
  unsigned long hours = totalSeconds / 3600;
  unsigned long minutes = (totalSeconds % 3600) / 60;
  unsigned long seconds = totalSeconds % 60;

  char buf[16];
  if (hours > 0) {
    sprintf(buf, "%luh %02lum", hours, minutes);
  } else if (minutes > 0) {
    sprintf(buf, "%lum %02lus", minutes, seconds);
  } else {
    sprintf(buf, "%lus", seconds);
  }
  return String(buf);
}
