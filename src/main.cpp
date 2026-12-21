/*
 * ESP32-S3 Yogurt Maker with WiFi Web Interface
 * Version 3.0 - With Data Logging & Power Recovery
 *
 * Features:
 * - Multi-stage temperature controller
 * - Full temperature logging (PSRAM)
 * - Power failure recovery (NVS)
 * - Persistent log storage (LittleFS)
 * - Mobile-friendly web interface with charts
 *
 * Hardware:
 * - ESP32-S3 N16R8 (16MB Flash, 8MB PSRAM)
 * - DS18B20 waterproof temperature probe
 * - 3.3V relay module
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
#include <Preferences.h>
#include <LittleFS.h>
#include "webpage.h"

// ============== WIFI CONFIGURATION ==============
const char* WIFI_SSID = "GUEST_FI";
const char* WIFI_PASSWORD = "7335253943";

// ============== PIN CONFIGURATION ==============
const int TEMP_SENSOR_PIN = 4;
const int RELAY_PIN = 16;
const int I2C_SDA = 21;
const int I2C_SCL = 22;
const int BUTTON_NEXT_PIN = 18;
const int BUTTON_PREV_PIN = 13;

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

// ============== PREFERENCES (NVS) ==============
Preferences prefs;

// ============== DATA LOGGING ==============
// Using PSRAM for large log buffer - can store entire 12+ hour run
const int MAX_LOG_SIZE = 4000;        // ~66 hours at 1min intervals (PSRAM)
const unsigned long LOG_INTERVAL = 60000;  // Log every 60 seconds (1 minute)
const unsigned long STATE_SAVE_INTERVAL = 60000;  // Save state every 60 seconds

struct LogEntry {
  unsigned long timestamp;  // millis() when logged (relative to process start)
  float temp;
  uint8_t heaterOn;
  uint8_t stage;
};

LogEntry* dataLog = nullptr;  // Will be allocated in PSRAM
int logIndex = 0;
int logCount = 0;
unsigned long lastLogTime = 0;
unsigned long lastStateSaveTime = 0;
unsigned long processStartTime = 0;
bool psramAvailable = false;

// ============== RECOVERY STATE ==============
bool recoveryAvailable = false;
int recoveredStage = 0;
String recoveredStageName = "";
unsigned long recoveredElapsedMs = 0;

// ============== RECIPE SYSTEM ==============
enum StageType {
  STAGE_HEAT_TO,
  STAGE_COOL_TO,
  STAGE_HOLD,
  STAGE_WAIT,
  STAGE_DONE
};

struct Stage {
  const char* name;
  StageType type;
  float targetTemp;
  unsigned long duration;
  float tolerance;
};

// ============== YOGURT RECIPE ==============
Stage yogurtRecipe[] = {
  {"Heat to Scald",     STAGE_HEAT_TO, 180.0, 0,            2.0},
  {"Hold Scald",        STAGE_HOLD,    180.0, 20*60*1000,   3.0},
  {"Cool for Culture",  STAGE_COOL_TO, 110.0, 0,            2.0},
  {"Add Culture",       STAGE_WAIT,    110.0, 0,            2.0},
  {"Ferment",           STAGE_HOLD,    110.0, 8*60*60*1000, 2.0},
  {"Complete",          STAGE_DONE,    0.0,   0,            0.0}
};
const int RECIPE_STAGES = sizeof(yogurtRecipe) / sizeof(Stage);

// ============== STATE TRACKING ==============
int currentStage = 0;
unsigned long stageStartTime = 0;
unsigned long stageElapsedBeforeResume = 0;  // For recovery: time already spent in stage
bool stageInitialized = false;
bool processRunning = false;
bool heaterOn = false;
float currentTemp = 0.0;
float prevTemp = 0.0;  // For detecting rising/falling temperature

// Thermal mass compensation - turn off heater early when rising
// Must be LESS than tolerance so turn-off point (target - undershoot) is above turn-on point (target - tolerance)
const float UNDERSHOOT_OFFSET = 1.0;  // Turn off at 109°F for 110°F target, letting thermal mass coast to 110

// ============== TIMING ==============
unsigned long lastTempRequest = 0;
unsigned long lastDisplayUpdate = 0;
const unsigned long TEMP_READ_INTERVAL = 1000;
const unsigned long DISPLAY_UPDATE_INTERVAL = 250;
const unsigned long STAGE_START_DELAY = 5000;
bool tempRequested = false;

// ============== BUTTON DEBOUNCE ==============
const unsigned long DEBOUNCE_DELAY = 250;  // 250ms to prevent double-triggering stages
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
void logDataPoint();
void clearLog();
String getLogJson();
String getLogCsv();
void saveState();
void loadRecoveryState();
void clearSavedState();
void startProcess(bool isRecovery);
void saveLogToFile();
void loadLogFromFile();
String getRecoveryJson();

void setup() {
  Serial.begin(115200);
  delay(1000);

  // Initialize pins
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
  pinMode(BUTTON_NEXT_PIN, INPUT_PULLUP);
  pinMode(BUTTON_PREV_PIN, INPUT_PULLUP);

  // Check for PSRAM and allocate log buffer
  psramAvailable = psramFound();
  if (psramAvailable) {
    dataLog = (LogEntry*)ps_malloc(MAX_LOG_SIZE * sizeof(LogEntry));
    if (dataLog) {
      Serial.printf("PSRAM: Allocated %d bytes for log (%d entries)\n",
                    MAX_LOG_SIZE * sizeof(LogEntry), MAX_LOG_SIZE);
    } else {
      Serial.println("PSRAM: Allocation failed, falling back to RAM");
      psramAvailable = false;
    }
  }

  // Fallback to regular RAM if no PSRAM (larger buffer for 8+ hours)
  if (!dataLog) {
    dataLog = (LogEntry*)malloc(2000 * sizeof(LogEntry));  // ~24KB for 8+ hours
    Serial.println("Using regular RAM for log (limited to 2000 entries)");
  }

  // Initialize LittleFS
  if (!LittleFS.begin(true)) {
    Serial.println("LittleFS: Mount failed");
  } else {
    Serial.println("LittleFS: Mounted successfully");
  }

  // Initialize Preferences (NVS)
  prefs.begin("yogurt", false);

  // Check for recovery state
  loadRecoveryState();

  // Initialize I2C and OLED
  Wire.begin(I2C_SDA, I2C_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("ERROR: SSD1306 display not found!");
  }
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("Yogurt Maker v3.0");
  display.println("Power Recovery OK");
  display.display();

  // Initialize temperature sensor
  sensors.begin();
  sensors.setResolution(12);
  sensors.setWaitForConversion(false);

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

  // Show recovery option if available
  if (recoveryAvailable) {
    Serial.println("\n!!! RECOVERY AVAILABLE !!!");
    Serial.printf("Previous run interrupted at: %s\n", recoveredStageName.c_str());
    Serial.println("Type 'resume' to continue or 'clear' to start fresh\n");

    display.clearDisplay();
    display.setCursor(0, 0);
    display.println("RECOVERY AVAILABLE");
    display.println();
    display.println(recoveredStageName);
    display.println();
    display.println("Check web interface");
    display.println("or type 'resume'");
    display.display();
    delay(3000);
  }

  // Welcome message
  Serial.println("\n========================================");
  Serial.println("   ESP32-S3 Yogurt Maker v3.0");
  Serial.println("   With Power Recovery & Full Logging");
  Serial.println("========================================");
  Serial.printf("PSRAM: %s (%d KB free)\n", psramAvailable ? "Yes" : "No",
                ESP.getFreePsram() / 1024);
  Serial.printf("Log capacity: %d entries (~%d hours)\n",
                psramAvailable ? MAX_LOG_SIZE : 2000,
                (psramAvailable ? MAX_LOG_SIZE : 2000) / 60);  // 1 min intervals
  Serial.println("\nCommands: start, stop, skip, prev, status, temp, log, resume, clear");
  Serial.println("Web interface at IP shown above\n");

  delay(2000);
}

void loop() {
  unsigned long currentMillis = millis();

  handleButtons();
  handleSerialCommands();

  // Non-blocking temperature reading
  if (!tempRequested && (currentMillis - lastTempRequest >= TEMP_READ_INTERVAL)) {
    sensors.requestTemperatures();
    tempRequested = true;
    lastTempRequest = currentMillis;
  }
  if (tempRequested && (currentMillis - lastTempRequest >= 750)) {
    prevTemp = currentTemp;  // Save previous temp for rise/fall detection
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

  // Log data at regular intervals
  if (currentMillis - lastLogTime >= LOG_INTERVAL) {
    logDataPoint();
    lastLogTime = currentMillis;
  }

  // Save state periodically while running
  if (processRunning && (currentMillis - lastStateSaveTime >= STATE_SAVE_INTERVAL)) {
    saveState();
    lastStateSaveTime = currentMillis;
  }

  // Update display
  if (currentMillis - lastDisplayUpdate >= DISPLAY_UPDATE_INTERVAL) {
    updateDisplay();
    lastDisplayUpdate = currentMillis;
  }
}

// ============== LOGGING FUNCTIONS ==============

void logDataPoint() {
  if (!dataLog || currentTemp < -900) return;

  int maxSize = psramAvailable ? MAX_LOG_SIZE : 2000;
  if (logCount >= maxSize) return;  // Log full

  unsigned long relativeTime = processRunning ? (millis() - processStartTime) : millis();

  dataLog[logCount].timestamp = relativeTime;
  dataLog[logCount].temp = currentTemp;
  dataLog[logCount].heaterOn = heaterOn ? 1 : 0;
  dataLog[logCount].stage = currentStage;

  logCount++;
}

void clearLog() {
  logCount = 0;
  logIndex = 0;
  Serial.println("Data log cleared.");
}

String getLogJson() {
  String json = "{\"logInterval\":" + String(LOG_INTERVAL) + ",";
  json += "\"count\":" + String(logCount) + ",";
  json += "\"psram\":" + String(psramAvailable ? "true" : "false") + ",";
  json += "\"data\":[";

  for (int i = 0; i < logCount; i++) {
    if (i > 0) json += ",";
    json += "[";
    json += String(dataLog[i].timestamp);
    json += ",";
    json += String(dataLog[i].temp, 1);
    json += ",";
    json += String(dataLog[i].heaterOn);
    json += ",";
    json += String(dataLog[i].stage);
    json += "]";
  }
  json += "]}";
  return json;
}

String getLogCsv() {
  String csv = "timestamp_ms,elapsed_min,temp_f,heater_on,stage,stage_name\n";

  for (int i = 0; i < logCount; i++) {
    float elapsedMin = dataLog[i].timestamp / 60000.0;
    csv += String(dataLog[i].timestamp);
    csv += ",";
    csv += String(elapsedMin, 2);
    csv += ",";
    csv += String(dataLog[i].temp, 1);
    csv += ",";
    csv += String(dataLog[i].heaterOn);
    csv += ",";
    csv += String(dataLog[i].stage);
    csv += ",";
    csv += yogurtRecipe[dataLog[i].stage].name;
    csv += "\n";
  }
  return csv;
}

void saveLogToFile() {
  File file = LittleFS.open("/last_log.csv", "w");
  if (!file) {
    Serial.println("Failed to open log file for writing");
    return;
  }

  file.println("timestamp_ms,elapsed_min,temp_f,heater_on,stage,stage_name");
  for (int i = 0; i < logCount; i++) {
    float elapsedMin = dataLog[i].timestamp / 60000.0;
    file.printf("%lu,%.2f,%.1f,%d,%d,%s\n",
                dataLog[i].timestamp,
                elapsedMin,
                dataLog[i].temp,
                dataLog[i].heaterOn,
                dataLog[i].stage,
                yogurtRecipe[dataLog[i].stage].name);
  }
  file.close();
  Serial.printf("Log saved to file (%d entries)\n", logCount);
}

// ============== STATE PERSISTENCE (NVS) ==============

void saveState() {
  if (!processRunning) return;

  unsigned long elapsed = millis() - stageStartTime + stageElapsedBeforeResume;

  prefs.putBool("running", true);
  prefs.putInt("stage", currentStage);
  prefs.putULong("elapsed", elapsed);
  prefs.putFloat("targetTemp", yogurtRecipe[currentStage].targetTemp);
  prefs.putULong("saveTime", millis());

  // Also save log count so we know there's data
  prefs.putInt("logCount", logCount);

  Serial.printf("State saved: Stage %d, Elapsed %s\n",
                currentStage, formatTime(elapsed).c_str());
}

void loadRecoveryState() {
  bool wasRunning = prefs.getBool("running", false);

  if (wasRunning) {
    recoveredStage = prefs.getInt("stage", 0);
    recoveredElapsedMs = prefs.getULong("elapsed", 0);
    float savedTargetTemp = prefs.getFloat("targetTemp", 0);

    // Verify the stage is valid and recipe hasn't changed
    if (recoveredStage >= 0 && recoveredStage < RECIPE_STAGES &&
        yogurtRecipe[recoveredStage].targetTemp == savedTargetTemp) {
      recoveryAvailable = true;
      recoveredStageName = yogurtRecipe[recoveredStage].name;
      Serial.printf("Recovery state found: Stage %d (%s), Elapsed %s\n",
                    recoveredStage, recoveredStageName.c_str(),
                    formatTime(recoveredElapsedMs).c_str());
    } else {
      Serial.println("Recovery state invalid or recipe changed, clearing");
      clearSavedState();
    }
  }
}

void clearSavedState() {
  prefs.putBool("running", false);
  prefs.remove("stage");
  prefs.remove("elapsed");
  prefs.remove("targetTemp");
  prefs.remove("saveTime");
  prefs.remove("logCount");
  recoveryAvailable = false;
  Serial.println("Saved state cleared.");
}

String getRecoveryJson() {
  String json = "{";
  json += "\"available\":" + String(recoveryAvailable ? "true" : "false") + ",";
  json += "\"stage\":" + String(recoveredStage) + ",";
  json += "\"stageName\":\"" + recoveredStageName + "\",";
  json += "\"elapsed\":" + String(recoveredElapsedMs);
  json += "}";
  return json;
}

void startProcess(bool isRecovery) {
  if (isRecovery && recoveryAvailable) {
    // Resume from saved state
    currentStage = recoveredStage;
    stageElapsedBeforeResume = recoveredElapsedMs;
    processStartTime = millis() - recoveredElapsedMs;  // Adjust for elapsed time
    Serial.printf("Resuming from stage %d (%s)\n", currentStage, yogurtRecipe[currentStage].name);
  } else {
    // Fresh start
    clearLog();
    currentStage = 0;
    stageElapsedBeforeResume = 0;
    processStartTime = millis();
    Serial.println("Starting fresh process");
  }

  processRunning = true;
  stageInitialized = false;
  recoveryAvailable = false;
  clearSavedState();  // Clear old state, we'll save new state as we go
  lastStateSaveTime = millis();
}

// ============== WIFI & WEB SERVER ==============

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
    display.print("http://");
    display.println(WiFi.localIP());
    display.display();
    delay(2000);
  } else {
    Serial.println("\nWiFi connection failed!");
    display.println("WiFi FAILED");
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

  // API: Get recovery state
  server.on("/api/recovery", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "application/json", getRecoveryJson());
  });

  // API: Get log data
  server.on("/api/log", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "application/json", getLogJson());
  });

  // API: Download log as CSV
  server.on("/api/log.csv", HTTP_GET, [](AsyncWebServerRequest *request) {
    AsyncWebServerResponse *response = request->beginResponse(200, "text/csv", getLogCsv());
    response->addHeader("Content-Disposition", "attachment; filename=yogurt_log.csv");
    request->send(response);
  });

  // API: Clear log
  server.on("/api/clearlog", HTTP_POST, [](AsyncWebServerRequest *request) {
    clearLog();
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Start process (fresh)
  server.on("/api/start", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!processRunning) {
      startProcess(false);
      Serial.println("\n>>> STARTING YOGURT PROCESS (via web) <<<\n");
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Resume process (recovery)
  server.on("/api/resume", HTTP_POST, [](AsyncWebServerRequest *request) {
    if (!processRunning && recoveryAvailable) {
      startProcess(true);
      Serial.println("\n>>> RESUMING YOGURT PROCESS (via web) <<<\n");
    }
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Clear recovery state
  server.on("/api/clearrecovery", HTTP_POST, [](AsyncWebServerRequest *request) {
    clearSavedState();
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Stop process
  server.on("/api/stop", HTTP_POST, [](AsyncWebServerRequest *request) {
    processRunning = false;
    heaterOn = false;
    digitalWrite(RELAY_PIN, LOW);
    clearSavedState();
    saveLogToFile();  // Save log when stopped
    Serial.println("\n>>> PROCESS STOPPED (via web) <<<\n");
    request->send(200, "application/json", "{\"ok\":true}");
  });

  // API: Skip stage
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

  // API: Download last saved log file
  server.on("/api/lastlog.csv", HTTP_GET, [](AsyncWebServerRequest *request) {
    if (LittleFS.exists("/last_log.csv")) {
      request->send(LittleFS, "/last_log.csv", "text/csv", true);
    } else {
      request->send(404, "text/plain", "No saved log found");
    }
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

  unsigned long elapsed = processRunning ?
    (millis() - stageStartTime + stageElapsedBeforeResume) : 0;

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
  json += "\"stageType\":\"" + stageType + "\",";
  json += "\"logCount\":" + String(logCount) + ",";
  json += "\"recoveryAvailable\":" + String(recoveryAvailable ? "true" : "false");
  json += "}";

  return json;
}

float readTemperature() {
  float tempC = sensors.getTempCByIndex(0);
  if (tempC == DEVICE_DISCONNECTED_C) {
    Serial.println("ERROR: Temperature sensor disconnected!");
    return -999.0;
  }
  return (tempC * 9.0 / 5.0) + 32.0;
}

void handleSerialCommands() {
  if (Serial.available()) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    cmd.toLowerCase();

    if (cmd == "start" && !processRunning) {
      startProcess(false);
      Serial.println("\n>>> STARTING YOGURT PROCESS <<<\n");
    }
    else if (cmd == "resume" && !processRunning && recoveryAvailable) {
      startProcess(true);
      Serial.println("\n>>> RESUMING YOGURT PROCESS <<<\n");
    }
    else if (cmd == "stop") {
      processRunning = false;
      heaterOn = false;
      digitalWrite(RELAY_PIN, LOW);
      clearSavedState();
      saveLogToFile();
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
    else if (cmd == "log") {
      Serial.printf("Log entries: %d / %d\n", logCount, psramAvailable ? MAX_LOG_SIZE : 2000);
      Serial.printf("PSRAM: %s\n", psramAvailable ? "Yes" : "No");
      if (logCount > 0) {
        unsigned long duration = dataLog[logCount-1].timestamp - dataLog[0].timestamp;
        Serial.printf("Log duration: %.1f minutes\n", duration / 60000.0);
      }
    }
    else if (cmd == "clear") {
      clearSavedState();
      clearLog();
    }
    else if (cmd == "save") {
      saveLogToFile();
    }
    else if (cmd == "help") {
      Serial.println("\nCommands:");
      Serial.println("  start   - Begin fresh yogurt process");
      Serial.println("  resume  - Resume from power failure");
      Serial.println("  stop    - Stop process and save log");
      Serial.println("  skip    - Skip to next stage");
      Serial.println("  prev    - Go to previous stage");
      Serial.println("  status  - Show current status");
      Serial.println("  temp    - Show current temperature");
      Serial.println("  ip      - Show IP address");
      Serial.println("  log     - Show log info");
      Serial.println("  clear   - Clear saved state and log");
      Serial.println("  save    - Save log to file\n");
    }
  }
}

void runStage() {
  Stage* stage = &yogurtRecipe[currentStage];

  if (!stageInitialized) {
    stageStartTime = millis();
    stageInitialized = true;

    Serial.println("\n----------------------------------------");
    Serial.printf("STAGE %d/%d: %s\n", currentStage + 1, RECIPE_STAGES, stage->name);
    Serial.printf("Target: %.1f°F", stage->targetTemp);
    if (stage->duration > 0) {
      unsigned long remaining = stage->duration - stageElapsedBeforeResume;
      Serial.printf(" for %s", formatTime(remaining).c_str());
      if (stageElapsedBeforeResume > 0) {
        Serial.printf(" (resumed, %s elapsed)", formatTime(stageElapsedBeforeResume).c_str());
      }
    }
    Serial.println("\n----------------------------------------");

    if (stage->type == STAGE_COOL_TO) {
      Serial.println("\n*** COOLING - Heater is OFF ***");
      Serial.println("*** Remove lid to speed cooling ***\n");
    }
  }

  unsigned long elapsed = millis() - stageStartTime + stageElapsedBeforeResume;

  // Wait for stage start delay
  if ((millis() - stageStartTime) < STAGE_START_DELAY) {
    heaterOn = false;
    return;
  }

  switch (stage->type) {
    case STAGE_HEAT_TO:
      heaterOn = (currentTemp < stage->targetTemp);
      if (currentTemp >= stage->targetTemp) {
        Serial.println("\n>>> Target temperature reached! <<<");
        advanceStage();
      }
      break;

    case STAGE_COOL_TO:
      heaterOn = false;
      if (currentTemp <= stage->targetTemp) {
        Serial.println("\n>>> Cooled to target temperature! <<<");
        Serial.println("\n***********************************");
        Serial.println("*   ADD YOUR YOGURT CULTURE NOW   *");
        Serial.println("***********************************\n");
        advanceStage();
      }
      break;

    case STAGE_HOLD:
      // Smart thermal control with overshoot compensation
      // When heating (temp rising), turn off EARLY to let thermal mass coast to target
      // When cooling (temp falling), turn on at normal threshold
      {
        bool tempRising = (currentTemp > prevTemp + 0.1);  // Rising if gaining > 0.1°F
        float turnOffTemp = tempRising ?
          (stage->targetTemp - UNDERSHOOT_OFFSET) :  // Turn off early when heating
          (stage->targetTemp + stage->tolerance);     // Normal upper threshold otherwise

        if (currentTemp < (stage->targetTemp - stage->tolerance)) {
          heaterOn = true;
        } else if (currentTemp > turnOffTemp) {
          heaterOn = false;
        }
      }

      if (elapsed >= stage->duration) {
        Serial.println("\n>>> Hold duration complete! <<<");
        advanceStage();
      }
      break;

    case STAGE_WAIT:
      // Hold at target temperature while waiting for user action (e.g., adding culture)
      // Uses same smart thermal control as STAGE_HOLD
      {
        bool tempRising = (currentTemp > prevTemp + 0.1);
        float turnOffTemp = tempRising ?
          (stage->targetTemp - UNDERSHOOT_OFFSET) :
          (stage->targetTemp + stage->tolerance);

        if (currentTemp < (stage->targetTemp - stage->tolerance)) {
          heaterOn = true;
        } else if (currentTemp > turnOffTemp) {
          heaterOn = false;
        }
      }
      // No auto-advance - user must press Next when ready
      break;

    case STAGE_DONE:
      heaterOn = false;
      processRunning = false;
      clearSavedState();
      saveLogToFile();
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
    stageElapsedBeforeResume = 0;  // Reset for new stage
  }
}

void previousStage() {
  if (currentStage > 0) {
    currentStage--;
    stageInitialized = false;
    stageElapsedBeforeResume = 0;
  }
}

void handleButtons() {
  unsigned long currentMillis = millis();

  bool nextButtonState = digitalRead(BUTTON_NEXT_PIN);
  bool prevButtonState = digitalRead(BUTTON_PREV_PIN);

  if (nextButtonState == LOW && lastNextButtonState == HIGH) {
    if (currentMillis - lastNextButtonTime > DEBOUNCE_DELAY) {
      lastNextButtonTime = currentMillis;
      if (processRunning) {
        Serial.println(">>> NEXT STAGE (button) <<<");
        advanceStage();
      } else if (recoveryAvailable) {
        startProcess(true);
        Serial.println("\n>>> RESUMING YOGURT PROCESS (button) <<<\n");
      } else {
        startProcess(false);
        Serial.println("\n>>> STARTING YOGURT PROCESS (button) <<<\n");
      }
    }
  }
  lastNextButtonState = nextButtonState;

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
  Serial.printf("Log entries: %d\n", logCount);
  Serial.printf("PSRAM: %s (%d KB free)\n", psramAvailable ? "Yes" : "No",
                ESP.getFreePsram() / 1024);
  Serial.printf("Recovery available: %s\n", recoveryAvailable ? "Yes" : "No");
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
      unsigned long elapsed = millis() - stageStartTime + stageElapsedBeforeResume;
      unsigned long remaining = (stage->duration > elapsed) ? stage->duration - elapsed : 0;
      Serial.printf("Time remaining: %s\n", formatTime(remaining).c_str());
    }
  }
  Serial.println("----------------------\n");
}

void updateDisplay() {
  display.clearDisplay();

  display.setTextSize(2);
  display.setCursor(0, 0);
  if (currentTemp > -900) {
    display.printf("%.1fF", currentTemp);
  } else {
    display.print("ERROR");
  }

  display.setTextSize(1);
  display.setCursor(100, 4);
  display.print(heaterOn ? "[ON]" : "[--]");

  display.setTextSize(1);
  display.setCursor(0, 20);

  if (recoveryAvailable && !processRunning) {
    display.println("RECOVERY READY");
    display.println(recoveredStageName);
    display.println();
    display.println("Press NEXT to resume");
  } else if (!processRunning) {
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
    display.printf("Stage %d/%d\n", currentStage + 1, RECIPE_STAGES);
    display.println(stage->name);
    display.printf("Target: %.0fF\n", stage->targetTemp);

    if (stage->duration > 0) {
      unsigned long elapsed = millis() - stageStartTime + stageElapsedBeforeResume;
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
