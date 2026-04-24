#include "Drawer.h"
#include <math.h>
#include <stdarg.h>

Drawer::Drawer(const char* name, uint8_t lpwm, uint8_t rpwm, uint8_t limO,
               uint8_t limC)
    : _name(name), _lpwm(lpwm), _rpwm(rpwm), _limO(limO), _limC(limC) {}

void Drawer::attachDebug(Print *p) { _debugStream = p; }

void Drawer::setLimitFlags(volatile bool *openFlag, volatile bool *closeFlag) {
  _limOFlag = openFlag;
  _limCFlag = closeFlag;
}

void Drawer::logf(const char *fmt, ...) {
  char buf[160];

  va_list args;
  va_start(args, fmt);
  vsnprintf(buf, sizeof(buf), fmt, args);
  va_end(args);

  Serial.print('[');
  Serial.print(_name);
  Serial.print("] ");
  Serial.println(buf);

  if (_debugStream) {
    _debugStream->print('[');
    _debugStream->print(_name);
    _debugStream->print("] ");
    _debugStream->println(buf);
  }
}

const char* Drawer::getStateString() const {
  switch(_currentState) {
    case DrawerState::Closed: return "closed";
    case DrawerState::Open: return "open";
    case DrawerState::Opening: return "opening";
    case DrawerState::Closing: return "closing";
    case DrawerState::Stopped: return "stopped";
    case DrawerState::Error: return "error";
    default: return "unknown";
  }
}

const char* Drawer::getStateStringFromEnum(DrawerState state) {
  switch(state) {
    case DrawerState::Closed: return "closed";
    case DrawerState::Open: return "open";
    case DrawerState::Opening: return "opening";
    case DrawerState::Closing: return "closing";
    case DrawerState::Stopped: return "stopped";
    case DrawerState::Error: return "error";
    default: return "unknown";
  }
}

void Drawer::publishState(const char* state) {
  logf("[MQTT PUBLISH] Sending state to backend: %s (Drawer %d)", 
       state, _drawerIdx + 3);
  
  if (_statusCallback) {
    _statusCallback(_drawerIdx, state);
  }
}

void Drawer::_checkAndPublishStateChange() {
  // Cek apakah state berubah
  if (_currentState != _previousState) {
    _stateHasChanged = true;
    logf("[STATE CHANGE] %s -> %s", 
         getStateStringFromEnum(_previousState),
         getStateString());
    
    _previousState = _currentState;
  }
  
  // Jika ada perubahan, publish ke MQTT
  if (_stateHasChanged) {
    publishState(getStateString());
    _stateHasChanged = false;
  }
}

void Drawer::begin() {
  pinMode(_limO, INPUT_PULLUP);
  pinMode(_limC, INPUT_PULLUP);

  // Pastikan pin PWM aman di startup
  pinMode(_lpwm, OUTPUT);
  pinMode(_rpwm, OUTPUT);
  digitalWrite(_lpwm, LOW);
  digitalWrite(_rpwm, LOW);

  _motor = new BTS7960(PIN_MASTER_ENABLE, PIN_MASTER_ENABLE, _lpwm, _rpwm);

  _motor->setMaxDuty(255);
  _motor->setMinStartDuty(60);
  _motor->setRampProfile(BTS7960::RAMP_SIGMOID);
  _motor->setSigmoidK(8.0f);
  _motor->setUpdateInterval(20);
  
  // Initial state (TIDAK publish ke MQTT saat startup)
  _currentState = DrawerState::Closed;
  _previousState = DrawerState::Closed;
}

float Drawer::computeSpeed(float weight) {
  float effective = weight - WEIGHT_OFFSET_G;
  if (effective < 0) effective = 0;

  float effBase = BASE_LOAD_G - WEIGHT_OFFSET_G;
  float effMax  = MAX_WEIGHT_G - WEIGHT_OFFSET_G;

  if (effective >= effMax) return MIN_SPEED_PCT;
  if (effective <= effBase) return MAX_SPEED_PCT;

  float t = (effective - effBase) / (effMax - effBase);
  return MAX_SPEED_PCT - t * (MAX_SPEED_PCT - MIN_SPEED_PCT);
}

