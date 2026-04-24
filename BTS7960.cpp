#include "BTS7960.h"
#include <math.h>

#ifdef BTS7960_USE_LEDC
  #include "esp32-hal-ledc.h"
  #include "esp_arduino_version.h"
#endif

#ifdef BTS7960_USE_LEDC
  #if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
    #define LEDC_NEW_API 1
  #else
    #define LEDC_NEW_API 0
  #endif

  #if !LEDC_NEW_API
    static bool s_ledcUsed[16] = {false};

    static int8_t allocCh() {
      for (int i = 0; i < 16; i++) {
        if (!s_ledcUsed[i]) { s_ledcUsed[i] = true; return (int8_t)i; }
      }
      return -1;
    }
    static void freeCh(int8_t ch) {
      if (ch >= 0 && ch < 16) s_ledcUsed[(int)ch] = false;
    }
  #endif
#endif

BTS7960::BTS7960(uint8_t L_EN, uint8_t R_EN, uint8_t L_PWM, uint8_t R_PWM)
: _L_EN(L_EN), _R_EN(R_EN), _L_PWM(L_PWM), _R_PWM(R_PWM) {
  // Ensure sigmoid constants are valid even if user never calls setSigmoidK().
  setSigmoidK(_sigmoidK);
}

void BTS7960::Enable() {
  pinMode(_L_EN, OUTPUT);
  pinMode(_R_EN, OUTPUT);
  digitalWrite(_L_EN, HIGH);
  digitalWrite(_R_EN, HIGH);
}


void BTS7960::Disable() {
  pinMode(_L_EN, OUTPUT);
  pinMode(_R_EN, OUTPUT);
  digitalWrite(_L_EN, LOW);
  digitalWrite(_R_EN, LOW);
}




#ifdef BTS7960_USE_LEDC
bool BTS7960::attachPwm(uint32_t freqHz, uint8_t resolutionBits) {
  _freqHz = freqHz;
  _resBits = resolutionBits;
  _maxDuty = (uint16_t)((1u << _resBits) - 1u);

  if (_pwmAttached) return true;

#if LEDC_NEW_API
  bool okL = ledcAttach(_L_PWM, _freqHz, _resBits);
  bool okR = ledcAttach(_R_PWM, _freqHz, _resBits);
  _pwmAttached = okL && okR;
  if (!_pwmAttached) {
    if (okL) ledcDetach(_L_PWM);
    if (okR) ledcDetach(_R_PWM);
  }
#else
  _chL = allocCh();
  _chR = allocCh();
  if (_chL < 0 || _chR < 0) {
    if (_chL >= 0) freeCh(_chL);
    if (_chR >= 0) freeCh(_chR);
    _chL = _chR = -1;
    _pwmAttached = false;
    return false;
  }

  ledcSetup((uint8_t)_chL, _freqHz, _resBits);
  ledcSetup((uint8_t)_chR, _freqHz, _resBits);
  ledcAttachPin(_L_PWM, (uint8_t)_chL);
  ledcAttachPin(_R_PWM, (uint8_t)_chR);

  ledcWrite((uint8_t)_chL, 0);
  ledcWrite((uint8_t)_chR, 0);

  _pwmAttached = true;
#endif

  return _pwmAttached;
}

void BTS7960::detachPwm() {
  if (!_pwmAttached) return;

#if LEDC_NEW_API
  ledcDetach(_L_PWM);
  ledcDetach(_R_PWM);
#else
  ledcDetachPin(_L_PWM);
  ledcDetachPin(_R_PWM);
  freeCh(_chL);
  freeCh(_chR);
  _chL = _chR = -1;
#endif

  _pwmAttached = false;

  pinMode(_L_PWM, OUTPUT);
  pinMode(_R_PWM, OUTPUT);
  digitalWrite(_L_PWM, LOW);
  digitalWrite(_R_PWM, LOW);
}
#endif

void BTS7960::Stop() {
#ifdef BTS7960_USE_LEDC
  if (_pwmAttached) {
  #if LEDC_NEW_API
    ledcWrite(_L_PWM, 0);
    ledcWrite(_R_PWM, 0);
  #else
    ledcWrite((uint8_t)_chL, 0);
    ledcWrite((uint8_t)_chR, 0);
  #endif
  } else {
    digitalWrite(_L_PWM, LOW);
    digitalWrite(_R_PWM, LOW);
  }
#else
  analogWrite(_L_PWM, 0);
  analogWrite(_R_PWM, 0);
#endif

  _currentPercent = 0;
  _lastMagDuty = 0;
}

void BTS7960::setDir(Dir d) {
  if (_rampActive) return;

  if (d == Dir_Forward) setPercent(0);
  else if (d == Dir_Backward) setPercent(0);
  else Stop();
}

void BTS7960::TurnLeft(uint16_t duty) { _writeSignedDuty(-(int32_t)duty); }
void BTS7960::TurnRight(uint16_t duty) { _writeSignedDuty((int32_t)duty); }

void BTS7960::setMaxDuty(uint16_t maxDuty) {
  if (maxDuty == 0) maxDuty = 1;
  _maxDuty = maxDuty;
}

