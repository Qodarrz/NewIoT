#ifndef SYSTEM_NET_H
#define SYSTEM_NET_H

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <ArduinoJson.h>
#include <strings.h>
#include <stdarg.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "Config.h"
#include "Drawer.h"
#include "MotorCommands.h"
#include "Solenoid.h"
#include "WS2812B.h"

#include <PubSubClient.h>  // ✅ Hanya gunakan PubSubClient untuk TCP
#include <ArduinoOTA.h>

extern Drawer *drawers[];
extern QueueHandle_t g_motorCommandQueue;

class CabinetNet {
private:
  WiFiServer telnetServer;
  WiFiClient telnetClient;
  WiFiClient espClient;
  PubSubClient _mqtt;
  SemaphoreHandle_t _mqttMutex = nullptr;


  String _clientId;
  String _topicCmd;
  String _topicLed;
  String _topicLock;
  String _otaHostname;

  bool _isTelnetStarted = false;
  unsigned long _lastMqttRetry = 0;
  const unsigned long MQTT_RETRY_MS = 10000;
  bool _otaStarted = false;
  uint8_t _lastOtaProgressPct = 0;

  void logf(const char *fmt, ...) {
    char buf[128];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    Serial.println(buf);
  }

#if OTA_ENABLED
  const char *otaErrorToString(ota_error_t err) {
    switch (err) {
    case OTA_AUTH_ERROR:
      return "auth failed";
    case OTA_BEGIN_ERROR:
      return "begin failed";
    case OTA_CONNECT_ERROR:
      return "connect failed";
    case OTA_RECEIVE_ERROR:
      return "receive failed";
    case OTA_END_ERROR:
      return "end failed";
    default:
      return "unknown";
    }
  }

  void setupOtaIfReady() {
    if (_otaStarted) return;
    if (WiFi.status() != WL_CONNECTED) return;

    _otaHostname = String(OTA_HOSTNAME_PREFIX) + "-" + CABINET_ID;
    ArduinoOTA.setPort(OTA_PORT);
    ArduinoOTA.setHostname(_otaHostname.c_str());
    if (strlen(OTA_PASSWORD) > 0) {
      ArduinoOTA.setPassword(OTA_PASSWORD);
    }

    ArduinoOTA.onStart([this]() {
      _lastOtaProgressPct = 0;
      logf("[OTA] Start");
    });

    ArduinoOTA.onProgress([this](unsigned int progress, unsigned int total) {
      if (total == 0) return;
      uint8_t pct = (uint8_t)((progress * 100U) / total);
      if (pct >= (uint8_t)(_lastOtaProgressPct + 10) || pct == 100) {
        _lastOtaProgressPct = pct;
        logf("[OTA] Progress: %u%%", pct);
      }
    });

    ArduinoOTA.onEnd([this]() { logf("[OTA] End. Rebooting..."); });

    ArduinoOTA.onError([this](ota_error_t err) {
      logf("[OTA] Error %d: %s", (int)err, otaErrorToString(err));
    });

    ArduinoOTA.begin();
    _otaStarted = true;
    logf("[OTA] Ready: host=%s port=%u", _otaHostname.c_str(), (unsigned)OTA_PORT);
  }
#else
  void setupOtaIfReady() {}
#endif

public:
  CabinetNet() : _mqtt(espClient) {}

  void setup() {
    _clientId = String("cabinet-") + CABINET_ID + "-" + String(ESP.getEfuseMac(), HEX);
    
    _topicCmd = String(TOPIC_ROOT) + CABINET_ID + "/motor";
    _topicLed = String(TOPIC_ROOT) + CABINET_ID + "/led";
    _topicLock = String(TOPIC_ROOT) + CABINET_ID + "/lock";

    Serial.println("\n=== NETWORK SETUP ===");
    Serial.print("Cabinet ID: ");
    Serial.println(CABINET_ID);
    Serial.print("Client ID: ");
    Serial.println(_clientId);
    Serial.print("Command Topic: ");
    Serial.println(_topicCmd);
    Serial.print("LED Topic: ");
    Serial.println(_topicLed);
    Serial.print("Lock Topic: ");
    Serial.println(_topicLock);

    // ✅ FIX: Setup MQTT - TIDAK ADA TYPO LAGI
    _mqtt.setServer(MQTT_TCP_HOST, MQTT_TCP_PORT);
    _mqtt.setBufferSize(1024);
    _mqtt.setKeepAlive(60);
    
    _mqtt.setCallback([this](char *topic, byte *payload, unsigned int length) {
      this->mqttCallback(topic, payload, length);
    });

    // Setup WiFi
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);
    
