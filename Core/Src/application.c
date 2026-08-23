#include "application.h"
#include <stdio.h>
#include "DateHelper.h"

static View* clock_view;
static View* flip_clock_view;
static View* status_view;
static View* alarm_view;
static View* settings_view;
static bool boot_complete = false;
struct DigitalEncoderValue old_encoder_value;

// AlarmView editing state
static bool alarm_view_active = false;
// SettingsView editing state
static bool settings_view_active = false;
extern TIM_HandleTypeDef htim1;
extern TIM_HandleTypeDef htim2;
extern TIM_HandleTypeDef htim3;
extern SPI_HandleTypeDef hspi2;
extern UART_HandleTypeDef huart2;
extern RTC_HandleTypeDef hrtc;
#define DATA_SIZE 32
uint8_t RX_Data[DATA_SIZE] = {0};

#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))

#define MAX_VIEWS 1
static View* views[MAX_VIEWS];
size_t VIEW_COUNT = ARRAY_SIZE(views);
size_t CURRENT_VIEW = 0;

// Move forward with wrap-around
View* next_view(View* const views[], size_t count, size_t* index) {
  *index = (*index + 1) % count;
  return views[*index];
}

// Move backward with wrap-around
View* prev_view(View* const views[], size_t count, size_t* index) {
  *index = (*index + count - 1) % count;
  return views[*index];
}
View* get_current_view(void) {
  return views[CURRENT_VIEW];
}
// Configuration storage
#define MAX_SSID_LEN 64
#define MAX_PASSWORD_LEN 128
#define MAX_API_KEY_LEN 64
#define MAX_CITY_LEN 64
#define MAX_COUNTRY_LEN 8

static char wifi_ssid[MAX_SSID_LEN];
static char wifi_password[MAX_PASSWORD_LEN];
static char openweather_api_key[MAX_API_KEY_LEN];
static char weather_city[MAX_CITY_LEN];
static char weather_country[MAX_COUNTRY_LEN];

// WIFI_SSID
bool wifi_ssid_validator(u8 str[]) {
  return strlen((char*)str) > 0 && strlen((char*)str) < MAX_SSID_LEN;
}
void wifi_ssid_updater(u8 str[]) {
  strncpy(wifi_ssid, (char*)str, MAX_SSID_LEN - 1);
  wifi_ssid[MAX_SSID_LEN - 1] = '\0';
}
void wifi_ssid_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "WIFI_SSID=%s", wifi_ssid);
}

// WIFI_PASSWORD
bool wifi_password_validator(u8 str[]) {
  return strlen((char*)str) < MAX_PASSWORD_LEN;
}
void wifi_password_updater(u8 str[]) {
  strncpy(wifi_password, (char*)str, MAX_PASSWORD_LEN - 1);
  wifi_password[MAX_PASSWORD_LEN - 1] = '\0';
}
void wifi_password_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "WIFI_PASSWORD=%s", wifi_password);
}

// OPENWEATHER_API_KEY
bool openweather_api_key_validator(u8 str[]) {
  return strlen((char*)str) < MAX_API_KEY_LEN;
}
void openweather_api_key_updater(u8 str[]) {
  strncpy(openweather_api_key, (char*)str, MAX_API_KEY_LEN - 1);
  openweather_api_key[MAX_API_KEY_LEN - 1] = '\0';
}
void openweather_api_key_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "OPENWEATHER_API_KEY=%s", openweather_api_key);
}

// WEATHER_CITY
bool weather_city_validator(u8 str[]) {
  return strlen((char*)str) < MAX_CITY_LEN;
}
void weather_city_updater(u8 str[]) {
  strncpy(weather_city, (char*)str, MAX_CITY_LEN - 1);
  weather_city[MAX_CITY_LEN - 1] = '\0';
}
void weather_city_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "WEATHER_CITY=%s", weather_city);
}

// WEATHER_COUNTRY
bool weather_country_validator(u8 str[]) {
  return strlen((char*)str) < MAX_COUNTRY_LEN;
}
void weather_country_updater(u8 str[]) {
  strncpy(weather_country, (char*)str, MAX_COUNTRY_LEN - 1);
  weather_country[MAX_COUNTRY_LEN - 1] = '\0';
}
void weather_country_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "WEATHER_COUNTRY=%s", weather_country);
}

