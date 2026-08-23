#include "SettingsView.h"
#include "NeoPixel.h"
#include "DFPlayerMini.h"
#include <stdio.h>

extern TIM_HandleTypeDef htim1;  // Drives the LCD backlight PWM (TIM1 CH1)

#define BRIGHTNESS_STEP 15
#define VOLUME_MAX DFPLAYER_MAX_VOLUME
#define VOLUME_STEP 1
#define TEST_TRACK 2000

// Never let the LCD backlight go fully dark from within the settings screen -
// there'd be no way to see the menu to turn it back up.
#define LCD_BRIGHTNESS_MIN 26

static View view;

#define DISPLAY_WIDTH 160
#define DISPLAY_HEIGHT 160

static const char* pattern_names[ALARM_PATTERN_COUNT] = {
    "Police", "Strobe", "Breathe", "Rainbow", "Solid", "Blink", "Chase", "FlashFade", "Wipe"};

// Settings state (LED/LCD brightness defaults match the previous hardcoded behavior)
static uint8_t brightness = 200;
static uint8_t lcd_brightness = 182;  // ~71%, matches the original fixed PWM duty
static neopixel_alarm_pattern_t alarm_pattern = ALARM_PATTERN_POLICE;
static uint8_t volume = 28;
static settings_field_t selected_field = SETTINGS_FIELD_LED_BRIGHTNESS;

// Live preview state - lets brightness/pattern changes show up on the strip
// immediately instead of only taking effect the next time an alarm fires.
// Long enough for a full cycle of the slowest effects (Wipe needs ~1.6s and
// Chase ~1.4s for one lap around a 17-LED strip) plus main-loop overhead.
#define PREVIEW_DURATION_MS 3000
static bool previewing = false;
static uint32_t preview_deadline = 0;

// Run the currently-selected alarm pattern briefly so brightness/pattern
// changes are visible right away, at the actual brightness that will be used.
static void start_neopixel_preview(void) {
  switch (alarm_pattern) {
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
      NeoPixel.effectAlternating(255, 0, 0, 0, 0, 255, 255, 150);
      break;
  }
  previewing = true;
  preview_deadline = HAL_GetTick() + PREVIEW_DURATION_MS;
}

static void apply_lcd_backlight(void) {
  uint32_t pulse = ((uint32_t)lcd_brightness * htim1.Init.Period) / 255;
  __HAL_TIM_SET_COMPARE(&htim1, TIM_CHANNEL_1, pulse);
}

static void draw_row(int y, const char* label, const char* value, bool selected) {
  font_t font = gdispOpenFont("DejaVuSans12");

  if (selected) {
    gdispFillArea(0, y, DISPLAY_WIDTH, 26, White);
    gdispDrawString(10, y + 6, label, font, Black);
  } else {
    gdispDrawString(10, y + 6, label, font, White);
  }

  int value_width = gdispGetStringWidth(value, font);
  if (selected) {
    gdispDrawString(DISPLAY_WIDTH - value_width - 15, y + 6, value, font, Black);
  } else {
    gdispDrawString(DISPLAY_WIDTH - value_width - 15, y + 6, value, font, White);
  }

  gdispCloseFont(font);
}

static void render(void) {
  if (previewing && HAL_GetTick() >= preview_deadline) {
    NeoPixel.stopEffect();
    previewing = false;
  }

  gdispClear(Black);

  font_t font = gdispOpenFont("DejaVuSans12");
  const char* title = "Settings";
  int title_width = gdispGetStringWidth(title, font);
  gdispDrawString((DISPLAY_WIDTH - title_width) / 2, 8, title, font, White);
  gdispCloseFont(font);

  gdispDrawLine(5, 28, DISPLAY_WIDTH - 5, 28, White);

  char led_str[8];
  snprintf(led_str, sizeof(led_str), "%d%%", (brightness * 100) / 255);
  draw_row(32, "LED Bright", led_str, selected_field == SETTINGS_FIELD_LED_BRIGHTNESS);

  char lcd_str[8];
  snprintf(lcd_str, sizeof(lcd_str), "%d%%", (lcd_brightness * 100) / 255);
  draw_row(59, "LCD Bright", lcd_str, selected_field == SETTINGS_FIELD_LCD_BRIGHTNESS);

  draw_row(86, "Pattern", pattern_names[alarm_pattern], selected_field == SETTINGS_FIELD_PATTERN);

  char volume_str[8];
  snprintf(volume_str, sizeof(volume_str), "%d/%d", volume, VOLUME_MAX);
  draw_row(113, "Volume", volume_str, selected_field == SETTINGS_FIELD_VOLUME);

  font_t small_font = gdispOpenFont("DejaVuSans10");
  gdispDrawString(5, 145, "Rotate:adjust  Btn:next", small_font, White);
  gdispCloseFont(small_font);

  gdispGFlush(gdispGetDisplay(0));
}

