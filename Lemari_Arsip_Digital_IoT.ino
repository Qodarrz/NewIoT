#include "Buzzer.h"
#include "CabinetTypes.h"
#include "Config.h"
#include "Drawer.h"
#include "MotorCommands.h"
#include "Solenoid.h"
#include "SystemNet.h"
#include "WS2812B.h"
#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#ifndef POWER_STABILIZE_BEFORE_WIFI_MS
#define POWER_STABILIZE_BEFORE_WIFI_MS 0
#endif

// ============================================================
// Globals
// ============================================================

const uint8_t NUM_DRAWERS = 5;

// Array Pointer ke 5 Laci
Drawer *drawers[NUM_DRAWERS];

// Queue command dari MQTT -> Motor task
QueueHandle_t g_motorCommandQueue = nullptr;

// Limit switch interrupt flags
volatile bool g_limHitOpen[NUM_DRAWERS];
volatile bool g_limHitClose[NUM_DRAWERS];

// Manager Jaringan
CabinetNet network;

// Buzzer Warning System
Buzzer buzzer;

// ============================================================
// Motor command queue helpers (Definisi)
// ============================================================

bool MotorCommands_init(size_t queueLen) {
  if (g_motorCommandQueue)
    return true;
  g_motorCommandQueue = xQueueCreate(queueLen, sizeof(MotorCommand));
  return (g_motorCommandQueue != nullptr);
}

bool enqueueMotorCommand(uint8_t drawerIdx, DrawerAction action, float weight,
                         TickType_t ticksToWait) {
  if (!g_motorCommandQueue)
    return false;
  MotorCommand cmd{drawerIdx, action, weight};
  return (xQueueSend(g_motorCommandQueue, &cmd, ticksToWait) == pdTRUE);
}

// ============================================================
// Limit switch ISRs (Global, bukan member class)
// ============================================================

void IRAM_ATTR isrLimO0() { g_limHitOpen[0] = true; }
void IRAM_ATTR isrLimC0() { g_limHitClose[0] = true; }
void IRAM_ATTR isrLimO1() { g_limHitOpen[1] = true; }
void IRAM_ATTR isrLimC1() { g_limHitClose[1] = true; }
void IRAM_ATTR isrLimO2() { g_limHitOpen[2] = true; }
void IRAM_ATTR isrLimC2() { g_limHitClose[2] = true; }
void IRAM_ATTR isrLimO3() { g_limHitOpen[3] = true; }
void IRAM_ATTR isrLimC3() { g_limHitClose[3] = true; }
void IRAM_ATTR isrLimO4() { g_limHitOpen[4] = true; }
void IRAM_ATTR isrLimC4() { g_limHitClose[4] = true; }

void attachLimitInterrupts() {
  attachInterrupt(digitalPinToInterrupt(D1_LIM_O), isrLimO0, FALLING);
  attachInterrupt(digitalPinToInterrupt(D1_LIM_C), isrLimC0, FALLING);
  attachInterrupt(digitalPinToInterrupt(D2_LIM_O), isrLimO1, FALLING);
  attachInterrupt(digitalPinToInterrupt(D2_LIM_C), isrLimC1, FALLING);
  attachInterrupt(digitalPinToInterrupt(D3_LIM_O), isrLimO2, FALLING);
  attachInterrupt(digitalPinToInterrupt(D3_LIM_C), isrLimC2, FALLING);
  attachInterrupt(digitalPinToInterrupt(D4_LIM_O), isrLimO3, FALLING);
  attachInterrupt(digitalPinToInterrupt(D4_LIM_C), isrLimC3, FALLING);
  attachInterrupt(digitalPinToInterrupt(D5_LIM_O), isrLimO4, FALLING);
  attachInterrupt(digitalPinToInterrupt(D5_LIM_C), isrLimC4, FALLING);
}

// ============================================================
// Motor-control task dengan periodic status publish
// ============================================================

void motorTask(void *pv) {
  (void)pv;

  const TickType_t period = pdMS_TO_TICKS(10);
  TickType_t lastWake = xTaskGetTickCount();
  uint32_t lastStatusPublish = 0;
  uint32_t lastHeartbeat = 0;

  for (;;) {
    // Drain queue
    MotorCommand cmd;
    while (g_motorCommandQueue &&
           xQueueReceive(g_motorCommandQueue, &cmd, 0) == pdTRUE) {
      if (cmd.drawerIdx < NUM_DRAWERS && drawers[cmd.drawerIdx]) {
        drawers[cmd.drawerIdx]->execute(cmd.action, cmd.weight);
      }
    }

    // Update all drawers
    for (uint8_t i = 0; i < NUM_DRAWERS; i++) {
      if (drawers[i])
        drawers[i]->update();
    }

    uint32_t now = millis();

    // Heartbeat
    if (now - lastHeartbeat > 30000) {
      lastHeartbeat = now;
      network.publishHeartbeat();
    }

    vTaskDelayUntil(&lastWake, period);
  }
}