// ALARM: hour(0-23),minute(0-59),enabled(0/1) - bridges to AlarmView's own state
bool alarm_validator(u8 str[]) {
  int hour, minute, enabled;
  if (sscanf((char*)str, "%d,%d,%d", &hour, &minute, &enabled) != 3) return false;
  return hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59 && (enabled == 0 || enabled == 1);
}
void alarm_updater(u8 str[]) {
  int hour, minute, enabled;
  if (sscanf((char*)str, "%d,%d,%d", &hour, &minute, &enabled) == 3) {
    AlarmView.set_alarm_hour((uint8_t)hour);
    AlarmView.set_alarm_minute((uint8_t)minute);
    AlarmView.set_enabled(enabled != 0);
  }
}
void alarm_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "ALARM=%d,%d,%d", AlarmView.get_alarm_hour(), AlarmView.get_alarm_minute(),
           AlarmView.is_enabled() ? 1 : 0);
}

// APP_SETTINGS: led_brightness(0-255),lcd_brightness(0-255),alarm_pattern(0-8),volume(0-30)
// bridges to SettingsView's own state
bool app_settings_validator(u8 str[]) {
  int led, lcd, pattern, vol;
  if (sscanf((char*)str, "%d,%d,%d,%d", &led, &lcd, &pattern, &vol) != 4) return false;
  return led >= 0 && led <= 255 && lcd >= 0 && lcd <= 255 && pattern >= 0 && pattern < ALARM_PATTERN_COUNT &&
         vol >= 0 && vol <= DFPLAYER_MAX_VOLUME;
}
void app_settings_updater(u8 str[]) {
  int led, lcd, pattern, vol;
  if (sscanf((char*)str, "%d,%d,%d,%d", &led, &lcd, &pattern, &vol) == 4) {
    SettingsView.set_brightness((uint8_t)led);
    SettingsView.set_lcd_brightness((uint8_t)lcd);
    SettingsView.set_alarm_pattern((neopixel_alarm_pattern_t)pattern);
    SettingsView.set_volume((uint8_t)vol);
  }
}
void app_settings_printer(char* buffer, size_t buffer_size) {
  snprintf(buffer, buffer_size, "APP_SETTINGS=%d,%d,%d,%d", SettingsView.get_brightness(),
           SettingsView.get_lcd_brightness(), SettingsView.get_alarm_pattern(), SettingsView.get_volume());
}

static void config() {
  Disk.register_entry("WIFI_SSID", "", "#WiFi network name", &wifi_ssid_validator, &wifi_ssid_updater,
                      &wifi_ssid_printer);
  Disk.register_entry("WIFI_PASSWORD", "", "#WiFi password", &wifi_password_validator, &wifi_password_updater,
                      &wifi_password_printer);
  Disk.register_entry("OPENWEATHER_API_KEY", "", "#OpenWeather API key", &openweather_api_key_validator,
                      &openweather_api_key_updater, &openweather_api_key_printer);
  Disk.register_entry("WEATHER_CITY", "", "#Weather city name", &weather_city_validator, &weather_city_updater,
                      &weather_city_printer);
  Disk.register_entry("WEATHER_COUNTRY", "", "#Weather country code", &weather_country_validator,
                      &weather_country_updater, &weather_country_printer);
  Disk.register_entry("ALARM", "7,0,0", "#Alarm hour(0-23),minute(0-59),enabled(0/1)", &alarm_validator,
                      &alarm_updater, &alarm_printer);
  Disk.register_entry("APP_SETTINGS", "200,182,0,28", "#LED bright,LCD bright,pattern(0-8),volume(0-30)",
                      &app_settings_validator, &app_settings_updater, &app_settings_printer);
  Disk.init();
}

static bool ESP_READY = false;
// this is kinda awkward, but basically you need to wrap the callbacks for all the async
// functions so they can be properly invoked by the timer lib
// since it needs to be able to pass it's own callback as well
static void on_esp_time_received(esp_time_t* time);
static void on_esp_weather_received(esp_weather_t* weather);
static void on_esp_status_received(esp_status_t* status);
static void request_weather_and_time_cb(void);
static void on_esp_error(const char* error);

