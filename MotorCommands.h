#pragma once

#include <Arduino.h>

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

#include "CabinetTypes.h"

// Command payload sent from the network/MQTT side to the motor-control task.
struct MotorCommand {
  uint8_t     drawerIdx; // 0..4
  DrawerAction action;
  float       weight;
};

// Queue handle is defined in the main sketch.
extern QueueHandle_t g_motorCommandQueue;

// Initialize queue (safe to call multiple times).
bool MotorCommands_init(size_t queueLen = 16);

// Enqueue a command (non-blocking by default).
bool enqueueMotorCommand(uint8_t drawerIdx, DrawerAction action, float weight,
                         TickType_t ticksToWait = 0);