void setup() {
  delay(1000);
  Serial.begin(115200);
  Serial.println("=== ESP32 CABINET SYSTEM ===");
  Serial.println("Cabinet ID: " + String(CABINET_ID));

  // 1. Setup Master Enable pin
  pinMode(PIN_MASTER_ENABLE, OUTPUT);
  digitalWrite(PIN_MASTER_ENABLE, LOW);

  // 2. Init motor command queue
  if (!MotorCommands_init(16)) {
    Serial.println("[FATAL] Motor command queue allocation failed!");
  }

  // 3. Instansiasi Laci dengan callback
  drawers[0] = new Drawer("D1", D1_LPWM, D1_RPWM, D1_LIM_O, D1_LIM_C);
  drawers[1] = new Drawer("D2", D2_LPWM, D2_RPWM, D2_LIM_O, D2_LIM_C);
  drawers[2] = new Drawer("D3", D3_LPWM, D3_RPWM, D3_LIM_O, D3_LIM_C);
  drawers[3] = new Drawer("D4", D4_LPWM, D4_RPWM, D4_LIM_O, D4_LIM_C);
  drawers[4] = new Drawer("D5", D5_LPWM, D5_RPWM, D5_LIM_O, D5_LIM_C);

  // Mapping table untuk debug
  Serial.println("=== DRAWER MAPPING TABLE ===");
  Serial.println("MQTT Drawer ID -> Physical Drawer");
  Serial.println("3 -> D1 (Laci 1)");
  Serial.println("4 -> D2 (Laci 2)");
  Serial.println("5 -> D3 (Laci 3)");
  Serial.println("6 -> D4 (Laci 4)");
  Serial.println("7 -> D5 (Laci 5)");
  Serial.println("1,2 -> Sertifikat (LED Only)");
  Serial.println("============================");

  for (uint8_t i = 0; i < NUM_DRAWERS; i++) {
    drawers[i]->begin();
    drawers[i]->setLimitFlags(&g_limHitOpen[i], &g_limHitClose[i]);

    // SET INDEX DAN CALLBACK
    drawers[i]->setIndex(i);
    drawers[i]->setStatusCallback(
        [&network, i](uint8_t idx, const char *state) {
          uint8_t mqttDrawerId = idx + 3;
          network.publishDrawerStatus(idx, state, mqttDrawerId);
        });

    delay(50);
  }

  // 4. Attach limit-switch interrupts
  attachLimitInterrupts();

  // 5. Init Peripherals
  Solenoid_begin();
  buzzer.begin();

  // 6. WS2812B Startup "Homing" Animation
  WS2812B_begin();
  WS2812B_startHomingTask();

  if (POWER_STABILIZE_BEFORE_WIFI_MS > 0) {
    Serial.println("[POWER] Waiting for voltage stabilization...");
    delay(POWER_STABILIZE_BEFORE_WIFI_MS);
  }

  // 7. Setup Network
  network.setup();

  // 8. Enable motors
  digitalWrite(PIN_MASTER_ENABLE, HIGH);

  // 9. Start motor task di Core 1
  xTaskCreatePinnedToCore(motorTask, "motorTask", 8192, nullptr, 3, nullptr, 1);

  Serial.println("=== SYSTEM READY ===");
}

void loop() {
  network.loop();

  // Update Buzzer based on connection state
  buzzer.update(WiFi.status() == WL_CONNECTED, network.isMqttConnected());

  // HANDLE SERIAL COMMANDS FOR TESTING
  if (Serial.available() > 0) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    if (cmd.equalsIgnoreCase("testwifi")) {
      buzzer.testWifi();
    } else if (cmd.equalsIgnoreCase("testmqtt")) {
      buzzer.testMqtt();
    } else if (cmd.equalsIgnoreCase("stoptest")) {
      buzzer.stopTest();
    }
  }

  delay(1);

  // PERIODIC SYSTEM STATUS MONITOR
  static unsigned long lastStatus = 0;
  if (millis() - lastStatus > 60000) {
    lastStatus = millis();

    unsigned long upSeconds = millis() / 1000;
    unsigned long upMinutes = upSeconds / 60;
    unsigned long upHours = upMinutes / 60;

    Serial.print("[SYSTEM] Uptime: ");
    Serial.print(upHours);
    Serial.print("h ");
    Serial.print(upMinutes % 60);
    Serial.print("m ");
    Serial.print(upSeconds % 60);
    Serial.print("s | ");

    if (WiFi.status() == WL_CONNECTED) {
      Serial.print("WiFi: OK (");
      Serial.print(WiFi.RSSI());
      Serial.print("dBm) | ");
    } else {
      Serial.print("WiFi: DISCONNECTED | ");
    }

    if (network.isMqttConnected()) {
      Serial.print("MQTT: CONNECTED | ");
    } else {
      Serial.print("MQTT: DISCONNECTED | ");
    }

    Serial.print("Drawers: ");
    for (uint8_t i = 0; i < NUM_DRAWERS; i++) {
      if (drawers[i]) {
        Serial.print(drawers[i]->getStateString());
        if (i < NUM_DRAWERS - 1)
          Serial.print(",");
      }
    }
    Serial.print(" | ");

    Serial.print("Heap: ");
    Serial.print(ESP.getFreeHeap());
    Serial.println(" bytes");
  }
}