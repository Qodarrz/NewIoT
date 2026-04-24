#include "WS2812B.h"
#include "Config.h"

#include <Adafruit_NeoPixel.h>

#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/semphr.h>

#include <ctype.h>
#include <string.h>
#include <stdlib.h>

// ---------- WS2812B Configuration ----------
#define LED_FLAGS (NEO_GRB + NEO_KHZ800)

#ifndef LED_STRIP_COUNT
  #define LED_STRIP_COUNT 1
#endif

#ifndef LED_DEFAULT_BRIGHTNESS
  #define LED_DEFAULT_BRIGHTNESS 100
#endif

// ---------- LED Segment Configuration ----------
// Tiap drawer memiliki 4 sekat, masing-masing sekat memiliki 60 LED
#define SEGMENT_PER_DRAWER 4
#define LED_PER_SEGMENT 60
// Total LED per drawer harus sesuai dengan LED_COUNT di Config.h
// LED_COUNT = 240 (4 sekat * 60 LED)

// ---------- Pin mapping (1 strip per drawer) ----------
static const uint8_t STRIP_PINS[LED_STRIP_COUNT] = {
#if LED_STRIP_COUNT >= 1
  PIN_LED_STRIP_D1,
#endif
#if LED_STRIP_COUNT >= 2
  PIN_LED_STRIP_D2,
#endif
#if LED_STRIP_COUNT >= 3
  PIN_LED_STRIP_D3,
#endif
#if LED_STRIP_COUNT >= 4
  PIN_LED_STRIP_D4,
#endif
#if LED_STRIP_COUNT >= 5
  PIN_LED_STRIP_D5,
#endif
#if LED_STRIP_COUNT >= 6
  PIN_LED_STRIP_D6,
#endif
#if LED_STRIP_COUNT >= 7
  PIN_LED_STRIP_D7,
#endif
};

// ---------- Strips ----------
#if LED_STRIP_COUNT >= 1
static Adafruit_NeoPixel strip1(LED_COUNT, PIN_LED_STRIP_D1, LED_FLAGS);
#endif
#if LED_STRIP_COUNT >= 2
static Adafruit_NeoPixel strip2(LED_COUNT, PIN_LED_STRIP_D2, LED_FLAGS);
#endif
#if LED_STRIP_COUNT >= 3
static Adafruit_NeoPixel strip3(LED_COUNT, PIN_LED_STRIP_D3, LED_FLAGS);
#endif
#if LED_STRIP_COUNT >= 4
static Adafruit_NeoPixel strip4(LED_COUNT, PIN_LED_STRIP_D4, LED_FLAGS);
#endif
#if LED_STRIP_COUNT >= 5
static Adafruit_NeoPixel strip5(LED_COUNT, PIN_LED_STRIP_D5, LED_FLAGS);
#endif
#if LED_STRIP_COUNT >= 6
static Adafruit_NeoPixel strip6(LED_COUNT, PIN_LED_STRIP_D6, LED_FLAGS);
#endif
#if LED_STRIP_COUNT >= 7
static Adafruit_NeoPixel strip7(LED_COUNT, PIN_LED_STRIP_D7, LED_FLAGS);
#endif

static Adafruit_NeoPixel *STRIPS[LED_STRIP_COUNT] = {
#if LED_STRIP_COUNT >= 1
  &strip1,
#endif
#if LED_STRIP_COUNT >= 2
  &strip2,
#endif
#if LED_STRIP_COUNT >= 3
  &strip3,
#endif
#if LED_STRIP_COUNT >= 4
  &strip4,
#endif
#if LED_STRIP_COUNT >= 5
  &strip5,
#endif
#if LED_STRIP_COUNT >= 6
  &strip6,
#endif
#if LED_STRIP_COUNT >= 7
  &strip7,
#endif
};

// ---------- State per strip ----------
static bool    g_stateInit = false;
static bool    g_initialized[LED_STRIP_COUNT];
static uint8_t g_brightness[LED_STRIP_COUNT];

// ---------- Concurrency (FreeRTOS) ----------
static SemaphoreHandle_t g_ledMutex = nullptr;
static TaskHandle_t g_homingTaskHandle = nullptr;
static volatile bool g_homingActive = false;
static volatile bool g_homingAbort  = false;

static inline void ledLock() {
  if (g_ledMutex) xSemaphoreTakeRecursive(g_ledMutex, portMAX_DELAY);
}
static inline void ledUnlock() {
  if (g_ledMutex) xSemaphoreGiveRecursive(g_ledMutex);
}


static inline uint32_t allMask() {
  if (LED_STRIP_COUNT >= 32) return 0xFFFFFFFFu;
  return (1u << LED_STRIP_COUNT) - 1u;
}

static void ensureStateInit() {
  if (g_stateInit) return;

  if (!g_ledMutex) {
    g_ledMutex = xSemaphoreCreateRecursiveMutex();
    if (!g_ledMutex) {
      Serial.println("[WS2812B] Failed to create mutex");
    }
  }

  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    g_initialized[i] = false;
    g_brightness[i]  = (uint8_t)LED_DEFAULT_BRIGHTNESS;
  }
  g_stateInit = true;
}

static inline bool stripEnabled(uint8_t idx) {
  if (idx >= LED_STRIP_COUNT) return false;
  return (STRIP_PINS[idx] != 255);
}

static void initStrip(uint8_t idx) {
  ensureStateInit();
  if (!stripEnabled(idx)) return;
  if (g_initialized[idx]) return;

  Adafruit_NeoPixel *s = STRIPS[idx];
  if (!s) return;

  ledLock();
  s->begin();
  s->setBrightness(g_brightness[idx]);
  s->clear();
  s->show();
  ledUnlock();

  g_initialized[idx] = true;
  Serial.printf("[WS2812B] Strip D%u init GPIO %u, LEDs=%u, brightness=%u\n",
                (unsigned)(idx + 1), (unsigned)STRIP_PINS[idx],
                (unsigned)LED_COUNT, (unsigned)g_brightness[idx]);
}