void Drawer::execute(DrawerAction action, float weight) {
  if (!_motor) {
    logf("ERROR: Motor not initialized!");
    _currentState = DrawerState::Error;
    _checkAndPublishStateChange();
    return;
  }

  _filteredWeight = weight;

  if (action == DrawerAction::Stop) {
    stop();
    return;
  }

  if (!(action == DrawerAction::Open || action == DrawerAction::Close)) return;

  int8_t newDir = (action == DrawerAction::Open) ? 1 : -1;

  // Clear ISR flags at the start of travel
  if (_limOFlag) *_limOFlag = false;
  if (_limCFlag) *_limCFlag = false;

  // attach PWM hanya saat perlu gerak
  if (!_motor->attachPwm(20000, 8)) {
    logf("ERROR: PWM attach failed!");
    _currentState = DrawerState::Error;
    _checkAndPublishStateChange();
    return;
  }

  _motor->Enable();

  float speedPct = computeSpeed(weight);
  float targetSigned = speedPct * (float)newDir;

  if (fabs(targetSigned - _lastSignedCmd) < SPEED_DEADBAND_PCT && _motorDir == newDir) {
    logf("Deadband skip.");
    return;
  }

  _motor->rampToPercent((int8_t)targetSigned, RAMP_TIME_MS);

  _lastSignedCmd = targetSigned;
  _motorDir = newDir;
  _travelStartMs = millis();
  _softLandingActive = false;
  _preLimitActive = false;

  // UPDATE STATE DAN PUBLISH
  if (action == DrawerAction::Open) {
    _currentState = DrawerState::Opening;
  } else {
    _currentState = DrawerState::Closing;
  }
  
  // ✅ PUBLISH HANYA SAAT STATE BERUBAH
  _checkAndPublishStateChange();

  // Hitung estimasi waktu tempuh
  float effectiveG = weight - WEIGHT_OFFSET_G;
  if (effectiveG < 0) effectiveG = 0;
  
  float kg = effectiveG / 1000.0f;
  _estimatedTravelMs = (uint32_t)(TRAVEL_TIME_EMPTY_MS + (TRAVEL_TIME_SLOPE_MS_KG * kg));
  
  if (_estimatedTravelMs > TRAVEL_TIME_MAX_MS) {
    _estimatedTravelMs = TRAVEL_TIME_MAX_MS;
  }

  logf("%s W:%.0fg Spd:%.1f%% Est:%dms (%.1fs)",
       (action == DrawerAction::Open) ? "open" : "close",
       weight,
       speedPct,
       _estimatedTravelMs,
       (float)_estimatedTravelMs / 1000.0f);
}

void Drawer::stop() {
  if (!_motor) return;
  
  // Simpan arah terakhir untuk menentukan state
  int8_t lastDir = _motorDir;
  
  _motor->rampToPercent(0, RAMP_TIME_MS);
  _motorDir = 0;
  _lastSignedCmd = 0;
  
  // Determine final state based on last direction
  if (lastDir == 1) {
    _currentState = DrawerState::Open;
  } else if (lastDir == -1) {
    _currentState = DrawerState::Closed;
  } else {
    _currentState = DrawerState::Stopped;
  }
  
  // ✅ PUBLISH STATE CHANGE
  _checkAndPublishStateChange();
  
  logf("STOP -> State:%s", getStateString());
}

