#include "SettingsView.h"
#include <stdio.h>

extern RTC_HandleTypeDef hrtc;

#define SETTINGS_BACKUP_REG RTC_BKP_DR2
#define SETTINGS_MAGIC 0xB1B2

static View view;

#define DISPLAY_WIDTH 160
#define DISPLAY_HEIGHT 160

// Settings state (default all enabled)
static bool view_enabled[3] = {true, true, true};
static settings_field_t selected_field = SETTINGS_FIELD_CLOCK;

static const char* view_names[3] = {"Clock", "Calendar", "Bank"};

static void draw_row(int y, const char* label, bool enabled, bool selected) {
  font_t font = gdispOpenFont("DejaVuSans12");

  // Highlight selected row
  if (selected) {
    gdispFillArea(0, y, DISPLAY_WIDTH, 30, White);
    gdispDrawString(10, y + 7, label, font, Black);
  } else {
    gdispDrawString(10, y + 7, label, font, White);
  }

  // On/off indicator on right side
  const char* state = enabled ? "ON" : "OFF";
  int state_width = gdispGetStringWidth(state, font);
  if (selected) {
    gdispDrawString(DISPLAY_WIDTH - state_width - 15, y + 7, state, font, Black);
  } else {
    gdispDrawString(DISPLAY_WIDTH - state_width - 15, y + 7, state, font, White);
  }

  gdispCloseFont(font);
}

static void render(void) {
  gdispClear(Black);

  // Title
  font_t font = gdispOpenFont("DejaVuSans12");
  gdispDrawString(35, 10, "Settings", font, White);
  gdispCloseFont(font);

  // Separator
  gdispDrawLine(5, 32, DISPLAY_WIDTH - 5, 32, White);

  // Draw 3 rows
  for (int i = 0; i < SETTINGS_FIELD_COUNT; i++) {
    draw_row(40 + i * 35, view_names[i], view_enabled[i], selected_field == i);
  }

  // Instructions at bottom
  font_t small_font = gdispOpenFont("DejaVuSans10");
  gdispDrawString(5, 148, "Rotate:toggle  Btn:next", small_font, White);
  gdispCloseFont(small_font);

  gdispGFlush(gdispGetDisplay(0));
}

static void set_selected_field(settings_field_t field) {
  selected_field = field;
}

static settings_field_t get_selected_field(void) {
  return selected_field;
}

static void next_field(void) {
  selected_field = (selected_field + 1) % SETTINGS_FIELD_COUNT;
}

static void adjust_selected(int8_t delta) {
  (void)delta;
  // Count how many views are currently enabled
  int enabled_count = 0;
  for (int i = 0; i < 3; i++) {
    if (view_enabled[i]) enabled_count++;
  }

  // If this view is currently enabled and it's the last one, don't allow disabling
  if (view_enabled[selected_field] && enabled_count <= 1) {
    return;
  }

  view_enabled[selected_field] = !view_enabled[selected_field];
}

static void save_to_backup(void) {
  // Pack: [31:16] magic, [2] bank, [1] calendar, [0] clock
  uint32_t data = (SETTINGS_MAGIC << 16) |
                  (view_enabled[2] ? (1 << 2) : 0) |
                  (view_enabled[1] ? (1 << 1) : 0) |
                  (view_enabled[0] ? (1 << 0) : 0);
  HAL_RTCEx_BKUPWrite(&hrtc, SETTINGS_BACKUP_REG, data);
}

static void load_from_backup(void) {
  uint32_t data = HAL_RTCEx_BKUPRead(&hrtc, SETTINGS_BACKUP_REG);
  uint16_t magic = (data >> 16) & 0xFFFF;
  if (magic == SETTINGS_MAGIC) {
    view_enabled[0] = (data & (1 << 0)) ? true : false;
    view_enabled[1] = (data & (1 << 1)) ? true : false;
    view_enabled[2] = (data & (1 << 2)) ? true : false;
    // Ensure at least one is enabled
    if (!view_enabled[0] && !view_enabled[1] && !view_enabled[2]) {
      view_enabled[0] = true;
    }
  }
  // If magic doesn't match, keep defaults (all enabled)
}

static bool is_view_enabled(uint8_t view_index) {
  if (view_index >= 3) return false;
  return view_enabled[view_index];
}

static View* init(void) {
  view.render = render;
  selected_field = SETTINGS_FIELD_CLOCK;
  load_from_backup();
  return &view;
}

const struct settingsview SettingsView = {
    .init = init,
    .set_selected_field = set_selected_field,
    .get_selected_field = get_selected_field,
    .next_field = next_field,
    .adjust_selected = adjust_selected,
    .save = save_to_backup,
    .is_view_enabled = is_view_enabled,
};