// Retry delay in milliseconds
#define ESP_RETRY_DELAY 3000
static void on_esp_status_received_cb(void) {
  ESPComm.request_status(on_esp_status_received);
}
static void retry_time_cb(void) {
  app_log_debug("Retrying time request...");
  ESPComm.request_time(on_esp_time_received);
}
static void retry_weather_cb(void) {
  app_log_debug("Retrying weather request...");
  ESPComm.request_weather(on_esp_weather_received);
}
static void request_weather_and_time_cb(void) {
  // Request time first, then weather callback will be triggered after time
  ESPComm.request_time(on_esp_time_received);
}

// Re-send all configuration to ESP8266 (called after ESP reset)
static void send_esp_config(void) {
  app_log_debug("Re-sending ESP configuration...");
  // No delays between these: ESPComm queues commands and drains them one at a
  // time via the UART DMA-complete callback, so order is preserved without
  // blocking. This can run from the Timer-ISR retry path (on_esp_error), where
  // HAL_Delay would deadlock waiting on a SysTick that can't preempt it.
  ESPComm.set_wifi(wifi_ssid, wifi_password);
  ESPComm.set_weather_api_key(openweather_api_key);
  ESPComm.set_weather_location(weather_city, weather_country);
  ESPComm.request_status(on_esp_status_received);
}
static void send_esp_config_cb(void) {
  send_esp_config();
}
static void on_esp_error(const char* error) {
  app_log_error("ESP error: %s", error);

  // ESP8266 WiFi connection failed - likely reset and lost config, re-send it
  if (strstr(error, "WIFI_CONNECT_FAILED") != NULL) {
    app_log_debug("ESP8266 WiFi failed, re-sending configuration...");
    // Reset boot state to show status view again
    boot_complete = false;
    ESP_READY = false;
    StatusView.set_wifi_state(BOOT_PHASE_IN_PROGRESS);
    StatusView.set_time_state(BOOT_PHASE_PENDING);
    StatusView.set_weather_state(BOOT_PHASE_PENDING);
    // Small delay before sending config
    Timer.in(500, send_esp_config_cb);
    return;
  }

  // Determine which request failed and schedule a retry
  if (strstr(error, "NTP") != NULL) {
    Timer.in(ESP_RETRY_DELAY, retry_time_cb);
  } else if (strstr(error, "WEATHER") != NULL || (strstr(error, "JSON_PARSE") != NULL && !boot_complete)) {
    // JSON_PARSE during boot is likely weather-related
    Timer.in(ESP_RETRY_DELAY, retry_weather_cb);
  } else if (strstr(error, "HTTP_") != NULL) {
    // Generic HTTP error - retry the current boot phase
    if (!boot_complete) {
      if (StatusView.get_time_state() == BOOT_PHASE_IN_PROGRESS) {
        Timer.in(ESP_RETRY_DELAY, retry_time_cb);
      } else if (StatusView.get_weather_state() == BOOT_PHASE_IN_PROGRESS) {
        Timer.in(ESP_RETRY_DELAY, retry_weather_cb);
      }
    }
  }
}
static void on_esp_status_received(esp_status_t* status) {
  if (!status->valid || !status->connected) {
    Timer.in(5000, on_esp_status_received_cb);
  } else {
    ESP_READY = true;
    // WiFi connected, mark complete and start time phase
    StatusView.set_wifi_state(BOOT_PHASE_COMPLETE);
    StatusView.set_time_state(BOOT_PHASE_IN_PROGRESS);
    // Request time first, then weather (to match boot status display order)
    ESPComm.request_time(on_esp_time_received);
  }
  app_log_debug("ESP status: valid=%d connected=%d connecting=%d rssi=%d ip=%s", status->valid,
                status->connected, status->connecting, status->rssi, status->ip_address);
}

