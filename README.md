# IoT Mini Weather Station 🌦️
A project developed for the FabLab elective at Rotterdam UAS. This compact weather station focuses on embedded system architecture, I2C protocol integration, and real-time data visualization.

## 🛠️ Technical Stack
- **Language:** C++ (Arduino/Embedded)
- **Hardware:** BME280 (Temp/Humidity/Pressure), DS3231 RTC (Real-time Clock), SSD1306 OLED Display.
- **Protocols:** I2C communication for multi-device sensor bus integration.

## 🧠 Key Engineering Features
- **Finite State Machine (FSM):** Efficiently manages navigation between 9 distinct modes (Time, Date, Environment, Stopwatch, Alarm).
- **Non-blocking Logic:** Utilizes `millis()` timing instead of `delay()` to ensure high UI responsiveness and millisecond precision for the stopwatch.
- **Heat Index Algorithm:** Custom implementation to calculate perceived temperature based on ambient humidity and heat.
- **Manual Calibration:** Full UI support for manual RTC adjustment and persistent alarm settings via a 3-button debounced interface.

## 🔌 Pin Mapping
| Component | Protocol | Pins |
| :--- | :--- | :--- |
| OLED / BME280 / RTC | I2C | SDA / SCL |
| User Buttons | Digital In | 12, 13, 14 (Internal Pull-up) |

## 🚀 Setup
1. Clone the repository.
2. Install `Adafruit_BME280` and `Adafruit_SSD1306` libraries.
3. Upload to your microcontroller via the Arduino IDE.