// ---------- Warna ----------
static uint32_t colorFromName(Adafruit_NeoPixel *s, const char *colorStr) {
  if (!s || !colorStr || colorStr[0] == '\0') return s->Color(0, 0, 0);
  
  // Buat copy lowercase
  char lower[64];
  size_t i;
  for (i = 0; colorStr[i] && i < sizeof(lower) - 1; i++) {
    lower[i] = (char)tolower((unsigned char)colorStr[i]);
  }
  lower[i] = '\0';
  
  // Cek warna named (ID + EN aliases)
  if (strcmp(lower, "off") == 0 || strcmp(lower, "black") == 0)
    return s->Color(0, 0, 0);
  if (strcmp(lower, "merah") == 0 || strcmp(lower, "red") == 0)
    return s->Color(255, 0, 0);
  if (strcmp(lower, "hijau") == 0 || strcmp(lower, "green") == 0)
    return s->Color(0, 255, 0);
  if (strcmp(lower, "kuning") == 0 || strcmp(lower, "yellow") == 0)
    return s->Color(255, 255, 0);
  if (strcmp(lower, "biru") == 0 || strcmp(lower, "blue") == 0)
    return s->Color(0, 0, 255);
  if (strcmp(lower, "putih") == 0 || strcmp(lower, "white") == 0)
    return s->Color(255, 255, 255);
  if (strcmp(lower, "cyan") == 0)     return s->Color(0, 255, 255);
  if (strcmp(lower, "magenta") == 0)  return s->Color(255, 0, 255);
  if (strcmp(lower, "orange") == 0)   return s->Color(255, 165, 0);
  if (strcmp(lower, "pink") == 0)     return s->Color(255, 192, 203);
  if (strcmp(lower, "ungu") == 0 || strcmp(lower, "purple") == 0 || strcmp(lower, "violet") == 0)
    return s->Color(128, 0, 128);
  if (strcmp(lower, "gold") == 0)     return s->Color(255, 215, 0);
  if (strcmp(lower, "silver") == 0)   return s->Color(192, 192, 192);
  
  // Hex color: #RRGGBB atau RRGGBB
  if (lower[0] == '#' && strlen(lower) == 7) {
    char hex[7];
    strncpy(hex, lower + 1, 6);
    hex[6] = '\0';
    
    char *endptr;
    long rgb = strtol(hex, &endptr, 16);
    if (endptr == hex + 6) {
      uint8_t r = (rgb >> 16) & 0xFF;
      uint8_t g = (rgb >> 8) & 0xFF;
      uint8_t b = rgb & 0xFF;
      return s->Color(r, g, b);
    }
  }
  // Tanpa #, langsung 6 digit hex
  else if (strlen(lower) == 6) {
    bool isHex = true;
    for (size_t j = 0; j < 6; j++) {
      char c = lower[j];
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) {
        isHex = false;
        break;
      }
    }
    if (isHex) {
      char *endptr;
      long rgb = strtol(lower, &endptr, 16);
      if (endptr == lower + 6) {
        uint8_t r = (rgb >> 16) & 0xFF;
        uint8_t g = (rgb >> 8) & 0xFF;
        uint8_t b = rgb & 0xFF;
        return s->Color(r, g, b);
      }
    }
  }
  
  // RGB values: rgb(255,0,0) atau rgb(255, 0, 0)
  if (strncmp(lower, "rgb(", 4) == 0) {
    int r = 0, g = 0, b = 0;
    // Hilangkan "rgb(" dan ")"
    char rgbStr[64];
    strncpy(rgbStr, lower + 4, sizeof(rgbStr) - 1);
    rgbStr[sizeof(rgbStr) - 1] = '\0';
    
    // Cari dan hilangkan closing paren
    char *closingParen = strchr(rgbStr, ')');
    if (closingParen) *closingParen = '\0';
    
    // Parse angka
    char *token;
    token = strtok(rgbStr, ",");
    if (token) {
      r = atoi(token);
      token = strtok(NULL, ",");
      if (token) {
        g = atoi(token);
        token = strtok(NULL, ",");
        if (token) {
          b = atoi(token);
        }
      }
    }
    
    // Clamp values
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    
    return s->Color((uint8_t)r, (uint8_t)g, (uint8_t)b);
  }
  
  // Jika tidak dikenali, default ke hijau
  Serial.printf("[WS2812B] Color '%s' not recognized, defaulting to green\n", colorStr);
  return s->Color(0, 255, 0);
}

// ---------- Certificate LEDs (A1/A2) ----------
static bool g_certLedsInit = false;
static bool g_certSharedPinMode = false;
static Adafruit_NeoPixel g_certStripA1(CERT_LED_PIXELS, PIN_CERT_LED_A1, LED_FLAGS);
static Adafruit_NeoPixel g_certStripA2(CERT_LED_PIXELS, PIN_CERT_LED_A2, LED_FLAGS);
static Adafruit_NeoPixel g_certStripShared((uint16_t)(CERT_LED_PIXELS * 2u), PIN_CERT_LED_A1, LED_FLAGS);

static inline bool certLedPinValid(uint8_t pin) { return pin != 255; }

static inline Adafruit_NeoPixel *certStrip(bool isA1) {
  (void)isA1;
  if (g_certSharedPinMode) return certLedPinValid(PIN_CERT_LED_A1) ? &g_certStripShared : nullptr;
  if (isA1) return certLedPinValid(PIN_CERT_LED_A1) ? &g_certStripA1 : nullptr;
  return certLedPinValid(PIN_CERT_LED_A2) ? &g_certStripA2 : nullptr;
}

static inline uint16_t certSegmentStart(bool isA1) {
  if (!g_certSharedPinMode) return 0;
  return isA1 ? 0 : (uint16_t)CERT_LED_PIXELS;
}

static inline uint16_t certSegmentLength() {
  return (uint16_t)CERT_LED_PIXELS;
}