static void on_esp_time_received(esp_time_t* time) {
  if (time->valid) {
    app_log_debug("Time (UTC): %04d-%02d-%02d %02d:%02d:%02d", time->year, time->month, time->day, time->hour,
                  time->minute, time->second);

    // Apply Eastern timezone offset (handles DST automatically)
    uint16_t local_year = time->year;
    uint8_t local_month = time->month;
    uint8_t local_day = time->day;
    uint8_t local_hour = time->hour;
    DateHelper.apply_tz_offset_eastern(&local_year, &local_month, &local_day, &local_hour);

    app_log_debug("Time (Local): %04d-%02d-%02d %02d:%02d:%02d", local_year, local_month, local_day, local_hour,
                  time->minute, time->second);

    // Set the RTC with the received time
    RTC_TimeTypeDef sTime = {0};
    RTC_DateTypeDef sDate = {0};

    // Convert 24-hour to 12-hour format (RTC is configured in 12-hour mode)
    if (local_hour == 0) {
      sTime.Hours = 12;
      sTime.TimeFormat = RTC_HOURFORMAT12_AM;
    } else if (local_hour < 12) {
      sTime.Hours = local_hour;
      sTime.TimeFormat = RTC_HOURFORMAT12_AM;
    } else if (local_hour == 12) {
      sTime.Hours = 12;
      sTime.TimeFormat = RTC_HOURFORMAT12_PM;
    } else {
      sTime.Hours = local_hour - 12;
      sTime.TimeFormat = RTC_HOURFORMAT12_PM;
    }
    sTime.Minutes = time->minute;
    sTime.Seconds = time->second;
    sTime.DayLightSaving = RTC_DAYLIGHTSAVING_NONE;
    sTime.StoreOperation = RTC_STOREOPERATION_RESET;

    if (HAL_RTC_SetTime(&hrtc, &sTime, RTC_FORMAT_BIN) != HAL_OK) {
      app_log_error("Failed to set RTC time!");
    }

    // Set date
    sDate.Year = local_year - 2000;  // RTC year is offset from 2000
    sDate.Month = local_month;
    sDate.Date = local_day;
    sDate.WeekDay = DateHelper.calc_rtc_weekday(local_year, local_month, local_day);

    if (HAL_RTC_SetDate(&hrtc, &sDate, RTC_FORMAT_BIN) != HAL_OK) {
      app_log_error("Failed to set RTC date!");
    }

    app_log_debug("RTC set successfully");
    // Time received, mark complete and start weather phase
    if (!boot_complete) {
      StatusView.set_time_state(BOOT_PHASE_COMPLETE);
      StatusView.set_weather_state(BOOT_PHASE_IN_PROGRESS);
    }
    // Always request weather after time sync
    ESPComm.request_weather(on_esp_weather_received);
  } else {
    app_log_error("Unable to fetch time!");
  }
}

// Weather handling
static void on_esp_weather_received(esp_weather_t* weather);
static void on_esp_weather_received(esp_weather_t* weather) {
  if (weather->valid) {
    app_log_debug("Weather: %d°F, %s, humidity=%d%%, precip=%d%%", weather->temp_f, weather->condition,
                  weather->humidity, weather->precip_chance);
    // Update FlipClockView with weather data
    FlipClockView.set_weather(weather->temp_f, weather->condition, weather->precip_chance);
    // Weather phase complete, boot is done
    if (!boot_complete) {
      StatusView.set_weather_state(BOOT_PHASE_COMPLETE);
      boot_complete = true;
      app_log_debug("Boot complete, switching to flip clock view");
      // Start periodic weather/time refresh (10 minutes)
      Timer.every(600000, request_weather_and_time_cb);
    }
  } else {
    app_log_error("Unable to fetch weather!");
  }
}
void rainbow_cycle(void) {
  static uint8_t offset = 0;
  uint16_t num_leds = NeoPixel.getNumLeds();

  for (uint16_t i = 0; i < num_leds; i++) {
    uint8_t pos = (i * 256 / num_leds + offset) & 0xFF;
    NeoPixel.setPixelColor32(i, NeoPixel.colorWheel(pos));
  }

  NeoPixel.show();
  offset++;
}
// Alarm callbacks
static void on_alarm_10min_before(void) {
  NeoPixel.effectAlternating(255, 0, 0,  // Color 1: Red
                             0, 0, 255,  // Color 2: Blue
                             255,        // Full brightness
                             150         // Fast alternation
  );
  DFPlayerMini.playFromMP3Folder(2000);
  Timer.in(10000, NeoPixel.stopEffect);
  app_log_debug("Alarm: 10 minutes before");
}