void Drawer::update() {
  if (!_motor) return;

  _motor->update();

  // Jika motor sudah stop & ramp selesai -> detach PWM
  if (_motorDir == 0 && !_motor->isRamping()) {
    _motor->detachPwm();
    digitalWrite(_lpwm, LOW);
    digitalWrite(_rpwm, LOW);
    return;
  }

  // ✅ LIMIT SWITCH DETECTION
  bool limitHit = false;
  DrawerState newState = _currentState;
  
  if (_motorDir == 1) { // Opening
    bool physicalLimit = digitalRead(_limO) == HIGH;
    bool isrFlag = (_limOFlag && *_limOFlag);
    
    if (physicalLimit || isrFlag) {
      limitHit = true;
      newState = DrawerState::Open;
      logf("✓ LIMIT OPEN HIT: physical=%d, isr=%d", physicalLimit, isrFlag);
    }
  } 
  else if (_motorDir == -1) { // Closing
    bool physicalLimit = digitalRead(_limC) == HIGH;
    bool isrFlag = (_limCFlag && *_limCFlag);
    
    if (physicalLimit || isrFlag) {
      limitHit = true;
      newState = DrawerState::Closed;
      logf("✓ LIMIT CLOSE HIT: physical=%d, isr=%d", physicalLimit, isrFlag);
    }
  }

  // Jika limit switch terdeteksi
  if (limitHit) {
    // STOP MOTOR
    _motor->rampToPercent(0, 0);
    digitalWrite(_lpwm, LOW);
    digitalWrite(_rpwm, LOW);
    _motor->detachPwm();
    
    // Reset state variables
    _motorDir = 0;
    _lastSignedCmd = 0;
    _softLandingActive = false;
    _preLimitActive = false;
    
    // Update state
    _currentState = newState;
    
    // Clear ISR flags
    if (_limOFlag) *_limOFlag = false;
    if (_limCFlag) *_limCFlag = false;
    
    // ✅ PUBLISH STATE KE MQTT
    _checkAndPublishStateChange();
    
    logf("✓ LIMIT STOP - Motor SAFE (PWM detached)");
    return;
  }

  uint32_t elapsed = millis() - _travelStartMs;

  // === PRE-LIMIT TRIGGER ===
  if (_estimatedTravelMs > PRE_LIMIT_MARGIN_MS) {
    uint32_t preLimitTriggerMs = _estimatedTravelMs - PRE_LIMIT_MARGIN_MS;
    if (!_preLimitActive && elapsed >= preLimitTriggerMs) {
      _preLimitActive = true;
      int8_t safetyTarget = (int8_t)(SAFETY_SPEED_PCT * _motorDir);
      _motor->rampToPercent(safetyTarget, PRE_LIMIT_RAMP_MS);
      logf("Pre-Limit Decel -> %.1f%% @%dms",
           (float)SAFETY_SPEED_PCT, elapsed);
    }
  }

  // === SOFT LANDING ===
  uint32_t softStart = (uint32_t)(_estimatedTravelMs * 0.70f);
  if (!_softLandingActive && elapsed >= softStart) {
    _softLandingActive = true;
    int8_t softTarget = (int8_t)(25.0f * _motorDir);
    _motor->rampToPercent(softTarget, 400);
    logf("Soft Landing -> 25%% @%dms", elapsed);
  }

  // === SAFETY TIMEOUT ===
  if (elapsed >= _estimatedTravelMs) {
    logf("⚠️ SAFETY TIMEOUT - Stopping motor after %d ms", elapsed);
    
    int8_t lastDir = _motorDir;
    
    // Stop motor
    _motor->rampToPercent(0, 0);
    _motorDir = 0;
    _lastSignedCmd = 0;
    
    // Detach PWM
    digitalWrite(_lpwm, LOW);
    digitalWrite(_rpwm, LOW);
    _motor->detachPwm();
    
    // Tentukan state berdasarkan arah terakhir
    if (lastDir == 1) {
      _currentState = DrawerState::Open;
    } else if (lastDir == -1) {
      _currentState = DrawerState::Closed;
    }
    
    // ✅ PUBLISH STATE KE MQTT
    _checkAndPublishStateChange();
    
    logf("⚠️ Timeout - assuming %s", getStateString());
    return;
  }
}