#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <Adafruit_SSD1306.h>
#include <RTClib.h>

// --- HARDWARE & PIN DEFINITIONS ---

// OLED Setup
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 32
#define OLED_RESET -1
// You may need to change 0x3C to 0x3D depending on your OLED
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

// BME280 Setup
Adafruit_BME280 bme;
#define BME280_ADDRESS 0x76

// RTC Setup
RTC_DS3231 rtc;

// Buttons
#define BTN_NEXT 12      // Cycle modes/Increment value/Timer Stop
#define BTN_PREV 13      // Cycle modes/Decrement value/Timer Reset
#define BTN_SELECT 14    // Enter setting mode/Select field/Timer Start

// --- STATE & POLLING VARIABLES ---

unsigned long lastDebounce = 0;
const unsigned long debounceDelay = 200;

// --- TIMER SCREEN UPDATE RATE LIMITER ---
unsigned long lastTimerDraw = 0;
const unsigned long TIMER_DRAW_INTERVAL = 100; // Draw stopwatch max 10 times per second
// ------------------------------------------

// Modes (Main Menu)
#define TOTAL_MODES 9
#define MODE_TIME_DISPLAY 0
#define MODE_DATE_DISPLAY 1
#define MODE_TEMP 2
#define MODE_HUMIDITY 3
#define MODE_PRESSURE 4
#define MODE_ALTITUDE 5
#define MODE_HEAT_INDEX 6
#define MODE_TIMER 7
#define MODE_ALARM 8

// Start in the new Time display mode
int mode = MODE_TIME_DISPLAY;

// Time set variables (Used while editing RTC)
int setHour, setMinute, setDay, setMonth, setYear;
bool inSettingMode = false; // For RTC Time/Date setting
// 0: Hour, 1: Minute, 2: Day, 3: Month, 4: Year, 5: Exit/Apply
int settingField = 0;

// --- ALARM SETTING VARIABLES ---
bool inAlarmSettingMode = false; // Separate state for alarm setting
int alarmSettingField = 0;       // 0: Hour, 1: Minute, 2: Toggle ON/OFF, 3: Apply/Exit
int alarmHour = 7;
int alarmMinute = 0;
bool alarmSet = false;
bool alarmTriggered = false; // Flag to show alert
// Temp variables for editing
int tempAlarmHour;
int tempAlarmMinute;
bool tempAlarmSet;


// Constant for Altitude Calculation (Sea Level Pressure in hPa/millibar)
#define SEALEVELPRESSURE_HPA (1013.25)

// --- TIMER/STOPWATCH VARIABLES ---
enum TimerState { STOPPED, RUNNING, PAUSED };
TimerState timerState = STOPPED;
unsigned long startTime = 0;
unsigned long elapsedTime = 0;

// --- FORWARD DECLARATIONS ---

void print2Digits(Adafruit_SSD1306 &disp, int number);
float calculateHeatIndex(float T_c, float RH);
void handleNormalMode();
void handleTimerMode();
void drawTimerScreen();
void handleAlarmMode();
void drawSettingScreen();
void drawAlarmSettingScreen();
void applySettingsAndExit();
void applyAlarmSettingsAndExit();
void updateSetVariablesFromRTC();
void updateTempAlarmVariables();


// =========================================================================
//                       SETUP
// =========================================================================

void setup() {
  Serial.begin(115200);
  while (!Serial) {}

  // Initialize buttons with pull-ups
  pinMode(BTN_NEXT, INPUT_PULLUP);
  pinMode(BTN_PREV, INPUT_PULLUP);
  pinMode(BTN_SELECT, INPUT_PULLUP);

  // Initialize OLED display
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    while (1);
  }
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Initializing...");
  display.display();

  // Initialize BME280
  if (!bme.begin(BME280_ADDRESS)) {
    Serial.println("BME280 not found!");
  }

  // Initialize RTC
  if (!rtc.begin()) {
    Serial.println("Couldn't find RTC");
    while (1);
  }

  if (rtc.lostPower()) {
    Serial.println("RTC lost power, setting time to compile time");
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  updateSetVariablesFromRTC();

  delay(1000);
}

