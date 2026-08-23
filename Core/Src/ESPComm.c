// DMA-based version of ESP communication
// To use this instead of esp_comm.c:
// 1. Remove esp_comm.c from build
// 2. Rename this to esp_comm.c
// 3. Configure DMA in CubeMX as per ESP_README.md

#include "ESPComm.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// RX buffer for DMA (circular)
#define ESP_RX_BUFFER_SIZE 512
static uint8_t esp_rx_buffer[ESP_RX_BUFFER_SIZE];
static uint16_t esp_rx_old_pos = 0;

// Message parsing buffer
#define ESP_MSG_BUFFER_SIZE 512
static char esp_msg_buffer[ESP_MSG_BUFFER_SIZE];
static bool esp_message_ready = false;

// TX buffer (large enough for private key ~1800 bytes)
#define ESP_TX_BUFFER_SIZE 2048
static char esp_tx_buffer[ESP_TX_BUFFER_SIZE];
static bool esp_tx_busy = false;

// Command queue - use smaller buffer for normal commands to save RAM
#define ESP_CMD_QUEUE_SIZE 8
#define ESP_CMD_QUEUE_ITEM_SIZE 384
static char esp_cmd_queue[ESP_CMD_QUEUE_SIZE][ESP_CMD_QUEUE_ITEM_SIZE];
static uint8_t esp_cmd_queue_head = 0;
static uint8_t esp_cmd_queue_tail = 0;
static uint8_t esp_cmd_queue_count = 0;

// UART handle
static UART_HandleTypeDef* esp_uart = NULL;

// Last received data
static esp_time_t last_time = {0};
static esp_weather_t last_weather = {0};
static esp_stock_t last_stock = {0};
static esp_status_t last_status = {0};

// Callbacks
static esp_time_callback_t time_callback = NULL;
static esp_weather_callback_t weather_callback = NULL;
static esp_stock_callback_t stock_callback = NULL;
static esp_status_callback_t status_callback = NULL;
static esp_error_callback_t error_callback = NULL;

// Internal functions
static bool esp_queue_command(const char* cmd);
static void esp_send_next_command(void);
static void esp_parse_response(const char* response);
static void esp_parse_time(const char* data);
static void esp_parse_weather(const char* data);
static void esp_parse_stock(const char* data);
static void esp_parse_status(const char* data);
static void esp_process_dma_buffer(void);

// Public API functions
void esp_comm_init(UART_HandleTypeDef* huart) {
  esp_uart = huart;
  esp_rx_old_pos = 0;
  esp_message_ready = false;
  esp_tx_busy = false;
  esp_cmd_queue_head = 0;
  esp_cmd_queue_tail = 0;
  esp_cmd_queue_count = 0;

  // Enable UART idle line interrupt
  SET_BIT(esp_uart->Instance->CR1, USART_CR1_IDLEIE);

  // Start DMA reception in circular mode
  HAL_UART_Receive_DMA(esp_uart, esp_rx_buffer, ESP_RX_BUFFER_SIZE);
}

// Internal implementation
static bool esp_queue_command(const char* cmd) {
  size_t cmd_len = strlen(cmd);

  // Large command - wait for queue to drain, then send directly
  if (cmd_len >= ESP_CMD_QUEUE_ITEM_SIZE) {
    // Wait for queue to empty and TX to complete
    while (esp_tx_busy || esp_cmd_queue_count > 0) {
      // Busy wait - acceptable for one-time setup
    }
    // Send directly
    esp_tx_busy = true;
    strncpy(esp_tx_buffer, cmd, ESP_TX_BUFFER_SIZE - 1);
    esp_tx_buffer[ESP_TX_BUFFER_SIZE - 1] = '\0';
    HAL_UART_Transmit_DMA(esp_uart, (uint8_t*)esp_tx_buffer, strlen(esp_tx_buffer));
    return true;
  }

  // Normal command - queue it
  if (esp_cmd_queue_count >= ESP_CMD_QUEUE_SIZE) {
    return false;  // Queue full
  }

  // Copy command to queue
  strncpy(esp_cmd_queue[esp_cmd_queue_tail], cmd, ESP_CMD_QUEUE_ITEM_SIZE - 1);
  esp_cmd_queue[esp_cmd_queue_tail][ESP_CMD_QUEUE_ITEM_SIZE - 1] = '\0';
  esp_cmd_queue_tail = (esp_cmd_queue_tail + 1) % ESP_CMD_QUEUE_SIZE;
  esp_cmd_queue_count++;

  // If not currently transmitting, start sending
  if (!esp_tx_busy) {
    esp_send_next_command();
  }

  return true;
}

