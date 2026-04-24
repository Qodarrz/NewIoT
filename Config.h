#pragma once
#include <Arduino.h>

// ESP32-S3-N16R8 IoT Cabinet System
// Configuration File
// Last Updated: 21 December 2026

// ==========================================
// IDENTITAS & JARINGAN
// ==========================================
#define CABINET_ID "002"
#define WIFI_SSID "routerTesting"
#define WIFI_PASS "Startcode2026"

#define TOPIC_ROOT "cabinet/"

// ========================
// MQTT Transport Selector
// ========================
// 1 = MQTT via WSS (bkad.kotabogor.go.id)
// 0 = MQTT via TCP lokal (192.168.x.x)
#define MQTT_USE_WSS 0

#if MQTT_USE_WSS
#define MQTT_WS_HOST "bkad.kotabogor.go.id"
#define MQTT_WS_PORT 443
#define MQTT_WS_PATH "/mqtt/"
#define MQTT_WS_USE_SSL 1

#define MQTT_USERNAME "sfs_mqtt"
#define MQTT_PASSWORD "s+TA+3J8mX&x81"
#else
#define MQTT_TCP_HOST "203.194.113.30"
#define MQTT_TCP_PORT 1884
#define MQTT_USERNAME "bkad-mqtt"
#define MQTT_PASSWORD "qQ2::=k8A1.f"

#endif

// ========================
// OTA Firmware Update
// ========================
// Upload firmware over WiFi (no USB cable needed after initial flash).
#define OTA_ENABLED 1
#define OTA_PORT 3232
#define OTA_HOSTNAME_PREFIX "cabinet"
// Leave empty to disable OTA password auth.
#define OTA_PASSWORD ""

// ==========================================
// PIN MAPPING (FINAL)
// ==========================================

// GLOBAL PINS
#define PIN_MASTER_ENABLE 46
#define PIN_BUZZER 21 // Relay/Buzzer for warning

// WS2812B Strips Configuration
#define LED_STRIP_COUNT 7
#define LED_COUNT 240 // 4 sekat × 60 LED per drawer
#define LED_HOMING_BRIGHTNESS 100
#define LED_HOMING_STEP_DELAY_MS 50

// Sertifikat LED (A1/A2)
// NOTE: GPIO19/20 are USB D-/D+ on ESP32-S3.
#define PIN_CERT_LED_A1 19
#define PIN_CERT_LED_A2 20
#define CERT_LED_PIXELS 44
#define CERT_LED_BRIGHTNESS 40

// PIN data WS2812B per drawer
#define PIN_LED_STRIP_D1 9
#define PIN_LED_STRIP_D2 10
#define PIN_LED_STRIP_D3 35
#define PIN_LED_STRIP_D4 36
#define PIN_LED_STRIP_D5 37
#define PIN_LED_STRIP_D6 38
#define PIN_LED_STRIP_D7 48

// SOLENOID LOCK (Certificate Door)
#define SOLENOID_CERT 47 // Relay control pin

// --- LACI 1 (Kiri Atas) ---
#define D1_LPWM 4
#define D1_RPWM 5
#define D1_LIM_O 1
#define D1_LIM_C 2

// --- LACI 2 (Kiri Tengah) ---
#define D2_LPWM 6
#define D2_RPWM 7
#define D2_LIM_O 42
#define D2_LIM_C 41

// --- LACI 3 (Kanan Atas) ---
#define D3_LPWM 15
#define D3_RPWM 16
#define D3_LIM_O 40
#define D3_LIM_C 39

// --- LACI 4 (Kanan Bawah) ---
#define D4_LPWM 17
#define D4_RPWM 18
#define D4_LIM_O 11
#define D4_LIM_C 12

// --- LACI 5 (Kiri Bawah) ---
#define D5_LPWM 8
#define D5_RPWM 3
#define D5_LIM_O 13
#define D5_LIM_C 14

// ==========================================
// MQTT STATUS PUBLISHING
// ==========================================
#define STATUS_PUBLISH_INTERVAL_MS 30000 // 30 detik periodic status
#define STATUS_PUBLISH_QOS 1
#define STATUS_PUBLISH_RETAIN false

// Drawer status constants
#define STATUS_OPEN "open"
#define STATUS_CLOSED "closed"
#define STATUS_OPENING "opening"
#define STATUS_CLOSING "closing"
#define STATUS_ERROR "error"

// ==========================================
// FISIKA & PERGERAKAN
// ==========================================
const float MAX_WEIGHT_G = 25000.0f;
const float WEIGHT_OFFSET_G = 2000.0f;
const float BASE_LOAD_G = 10000.0f;

const float MIN_SPEED_PCT = 70.0f;
const float MAX_SPEED_PCT = 100.0f;

const uint32_t RAMP_TIME_MS = 500;
const uint32_t TOTAL_TRAVEL_MS = 7000;
const uint32_t SOFT_LANDING_MS = 1200;
const float SPEED_DEADBAND_PCT = 5.0f;

#define TRAVEL_TIME_EMPTY_MS 8000 // Waktu travel untuk drawer kosong (0kg)
#define TRAVEL_TIME_MAX_MS 9500   // Waktu travel untuk drawer penuh (20kg)
#define TRAVEL_TIME_SLOPE_MS_KG 150

// ==========================================
// PRE-LIMIT TRIGGER CONFIGURATION
// Referensi: kosong=8s, 20kg=11s (data aktual)
// ==========================================
const float REFERENCE_SPEED_PCT = 55.0f;
const uint32_t BASE_TRAVEL_MS = 10000;
const float SAFETY_SPEED_PCT = 35.0f;
const uint32_t PRE_LIMIT_MARGIN_MS = 1500;
const uint32_t PRE_LIMIT_RAMP_MS = 200;
const uint32_t LIMIT_STOP_RAMP_MS = 300;