// =========================================================================
//                       MAIN LOOP
// =========================================================================

void loop() {
  bool buttonPressed = false;

  // --- BUTTON POLLING & DEBOUNCING ---
  if (millis() - lastDebounce > debounceDelay) {

    // --- Alarm SNOOZE/DISABLE Check (Highest Priority) ---
    if (alarmTriggered) {
        if (digitalRead(BTN_NEXT) == LOW || digitalRead(BTN_PREV) == LOW || digitalRead(BTN_SELECT) == LOW) {
            alarmTriggered = false; // Disable the visual alert on ANY button press
            buttonPressed = true;
        }
        // If alarm is triggered, skip all other button/mode logic and stay on the handleAlarmMode path below.
        if (buttonPressed) lastDebounce = millis();
        // Fall through to handleAlarmMode() to draw the normal mode screen after snooze.
    }

    // --- Alarm Setting Mode Handling ---
    else if (inAlarmSettingMode) {
        if (digitalRead(BTN_NEXT) == LOW) {
            if (alarmSettingField == 0) tempAlarmHour = (tempAlarmHour + 1) % 24;
            else if (alarmSettingField == 1) tempAlarmMinute = (tempAlarmMinute + 1) % 60;
            else if (alarmSettingField == 2) tempAlarmSet = !tempAlarmSet; // Toggle ON/OFF
            buttonPressed = true;
        } else if (digitalRead(BTN_PREV) == LOW) {
            if (alarmSettingField == 0) tempAlarmHour = (tempAlarmHour - 1 + 24) % 24;
            else if (alarmSettingField == 1) tempAlarmMinute = (tempAlarmMinute - 1 + 60) % 60;
            else if (alarmSettingField == 2) tempAlarmSet = !tempAlarmSet; // Toggle ON/OFF
            else if (alarmSettingField == 3) {
                inAlarmSettingMode = false; // Cancel setting
                mode = MODE_ALARM;
            }
            buttonPressed = true;
        } else if (digitalRead(BTN_SELECT) == LOW) {
            alarmSettingField++;
            if (alarmSettingField > 3) {
                applyAlarmSettingsAndExit();
            }
            buttonPressed = true;
        }
        if (buttonPressed) lastDebounce = millis();

        drawAlarmSettingScreen();
        return; // Skip normal flow and delay
    }

    // --- RTC Setting Mode Handling ---
    else if (inSettingMode) {
        // Determine button behavior limits based on mode
        int fieldEnd = 4; // Default to Year (4)
        if (mode == MODE_TIME_DISPLAY) fieldEnd = 1;   // Minute
        else if (mode == MODE_DATE_DISPLAY) fieldEnd = 4;   // Year

        if (digitalRead(BTN_NEXT) == LOW) {
            if (settingField == 0) setHour = (setHour + 1) % 24;
            else if (settingField == 1) setMinute = (setMinute + 1) % 60;
            else if (settingField == 2) setDay = constrain(setDay + 1, 1, 31);
            else if (settingField == 3) setMonth = constrain(setMonth + 1, 1, 12);
            else if (settingField == 4) setYear = constrain(setYear + 1, 2000, 2099);
            buttonPressed = true;
        } else if (digitalRead(BTN_PREV) == LOW) {
            if (settingField == 5) {
              inSettingMode = false;
              mode = MODE_TIME_DISPLAY;
            }
            else if (settingField == 0) setHour = (setHour - 1 + 24) % 24;
            else if (settingField == 1) setMinute = (setMinute - 1 + 60) % 60;
            else if (settingField == 2) setDay = constrain(setDay - 1, 1, 31);
            else if (settingField == 3) setMonth = constrain(setMonth - 1, 1, 12);
            else if (settingField == 4) setYear = constrain(setYear - 1, 2000, 2099);
            buttonPressed = true;
        } else if (digitalRead(BTN_SELECT) == LOW) {
            settingField++;
            if (settingField > fieldEnd && settingField <= 5) {
                settingField = 5; // Jump to Apply/Exit
            }
            if (settingField > 5) {
                applySettingsAndExit();
            }
            buttonPressed = true;
        }
        if (buttonPressed) lastDebounce = millis();

        drawSettingScreen();
        return; // Skip normal flow and delay
    }
    // --- END RTC Setting Mode Handling ---

    // --- Normal Mode Button Handling ---
    else {
        if (digitalRead(BTN_NEXT) == LOW) {
            mode = (mode + 1) % TOTAL_MODES;
            buttonPressed = true;
        }

        else if (digitalRead(BTN_PREV) == LOW) {
            // PREV button switches mode for all modes *except* the Timer mode (where it Resets)
            if (mode != MODE_TIMER) {
                mode = (mode - 1 + TOTAL_MODES) % TOTAL_MODES;
            } else {
                // Timer Reset logic
                timerState = STOPPED;
                startTime = 0;
                elapsedTime = 0;
            }
            buttonPressed = true;
        }

        else if (digitalRead(BTN_SELECT) == LOW) {
            if (mode == MODE_TIME_DISPLAY || mode == MODE_DATE_DISPLAY) {
                updateSetVariablesFromRTC();
                inSettingMode = true;
                settingField = (mode == MODE_TIME_DISPLAY) ? 0 : 2;
            } else if (mode == MODE_ALARM) {
                // Enter Alarm setting mode
                updateTempAlarmVariables();
                inAlarmSettingMode = true;
                alarmSettingField = 0;
            } else if (mode == MODE_TIMER) {
                // Timer Start/Pause logic
                if (timerState == RUNNING) timerState = PAUSED;
                else if (timerState == STOPPED || timerState == PAUSED) {
                    if (timerState == STOPPED) startTime = millis();
                    timerState = RUNNING;
                }
            }
            buttonPressed = true;
        }
    }

    // If any button was pressed, reset the debounce timer.
    if (buttonPressed) {
      lastDebounce = millis();
    }
  }

  // --- Mode Handling ---
  if (mode == MODE_TIMER) {
    handleTimerMode();
  } else {
    handleNormalMode();
    handleAlarmMode();
  }

  delay(50);
}

