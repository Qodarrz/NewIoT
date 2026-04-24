#ifndef DRAWER_H
#define DRAWER_H

#include <Arduino.h>
#include "Config.h"
#include "CabinetTypes.h"
#include "BTS7960.h"
#include <functional>

class Drawer {
private:
  const char* _name;
  uint8_t _lpwm, _rpwm, _limO, _limC;

  BTS7960 *_motor = nullptr;

  // Debugging
  Print *_debugStream = nullptr;

  // Interrupt flags (optional, set by ISR)
  volatile bool* _limOFlag = nullptr;
  volatile bool* _limCFlag = nullptr;

  // State Variables
  int8_t _motorDir = 0;
  float _lastSignedCmd = 0.0f;

  // Telemetry / control state
  float _filteredWeight = 0.0f;
  uint32_t _travelStartMs = 0;
  uint32_t _estimatedTravelMs = 0;

  bool _softLandingActive = false;
  bool _preLimitActive = false;

  // NEW: State tracking
  enum class DrawerState : uint8_t {
    Unknown = 0,
    Closed,
    Opening,
    Open,
    Closing,
    Stopped,
    Error
  };
  
  DrawerState _currentState = DrawerState::Closed;
  DrawerState _previousState = DrawerState::Closed;
  bool _stateHasChanged = false;
  
  uint8_t _drawerIdx = 0;
  std::function<void(uint8_t, const char*)> _statusCallback = nullptr;

  // Logic Helpers
  void logf(const char* fmt, ...);
  float computeSpeed(float weight);
  void publishState(const char* state);
  void _checkAndPublishStateChange();
  const char* getStateStringFromEnum(DrawerState state);

public:
  Drawer(const char* name, uint8_t lpwm, uint8_t rpwm, uint8_t limO, uint8_t limC);

  void attachDebug(Print *p);
  void setLimitFlags(volatile bool* openFlag, volatile bool* closeFlag);
  void begin();
  
  // NEW: Setter methods
  void setIndex(uint8_t idx) { _drawerIdx = idx; }
  void setStatusCallback(std::function<void(uint8_t, const char*)> cb) { _statusCallback = cb; }
  DrawerState getState() const { return _currentState; }
  const char* getStateString() const;

  void execute(DrawerAction action, float weight);
  void stop();
  void update();
};

#endif