static inline void certFillSegment(Adafruit_NeoPixel *s, bool isA1, uint32_t c) {
  if (!s) return;
  const uint16_t n = (uint16_t)s->numPixels();
  const uint16_t start = certSegmentStart(isA1);
  uint16_t end = (uint16_t)(start + certSegmentLength());
  if (start >= n) return;
  if (end > n) end = n;
  for (uint16_t i = start; i < end; i++) s->setPixelColor(i, c);
  s->show();
}

static void initCertificateLeds() {
  if (g_certLedsInit) return;
  g_certLedsInit = true;

  if (CERT_LED_PIXELS == 0) return;

  g_certSharedPinMode =
      certLedPinValid(PIN_CERT_LED_A1) &&
      certLedPinValid(PIN_CERT_LED_A2) &&
      (PIN_CERT_LED_A1 == PIN_CERT_LED_A2);

  if (PIN_CERT_LED_A1 == 19 || PIN_CERT_LED_A1 == 20 ||
      PIN_CERT_LED_A2 == 19 || PIN_CERT_LED_A2 == 20) {
    Serial.println("[CERT LED] WARNING: GPIO19/20 are USB D-/D+, WS2812 signal can be unstable.");
  }

  if (g_certSharedPinMode) {
    ledLock();
    g_certStripShared.begin();
    g_certStripShared.setBrightness((uint8_t)CERT_LED_BRIGHTNESS);
    g_certStripShared.clear();
    g_certStripShared.show();
    ledUnlock();
    Serial.printf("[CERT LED] Shared data pin mode: GPIO%u total=%u (A1:1-%u, A2:%u-%u)\n",
                  (unsigned)PIN_CERT_LED_A1,
                  (unsigned)(CERT_LED_PIXELS * 2u),
                  (unsigned)CERT_LED_PIXELS,
                  (unsigned)(CERT_LED_PIXELS + 1u),
                  (unsigned)(CERT_LED_PIXELS * 2u));
  } else if (certLedPinValid(PIN_CERT_LED_A1)) {
    ledLock();
    g_certStripA1.begin();
    g_certStripA1.setBrightness((uint8_t)CERT_LED_BRIGHTNESS);
    g_certStripA1.clear();
    g_certStripA1.show();
    ledUnlock();
    if (certLedPinValid(PIN_CERT_LED_A2)) {
      ledLock();
      g_certStripA2.begin();
      g_certStripA2.setBrightness((uint8_t)CERT_LED_BRIGHTNESS);
      g_certStripA2.clear();
      g_certStripA2.show();
      ledUnlock();
    }
  }
}

static bool parseOnOffValue(const char *value, bool *outOn) {
  if (!value || !outOn) return false;
  while (*value && isspace((unsigned char)*value)) value++;

  char lower[24];
  size_t n = 0;
  while (value[n] && n < sizeof(lower) - 1) {
    lower[n] = (char)tolower((unsigned char)value[n]);
    n++;
  }
  while (n > 0 && isspace((unsigned char)lower[n - 1])) n--;
  lower[n] = '\0';

  if (strcmp(lower, "1") == 0 || strcmp(lower, "on") == 0 ||
      strcmp(lower, "true") == 0 || strcmp(lower, "high") == 0 ||
      strcmp(lower, "nyala") == 0 || strcmp(lower, "hidup") == 0) {
    *outOn = true;
    return true;
  }
  if (strcmp(lower, "0") == 0 || strcmp(lower, "off") == 0 ||
      strcmp(lower, "false") == 0 || strcmp(lower, "low") == 0 ||
      strcmp(lower, "mati") == 0) {
    *outOn = false;
    return true;
  }
  return false;
}

static void setCertificateLedColor(bool isA1, const char *value) {
  initCertificateLeds();
  Adafruit_NeoPixel *s = certStrip(isA1);
  if (!s) return;

  bool on = false;
  uint32_t c = 0;
  if (parseOnOffValue(value, &on)) {
    c = on ? s->Color(0, 255, 0) : s->Color(0, 0, 0);
  } else {
    c = colorFromName(s, value);
  }

  ledLock();
  certFillSegment(s, isA1, c);
  ledUnlock();
}

static inline void setCertificateLedA1(const char *value) {
  setCertificateLedColor(true, value);
}

static inline void setCertificateLedA2(const char *value) {
  setCertificateLedColor(false, value);
}

static bool parseCertPixelKey(const char *keyLower, bool *outIsA1, uint16_t *outPixelOneBased) {
  if (!keyLower || !outIsA1 || !outPixelOneBased) return false;

  const char *numPart = nullptr;
  bool isA1 = false;

  if (strncmp(keyLower, "a1_led_", 7) == 0) {
    isA1 = true;
    numPart = keyLower + 7;
  } else if (strncmp(keyLower, "a2_led_", 7) == 0) {
    isA1 = false;
    numPart = keyLower + 7;
  } else if (strncmp(keyLower, "cert_a1_led_", 12) == 0) {
    isA1 = true;
    numPart = keyLower + 12;
  } else if (strncmp(keyLower, "cert_a2_led_", 12) == 0) {
    isA1 = false;
    numPart = keyLower + 12;
  } else if (strncmp(keyLower, "a1_", 3) == 0) {
    isA1 = true;
    numPart = keyLower + 3;
  } else if (strncmp(keyLower, "a2_", 3) == 0) {
    isA1 = false;
    numPart = keyLower + 3;
  } else {
    return false;
  }

  if (!numPart || *numPart == '\0') return false;
  for (const char *p = numPart; *p; ++p) {
    if (*p < '0' || *p > '9') return false;
  }

  int pixel = atoi(numPart);
  if (pixel < 1 || pixel > CERT_LED_PIXELS) return false;

  *outIsA1 = isA1;
  *outPixelOneBased = (uint16_t)pixel;
  return true;
}