// =========================================================================
//                        WEATHER CALCULATIONS
// =========================================================================

float calculateHeatIndex(float T_c, float RH) {
  float T_f = T_c * 9.0/5.0 + 32.0;
  if (T_f < 80.0) {
    return T_c;
  }
  float HI = -42.379 + 2.04901523 * T_f + 10.14333127 * RH - 0.22475541 * T_f * RH - 0.00683783 * T_f * T_f - 0.05481717 * RH * RH + 0.00122874 * T_f * T_f * RH + 0.00085282 * T_f * RH * RH - 0.00000199 * T_f * T_f * RH * RH;
  return (HI - 32.0) * 5.0/9.0;
}


// =========================================================================
//                        MODE HANDLERS (DISPLAY LOGIC)
// =========================================================================

void handleNormalMode() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);

  // Read BME280 only when needed (improves stability)
  float temp = bme.readTemperature();
  float humidity = bme.readHumidity();
  float pressure_pa = bme.readPressure();
  float pressure_hpa = pressure_pa / 100.0F;
  float altitude = bme.readAltitude(SEALEVELPRESSURE_HPA);
  float heatIndex = calculateHeatIndex(temp, humidity);

  DateTime now = rtc.now();

  switch (mode) {

    case MODE_TIME_DISPLAY:
      display.print("Current Time:");
      display.setTextSize(2);
      display.setCursor(0, 16);
      print2Digits(display, now.hour());
      display.print(':');
      print2Digits(display, now.minute());
      display.print(':');
      print2Digits(display, now.second());
      break;

    case MODE_DATE_DISPLAY:
      display.print("Current Date:");
      display.setTextSize(2);
      display.setCursor(0, 16);
      print2Digits(display, now.day());
      display.print('/');
      print2Digits(display, now.month());
      display.print('/');
      display.print(now.year());
      break;

    case MODE_TEMP:
      display.print("Temperature:");
      display.setTextSize(2);
      display.setCursor(0, 16);
      display.print(temp, 1);
      display.print(" C");
      break;

    case MODE_HUMIDITY:
      display.print("Humidity:");
      display.setTextSize(2);
      display.setCursor(0, 16);
      display.print(humidity, 0);
      display.print(" %");
      break;

    case MODE_PRESSURE:
      display.print("Pressure:");
      display.setTextSize(2);
      display.setCursor(0, 16);
      display.print(pressure_hpa, 1);
      display.print(" hPa");
      break;

    case MODE_ALTITUDE:
      display.print("Altitude (m):");
      display.setTextSize(2);
      display.setCursor(0, 16);
      display.print(altitude, 0);
      display.print(" m");
      break;

    case MODE_HEAT_INDEX:
      display.print("Feels Like:");
      display.setTextSize(2);
      display.setCursor(0, 16);
      display.print(heatIndex, 1);
      display.print(" C");
      break;

    case MODE_TIMER:
      break;

    case MODE_ALARM:
      display.setTextSize(1);
      display.setCursor(0, 0);
      display.print("Alarm: ");
      if (alarmSet) {
        display.print("ON");
      } else {
        display.print("OFF");
      }

      display.setTextSize(2);
      display.setCursor(0, 16);

      // Display the configured alarm time
      display.print("Set: ");
      print2Digits(display, alarmHour);
      display.print(':');
      print2Digits(display, alarmMinute);

      break;
  }

  display.display();
}