static void esp_send_next_command(void) {
  if (esp_cmd_queue_count == 0) {
    return;  // Queue empty
  }

  // Get command from head of queue
  const char* cmd = esp_cmd_queue[esp_cmd_queue_head];
  esp_cmd_queue_head = (esp_cmd_queue_head + 1) % ESP_CMD_QUEUE_SIZE;
  esp_cmd_queue_count--;

  // Send via DMA
  esp_tx_busy = true;
  strncpy(esp_tx_buffer, cmd, ESP_TX_BUFFER_SIZE - 1);
  esp_tx_buffer[ESP_TX_BUFFER_SIZE - 1] = '\0';
  HAL_UART_Transmit_DMA(esp_uart, (uint8_t*)esp_tx_buffer, strlen(esp_tx_buffer));
}

static void esp_process_dma_buffer(void) {
  // Get current DMA position
  uint16_t pos = ESP_RX_BUFFER_SIZE - __HAL_DMA_GET_COUNTER(esp_uart->hdmarx);

  if (pos == esp_rx_old_pos) {
    return;  // No new data
  }

  // Extract data between old_pos and pos
  static uint16_t msg_index = 0;

  if (pos > esp_rx_old_pos) {
    // Linear copy
    for (uint16_t i = esp_rx_old_pos; i < pos; i++) {
      if (esp_rx_buffer[i] == '\n') {
        // Message complete
        esp_msg_buffer[msg_index] = '\0';
        esp_message_ready = true;
        msg_index = 0;
      } else if (esp_rx_buffer[i] != '\r' && msg_index < ESP_MSG_BUFFER_SIZE - 1) {
        esp_msg_buffer[msg_index++] = esp_rx_buffer[i];
      }
    }
  } else {
    // Wrap-around copy
    for (uint16_t i = esp_rx_old_pos; i < ESP_RX_BUFFER_SIZE; i++) {
      if (esp_rx_buffer[i] == '\n') {
        esp_msg_buffer[msg_index] = '\0';
        esp_message_ready = true;
        msg_index = 0;
      } else if (esp_rx_buffer[i] != '\r' && msg_index < ESP_MSG_BUFFER_SIZE - 1) {
        esp_msg_buffer[msg_index++] = esp_rx_buffer[i];
      }
    }
    for (uint16_t i = 0; i < pos; i++) {
      if (esp_rx_buffer[i] == '\n') {
        esp_msg_buffer[msg_index] = '\0';
        esp_message_ready = true;
        msg_index = 0;
      } else if (esp_rx_buffer[i] != '\r' && msg_index < ESP_MSG_BUFFER_SIZE - 1) {
        esp_msg_buffer[msg_index++] = esp_rx_buffer[i];
      }
    }
  }

  esp_rx_old_pos = pos;
}

static void esp_parse_response(const char* response) {
  if (strncmp(response, "TIME:", 5) == 0) {
    esp_parse_time(response + 5);
  } else if (strncmp(response, "WEATHER:", 8) == 0) {
    esp_parse_weather(response + 8);
  } else if (strncmp(response, "STOCK:", 6) == 0) {
    esp_parse_stock(response + 6);
  } else if (strncmp(response, "STATUS:", 7) == 0) {
    esp_parse_status(response + 7);
  } else if (strncmp(response, "ERROR:", 6) == 0) {
    if (error_callback) {
      error_callback(response + 6);
    }
  }
  // "OK" response is acknowledged but no action needed
}