static void setCertificateLedPixel(bool isA1, uint16_t pixelOneBased, const char *value) {
  initCertificateLeds();
  Adafruit_NeoPixel *s = certStrip(isA1);
  if (!s) return;
  if (pixelOneBased < 1 || pixelOneBased > (uint16_t)CERT_LED_PIXELS) return;

  bool on = false;
  uint32_t c = 0;
  if (parseOnOffValue(value, &on)) {
    c = on ? s->Color(0, 255, 0) : s->Color(0, 0, 0);
  } else {
    c = colorFromName(s, value);
  }

  ledLock();
  const uint16_t n = (uint16_t)s->numPixels();
  const uint16_t start = certSegmentStart(isA1);
  uint16_t end = (uint16_t)(start + certSegmentLength());
  if (start >= n) {
    ledUnlock();
    return;
  }
  if (end > n) end = n;
  for (uint16_t i = start; i < end; i++) s->setPixelColor(i, 0);
  if (c != 0) {
    uint16_t idx = (uint16_t)(start + (pixelOneBased - 1));
    if (idx < end) s->setPixelColor(idx, c);
  }
  s->show();
  ledUnlock();

  Serial.printf("[CERT LED] %s pixel %u -> %s\n",
                isA1 ? "A1" : "A2",
                (unsigned)pixelOneBased,
                value ? value : "");
}

static bool isCertA1Key(const char *keyLower) {
  if (!keyLower) return false;
  return strcmp(keyLower, "a1") == 0 || strcmp(keyLower, "cert_a1") == 0 ||
         strcmp(keyLower, "sertifikat_a1") == 0;
}

static bool isCertA2Key(const char *keyLower) {
  if (!keyLower) return false;
  return strcmp(keyLower, "a2") == 0 || strcmp(keyLower, "cert_a2") == 0 ||
         strcmp(keyLower, "sertifikat_a2") == 0;
}

// ---------- String helpers (in-place, no dynamic alloc) ----------
static inline void ltrim(char *s) {
  if (!s) return;
  size_t i = 0;
  while (s[i] && isspace((unsigned char)s[i])) i++;
  if (i) memmove(s, s + i, strlen(s + i) + 1);
}

static inline void rtrim(char *s) {
  if (!s) return;
  size_t len = strlen(s);
  while (len > 0 && isspace((unsigned char)s[len - 1])) {
    s[len - 1] = '\0';
    len--;
  }
}

static inline void trim(char *s) {
  ltrim(s);
  rtrim(s);
}

static int parseFirstPositiveInt(const char *s) {
  if (!s) return -1;
  while (*s && (*s < '0' || *s > '9')) s++;
  if (!*s) return -1;
  return atoi(s);
}

static void setAllPixels(Adafruit_NeoPixel *s, uint32_t c) {
  if (!s) return;
  for (uint16_t i = 0; i < LED_COUNT; i++) s->setPixelColor(i, c);
}

// ---------- LED Segment Helper Functions ----------
static uint16_t getLEDIndexFromSegmentAndPin(uint8_t sekat, uint16_t pin) {
  // Validasi input
  if (sekat < 1 || sekat > SEGMENT_PER_DRAWER) return 0xFFFF;
  if (pin < 1 || pin > LED_PER_SEGMENT) return 0xFFFF;
  
  // Hitung index: (sekat-1) * LED_PER_SEGMENT + (pin-1)
  return (uint16_t)((sekat - 1) * LED_PER_SEGMENT + (pin - 1));
}

static bool parseLEDNotation(const char *str, uint8_t *outSekat, uint16_t *outPin) {
  // Format: "led1_12" atau "led(1)_12" atau "led1(1)_12"
  if (!str || str[0] == '\0') return false;
  
  char buf[32];
  strncpy(buf, str, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  
  // Cari underscore
  char *underscore = strchr(buf, '_');
  if (!underscore) return false;
  *underscore = '\0';
  
  // Parse bagian sebelum underscore (sekat)
  char *sekatPart = buf;
  
  // Hilangkan "led" prefix jika ada
  if (strncmp(sekatPart, "led", 3) == 0) {
    sekatPart += 3;
  }
  
  // Hilangkan kurung jika ada: led(1) atau led1(1)
  char *openParen = strchr(sekatPart, '(');
  if (openParen) {
    *openParen = '\0';
    char *closeParen = strchr(openParen + 1, ')');
    if (closeParen) {
      sekatPart = openParen + 1;
      *closeParen = '\0';
    }
  }
  
  int sekatNum = atoi(sekatPart);
  if (sekatNum < 1 || sekatNum > SEGMENT_PER_DRAWER) return false;
  
  // Parse bagian setelah underscore (pin)
  char *pinPart = underscore + 1;
  int pinNum = atoi(pinPart);
  if (pinNum < 1 || pinNum > LED_PER_SEGMENT) return false;
  
  *outSekat = (uint8_t)sekatNum;
  *outPin = (uint16_t)pinNum;
  return true;
}

// ============================================================
// Startup animation (Homing)
// ============================================================

static void runRunningLed(Adafruit_NeoPixel *s, uint32_t color, uint16_t stepDelayMs) {
  if (!s) return;
  const uint16_t n = (uint16_t)s->numPixels();
  if (n == 0) return;

  // Pastikan start dari kondisi off
  s->clear();
  s->show();

  for (uint16_t i = 0; i < n; i++) {
    // Matikan pixel sebelumnya
    if (i > 0) s->setPixelColor((uint16_t)(i - 1), 0);
    // Nyalakan pixel sekarang
    s->setPixelColor(i, color);
    s->show();
    if (stepDelayMs) delay(stepDelayMs);
  }

  // Matikan pixel terakhir
  s->setPixelColor((uint16_t)(n - 1), 0);
  s->show();
 }

// ============================================================
// Startup animation (Homing) - Async FreeRTOS task
// ============================================================

static void homingTaskFn(void *param) {
  (void)param;
  ensureStateInit();
  g_homingAbort = false;
  g_homingActive = true;

  // Simpan brightness user saat ini, lalu set ke brightness homing
  uint8_t prevBrightness[LED_STRIP_COUNT];
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    prevBrightness[i] = g_brightness[i];
    g_brightness[i] = (uint8_t)LED_HOMING_BRIGHTNESS;
  }

  // Init semua strip dan apply brightness homing
  ledLock();
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!stripEnabled(i)) continue;
    initStrip(i);
    if (STRIPS[i]) {
      STRIPS[i]->setBrightness(g_brightness[i]);
      STRIPS[i]->clear();
      STRIPS[i]->show();
    }
  }
  ledUnlock();

  const TickType_t stepDelay = pdMS_TO_TICKS((uint32_t)LED_HOMING_STEP_DELAY_MS);

  // Running LED per drawer berurutan: D1 -> D7
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (g_homingAbort) break;
    if (!stripEnabled(i) || !STRIPS[i]) continue;

    Adafruit_NeoPixel *s = STRIPS[i];
    const uint16_t n = (uint16_t)s->numPixels();
    if (n == 0) continue;

    // Warna homing default
    const uint32_t c = s->Color(255, 255, 0);

    // Start dari off
    ledLock();
    s->clear();
    s->show();
    ledUnlock();

    for (uint16_t px = 0; px < n; px++) {
      if (g_homingAbort) break;
      ledLock();
      if (px > 0) s->setPixelColor((uint16_t)(px - 1), 0);
      s->setPixelColor(px, c);
      s->show();
      ledUnlock();
      if (stepDelay) vTaskDelay(stepDelay);
      else taskYIELD();
    }

    // Matikan pixel terakhir
    ledLock();
    s->setPixelColor((uint16_t)(n - 1), 0);
    s->show();
    ledUnlock();
  }

  // Setelah homing selesai/abort: matikan semua LED, kembalikan brightness sebelumnya
  ledLock();
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!stripEnabled(i) || !STRIPS[i]) continue;
    STRIPS[i]->clear();
    STRIPS[i]->show();
    g_brightness[i] = prevBrightness[i];
    STRIPS[i]->setBrightness(g_brightness[i]);
  }
  ledUnlock();

  g_homingActive = false;
  g_homingTaskHandle = NULL;
  vTaskDelete(NULL);
}