void handleTimerMode() {
  if (timerState == RUNNING) {
    // Continuous, non-blocking time tracking
    elapsedTime = millis() - startTime;
  }

  // Rate limit the display update to prevent freezing/slowness
  if (millis() - lastTimerDraw >= TIMER_DRAW_INTERVAL) {
    drawTimerScreen();
    lastTimerDraw = millis();
  }
}

void drawTimerScreen() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);

  // Controls/State
  display.print("Stopwatch: ");
  if (timerState == RUNNING) display.print("[RUN]");
  else if (timerState == PAUSED) display.print("[PAUSE]");
  else display.print("[STOP]");

  // --- Display Timer Value ---
  display.setTextSize(2);
  display.setCursor(0, 15);

  unsigned long totalSeconds = elapsedTime / 1000;
  unsigned int minutes = totalSeconds / 60;
  unsigned int seconds = totalSeconds % 60;
  // Calculate hundredths of a second
  unsigned int milliseconds = (elapsedTime % 1000) / 10;

  // Display Time (M:SS)
  print2Digits(display, minutes);
  display.print(':');
  print2Digits(display, seconds);

  // Display milliseconds (smaller text)
  display.setTextSize(1);
  display.print('.');
  print2Digits(display, milliseconds);

  display.display();
}

void handleAlarmMode() {
  // Only handle flashing if triggered and not currently in a setting mode
  if (!alarmSet || inSettingMode || inAlarmSettingMode) return;

  DateTime now = rtc.now();

  // Trigger alarm if the current time matches the alarm time (ignoring date)
  if (now.hour() == alarmHour && now.minute() == alarmMinute && now.second() == 0) {
    alarmTriggered = true;
  }

  if (alarmTriggered) {
    // Flash alert
    if (millis() % 500 < 250) {
      display.clearDisplay();
      display.setTextSize(1);
      display.setTextColor(WHITE);
      display.setCursor(0, 8);
      display.print("ALARM: WAKE UP!");
      display.display();
    }
  }
}

// =========================================================================
//                        SETTING MODE UTILITIES
// =========================================================================

void updateSetVariablesFromRTC() {
    DateTime now = rtc.now();
    setHour = now.hour();
    setMinute = now.minute();
    setDay = now.day();
    setMonth = now.month();
    setYear = now.year();
    settingField = 0;
}

void updateTempAlarmVariables() {
    tempAlarmHour = alarmHour;
    tempAlarmMinute = alarmMinute;
    tempAlarmSet = alarmSet;
    alarmSettingField = 0;
    alarmTriggered = false; // Dismiss any active alert when editing starts
}

