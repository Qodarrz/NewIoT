#ifndef WS2812B_H
#define WS2812B_H

#include <Arduino.h>

// Inisialisasi strip WS2812B
void WS2812B_begin();

// Homing animation
void WS2812B_runHoming();
void WS2812B_startHomingTask();
bool WS2812B_isHomingActive();

// Handle payload untuk semua drawer (broadcast)
void WS2812B_handlePayload(const char *payload, unsigned int length);

// Handle payload untuk SPECIFIC drawer (1-7 SEMUA, TIDAK HANYA 1-5)
void WS2812B_handlePayloadDrawer(uint8_t drawerId, const char *payload, unsigned int length);

// ===== FUNGSI BARU UNTUK DRAWER 1-7 =====
// Kontrol LED untuk drawer 1-7 SEMUA
void WS2812B_setDrawerColor(uint8_t drawerId, uint32_t color);
void WS2812B_setDrawerColorByName(uint8_t drawerId, const char* colorName);
void WS2812B_setDrawerBrightness(uint8_t drawerId, uint8_t brightness);
void WS2812B_turnOffDrawer(uint8_t drawerId);

// Kontrol multiple drawer dengan mask (bitmask: bit 0 = drawer 1, bit 1 = drawer 2, dst)
void WS2812B_setMultipleDrawers(uint32_t drawerMask, uint32_t color);
void WS2812B_turnOffMultipleDrawers(uint32_t drawerMask);

// Helper untuk mendapatkan drawer mask
uint32_t WS2812B_getDrawerMask(uint8_t drawerId); // single drawer
uint32_t WS2812B_getDrawerMaskRange(uint8_t startDrawer, uint8_t endDrawer); // range drawer
uint32_t WS2812B_getAllDrawersMask(); // semua 7 drawer

#endif // WS2812B_H