#pragma once

#if defined(STM32F103xB)
#include "stm32f1xx_hal.h"
#elif defined(STM32F411xE)
#include "stm32f4xx_hal.h"
#endif

#include "AlarmView.h"
#include "ClockView.h"
#include "DFPlayerMini.h"
#include "DigitalEncoder.h"
#include "FlipClockView.h"
#include "NeoPixel.h"
#include "SettingsView.h"
#include "StatusView.h"
#include "gfx.h"

#include "ESPComm.h"
#include "Timer.h"
#include "disk.h"
#include "main.h"

struct application {
  void (*config)(void);
  void (*init)(void);
  void (*run)(void);
};

extern const struct application Application;

// Config value getters (values loaded from CONFIG.TXT on boot)
const char* get_wifi_ssid(void);
const char* get_wifi_password(void);