static settings_field_t get_selected_field(void) {
  return selected_field;
}

static void set_selected_field(settings_field_t field) {
  selected_field = field;
}

static void next_field(void) {
  selected_field = (selected_field + 1) % SETTINGS_FIELD_COUNT;
}

static void adjust_selected(int8_t delta) {
  switch (selected_field) {
    case SETTINGS_FIELD_LED_BRIGHTNESS: {
      int16_t next = (int16_t)brightness + (int16_t)delta * BRIGHTNESS_STEP;
      if (next < 0) next = 0;
      if (next > 255) next = 255;
      brightness = (uint8_t)next;
      NeoPixel.setBrightness(brightness);
      start_neopixel_preview();
      break;
    }
    case SETTINGS_FIELD_LCD_BRIGHTNESS: {
      int16_t next = (int16_t)lcd_brightness + (int16_t)delta * BRIGHTNESS_STEP;
      if (next < LCD_BRIGHTNESS_MIN) next = LCD_BRIGHTNESS_MIN;
      if (next > 255) next = 255;
      lcd_brightness = (uint8_t)next;
      apply_lcd_backlight();
      break;
    }
    case SETTINGS_FIELD_PATTERN:
      alarm_pattern = (alarm_pattern + ALARM_PATTERN_COUNT + (delta > 0 ? 1 : -1)) % ALARM_PATTERN_COUNT;
      start_neopixel_preview();
      break;
    case SETTINGS_FIELD_VOLUME: {
      int16_t next = (int16_t)volume + (int16_t)delta * VOLUME_STEP;
      if (next < 0) next = 0;
      if (next > VOLUME_MAX) next = VOLUME_MAX;
      volume = (uint8_t)next;
      DFPlayerMini.setVolume(volume);
      DFPlayerMini.playFromMP3Folder(TEST_TRACK);
      break;
    }
    default:
      break;
  }
}

static uint8_t get_brightness(void) {
  return brightness;
}

static void set_brightness(uint8_t new_brightness) {
  brightness = new_brightness;
}

static uint8_t get_lcd_brightness(void) {
  return lcd_brightness;
}

static void set_lcd_brightness(uint8_t new_brightness) {
  lcd_brightness = (new_brightness < LCD_BRIGHTNESS_MIN) ? LCD_BRIGHTNESS_MIN : new_brightness;
}

static neopixel_alarm_pattern_t get_alarm_pattern(void) {
  return alarm_pattern;
}

static void set_alarm_pattern(neopixel_alarm_pattern_t pattern) {
  alarm_pattern = (pattern < ALARM_PATTERN_COUNT) ? pattern : ALARM_PATTERN_POLICE;
}

static uint8_t get_volume(void) {
  return volume;
}

static void set_volume(uint8_t new_volume) {
  volume = (new_volume > VOLUME_MAX) ? VOLUME_MAX : new_volume;
}

static View* init(void) {
  // brightness/lcd_brightness/alarm_pattern/volume are not reset here - they're
  // already populated from flash (via Disk's APP_SETTINGS entry updater) by the
  // time this runs, since Application.config() runs before Application.init().
  view.render = render;
  selected_field = SETTINGS_FIELD_LED_BRIGHTNESS;
  previewing = false;
  apply_lcd_backlight();
  return &view;
}

const struct settingsview SettingsView = {
    .init = init,
    .get_selected_field = get_selected_field,
    .set_selected_field = set_selected_field,
    .next_field = next_field,
    .adjust_selected = adjust_selected,
    .get_brightness = get_brightness,
    .set_brightness = set_brightness,
    .get_lcd_brightness = get_lcd_brightness,
    .set_lcd_brightness = set_lcd_brightness,
    .get_alarm_pattern = get_alarm_pattern,
    .set_alarm_pattern = set_alarm_pattern,
    .get_volume = get_volume,
    .set_volume = set_volume,
};