static void esp_parse_time(const char* data) {
  esp_time_t time = {0};

  int year, month, day, hour, minute, second;
  if (sscanf(data, "%d-%d-%dT%d:%d:%dZ", &year, &month, &day, &hour, &minute, &second) == 6) {
    time.year = year;
    time.month = month;
    time.day = day;
    time.hour = hour;
    time.minute = minute;
    time.second = second;
    time.valid = true;

    last_time = time;

    if (time_callback) {
      time_callback(&time);
    }
  } else {
    last_time.valid = false;
  }
}

static void esp_parse_weather(const char* data) {
  esp_weather_t weather = {0};

  int temp_f, temp_c, humidity, precip_chance;
  char condition[32];

  // Try new format with precip_chance first
  if (sscanf(data, "%d,%d,%31[^,],%d,%d", &temp_f, &temp_c, condition, &humidity, &precip_chance) == 5) {
    weather.temp_f = temp_f;
    strncpy(weather.condition, condition, sizeof(weather.condition) - 1);
    weather.condition[sizeof(weather.condition) - 1] = '\0';
    weather.humidity = humidity;
    weather.precip_chance = (uint8_t)precip_chance;
    weather.valid = true;

    last_weather = weather;

    if (weather_callback) {
      weather_callback(&weather);
    }
  // Fall back to old format without precip_chance
  } else if (sscanf(data, "%d,%d,%31[^,],%d", &temp_f, &temp_c, condition, &humidity) == 4) {
    weather.temp_f = temp_f;
    strncpy(weather.condition, condition, sizeof(weather.condition) - 1);
    weather.condition[sizeof(weather.condition) - 1] = '\0';
    weather.humidity = humidity;
    weather.precip_chance = 0;
    weather.valid = true;

    last_weather = weather;

    if (weather_callback) {
      weather_callback(&weather);
    }
  } else {
    last_weather.valid = false;
  }
}

static void esp_parse_stock(const char* data) {
  esp_stock_t stock = {0};

  char symbol[8];
  float price;

  if (sscanf(data, "%7[^:]:%f", symbol, &price) == 2) {
    strncpy(stock.symbol, symbol, sizeof(stock.symbol) - 1);
    stock.symbol[sizeof(stock.symbol) - 1] = '\0';
    stock.price = price;
    stock.valid = true;

    last_stock = stock;

    if (stock_callback) {
      stock_callback(&stock);
    }
  } else {
    last_stock.valid = false;
  }
}

static void esp_parse_status(const char* data) {
  esp_status_t status = {0};

  if (strncmp(data, "CONNECTED,", 10) == 0) {
    status.connected = true;
    status.connecting = false;

    // Parse IP and RSSI: "192.168.1.100,-50"
    char ip[16];
    int rssi;
    int parsed = sscanf(data + 10, "%15[^,],%d", ip, &rssi);
    if (parsed >= 1) {
      strncpy(status.ip_address, ip, sizeof(status.ip_address) - 1);
      status.ip_address[sizeof(status.ip_address) - 1] = '\0';
    }
    if (parsed >= 2) {
      status.rssi = (int8_t)rssi;
    }
    status.valid = true;
  } else if (strncmp(data, "CONNECTING", 10) == 0) {
    status.connected = false;
    status.connecting = true;
    status.ip_address[0] = '\0';
    status.rssi = 0;
    status.valid = true;
  } else if (strncmp(data, "DISCONNECTED", 12) == 0) {
    status.connected = false;
    status.connecting = false;
    status.ip_address[0] = '\0';
    status.rssi = 0;
    status.valid = true;
  } else {
    status.valid = false;
  }

  last_status = status;

  if (status_callback && status.valid) {
    status_callback(&status);
  }
}

