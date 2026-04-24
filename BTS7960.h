#ifndef BTS7960_H
#define BTS7960_H

#include <Arduino.h>

#define BTS7960_USE_LEDC

class BTS7960 {
public:
  enum Dir : int8_t { Dir_Backward = -1, Dir_Stop = 0, Dir_Forward = 1 };

  BTS7960(uint8_t L_EN, uint8_t R_EN, uint8_t L_PWM, uint8_t R_PWM);

  void Enable();
  void Disable();
  void Stop();

  void setDir(Dir d);

  void TurnLeft(uint16_t duty);
  void TurnRight(uint16_t duty);

  void setMaxDuty(uint16_t maxDuty);
  void setMinStartDuty(uint16_t d);
  void setGamma(float gamma);
  void setUpdateInterval(uint16_t stepMs);

  enum RampProfile : uint8_t { RAMP_LINEAR = 0, RAMP_SIGMOID = 1 };
  void setRampProfile(RampProfile p);
  void setSigmoidK(float k);

  void setPercent(int8_t percent);
  int8_t currentPercent() const { return _currentPercent; }

  void rampToPercent(int8_t targetPercent, uint32_t durationMs);
  void rampToPercentBlocking(int8_t targetPercent, uint32_t durationMs);

  bool isRamping() const { return _rampActive; }
  float rampProgress() const;

  void update();

#ifdef BTS7960_USE_LEDC
  // attach/detach PWM secara aman (support ESP32 core v2 & v3)
  bool attachPwm(uint32_t freqHz = 20000, uint8_t resolutionBits = 8);
  void detachPwm();
  bool pwmAttached() const { return _pwmAttached; }
#endif

private:
  uint8_t _L_EN = 0;
  uint8_t _R_EN = 0;
  uint8_t _L_PWM = 0;
  uint8_t _R_PWM = 0;

  uint16_t _maxDuty = 255;
  uint16_t _minStartDuty = 0;
  float _gamma = 1.0f;

#ifdef BTS7960_USE_LEDC
  bool _pwmAttached = false;
  uint32_t _freqHz = 20000;
  uint8_t _resBits = 8;

  // ESP32 core v2 butuh channel
  int8_t _chL = -1;
  int8_t _chR = -1;
#endif

  int8_t _currentPercent = 0;

  RampProfile _rampProfile = RAMP_LINEAR;
  float _sigmoidK = 10.0f;

  // Precomputed constants for sigmoid easing (to avoid repeated expf calls)
  float _sigmoidA = 0.0f;
  float _sigmoidInvSpan = 1.0f;

  bool _rampActive = false;
  int8_t _rampStartPct = 0;
  int8_t _rampTargetPct = 0;
  uint32_t _rampStartMs = 0;
  uint32_t _rampDurationMs = 0;

  uint16_t _updateIntervalMs = 20;
  uint32_t _lastUpdateMs = 0;

  uint16_t _lastMagDuty = 0;

  void _writeSignedDuty(int32_t signedDuty);
  float _easeSigmoid(float t) const;
};

#endif
