#include "Solenoid.h"
#include "Config.h"

static bool _isLocked = false;

// Relay active-low: LOW = ON, HIGH = OFF
static inline void relayOn()  { digitalWrite(SOLENOID_CERT, LOW);  }
static inline void relayOff() { digitalWrite(SOLENOID_CERT, HIGH); }

void Solenoid_begin() {
  pinMode(SOLENOID_CERT, OUTPUT);
  relayOff(); // Start locked (relay OFF)
  _isLocked = true;
  Serial.println("[SOLENOID] Initialized - UNLOCKED");
}

void Solenoid_lock() {
  relayOn(); // Relay ON = Solenoid energized
  _isLocked = false;
  Serial.println("[SOLENOID] LOCKED");
}

void Solenoid_unlock() {
  relayOff(); // Relay OFF = Solenoid de-energized
  _isLocked = true;
  Serial.println("[SOLENOID] UNLOCKED");
}

bool Solenoid_isLocked() { return _isLocked; }

void Solenoid_handlePayload(const char *payload, unsigned int length) {
  if (!payload || length == 0) return;

  String msg;
  msg.reserve(length + 1);
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }

  msg.toLowerCase();
  msg.trim();

  msg.replace("{", "");
  msg.replace("}", "");
  msg.replace("\"", "");
  msg.replace(" ", "");

  if (msg.indexOf("action:unlock") >= 0 || msg == "unlock") {
    Solenoid_unlock();
    return;
  }

  if (msg.indexOf("action:lock") >= 0 || msg == "lock") {
    Solenoid_lock();
    return;
  }

  if (msg.indexOf("lock") >= 0) {
    Solenoid_lock();
    return;
  }
  if (msg.indexOf("unlock") >= 0) {
    Solenoid_unlock();
    return;
  }

  Serial.println("[SOLENOID] Unknown Payload: " + msg);
}