// ============================================================
// Core parser/apply dengan support segment notation
// ============================================================

// ============================================================
// Core parser/apply dengan support segment notation - FIXED
// ============================================================
// ============================================================
// Core parser/apply dengan support segment notation - FIXED V2
// ============================================================

// Helper untuk remove quotes
static void removeQuotes(char *str) {
  if (!str) return;
  size_t len = strlen(str);
  if (len >= 2 && str[0] == '"' && str[len - 1] == '"') {
    memmove(str, str + 1, len - 2);
    str[len - 2] = '\0';
  }
}

// Helper untuk check if string looks like JSON
static bool isJsonObject(const char *str) {
  if (!str) return false;
  trim((char *)str); // cast const away for trim
  return (str[0] == '{' && str[strlen(str) - 1] == '}');
}

static void handlePayloadInternal(const char *payload,
                                  unsigned int length,
                                  uint32_t initialTargetMask,
                                  bool allowSelectorKey) {
  ensureStateInit();

  // Debug: print payload
  Serial.printf("[WS2812B] Payload (%d bytes): ", length);
  for (unsigned int i = 0; i < length && i < 100; i++) {
    if (payload[i] == '\n' || payload[i] == '\r') continue;
    Serial.print(payload[i]);
  }
  Serial.println();

  // Empty payload => all off untuk target
  if (!payload || length == 0) {
    for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
      if (!(initialTargetMask & (1u << i))) continue;
      if (!stripEnabled(i) || !g_initialized[i]) continue;
      Adafruit_NeoPixel *s = STRIPS[i];
      if (!s) continue;
      setAllPixels(s, 0);
      s->show();
    }
    return;
  }

  // Copy into a bounded buffer so we can edit in-place.
  char buf[512];
  unsigned int n = length;
  if (n > sizeof(buf) - 1) n = sizeof(buf) - 1;
  memcpy(buf, payload, n);
  buf[n] = '\0';

  // Debug: print raw buffer
  Serial.printf("[WS2812B] Raw buffer: %s\n", buf);

  // ===== FIX: HANDLE BOTH JSON AND STRING FORMAT =====
  
  // Cek apakah ini JSON object
  trim(buf);
  
  if (isJsonObject(buf)) {
    // Ini JSON, parse khusus
    Serial.println("[WS2812B] Detected JSON format");
    
    // Remove outer braces
    char *jsonContent = buf + 1;
    jsonContent[strlen(jsonContent) - 1] = '\0';
    trim(jsonContent);
    
    // Sekarang kita punya: "drawer": "1", "led1_10": "#FF0000"
    // Parse manual karena kita ga mau include JSON library
    
    char workBuf[512];
    strncpy(workBuf, jsonContent, sizeof(workBuf) - 1);
    workBuf[sizeof(workBuf) - 1] = '\0';
    
    // Target mask
    uint32_t targetMask = initialTargetMask;
    bool needShow[LED_STRIP_COUNT];
    for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) needShow[i] = false;
    
    // Split by comma
    char *p = workBuf;
    while (p && *p) {
      // Cari koma berikutnya
      char *comma = strchr(p, ',');
      if (comma) *comma = '\0';
      
      trim(p);
      
      // Parse key:value
      char *colon = strchr(p, ':');
      if (colon) {
        *colon = '\0';
        char *key = p;
        char *val = colon + 1;
        
        trim(key);
        trim(val);
        
        // Remove quotes dari key dan value
        removeQuotes(key);
        removeQuotes(val);
        
        char keyLower[64];
        strncpy(keyLower, key, sizeof(keyLower) - 1);
        keyLower[sizeof(keyLower) - 1] = '\0';
        for (size_t i = 0; keyLower[i]; i++) {
          keyLower[i] = (char)tolower((unsigned char)keyLower[i]);
        }

        Serial.printf("[WS2812B] JSON Parsing: key='%s', val='%s'\n", key, val);
        
        // Process commands
        bool certIsA1 = false;
        uint16_t certPixel = 0;
        if (parseCertPixelKey(keyLower, &certIsA1, &certPixel)) {
          setCertificateLedPixel(certIsA1, certPixel, val);
        }
        else if (isCertA1Key(keyLower)) {
          setCertificateLedA1(val);
        }
        else if (isCertA2Key(keyLower)) {
          setCertificateLedA2(val);
        }
        else if (allowSelectorKey &&
            (strcmp(key, "drawer") == 0 || strcmp(key, "laci") == 0 || strcmp(key, "strip") == 0)) {
          if (strcmp(val, "all") == 0 || strcmp(val, "semua") == 0) {
            targetMask = allMask();
          } else {
            char *dash = strchr(val, '-');
            if (dash) {
              int a = atoi(val);
              int b = atoi(dash + 1);
              if (a < 1) a = 1;
              if (b < 1) b = 1;
              if (a > (int)LED_STRIP_COUNT) a = LED_STRIP_COUNT;
              if (b > (int)LED_STRIP_COUNT) b = LED_STRIP_COUNT;
              if (a > b) {
                int t = a;
                a = b;
                b = t;
              }
              uint32_t m = 0;
              for (int i = a; i <= b; i++) m |= (1u << (uint8_t)(i - 1));
              targetMask = (m ? m : targetMask);
            } else {
              int d = atoi(val);
              if (d >= 1 && d <= (int)LED_STRIP_COUNT) {
                targetMask = (1u << (uint8_t)(d - 1));
              }
            }
          }
        }
        // Handle other commands...
        else if (strcmp(key, "brightness") == 0 || strcmp(key, "bright") == 0) {
          int b = atoi(val);
          if (b < 0) b = 0;
          if (b > 255) b = 255;
          
          for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
            if (!(targetMask & (1u << i))) continue;
            g_brightness[i] = (uint8_t)b;
            if (stripEnabled(i) && g_initialized[i] && STRIPS[i]) {
              STRIPS[i]->setBrightness(g_brightness[i]);
              needShow[i] = true;
            }
          }
        }
        else if (strcmp(key, "all") == 0) {
          for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
            if (!(targetMask & (1u << i))) continue;
            if (!stripEnabled(i)) continue;
            initStrip(i);
            Adafruit_NeoPixel *s = STRIPS[i];
            if (!s) continue;
            uint32_t c = colorFromName(s, val);
            setAllPixels(s, c);
            needShow[i] = true;
          }
        }
        // Check for LED commands
        else if (strncmp(key, "led", 3) == 0) {
          // LED notation
          uint8_t sekat;
          uint16_t pin;
          if (parseLEDNotation(key, &sekat, &pin)) {
            for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
              if (!(targetMask & (1u << i))) continue;
              if (!stripEnabled(i)) continue;
              initStrip(i);
              Adafruit_NeoPixel *s = STRIPS[i];
              if (!s) continue;
              
              uint32_t c = colorFromName(s, val);
              uint16_t idx = getLEDIndexFromSegmentAndPin(sekat, pin);
              if (idx != 0xFFFF) {
                s->setPixelColor(idx, c);
                needShow[i] = true;
              }
            }
          }
        }
        else if (strcmp(key, "segment") == 0 || strcmp(key, "sekat") == 0) {
          // Format: "segment": "2:hijau" atau "sekat": "3:merah"
          char *segmentVal = val;
          char *colorVal = strchr(val, ':');
          if (colorVal) {
            *colorVal = '\0';
            colorVal++;
            trim(segmentVal);
            trim(colorVal);
            
            int segmentNum = atoi(segmentVal);
            if (segmentNum >= 1 && segmentNum <= SEGMENT_PER_DRAWER) {
              for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
                if (!(targetMask & (1u << i))) continue;
                if (!stripEnabled(i)) continue;
                initStrip(i);
                Adafruit_NeoPixel *s = STRIPS[i];
                if (!s) continue;
                
                uint32_t c = colorFromName(s, colorVal);
                uint16_t startIdx = (uint16_t)((segmentNum - 1) * LED_PER_SEGMENT);
                uint16_t endIdx = (uint16_t)(startIdx + LED_PER_SEGMENT - 1);
                
                for (uint16_t idx = startIdx; idx <= endIdx; idx++) {
                  s->setPixelColor(idx, c);
                }
                needShow[i] = true;
              }
            }
          }
        }
      }
      
      if (!comma) break;
      p = comma + 1;
    }
    
    // Show strips
    for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
      if (!needShow[i]) continue;
      if (!stripEnabled(i) || !g_initialized[i] || !STRIPS[i]) continue;
      STRIPS[i]->show();
      Serial.printf("[WS2812B] Show strip D%d\n", i + 1);
    }
    
    return; // Done with JSON parsing
  }
  
  // ===== ORIGINAL STRING PARSING (untuk format: "drawer:1; led1_12:#FF0000") =====
  Serial.println("[WS2812B] Detected string format");
  
  // Normalize: remove quotes, convert commas to ';'
  char *src = buf;
  char *dst = buf;
  while (*src) {
    char c = *src++;
    if (c == '"') continue; // Remove quotes
    if (c == ',') c = ';';  // Convert commas to semicolons
    *dst++ = c;
  }
  *dst = '\0';
  
  // Trim again after quote removal
  trim(buf);
  
  // Target mask
  uint32_t targetMask = initialTargetMask;
  bool needShow[LED_STRIP_COUNT];
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) needShow[i] = false;
  
  // Split by ';'
  char *p = buf;
  while (p && *p) {
    char *sep = strchr(p, ';');
    if (sep) *sep = '\0';
    
    trim(p);
    if (*p) {
      char *colon = strchr(p, ':');
      if (colon) {
        *colon = '\0';
        char *key = p;
        char *val = colon + 1;
        
        trim(key);
        trim(val);
        
        Serial.printf("[WS2812B] String Parsing: key='%s', val='%s'\n", key, val);
        
        // LOWERCASE hanya untuk key comparison
        char keyLower[64];
        strncpy(keyLower, key, sizeof(keyLower) - 1);
        keyLower[sizeof(keyLower) - 1] = '\0';
        for (size_t i = 0; keyLower[i]; i++) {
          keyLower[i] = tolower((unsigned char)keyLower[i]);
        }
        
        // Process commands...
        // (Sama seperti bagian JSON di atas, tapi dengan keyLower)
        bool certIsA1 = false;
        uint16_t certPixel = 0;
        if (parseCertPixelKey(keyLower, &certIsA1, &certPixel)) {
          setCertificateLedPixel(certIsA1, certPixel, val);
        }
        else if (isCertA1Key(keyLower)) {
          setCertificateLedA1(val);
        }
        else if (isCertA2Key(keyLower)) {
          setCertificateLedA2(val);
        }
        else if (allowSelectorKey &&
            (strcmp(keyLower, "drawer") == 0 || 
             strcmp(keyLower, "laci") == 0 || 
             strcmp(keyLower, "strip") == 0)) {
          
          // LOWERCASE value untuk drawer selection
          char valLower[64];
          strncpy(valLower, val, sizeof(valLower) - 1);
          valLower[sizeof(valLower) - 1] = '\0';
          for (size_t i = 0; valLower[i]; i++) {
            valLower[i] = tolower((unsigned char)valLower[i]);
          }
          
          if (strcmp(valLower, "all") == 0 || strcmp(valLower, "semua") == 0) {
            targetMask = allMask();
          } else {
            char *dash = strchr(valLower, '-');
            if (dash) {
              int a = parseFirstPositiveInt(valLower);
              int b = parseFirstPositiveInt(dash + 1);
              if (a < 1) a = 1;
              if (b < 1) b = 1;
              if (a > (int)LED_STRIP_COUNT) a = LED_STRIP_COUNT;
              if (b > (int)LED_STRIP_COUNT) b = LED_STRIP_COUNT;
              if (a > b) {
                int t = a;
                a = b;
                b = t;
              }
              uint32_t m = 0;
              for (int i = a; i <= b; i++) m |= (1u << (uint8_t)(i - 1));
              targetMask = (m ? m : targetMask);
            } else {
              int d = parseFirstPositiveInt(valLower);
              if (d >= 1 && d <= (int)LED_STRIP_COUNT) {
                targetMask = (1u << (uint8_t)(d - 1));
              }
            }
          }
        }
        else if (strcmp(keyLower, "brightness") == 0 || strcmp(keyLower, "bright") == 0) {
          int b = atoi(val);
          if (b < 0) b = 0;
          if (b > 255) b = 255;
          
          for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
            if (!(targetMask & (1u << i))) continue;
            g_brightness[i] = (uint8_t)b;
            if (stripEnabled(i) && g_initialized[i] && STRIPS[i]) {
              STRIPS[i]->setBrightness(g_brightness[i]);
              needShow[i] = true;
            }
          }
        }
        else if (strcmp(keyLower, "all") == 0) {
          for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
            if (!(targetMask & (1u << i))) continue;
            if (!stripEnabled(i)) continue;
            initStrip(i);
            Adafruit_NeoPixel *s = STRIPS[i];
            if (!s) continue;
            uint32_t c = colorFromName(s, val);
            setAllPixels(s, c);
            needShow[i] = true;
          }
        }
        // Check for LED commands
        else if (strncmp(keyLower, "led", 3) == 0) {
          // LED notation
          uint8_t sekat;
          uint16_t pin;
          if (parseLEDNotation(key, &sekat, &pin)) {
            for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
              if (!(targetMask & (1u << i))) continue;
              if (!stripEnabled(i)) continue;
              initStrip(i);
              Adafruit_NeoPixel *s = STRIPS[i];
              if (!s) continue;
              
              uint32_t c = colorFromName(s, val);
              uint16_t idx = getLEDIndexFromSegmentAndPin(sekat, pin);
              if (idx != 0xFFFF) {
                s->setPixelColor(idx, c);
                needShow[i] = true;
              }
            }
          }
        }
        else if (strcmp(keyLower, "segment") == 0 || strcmp(keyLower, "sekat") == 0) {
          // Format: segment:1:hijau
          char *segmentVal = val;
          char *colorVal = strchr(val, ':');
          if (colorVal) {
            *colorVal = '\0';
            colorVal++;
            trim(segmentVal);
            trim(colorVal);
            
            int segmentNum = atoi(segmentVal);
            if (segmentNum >= 1 && segmentNum <= SEGMENT_PER_DRAWER) {
              for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
                if (!(targetMask & (1u << i))) continue;
                if (!stripEnabled(i)) continue;
                initStrip(i);
                Adafruit_NeoPixel *s = STRIPS[i];
                if (!s) continue;
                
                uint32_t c = colorFromName(s, colorVal);
                uint16_t startIdx = (uint16_t)((segmentNum - 1) * LED_PER_SEGMENT);
                uint16_t endIdx = (uint16_t)(startIdx + LED_PER_SEGMENT - 1);
                
                for (uint16_t idx = startIdx; idx <= endIdx; idx++) {
                  s->setPixelColor(idx, c);
                }
                needShow[i] = true;
              }
            }
          }
        }
      }
    }
    
    if (!sep) break;
    p = sep + 1;
  }
  
  // Show strips
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!needShow[i]) continue;
    if (!stripEnabled(i) || !g_initialized[i] || !STRIPS[i]) continue;
    STRIPS[i]->show();
    Serial.printf("[WS2812B] Show strip D%d\n", i + 1);
  }
}
// ============================================================
// API Publik untuk drawer 1-7
// ============================================================

