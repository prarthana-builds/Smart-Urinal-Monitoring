#define BLYNK_TEMPLATE_ID "PASTE_REAL_TEMPLATE_ID"
#define BLYNK_TEMPLATE_NAME "Smart Urinal Monitoring"
#define BLYNK_AUTH_TOKEN "PASTE_DEVICE_AUTH_TOKEN"

#include <WiFi.h>
#include <BlynkSimpleEsp32.h>
#include <Preferences.h>
#include <time.h>

// Wi-Fi credentials
char ssid[] = "YOUR_WIFI_NAME";
char pass[] = "YOUR_WIFI_PASSWORD";

// ESP32 pins
#define TRIG_PIN 4
#define ECHO_PIN 2
#define GREEN_LED 18
#define YELLOW_LED 19
#define RED_LED 21

// Distance thresholds
const float PERSON_ENTER = 60.0;
const float PERSON_LEAVE = 70.0;

// Timing
const unsigned long LEAVE_CONFIRM = 2000;
const unsigned long FLUSH_DURATION = 5000;
const unsigned long BLINK_INTERVAL = 500;

// Cleaning every 5 uses
const unsigned int CLEANING_THRESHOLD = 5;

// System states
enum SystemState {
  AVAILABLE,
  OCCUPIED,
  FLUSHING
};

SystemState state = AVAILABLE;

unsigned long leaveTime = 0;
unsigned long flushStartTime = 0;
unsigned long lastBlinkTime = 0;

bool leaving = false;
bool blinkState = false;

// Persistent storage
Preferences preferences;

unsigned int usageCount = 0;
unsigned int cleaningCount = 0;
unsigned int dailyCleaningCount = 0;
unsigned int currentDayKey = 0;

// Get current Indian date
bool getTodayKey(unsigned int &dayKey) {
  struct tm timeInfo;

  if (!getLocalTime(&timeInfo, 100)) {
    return false;
  }

  dayKey =
    (timeInfo.tm_year + 1900) * 10000 +
    (timeInfo.tm_mon + 1) * 100 +
    timeInfo.tm_mday;

  return true;
}

// Turn all LEDs OFF
void allLEDsOff() {
  digitalWrite(GREEN_LED, LOW);
  digitalWrite(YELLOW_LED, LOW);
  digitalWrite(RED_LED, LOW);
}

// Send data to Blynk
void updateDashboard() {
  if (!Blynk.connected()) {
    return;
  }

  // V0: Lifetime usage
  Blynk.virtualWrite(V0, usageCount);

  // V1: Occupancy
  Blynk.virtualWrite(
    V1,
    state == OCCUPIED ? 1 : 0
  );

  // V2: Cleaning alert
  Blynk.virtualWrite(
    V2,
    cleaningCount >= CLEANING_THRESHOLD ? 1 : 0
  );

  // V4: Daily cleaning count
  Blynk.virtualWrite(V4, dailyCleaningCount);
}

// Reset daily count when a new Indian calendar day begins
void checkNewDay() {
  unsigned int today;

  if (!getTodayKey(today)) {
    return;
  }

  if (today != currentDayKey) {
    currentDayKey = today;
    dailyCleaningCount = 0;

    preferences.putUInt("dayKey", currentDayKey);
    preferences.putUInt("dailyClean", 0);

    Serial.println("NEW DAY STARTED");
    Serial.println("DAILY CLEANING COUNT RESET");

    updateDashboard();
  }
}

// Read ultrasonic sensor
float getDistance() {
  digitalWrite(TRIG_PIN, LOW);
  delayMicroseconds(2);

  digitalWrite(TRIG_PIN, HIGH);
  delayMicroseconds(10);

  digitalWrite(TRIG_PIN, LOW);

  unsigned long duration =
    pulseIn(ECHO_PIN, HIGH, 30000);

  if (duration == 0) {
    return -1;
  }

  return duration * 0.0343 / 2.0;
}

// V3: Cleaning Done button
BLYNK_WRITE(V3) {
  int buttonValue = param.asInt();

  if (buttonValue == 1) {

    // Check whether the date has changed
    checkNewDay();

    // Record cleaning
    cleaningCount = 0;
    dailyCleaningCount++;

    // Save cleaning records
    preferences.putUInt("sinceClean", cleaningCount);
    preferences.putUInt("dailyClean", dailyCleaningCount);

    Serial.println("------------------------");
    Serial.println("CLEANING COMPLETED");
    Serial.println("CLEANING ALERT CLEARED");

    Serial.print("DAILY CLEANING COUNT: ");
    Serial.println(dailyCleaningCount);

    Serial.print("TOTAL LIFETIME USAGE: ");
    Serial.println(usageCount);

    Serial.println("------------------------");

    updateDashboard();
  }
}

