#pragma once
#include <stdint.h>

namespace Config {
constexpr char AP_SSID[] = "FLOWMETER-C3";
constexpr char AP_PASSWORD[] = "flowmeter32"; // Wi-Fi parolası, en az 8 karakter.
constexpr uint8_t AP_CHANNEL = 6;
constexpr int8_t AP_TX_POWER = 34; // Quarter-dBm: 8.5 dBm.
constexpr uint8_t PULSE_PIN = 4;
constexpr double PULSES_PER_LITER = 361.0;
constexpr uint32_t SAMPLE_MS = 1000;
constexpr uint32_t MIN_PULSE_US = 100; // 5000 L/h'de yaklaşık 2 ms periyot; kontak debounce'u değildir.
constexpr size_t MAX_LOG_BYTES = 1800000;
constexpr char LOG_PATH[] = "/flowmeter.txt";
constexpr char TEMP_PATH[] = "/new-record.tmp";
}