static void on_alarm_5min_before(void) {
  NeoPixel.effectAlternating(255, 0, 0,  // Color 1: Red
                             0, 0, 255,  // Color 2: Blue
                             255,        // Full brightness
                             150         // Fast alternation
  );
  DFPlayerMini.playFromMP3Folder(2001);
  Timer.in(10000, NeoPixel.stopEffect);
}

static void on_alarm_triggered(void) {
  // Effect brightness stays full — the configured settings brightness is a
  // master dimmer applied on top by NeoPixel.setBrightness().
  switch (SettingsView.get_alarm_pattern()) {
    case ALARM_PATTERN_STROBE:
      NeoPixel.effectStrobe(255, 255, 255, 255, 100);
      break;
    case ALARM_PATTERN_BREATHE:
      NeoPixel.effectBreathe(255, 0, 0, 255, 1000);
      break;
    case ALARM_PATTERN_RAINBOW:
      NeoPixel.effectRainbow(255, 50);
      break;
    case ALARM_PATTERN_SOLID:
      NeoPixel.effectSolid(255, 0, 0, 255);
      break;
    case ALARM_PATTERN_BLINK:
      NeoPixel.effectBlink(255, 0, 0, 255, 300);
      break;
    case ALARM_PATTERN_CHASE:
      NeoPixel.effectChase(255, 0, 0, 255, 80);
      break;
    case ALARM_PATTERN_FLASH_FADE:
      NeoPixel.effectFlashFade(255, 255, 255, 255, 500);
      break;
    case ALARM_PATTERN_WIPE:
      NeoPixel.effectWipe(255, 0, 0, 255, 800);
      break;
    case ALARM_PATTERN_POLICE:
    default:
      NeoPixel.effectAlternating(255, 0, 0,  // Color 1: Red
                                 0, 0, 255,  // Color 2: Blue
                                 255,        // Full brightness
                                 150         // Fast alternation
      );
      break;
  }
  DFPlayerMini.playFromMP3Folder(2002);
  Timer.in(10000, NeoPixel.stopEffect);
}

// DFPlayer TX pin (directly connect to DFPlayer RX pin)
#define DFPLAYER_TX_PORT GPIOA
#define DFPLAYER_TX_PIN GPIO_PIN_9

// DFPlayer BUSY pin (optional, directly connect to DFPlayer BUSY pin)
#define DFPLAYER_BUSY_PORT GPIOA
#define DFPLAYER_BUSY_PIN GPIO_PIN_10
static void init() {
  app_log_debug("Application init");
  // Load persisted brightness/pattern/volume before anything below applies them
  settings_view = SettingsView.init();

  // backlight PWM
  HAL_TIM_PWM_Start(&htim1, TIM_CHANNEL_1);
  HAL_TIM_Base_Start_IT(&htim3);

  if (DFPlayerMini.initBitBang(DFPLAYER_TX_PORT, DFPLAYER_TX_PIN) != DFPLAYER_OK) {
    app_log_error("Unable to initialize DFPLAYER!");
  }
  // Optional: configure BUSY pin for faster isPlaying() checks
  DFPlayerMini.setBusyPin(DFPLAYER_BUSY_PORT, DFPLAYER_BUSY_PIN);

  // Wait for DFPlayer to boot (needs ~1-2 seconds after power on)
  // COMBINE THIS WITH ESP8266!!!!!!
  HAL_Delay(2000);

  // Configure player
  DFPlayerMini.setVolume(SettingsView.get_volume());
  DFPlayerMini.setEQ(DFPLAYER_EQ_NORMAL);

  gfxInit();
  gdispGSetOrientation(gdispGetDisplay(0), GDISP_ROTATE_90);
  clock_view = ClockView.init();
  flip_clock_view = FlipClockView.init();
  status_view = StatusView.init();
  alarm_view = AlarmView.init();
  AlarmView.set_callbacks(on_alarm_10min_before, on_alarm_5min_before, on_alarm_triggered);

  Timer.init();
  DigitalEncoder.init(0x10);

  // Show status view and start wifi connection phase
  StatusView.set_wifi_state(BOOT_PHASE_IN_PROGRESS);

  // On startup wait a second to let the esp8266 settle before initializing
  // HAL_Delay(1000);
  ESPComm.init(&huart2);
  ESPComm.set_error_callback(on_esp_error);
  ESPComm.set_wifi(wifi_ssid, wifi_password);
  HAL_Delay(100);
  ESPComm.set_weather_api_key(openweather_api_key);
  HAL_Delay(100);
  ESPComm.set_weather_location(weather_city, weather_country);
  HAL_Delay(100);

  ESPComm.request_status(on_esp_status_received);
  HAL_Delay(100);

  NeoPixel.init(&htim2, TIM_CHANNEL_1, 17);
  NeoPixel.setBrightness(SettingsView.get_brightness());
  //  DFPlayerMini.init();
  //  DFPlayerMini.volumeAdjustSet(30);

  //  DigitalEncoder.init(0x10);

  views[0] = clock_view;
  VIEW_COUNT = MAX_VIEWS;
}