void WS2812B_begin() {
  ensureStateInit();
  initCertificateLeds();
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!stripEnabled(i)) continue;
    initStrip(i);
  }
  Serial.printf("[WS2812B] Initialized %d drawers (LED_COUNT=%d per drawer)\n", 
                LED_STRIP_COUNT, LED_COUNT);
}

void WS2812B_runHoming() {
  ensureStateInit();

  // Jika homing async sedang berjalan, minta abort dan tunggu task selesai
  if (g_homingActive && g_homingTaskHandle != NULL) {
    g_homingAbort = true;
    uint32_t t0 = millis();
    while (g_homingActive && (millis() - t0) < 2000) {
      delay(1);
    }
  }

  g_homingActive = true;
  g_homingAbort  = false;

  // Simpan brightness user saat ini, lalu set ke brightness homing
  uint8_t prevBrightness[LED_STRIP_COUNT];
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    prevBrightness[i] = g_brightness[i];
    g_brightness[i] = (uint8_t)LED_HOMING_BRIGHTNESS;
  }

  // Init semua strip dan apply brightness homing
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!stripEnabled(i)) continue;
    initStrip(i);
    if (STRIPS[i]) {
      ledLock();
      STRIPS[i]->setBrightness(g_brightness[i]);
      STRIPS[i]->clear();
      STRIPS[i]->show();
      ledUnlock();
    }
  }

  // Running LED per drawer berurutan: D1 -> D7
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!stripEnabled(i) || !STRIPS[i]) continue;
    // Warna homing default: hijau (indikator "ready")
    uint32_t c = STRIPS[i]->Color(0, 255, 0);
    // NB: fungsi ini blocking dan tidak memakai mutex per-step.
    // Gunakan WS2812B_startHomingTask() untuk versi non-blocking yang aman.
    runRunningLed(STRIPS[i], c, (uint16_t)LED_HOMING_STEP_DELAY_MS);
  }

  // Setelah homing selesai: matikan semua LED, kembalikan brightness sebelumnya
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (!stripEnabled(i) || !STRIPS[i]) continue;
    ledLock();
    STRIPS[i]->clear();
    STRIPS[i]->show();
    g_brightness[i] = prevBrightness[i];
    STRIPS[i]->setBrightness(g_brightness[i]);
    ledUnlock();
  }

  g_homingActive = false;
}

