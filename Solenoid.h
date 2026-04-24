#ifndef SOLENOID_H
#define SOLENOID_H

#include <Arduino.h>

// Inisialisasi solenoid lock
void Solenoid_begin();

// Lock/Unlock control
void Solenoid_lock();
void Solenoid_unlock();

// Status query
bool Solenoid_isLocked();

// MQTT payload handler
void Solenoid_handlePayload(const char *payload, unsigned int length);

#endif // SOLENOID_H