    // Static IP untuk Lemari B (Cabinet 002)
    IPAddress localIP(192, 168, 128, 101);
    IPAddress gateway(192, 168, 128, 1);
    IPAddress subnet(255, 255, 255, 0);
    IPAddress dns1(192, 168, 128, 1);
    IPAddress dns2(8, 8, 8, 8);
    
    if (WiFi.config(localIP, gateway, subnet, dns1, dns2)) {
      logf("[WiFi] Static IP: %s", localIP.toString().c_str());
    }
    
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    
    // Wait for WiFi
    int retries = 0;
    while (WiFi.status() != WL_CONNECTED && retries < 20) {
      delay(500);
      Serial.print(".");
      retries++;
    }
    
    if (WiFi.status() == WL_CONNECTED) {
      logf("\n[WiFi] Connected! IP: %s", WiFi.localIP().toString().c_str());
      logf("[WiFi] RSSI: %d dBm", WiFi.RSSI());
      setupOtaIfReady();
    } else {
      logf("\n[WiFi] Failed to connect!");
    }
    
    Serial.println("=== NETWORK READY ===\n");

    _mqttMutex = xSemaphoreCreateMutex();
if (_mqttMutex == nullptr) {
  Serial.println("[FATAL] Failed to create MQTT mutex");
}

  }

  void mqttCallback(char* topic, byte* payload, unsigned int length) {
    Serial.print("[MQTT] RX ");
    Serial.print(topic);
    Serial.print(": ");
    
    // Print payload (max 50 chars)
    for (unsigned int i = 0; i < length && i < 50; i++) {
      Serial.print((char)payload[i]);
    }
    if (length > 50) Serial.print("...");
    Serial.println();
    
    // Handle motor commands
    if (strcmp(topic, _topicCmd.c_str()) == 0) {
      handleMotorCommand(payload, length);
    }
    // Handle LED commands
    else if (strcmp(topic, _topicLed.c_str()) == 0) {
      if (length > 0) {
        WS2812B_handlePayload((const char*)payload, length);
      }
    }
    // Handle lock commands
    else if (strcmp(topic, _topicLock.c_str()) == 0) {
      if (length > 0) {
        Solenoid_handlePayload((const char*)payload, length);
      }
    }
  }

  void handleMotorCommand(byte* payload, unsigned int length) {
    StaticJsonDocument<256> doc;
    DeserializationError err = deserializeJson(doc, payload, length);
    
    if (err) {
      logf("[ERROR] JSON parse failed: %s", err.c_str());
      return;
    }
    
    int drawerId = doc["drawer"] | -1;
    const char* actionStr = doc["action"] | "";
    float weight = doc["weight"] | 10000.0f;
    
    // Drawer 1 & 2 untuk sertifikat (LED only)
    if (drawerId == 1 || drawerId == 2) {
      logf("[INFO] Drawer %d is LED only (sertifikat)", drawerId);
      return;
    }
    
    // Drawer 3-7 untuk motor
    if (drawerId < 3 || drawerId > 7) {
      logf("[ERROR] Invalid drawer ID: %d (must be 1-7)", drawerId);
      return;
    }
    
    DrawerAction action;
    if (strcasecmp(actionStr, "open") == 0) {
      action = DrawerAction::Open;
    } else if (strcasecmp(actionStr, "close") == 0) {
      action = DrawerAction::Close;
    } else if (strcasecmp(actionStr, "stop") == 0) {
      action = DrawerAction::Stop;
    } else {
      logf("[ERROR] Invalid action: %s", actionStr);
      return;
    }
    
    uint8_t arrayIdx = drawerId - 3; // 3->0, 4->1, 5->2, 6->3, 7->4
    logf("[INFO] Processing: drawer MQTT%d->array[%d], action=%s, weight=%.0fg", 
         drawerId, arrayIdx, actionStr, weight);
    
    // Enqueue command ke motor task
    if (g_motorCommandQueue && enqueueMotorCommand(arrayIdx, action, weight, 0)) {
      logf("[INFO] Command queued successfully");
    } else {
      logLine("[ERROR] Failed to queue motor command");
    }
  }

  void logLine(const char *msg) {
    Serial.println(msg);
    if (telnetClient && telnetClient.connected()) {
      telnetClient.println(msg);
    }
  }

  void loop() {
    setupOtaIfReady();
#if OTA_ENABLED
    if (_otaStarted) {
      ArduinoOTA.handle();
    }
#endif

    // Handle MQTT connection
    if (_mqttMutex && xSemaphoreTake(_mqttMutex, pdMS_TO_TICKS(200))) {
    if (!_mqtt.connected()) {
      unsigned long now = millis();
      if (now - _lastMqttRetry > MQTT_RETRY_MS) {
        _lastMqttRetry = now;
        
        Serial.print("[MQTT] Connecting to ");
        Serial.print(MQTT_TCP_HOST);
        Serial.print(":");
        Serial.print(MQTT_TCP_PORT);
        Serial.print("... ");
        
        if (_mqtt.connect(_clientId.c_str(), MQTT_USERNAME, MQTT_PASSWORD)) {
          Serial.println("Connected!");
          _mqtt.subscribe(_topicCmd.c_str());
          _mqtt.subscribe(_topicLed.c_str());
          _mqtt.subscribe(_topicLock.c_str());
          Serial.print("[MQTT] Subscribed: ");
          Serial.print(_topicCmd);
          Serial.print(", ");
          Serial.print(_topicLed);
          Serial.print(", ");
          Serial.println(_topicLock);
        } else {
          Serial.print("Failed, state=");
          Serial.println(_mqtt.state());
        }
      }
    } else {
      _mqtt.loop();
    }

  xSemaphoreGive(_mqttMutex);
}
    
    // Handle telnet
    if (!_isTelnetStarted && WiFi.status() == WL_CONNECTED) {
      telnetServer.begin();
      telnetServer.setNoDelay(true);
      _isTelnetStarted = true;
      Serial.println("[Telnet] Server started on port 23");
    }
    
    if (telnetServer.hasClient()) {
      if (!telnetClient || !telnetClient.connected()) {
        if (telnetClient) telnetClient.stop();
        telnetClient = telnetServer.available();
        telnetClient.println("=== ESP32 CABINET SYSTEM ===");
      } else {
        telnetServer.available().stop();
      }
    }
    
    delay(10);
  }

