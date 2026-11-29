#pragma once
#include <stdint.h>

namespace Config {
constexpr char AP_SSID[] = "FLOWMETER-C3";
constexpr char AP_PASSWORD[] = "flowmeter32"; // Wi-Fi parolası, en az 8 karakter.
constexpr uint8_t AP_CHANNEL = 6;
constexpr int8_t AP_TX_POWER = 34; // Quarter-dBm: 8.5 dBm.
constexpr uint8_t PULSE_PIN = 1;
constexpr uint8_t BOOT_PIN = 9;
constexpr int8_t STATUS_LED_PIN = 8; // Super Mini blue LED, active low; -1 disables it.
static_assert(PULSE_PIN != BOOT_PIN, "Sensor and BOOT pins must be different");
constexpr double PULSES_PER_LITER = 361.0;
constexpr uint32_t LIVE_MS = 50;
constexpr uint32_t RECORD_MS = 100;
constexpr uint32_t MIN_PULSE_US = 100; // IRAM pulse capture; reject edges closer than 100 us.
constexpr size_t MAX_LOG_BYTES = 1800000;
constexpr char LOG_PATH[] = "/flowmeter.txt";
constexpr char LOG_DIR[] = "/logs";
}
