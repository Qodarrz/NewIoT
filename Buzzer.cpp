#include "Buzzer.h"
#include "Config.h"

// ============================================================
// Buzzer / Warning System Implementation
// ============================================================

void Buzzer::begin() {
  _pin = PIN_BUZZER;
  pinMode(_pin, OUTPUT);

  // Kurangi timeout serial supaya readStringUntil tidak blocking terlalu lama
  Serial.setTimeout(50);

  // Default OFF (Asumsi Relay Active LOW, maka HIGH = OFF)
  digitalWrite(_pin, HIGH);
  _state = false;
  _testMode = 0;
  _testStart = 0;
}

void Buzzer::testWifi() {
  _testMode = 1;
  _testStart = millis();
  Serial.println("[BUZZER] Testing WiFi Pattern (Relaxed)");
}

void Buzzer::testMqtt() {
  _testMode = 2;
  _testStart = millis();
  Serial.println("[BUZZER] Testing MQTT Pattern (Panicky)");
}

void Buzzer::stopTest() {
  _testMode = 0;
  Serial.println("[BUZZER] Test Stopped");
}

void Buzzer::update(bool isWifiConnected, bool isMqttConnected) {
  unsigned long now = millis();
  bool shouldBeOn = false;

  // Cek jika sedang dalam Mode Test (berlangsung selama 10 detik atau manual
  // stop)
  bool wifiError = !isWifiConnected;
  bool mqttError = !isMqttConnected;

  if (_testMode != 0) {
    if (now - _testStart > 10000) { // Auto stop test setelah 10 detik
      _testMode = 0;
      Serial.println("[BUZZER] Test Timeout");
    } else {
      // Priority: Test mode overrides real state
      if (_testMode == 1) {
        wifiError = true;
        mqttError = false;
      } else if (_testMode == 2) {
        wifiError = false;
        mqttError = true;
      }
    }
  }

  // 1. Cek Koneksi WiFi (Peringatan Santai)
  // Pola: Beep.......Beep....... (Cycle 2 detik)
  if (wifiError) {
    if ((now % 2000) < 200) {
      shouldBeOn = true;
    }
  }
  // 2. Cek Koneksi MQTT (Agak Panik)
  // Pola: Beep..Beep..Beep.. (Cycle 400ms)
  else if (mqttError) {
    if ((now % 400) < 200) {
      shouldBeOn = true;
    }
  }

  // Update Pin State
  if (shouldBeOn != _state) {
    _state = shouldBeOn;
    // Relay Active LOW: Enable = LOW (Bunyi)
    digitalWrite(_pin, _state ? LOW : HIGH);
  }
}