bool isMqttConnected() {
  if (!_mqttMutex) return false;
  if (!xSemaphoreTake(_mqttMutex, pdMS_TO_TICKS(50))) return false;

  bool ok = _mqtt.connected();
  xSemaphoreGive(_mqttMutex);
  return ok;
}


  void publishDrawerStatus(uint8_t arrayIdx, const char* state, uint8_t mqttDrawerId) {

  if (!_mqttMutex) return;
  if (!xSemaphoreTake(_mqttMutex, pdMS_TO_TICKS(200))) return;

  if (!_mqtt.connected()) {
    xSemaphoreGive(_mqttMutex);
    logf("[MQTT] Not connected, skipping publish");
    return;
  }

  String topic = String(TOPIC_ROOT) + CABINET_ID + "/drawer/" + String(mqttDrawerId) + "/status";

  String payload = "{\"state\":\"" + String(state) +
                   "\",\"cabinet\":\"" + CABINET_ID +
                   "\",\"drawer\":" + String(mqttDrawerId) +
                   ",\"timestamp\":" + String(millis()) + "}";

  logf("[MQTT] Publishing: topic=%s, payload=%s", topic.c_str(), payload.c_str());

  bool success = _mqtt.publish(topic.c_str(), payload.c_str(), true);

  xSemaphoreGive(_mqttMutex);

  if (success) {
    logf("[MQTT] ✅ Published: drawer %d -> %s", mqttDrawerId, state);
  } else {
    logf("[MQTT] ❌ Publish FAILED: drawer %d", mqttDrawerId);
  }
}

  void publishDrawerStatus(uint8_t arrayIdx, const char* state) {
    publishDrawerStatus(arrayIdx, state, arrayIdx + 3);
  }

 void publishHeartbeat() {

  if (!_mqttMutex) return;
  if (!xSemaphoreTake(_mqttMutex, pdMS_TO_TICKS(200))) return;

  if (!_mqtt.connected()) {
    xSemaphoreGive(_mqttMutex);
    return;
  }

  String topic = String(TOPIC_ROOT) + CABINET_ID + "/heartbeat";
  String payload = "{\"uptime\":" + String(millis()) + ",\"heap\":" +
                   String(ESP.getFreeHeap()) + "}";

  _mqtt.publish(topic.c_str(), payload.c_str());

  xSemaphoreGive(_mqttMutex);

  static unsigned long lastLog = 0;
  if (millis() - lastLog > 60000) {
    lastLog = millis();
    logf("[MQTT] Heartbeat sent (heap: %d)", ESP.getFreeHeap());
  }
}

};

#endif