// Synchronise values after Blynk reconnects
BLYNK_CONNECTED() {
  updateDashboard();
}

void setup() {

  Serial.begin(115200);

  pinMode(TRIG_PIN, OUTPUT);
  pinMode(ECHO_PIN, INPUT);

  pinMode(GREEN_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(RED_LED, OUTPUT);

  allLEDsOff();
  digitalWrite(GREEN_LED, HIGH);

  // Open persistent memory
  preferences.begin("smarturinal", false);

  // Restore lifetime usage
  usageCount = preferences.getUInt("usage", 0);

  // Restore usage since last cleaning
  cleaningCount = preferences.getUInt(
    "sinceClean",
    usageCount % CLEANING_THRESHOLD
  );

  // Restore daily cleaning count
  dailyCleaningCount = preferences.getUInt(
    "dailyClean", 0
  );

  currentDayKey = preferences.getUInt("dayKey", 0);

  Serial.println("SMART HYGIENE SYSTEM STARTED");
  Serial.println("Connecting to Blynk...");

  // Connect to Blynk
  Blynk.begin(BLYNK_AUTH_TOKEN, ssid, pass);

  Serial.println("BLYNK CONNECTED");

  // Configure Indian Standard Time
  configTzTime(
    "IST-5:30",
    "pool.ntp.org",
    "time.nist.gov"
  );

  // Wait for time synchronisation
  struct tm timeInfo;

  if (getLocalTime(&timeInfo, 10000)) {

    unsigned int today;

    if (getTodayKey(today)) {
      currentDayKey = today;

      preferences.putUInt("dayKey", currentDayKey);

      Serial.println("INDIAN TIME SYNCHRONISED");

      checkNewDay();
    }

  } else {
    Serial.println("WARNING: TIME NOT SYNCHRONISED");
  }

  Serial.print("TOTAL LIFETIME USAGE: ");
  Serial.println(usageCount);

  Serial.print("USAGE SINCE LAST CLEANING: ");
  Serial.println(cleaningCount);

  Serial.print("DAILY CLEANING COUNT: ");
  Serial.println(dailyCleaningCount);

  updateDashboard();
}

void loop() {

  Blynk.run();

  // Check for midnight rollover
  checkNewDay();

  unsigned long now = millis();

  float distance = getDistance();

  // Ignore invalid sensor readings
  if (distance < 0) {
    delay(50);
    return;
  }

  // STEP 1: PERSON ENTERS
  if (state == AVAILABLE &&
      distance <= PERSON_ENTER) {

    state = OCCUPIED;
    leaving = false;

    allLEDsOff();
    digitalWrite(RED_LED, HIGH);

    Serial.println("PERSON DETECTED");
    Serial.println("WASHROOM OCCUPIED");

    updateDashboard();
  }

  // STEP 2: PERSON IS INSIDE
  if (state == OCCUPIED) {

    if (distance >= PERSON_LEAVE) {

      if (!leaving) {
        leaving = true;
        leaveTime = now;
      }

      // Confirm departure
      if (now - leaveTime >= LEAVE_CONFIRM) {

        state = FLUSHING;

        flushStartTime = now;
        lastBlinkTime = now;

        blinkState = false;
        leaving = false;

        allLEDsOff();

        Serial.println("PERSON LEFT");
        Serial.println("FLUSHING STARTED");

        updateDashboard();
      }

    } else {
      leaving = false;
    }
  }

  // STEP 3: YELLOW LED BLINKS DURING FLUSH
  if (state == FLUSHING) {

    if (now - lastBlinkTime >= BLINK_INTERVAL) {

      lastBlinkTime = now;
      blinkState = !blinkState;

      digitalWrite(YELLOW_LED, blinkState);
    }

    // Flush completed
    if (now - flushStartTime >= FLUSH_DURATION) {

      state = AVAILABLE;

      allLEDsOff();
      digitalWrite(GREEN_LED, HIGH);

      // Increment lifetime usage
      usageCount++;

      // Increment usage since cleaning
      cleaningCount++;

      // Save both counters
      preferences.putUInt("usage", usageCount);
      preferences.putUInt("sinceClean", cleaningCount);

      Serial.println("------------------------");
      Serial.println("FLUSH COMPLETE");
      Serial.println("WASHROOM AVAILABLE");

      Serial.print("TOTAL LIFETIME USAGE: ");
      Serial.println(usageCount);

      Serial.print("USAGE SINCE LAST CLEANING: ");
      Serial.println(cleaningCount);

      // Cleaning alert every 5 uses
      if (cleaningCount >= CLEANING_THRESHOLD) {
        Serial.println("CLEANING REQUIRED");
      }

      Serial.println("------------------------");

      updateDashboard();
    }
  }

  delay(50);
}