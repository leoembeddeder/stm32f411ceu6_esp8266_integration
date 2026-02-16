#pragma once

#include "View.h"
#include <stdbool.h>
#include <stdint.h>

typedef enum {
  SETTINGS_FIELD_CLOCK = 0,
  SETTINGS_FIELD_CALENDAR = 1,
  SETTINGS_FIELD_BANK = 2,
  SETTINGS_FIELD_COUNT = 3
} settings_field_t;

struct settingsview {
  View* (*init)(void);
  void (*set_selected_field)(settings_field_t field);
  settings_field_t (*get_selected_field)(void);
  void (*next_field)(void);
  void (*adjust_selected)(int8_t delta);
  void (*save)(void);
  bool (*is_view_enabled)(uint8_t view_index);
};
extern const struct settingsview SettingsView;