//
// refactoring starts here!!!
//
static void init(UART_HandleTypeDef* huart) {
  esp_uart = huart;
  esp_rx_old_pos = 0;
  esp_message_ready = false;
  esp_tx_busy = false;
  esp_cmd_queue_head = 0;
  esp_cmd_queue_tail = 0;
  esp_cmd_queue_count = 0;

  // Enable UART idle line interrupt
  SET_BIT(esp_uart->Instance->CR1, USART_CR1_IDLEIE);

  // Start DMA reception in circular mode
  HAL_UART_Receive_DMA(esp_uart, esp_rx_buffer, ESP_RX_BUFFER_SIZE);
}
static bool set_wifi(const char* ssid, const char* password) {
  if (!ssid || !password) {
    return false;
  }
  char cmd[ESP_TX_BUFFER_SIZE];
  snprintf(cmd, ESP_TX_BUFFER_SIZE, "WIFI:%s,%s\n", ssid, password);
  return esp_queue_command(cmd);
}

static bool set_weather_api_key(const char* api_key) {
  if (!api_key) {
    return false;
  }
  char cmd[ESP_TX_BUFFER_SIZE];
  snprintf(cmd, ESP_TX_BUFFER_SIZE, "SET_WEATHER_API_KEY:%s\n", api_key);
  return esp_queue_command(cmd);
}

static bool set_weather_location(const char* city, const char* country) {
  if (!city || !country) {
    return false;
  }
  char cmd[ESP_TX_BUFFER_SIZE];
  snprintf(cmd, ESP_TX_BUFFER_SIZE, "SET_WEATHER_LOCATION:%s,%s\n", city, country);
  return esp_queue_command(cmd);
}

static bool request_time(esp_time_callback_t callback) {
  if (callback) {
    time_callback = callback;
  } else {
    return false;
  }
  return esp_queue_command("TIME\n");
}

static bool request_weather(esp_weather_callback_t callback) {
  if (callback) {
    weather_callback = callback;
  } else {
    return false;
  }
  return esp_queue_command("WEATHER\n");
}

static bool request_stock(const char* symbol, esp_stock_callback_t callback) {
  if (callback) {
    stock_callback = callback;
  } else {
    return false;
  }
  if (!symbol) {
    return false;
  }
  char cmd[ESP_TX_BUFFER_SIZE];
  snprintf(cmd, ESP_TX_BUFFER_SIZE, "STOCK:%s\n", symbol);
  return esp_queue_command(cmd);
}

static bool request_status(esp_status_callback_t callback) {
  if (callback) {
    status_callback = callback;
  } else {
    return false;
  }
  return esp_queue_command("STATUS\n");
}

static void set_error_callback(esp_error_callback_t callback) {
  error_callback = callback;
}

void process(void) {
  // Process DMA buffer for complete messages
  esp_process_dma_buffer();

  // Parse if message ready
  if (esp_message_ready) {
    esp_parse_response(esp_msg_buffer);
    esp_message_ready = false;
  }
}

// Helper function to be called from USART2_IRQHandler in stm32f4xx_it.c
static void uart_irq_handler(void) {
  // Handle UART idle line interrupt
  if (esp_uart && READ_BIT(esp_uart->Instance->SR, USART_SR_IDLE)) {
    // Clear idle flag by reading SR then DR
    (void)esp_uart->Instance->SR;
    (void)esp_uart->Instance->DR;

    // Process any pending data
    esp_process_dma_buffer();
  }
}

void HAL_UART_TxCpltCallback(UART_HandleTypeDef* huart) {
  if (huart == esp_uart) {
    esp_tx_busy = false;
    // Send next queued command if any
    esp_send_next_command();
  }
}

void HAL_UART_ErrorCallback(UART_HandleTypeDef* huart) {
  if (huart == esp_uart) {
    // Handle error - DMA should keep running
    esp_rx_old_pos = 0;
  }
}
const struct espcomm ESPComm = {
    .init = init,
    .set_wifi = set_wifi,
    .set_weather_api_key = set_weather_api_key,
    .set_weather_location = set_weather_location,
    .request_time = request_time,
    .request_weather = request_weather,
    .request_stock = request_stock,
    .request_status = request_status,
    .set_error_callback = set_error_callback,
    .uart_irq_handler = uart_irq_handler,
    .process = process,
};