void BTS7960::setMinStartDuty(uint16_t d) { _minStartDuty = d; }
void BTS7960::setGamma(float gamma) { _gamma = (gamma < 1.0f) ? 1.0f : gamma; }
void BTS7960::setUpdateInterval(uint16_t stepMs) { _updateIntervalMs = (stepMs == 0) ? 1 : stepMs; }
void BTS7960::setRampProfile(RampProfile p) { _rampProfile = p; }
void BTS7960::setSigmoidK(float k) {
  _sigmoidK = (k < 0.1f) ? 0.1f : k;

  // Precompute a & span once. Then _easeSigmoid only needs 1 expf() per call.
  const float kk = _sigmoidK;
  const float a = 1.0f / (1.0f + expf(kk * 0.5f));
  const float b = 1.0f / (1.0f + expf(-kk * 0.5f));

  _sigmoidA = a;
  const float span = b - a;
  _sigmoidInvSpan = (fabsf(span) < 1e-6f) ? 1.0f : (1.0f / span);
}

void BTS7960::setPercent(int8_t percent) {
  if (percent > 100) percent = 100;
  if (percent < -100) percent = -100;
  _currentPercent = percent;

#ifdef BTS7960_USE_LEDC
  if (!_pwmAttached) {
    if (!attachPwm(_freqHz, _resBits)) {
      Stop();
      return;
    }
  }
#endif

  int32_t signedDuty = ((int32_t)percent * (int32_t)_maxDuty) / 100;
  int32_t mag = abs(signedDuty);

  if (_gamma > 1.01f) {
    float x = (float)mag / (float)_maxDuty;
    float y = powf(x, _gamma);
    mag = (int32_t)(y * (float)_maxDuty + 0.5f);
    if (mag > _maxDuty) mag = _maxDuty;
  }

  signedDuty = (percent >= 0) ? mag : -mag;
  _writeSignedDuty(signedDuty);
}

void BTS7960::rampToPercent(int8_t targetPercent, uint32_t durationMs) {
  if (targetPercent > 100) targetPercent = 100;
  if (targetPercent < -100) targetPercent = -100;

  _rampStartPct = _currentPercent;
  _rampTargetPct = targetPercent;
  _rampStartMs = millis();
  _rampDurationMs = durationMs;
  _rampActive = true;
  _lastUpdateMs = 0;
}

void BTS7960::rampToPercentBlocking(int8_t targetPercent, uint32_t durationMs) {
  rampToPercent(targetPercent, durationMs);
  while (_rampActive) {
    update();
    delay(_updateIntervalMs);
  }
}

float BTS7960::rampProgress() const {
  if (!_rampActive) return 1.0f;
  if (_rampDurationMs == 0) return 1.0f;
  uint32_t elapsed = millis() - _rampStartMs;
  float p = (float)elapsed / (float)_rampDurationMs;
  return (p > 1.0f) ? 1.0f : p;
}

void BTS7960::update() {
  uint32_t now = millis();
  if (_lastUpdateMs != 0 && (now - _lastUpdateMs) < _updateIntervalMs) return;
  _lastUpdateMs = now;

  if (!_rampActive) return;

  if (_rampDurationMs == 0) {
    setPercent(_rampTargetPct);
    _rampActive = false;
    return;
  }

  uint32_t elapsed = now - _rampStartMs;
  if (elapsed >= _rampDurationMs) {
    setPercent(_rampTargetPct);
    _rampActive = false;
    return;
  }

  float t = (float)elapsed / (float)_rampDurationMs;
  float e = (_rampProfile == RAMP_SIGMOID) ? _easeSigmoid(t) : t;

  int16_t start = _rampStartPct;
  int16_t target = _rampTargetPct;
  int8_t interp = (int8_t)roundf(start + (target - start) * e);

  setPercent(interp);
}

void BTS7960::_writeSignedDuty(int32_t signedDuty) {
  if (signedDuty == 0) {
    Stop();
    return;
  }

  uint16_t mag = (uint16_t)abs(signedDuty);
  bool startingFromStop = (_lastMagDuty == 0 && mag > 0);

  if (startingFromStop && mag < _minStartDuty) mag = _minStartDuty;
  if (mag > _maxDuty) mag = _maxDuty;

  _lastMagDuty = mag;

#ifdef BTS7960_USE_LEDC
  if (!_pwmAttached) {
    Stop();
    return;
  }

  if (signedDuty > 0) {
  #if LEDC_NEW_API
    ledcWrite(_L_PWM, 0);
    ledcWrite(_R_PWM, mag);
  #else
    ledcWrite((uint8_t)_chL, 0);
    ledcWrite((uint8_t)_chR, mag);
  #endif
  } else {
  #if LEDC_NEW_API
    ledcWrite(_R_PWM, 0);
    ledcWrite(_L_PWM, mag);
  #else
    ledcWrite((uint8_t)_chR, 0);
    ledcWrite((uint8_t)_chL, mag);
  #endif
  }
#else
  if (signedDuty > 0) {
    analogWrite(_L_PWM, 0);
    analogWrite(_R_PWM, mag);
  } else {
    analogWrite(_R_PWM, 0);
    analogWrite(_L_PWM, mag);
  }
#endif
}

float BTS7960::_easeSigmoid(float t) const {
  if (t <= 0.0f) return 0.0f;
  if (t >= 1.0f) return 1.0f;

  const float k = _sigmoidK;
  const float s = 1.0f / (1.0f + expf(-k * (t - 0.5f)));
  return (s - _sigmoidA) * _sigmoidInvSpan;
}