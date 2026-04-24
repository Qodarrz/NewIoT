#ifndef BUZZER_H
#define BUZZER_H

#include <Arduino.h>

class Buzzer {
public:
  void begin();

  // Update state berdasarkan koneksi
  void update(bool isWifiConnected, bool isMqttConnected);

  // Manual Test Mode
  void testWifi();
  void testMqtt();
  void stopTest();

private:
  uint8_t _pin;
  bool _state;
  uint8_t _testMode; // 0: None, 1: WiFi, 2: MQTT
  unsigned long _testStart;
};

#endif