void WS2812B_startHomingTask() {
  ensureStateInit();

  // Jika sudah berjalan, tidak perlu start lagi
  if (g_homingTaskHandle != NULL && g_homingActive) return;

  g_homingAbort = false;
  g_homingActive = true;

  // Pin task ke core 1 agar tidak mengganggu WiFi (umumnya core 0)
  BaseType_t ok = xTaskCreatePinnedToCore(
      homingTaskFn,
      "led_homing",
      4096,
      NULL,
      1,
      &g_homingTaskHandle,
      1);

  if (ok != pdPASS) {
    Serial.println("[WS2812B] Failed to start homing task");
    g_homingTaskHandle = NULL;
    g_homingActive = false;
  }
}

bool WS2812B_isHomingActive() {
  return g_homingActive;
}

// ============================================================
// Core parser/apply dengan support segment notation - FIXED V2
// ============================================================


void WS2812B_handlePayload(const char *payload, unsigned int length) {
  if (g_homingActive) g_homingAbort = true;

  ledLock();
  // Default => broadcast ke semua drawer
  handlePayloadInternal(payload, length, allMask(), true);
  ledUnlock();
}

void WS2812B_handlePayloadDrawer(uint8_t drawerId, const char *payload, unsigned int length) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return;
  if (g_homingActive) g_homingAbort = true;

  const uint32_t m = (1u << (uint8_t)(drawerId - 1));
  ledLock();
  handlePayloadInternal(payload, length, m, false);
  ledUnlock();
}

