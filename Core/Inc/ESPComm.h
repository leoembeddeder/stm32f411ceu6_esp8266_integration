#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "LOGGER.h"
#include "stm32f4xx_hal.h"

// Response data structures
typedef struct {
  uint8_t hour;
  uint8_t minute;
  uint8_t second;
  uint16_t year;
  uint8_t month;
  uint8_t day;
  bool valid;
} esp_time_t;

typedef struct {
  int16_t temp_f;
  char condition[32];
  uint8_t humidity;
  uint8_t precip_chance;  // 0-100 percentage
  bool valid;
} esp_weather_t;

typedef struct {
  char symbol[8];
  float price;
  bool valid;
} esp_stock_t;

typedef struct {
  bool connected;
  bool connecting;
  char ip_address[16];
  int8_t rssi;
  bool valid;
} esp_status_t;

// Callback function types
typedef void (*esp_status_callback_t)(esp_status_t* status);
typedef void (*esp_time_callback_t)(esp_time_t* time);
typedef void (*esp_weather_callback_t)(esp_weather_t* weather);
typedef void (*esp_stock_callback_t)(esp_stock_t* stock);
typedef void (*esp_error_callback_t)(const char* error);

// Process incoming data (call regularly from main loop)
void esp_comm_process(void);

struct espcomm {
  void (*init)(UART_HandleTypeDef*);
  bool (*set_wifi)(const char*, const char*);
  bool (*set_weather_api_key)(const char*);
  bool (*set_weather_location)(const char*, const char*);
  bool (*request_time)(esp_time_callback_t);
  bool (*request_weather)(esp_weather_callback_t);
  bool (*request_stock)(const char*, esp_stock_callback_t);
  bool (*request_status)(esp_status_callback_t);
  void (*set_error_callback)(esp_error_callback_t);
  void (*uart_irq_handler)(void);
  void (*process)(void);
};
extern const struct espcomm ESPComm;