static void run(void) {
  // Show status view during boot, alarm/settings view if active, or flip clock otherwise
  if (boot_complete) {
    if (alarm_view_active) {
      alarm_view->render();
    } else if (settings_view_active) {
      settings_view->render();
    } else {
      flip_clock_view->render();
    }
  } else {
    status_view->render();
  }
  if (DigitalEncoder.irq_raised()) {
    struct DigitalEncoderValue encoder_value = DigitalEncoder.query();

    if (encoder_value.status != ENCODER_OK) {
      app_log_error("encoder error");
    }

    // Handle encoder rotation
    if (encoder_value.encoder_value > old_encoder_value.encoder_value) {
      app_log_debug("rotary encoder forward");
      if (alarm_view_active) {
        AlarmView.adjust_selected(1);
      } else if (settings_view_active) {
        SettingsView.adjust_selected(1);
      } else {
        // Switch to alarm view
        alarm_view_active = true;
      }
    } else if (encoder_value.encoder_value < old_encoder_value.encoder_value) {
      app_log_debug("rotary encoder backward");
      if (alarm_view_active) {
        AlarmView.adjust_selected(-1);
      } else if (settings_view_active) {
        SettingsView.adjust_selected(-1);
      } else {
        // Switch to alarm view
        alarm_view_active = true;
      }
    }

    // Handle button press
    if (encoder_value.button_pressed) {
      app_log_debug("rotary encoder button");
      if (alarm_view_active) {
        if (AlarmView.get_selected_field() == ALARM_FIELD_ENABLED) {
          Disk.save_now();
          alarm_view_active = false;
          AlarmView.set_selected_field(ALARM_FIELD_HOUR);
        } else {
          AlarmView.next_field();
        }
      } else if (settings_view_active) {
        if (SettingsView.get_selected_field() == SETTINGS_FIELD_VOLUME) {
          // Last field — save and exit
          Disk.save_now();
          settings_view_active = false;
          SettingsView.set_selected_field(SETTINGS_FIELD_LED_BRIGHTNESS);
          // Stop any in-flight preview effect from leaking past the settings screen
          NeoPixel.stopEffect();
        } else {
          SettingsView.next_field();
        }
      } else {
        // Not in alarm or settings — enter settings view
        settings_view_active = true;
      }
    }

    old_encoder_value = encoder_value;
  }
  AlarmView.check();
  ESPComm.process();
  Disk.process();
  NeoPixel.updateEffect();
}
void _Error_Handler(char* file, int line) {
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  while (1) {
  }
  /* USER CODE END Error_Handler_Debug */
}
// Timer library callback should be triggered every 1ms
// Timer_Clock / ((Prescaler + 1) × (Counter_Period + 1))
// Don't forget you need to enable the interrupt in NVIC
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef* htim) {
  if (htim == &htim3) {
    Timer.tick();
  }
}
void HAL_GPIO_EXTI_Callback(uint16_t GPIO_Pin) {
  if (GPIO_Pin == GPIO_PIN_5) {
    DigitalEncoder.set_irq_raised(true);
  }
}
// Add this callback
void HAL_TIM_PWM_PulseFinishedCallback(TIM_HandleTypeDef* htim) {
  NeoPixel.dmaCompleteCallback(htim);
}

const struct application Application = {
    .config = config,
    .init = init,
    .run = run,
};