void applySettingsAndExit() {
  rtc.adjust(DateTime(setYear, setMonth, setDay, setHour, setMinute, 0));

  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor(0, 8);
  display.println("Time Updated!");
  display.display();
  delay(1000);

  inSettingMode = false;
  settingField = 0;
}

void applyAlarmSettingsAndExit() {
  alarmHour = tempAlarmHour;
  alarmMinute = tempAlarmMinute;
  alarmSet = tempAlarmSet;

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 8);
  display.println("Alarm Updated!");
  display.display();
  delay(1000);

  inAlarmSettingMode = false;
  alarmSettingField = 0;
  mode = MODE_ALARM;
}

void drawSettingScreen() {
  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);

  bool editingTimeOnly = (mode == MODE_TIME_DISPLAY);
  bool editingDateOnly = (mode == MODE_DATE_DISPLAY);

  if (settingField <= 4) {
    display.println("NEXT/PREV to adjust.");
    display.println("SEL to move field.");
  }

  // --- Display Time/Date values ---
  display.setTextSize(2);
  display.setCursor(0, 16);

  // --- TIME DISPLAY (Hour:Minute) ---
  if (editingTimeOnly) {
      // Hour
      if (settingField == 0) display.setTextColor(BLACK, WHITE);
      print2Digits(display, setHour);
      display.setTextColor(WHITE);
      display.print(':');

      // Minute
      if (settingField == 1) display.setTextColor(BLACK, WHITE);
      print2Digits(display, setMinute);
      display.setTextColor(WHITE);
  }

  // --- DATE DISPLAY (Day/Month/Year) ---
  if (editingDateOnly) {
      display.setCursor(0, 16);

      // Day
      if (settingField == 2) display.setTextColor(BLACK, WHITE);
      print2Digits(display, setDay);
      display.setTextColor(WHITE);
      display.print('/');

      // Month
      if (settingField == 3) display.setTextColor(BLACK, WHITE);
      print2Digits(display, setMonth);
      display.setTextColor(WHITE);
      display.print('/');

      // Year
      if (settingField == 4) display.setTextColor(BLACK, WHITE);
      display.print(setYear);
      display.setTextColor(WHITE);
  }


  // --- Exit/Apply screen ---
  if (settingField == 5) {
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);
    display.println("APPLY changes?");
    display.setCursor(0, 16);
    display.println("SEL=APPLY, PREV=Cancel");
  }

  display.display();
}

// Draw the Alarm Setting Screen
void drawAlarmSettingScreen() {
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);

    display.println("Set Alarm Time:");

    // Display Alarm Time
    display.setTextSize(2);
    display.setCursor(0, 16);

    // Hour
    if (alarmSettingField == 0) display.setTextColor(BLACK, WHITE);
    print2Digits(display, tempAlarmHour);
    display.setTextColor(WHITE);
    display.print(':');

    // Minute
    if (alarmSettingField == 1) display.setTextColor(BLACK, WHITE);
    print2Digits(display, tempAlarmMinute);
    display.setTextColor(WHITE);
    display.print(' ');

    // State (ON/OFF)
    display.setTextSize(1);
    display.setCursor(65, 20); // Position smaller text to the side
    if (alarmSettingField == 2) display.setTextColor(BLACK, WHITE);

    display.print("[");
    if (tempAlarmSet) {
        display.print("ON");
    } else {
        display.print("OFF");
    }
    display.print("]");
    display.setTextColor(WHITE);

    // Apply/Exit Screen
    if (alarmSettingField == 3) {
        display.clearDisplay();
        display.setTextSize(1);
        display.setCursor(0, 0);
        display.println("APPLY alarm changes?");
        display.setCursor(0, 16);
        display.println("SEL=APPLY\nPREV=Cancel");
    }

    display.display();
}

void print2Digits(Adafruit_SSD1306 &disp, int number) {
  if (number < 10) disp.print('0');
  disp.print(number);
}