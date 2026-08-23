#pragma once

#include "View.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  SETTINGS_FIELD_LED_BRIGHTNESS = 0,
  SETTINGS_FIELD_LCD_BRIGHTNESS = 1,
  SETTINGS_FIELD_PATTERN = 2,
  SETTINGS_FIELD_VOLUME = 3,
  SETTINGS_FIELD_COUNT = 4
} settings_field_t;

// NeoPixel patterns available for the alarm-triggered effect
typedef enum {
  ALARM_PATTERN_POLICE = 0,      // Alternating red/blue
  ALARM_PATTERN_STROBE = 1,      // Rapid white strobe
  ALARM_PATTERN_BREATHE = 2,     // Red breathing pulse
  ALARM_PATTERN_RAINBOW = 3,     // Rainbow cycle
  ALARM_PATTERN_SOLID = 4,       // Solid red
  ALARM_PATTERN_BLINK = 5,       // Red on/off blink
  ALARM_PATTERN_CHASE = 6,       // Red running lights
  ALARM_PATTERN_FLASH_FADE = 7,  // White flash, fade out
  ALARM_PATTERN_WIPE = 8,        // Red color wipe
  ALARM_PATTERN_COUNT = 9
} neopixel_alarm_pattern_t;

struct settingsview {
  View* (*init)(void);
  settings_field_t (*get_selected_field)(void);
  void (*set_selected_field)(settings_field_t field);
  void (*next_field)(void);
  void (*adjust_selected)(int8_t delta);
  // Getters/setters for the persisted values - setters are used by the Disk
  // config bridge in application.c to apply values loaded from flash at boot.
  uint8_t (*get_brightness)(void);
  void (*set_brightness)(uint8_t brightness);
  uint8_t (*get_lcd_brightness)(void);
  void (*set_lcd_brightness)(uint8_t brightness);
  neopixel_alarm_pattern_t (*get_alarm_pattern)(void);
  void (*set_alarm_pattern)(neopixel_alarm_pattern_t pattern);
  uint8_t (*get_volume)(void);
  void (*set_volume)(uint8_t volume);
};
extern const struct settingsview SettingsView;