bool WS2812B_isDrawerEnabled(uint8_t drawerId) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return false;
  return stripEnabled((uint8_t)(drawerId - 1));
}

uint8_t WS2812B_getDrawerBrightness(uint8_t drawerId) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return 0;
  return g_brightness[(uint8_t)(drawerId - 1)];
}

// ===== FUNGSI BARU UNTUK DRAWER 1-7 =====

void WS2812B_setDrawerColor(uint8_t drawerId, uint32_t color) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return;
  uint8_t idx = drawerId - 1;
  
  if (!stripEnabled(idx)) return;
  initStrip(idx);
  
  ledLock();
  Adafruit_NeoPixel *s = STRIPS[idx];
  if (s) {
    setAllPixels(s, color);
    s->show();
  }
  ledUnlock();
}

void WS2812B_setDrawerColorByName(uint8_t drawerId, const char* colorName) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return;
  uint8_t idx = drawerId - 1;
  
  if (!stripEnabled(idx)) return;
  initStrip(idx);
  
  ledLock();
  Adafruit_NeoPixel *s = STRIPS[idx];
  if (s) {
    uint32_t color = colorFromName(s, colorName);
    setAllPixels(s, color);
    s->show();
  }
  ledUnlock();
}

void WS2812B_setDrawerBrightness(uint8_t drawerId, uint8_t brightness) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return;
  uint8_t idx = drawerId - 1;
  
  g_brightness[idx] = brightness;
  if (stripEnabled(idx) && g_initialized[idx] && STRIPS[idx]) {
    ledLock();
    STRIPS[idx]->setBrightness(brightness);
    STRIPS[idx]->show();
    ledUnlock();
  }
}

void WS2812B_turnOffDrawer(uint8_t drawerId) {
  WS2812B_setDrawerColor(drawerId, 0);
}

void WS2812B_setMultipleDrawers(uint32_t drawerMask, uint32_t color) {
  for (uint8_t i = 0; i < LED_STRIP_COUNT; i++) {
    if (drawerMask & (1u << i)) {
      WS2812B_setDrawerColor(i + 1, color);
    }
  }
}

void WS2812B_turnOffMultipleDrawers(uint32_t drawerMask) {
  WS2812B_setMultipleDrawers(drawerMask, 0);
}

uint32_t WS2812B_getDrawerMask(uint8_t drawerId) {
  if (drawerId < 1 || drawerId > LED_STRIP_COUNT) return 0;
  return (1u << (drawerId - 1));
}

uint32_t WS2812B_getDrawerMaskRange(uint8_t startDrawer, uint8_t endDrawer) {
  if (startDrawer < 1) startDrawer = 1;
  if (endDrawer > LED_STRIP_COUNT) endDrawer = LED_STRIP_COUNT;
  if (startDrawer > endDrawer) {
    uint8_t temp = startDrawer;
    startDrawer = endDrawer;
    endDrawer = temp;
  }
  
  uint32_t mask = 0;
  for (uint8_t i = startDrawer; i <= endDrawer; i++) {
    mask |= WS2812B_getDrawerMask(i);
  }
  return mask;
}

uint32_t WS2812B_getAllDrawersMask() {
  return allMask();
}
