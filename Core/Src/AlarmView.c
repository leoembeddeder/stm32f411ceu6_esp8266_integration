#include "AlarmView.h"
#include <stdio.h>

extern RTC_HandleTypeDef hrtc;

static View view;

// Display dimensions
#define DISPLAY_WIDTH 160
#define DISPLAY_HEIGHT 160

// Layout: top 2/3 for bus, bottom 1/3 for controls
#define BUS_AREA_HEIGHT 100
#define CONTROL_AREA_Y 105

// Alarm state
static uint8_t alarm_hour = 7;
static uint8_t alarm_minute = 0;
static bool alarm_enabled = false;

// Editing state
static alarm_field_t selected_field = ALARM_FIELD_HOUR;

// Animation state
static int anim_frame = 0;

// Alarm callbacks
static alarm_callback_t cb_10min_before = NULL;
static alarm_callback_t cb_5min_before = NULL;
static alarm_callback_t cb_on_alarm = NULL;

// Track which callbacks have fired (by the minute they fired at, -1 = not fired)
static int16_t fired_10min = -1;
static int16_t fired_5min = -1;
static int16_t fired_alarm = -1;

// Draw the road with animated dashed lines
static void draw_road(int frame) {
  int road_y = 88;
  int road_height = 14;

  // Road surface
  gdispDrawLine(0, road_y, DISPLAY_WIDTH, road_y, White);
  gdispDrawLine(0, road_y + road_height, DISPLAY_WIDTH, road_y + road_height, White);

  // Animated center dashes - move right to left to simulate forward motion
  int dash_width = 15;
  int gap_width = 10;
  int total = dash_width + gap_width;
  int offset = (frame * 2) % total;  // Move 2 pixels per frame

  for (int x = -offset; x < DISPLAY_WIDTH; x += total) {
    int start_x = x;
    int end_x = x + dash_width;
    if (start_x < 0)
      start_x = 0;
    if (end_x > DISPLAY_WIDTH)
      end_x = DISPLAY_WIDTH;
    if (start_x < end_x) {
      gdispDrawLine(start_x, road_y + road_height / 2, end_x, road_y + road_height / 2, White);
    }
  }
}

// Draw the school bus (black and white, with bounce animation)
static void draw_school_bus(int frame) {
  // Slight vertical bounce
  int bounce = ((frame / 3) % 2);

  int bus_x = 15;
  int bus_y = 30 + bounce;
  int bus_width = 130;
  int bus_height = 50;

  // Main body - filled rectangle with outline
  gdispFillArea(bus_x, bus_y, bus_width, bus_height, White);
  gdispDrawBox(bus_x, bus_y, bus_width, bus_height, White);

  // Black stripe along bottom of bus
  gdispFillArea(bus_x, bus_y + bus_height - 6, bus_width, 6, Black);
  gdispDrawLine(bus_x, bus_y + bus_height - 6, bus_x + bus_width, bus_y + bus_height - 6, White);

  // Roof line (raised section)
  gdispDrawLine(bus_x + 3, bus_y - 3, bus_x + bus_width - 25, bus_y - 3, White);
  gdispDrawLine(bus_x + 3, bus_y - 3, bus_x + 3, bus_y, White);
  gdispDrawLine(bus_x + bus_width - 25, bus_y - 3, bus_x + bus_width - 25, bus_y, White);

  // Windows - 4 passenger windows (black rectangles on white body)
  int win_y = bus_y + 6;
  int win_height = 18;
  int win_width = 18;
  int win_gap = 4;

  for (int i = 0; i < 4; i++) {
    int win_x = bus_x + 6 + i * (win_width + win_gap);
    gdispFillArea(win_x, win_y, win_width, win_height, Black);
    gdispDrawBox(win_x, win_y, win_width, win_height, White);
  }

  // Front windshield (driver window)
  int front_win_x = bus_x + bus_width - 24;
  int front_win_y = bus_y + 6;
  gdispFillArea(front_win_x, front_win_y, 16, 16, Black);
  gdispDrawBox(front_win_x, front_win_y, 16, 16, White);

  // Door (between windows and front)
  int door_x = bus_x + 6 + 4 * (win_width + win_gap) - 2;
  int door_y = bus_y + 10;
  int door_height = bus_height - 16;
  gdispFillArea(door_x, door_y, 12, door_height, Black);
  gdispDrawBox(door_x, door_y, 12, door_height, White);
  // Door window
  gdispFillArea(door_x + 2, door_y + 2, 8, 10, Black);

  // Wheel arches (black semi-circles cut into body)
  int wheel_y = bus_y + bus_height;
  int rear_wheel_x = bus_x + 22;
  int front_wheel_x = bus_x + bus_width - 22;

  // Clear wheel arch areas
  gdispFillCircle(rear_wheel_x, wheel_y, 12, Black);
  gdispFillCircle(front_wheel_x, wheel_y, 12, Black);

  // Wheels - outer tire
  gdispDrawCircle(rear_wheel_x, wheel_y, 11, White);
  gdispDrawCircle(front_wheel_x, wheel_y, 11, White);

  // Wheels - inner hub
  gdispDrawCircle(rear_wheel_x, wheel_y, 6, White);
  gdispDrawCircle(front_wheel_x, wheel_y, 6, White);

  // Wheel spokes (rotate with animation)
  int sp = frame % 4;
  for (int w = 0; w < 2; w++) {
    int wx = (w == 0) ? rear_wheel_x : front_wheel_x;
    if (sp == 0 || sp == 2) {
      gdispDrawLine(wx, wheel_y - 5, wx, wheel_y + 5, White);
      gdispDrawLine(wx - 5, wheel_y, wx + 5, wheel_y, White);
    } else {
      gdispDrawLine(wx - 4, wheel_y - 4, wx + 4, wheel_y + 4, White);
      gdispDrawLine(wx - 4, wheel_y + 4, wx + 4, wheel_y - 4, White);
    }
  }

  // Front bumper
  gdispFillArea(bus_x + bus_width - 2, bus_y + bus_height - 8, 6, 8, White);

  // Rear bumper
  gdispFillArea(bus_x - 4, bus_y + bus_height - 8, 6, 8, White);

  // Headlights (front)
  gdispFillCircle(bus_x + bus_width + 1, bus_y + bus_height - 18, 3, White);
  gdispFillCircle(bus_x + bus_width + 1, bus_y + bus_height - 28, 3, White);

  // Tail lights (rear)
  gdispFillArea(bus_x - 3, bus_y + bus_height - 20, 3, 6, White);
  gdispFillArea(bus_x - 3, bus_y + bus_height - 30, 3, 6, White);

  // Stop sign arm (folded)
  gdispFillArea(bus_x - 6, bus_y + 8, 5, 12, White);
  gdispFillArea(bus_x - 5, bus_y + 9, 3, 10, Black);

  // "school" text on side of bus
  font_t font = gdispOpenFont("DejaVuSans10");
  gdispDrawString(bus_x + 38, bus_y + bus_height - 22, "SCHOOL", font, Black);
  gdispCloseFont(font);
}

// Right margin between the switch and the display edge
#define SWITCH_RIGHT_MARGIN 8

// Knob must be sized to fully contain the wider of "ON"/"OFF" at the switch's
// font, rather than a fixed radius that "OFF" can overflow.
static int toggle_switch_width(void) {
  font_t font = gdispOpenFont("DejaVuSans10");
  int on_width = gdispGetStringWidth("ON", font);
  int off_width = gdispGetStringWidth("OFF", font);
  gdispCloseFont(font);
  int max_label_width = (off_width > on_width) ? off_width : on_width;
  int knob_radius = (max_label_width / 2) + 2;
  int switch_height = knob_radius * 2 + 4;
  return switch_height + max_label_width + 6;
}

// Left edge the switch will be drawn at, anchored to the display's right edge
static int toggle_switch_x(void) {
  return DISPLAY_WIDTH - SWITCH_RIGHT_MARGIN - toggle_switch_width();
}

// Draw on/off toggle switch (black and white)
static void draw_toggle_switch(int x, int y, bool is_on, bool is_selected) {
  font_t font = gdispOpenFont("DejaVuSans10");
  int on_width = gdispGetStringWidth("ON", font);
  int off_width = gdispGetStringWidth("OFF", font);
  int font_height = gdispGetFontMetric(font, fontHeight);
  int max_label_width = (off_width > on_width) ? off_width : on_width;

  int knob_radius = (max_label_width / 2) + 2;
  int switch_height = knob_radius * 2 + 4;
  int switch_width = switch_height + max_label_width + 6;

  // Switch track outline - double box if selected
  gdispDrawBox(x, y, switch_width, switch_height, White);
  if (is_selected) {
    gdispDrawBox(x - 2, y - 2, switch_width + 4, switch_height + 4, White);
  }

  // Knob position - filled circle on the active side, sized to fully cover
  // whichever label it sits on
  int knob_x = is_on ? (x + switch_width - knob_radius - 3) : (x + knob_radius + 3);
  int knob_y = y + switch_height / 2;
  gdispFillCircle(knob_x, knob_y, knob_radius, White);

  // Center each label under where its own knob position would be
  int off_x = x + 6;
  int on_x = x + switch_width - on_width - 6;
  int label_y = y + (switch_height - font_height) / 2;

  // Draw both labels - text under knob is black, other is white
  if (is_on) {
    // Knob is on right covering ON - draw ON in black, OFF in white
    gdispDrawString(off_x, label_y, "OFF", font, White);
    gdispDrawString(on_x, label_y, "ON", font, Black);
  } else {
    // Knob is on left covering OFF - draw OFF in black, ON in white
    gdispDrawString(off_x, label_y, "OFF", font, Black);
    gdispDrawString(on_x, label_y, "ON", font, White);
  }
  gdispCloseFont(font);
}

// Draw the time display with selection highlight
static void draw_alarm_time(void) {
  // One size down from 24pt to leave real headroom next to the switch -
  // "12:00PM" at 24pt leaves next to no margin once the switch is sized to
  // properly contain "OFF" (see toggle_switch_width above).
  font_t font = gdispOpenFont("DejaVuSans20");
  int font_height = gdispGetFontMetric(font, fontHeight);

  uint8_t display_hour = alarm_hour;
  const char* ampm = "AM";

  if (display_hour == 0) {
    display_hour = 12;
    ampm = "AM";
  } else if (display_hour == 12) {
    ampm = "PM";
  } else if (display_hour > 12) {
    display_hour -= 12;
    ampm = "PM";
  }

  // Draw hour
  char hour_str[4];
  snprintf(hour_str, sizeof(hour_str), "%d", display_hour);
  int hour_width = gdispGetStringWidth(hour_str, font);

  // Draw minute
  char min_str[4];
  snprintf(min_str, sizeof(min_str), "%02d", alarm_minute);
  int min_width = gdispGetStringWidth(min_str, font);

  int colon_width = gdispGetStringWidth(":", font);
  int ampm_width = gdispGetStringWidth(ampm, font);
  int total_width = hour_width + colon_width + min_width + ampm_width;

  // Right-anchor against the switch's actual position so a 2-digit hour
  // (10/11/12) can't push the AM/PM text into the switch.
  int text_x = toggle_switch_x() - 6 - total_width;
  if (text_x < 5) text_x = 5;  // don't run off the left edge in the extreme case
  int text_y = CONTROL_AREA_Y + 15;

  int underline_y = text_y + font_height;

  if (selected_field == ALARM_FIELD_HOUR) {
    // Draw underline for selected hour
    gdispDrawLine(text_x, underline_y, text_x + hour_width, underline_y, White);
    gdispDrawLine(text_x, underline_y + 1, text_x + hour_width, underline_y + 1, White);
  }
  gdispDrawString(text_x, text_y, hour_str, font, White);
  text_x += hour_width;

  // Draw colon
  gdispDrawString(text_x, text_y, ":", font, White);
  text_x += colon_width;

  // Draw minute
  if (selected_field == ALARM_FIELD_MINUTE) {
    // Draw underline for selected minute
    gdispDrawLine(text_x, underline_y, text_x + min_width, underline_y, White);
    gdispDrawLine(text_x, underline_y + 1, text_x + min_width, underline_y + 1, White);
  }
  gdispDrawString(text_x, text_y, min_str, font, White);
  text_x += min_width;

  // Draw AM/PM
  gdispDrawString(text_x, text_y, ampm, font, White);

  gdispCloseFont(font);
}

static void render(void) {
  anim_frame++;

  gdispClear(Black);

  // Draw road first (background)
  draw_road(anim_frame);

  // Draw the school bus (top 2/3)
  draw_school_bus(anim_frame);

  // Draw separator line
  gdispDrawLine(5, CONTROL_AREA_Y - 2, DISPLAY_WIDTH - 5, CONTROL_AREA_Y - 2, White);

  // Draw alarm time (left side)
  draw_alarm_time();

  // Draw on/off toggle (right side, vertically centered in control area)
  draw_toggle_switch(toggle_switch_x(), CONTROL_AREA_Y + 15, alarm_enabled, selected_field == ALARM_FIELD_ENABLED);

  gdispGFlush(gdispGetDisplay(0));
}

static void set_alarm_hour(uint8_t hour) {
  alarm_hour = hour % 24;
}

static void set_alarm_minute(uint8_t minute) {
  alarm_minute = minute % 60;
}

static void set_enabled(bool enabled) {
  alarm_enabled = enabled;
}

static bool is_enabled(void) {
  return alarm_enabled;
}

static uint8_t get_alarm_hour(void) {
  return alarm_hour;
}

static uint8_t get_alarm_minute(void) {
  return alarm_minute;
}

static void set_selected_field(alarm_field_t field) {
  selected_field = field;
}

static alarm_field_t get_selected_field(void) {
  return selected_field;
}

static void next_field(void) {
  selected_field = (selected_field + 1) % ALARM_FIELD_COUNT;
}

static void adjust_selected(int8_t delta) {
  switch (selected_field) {
    case ALARM_FIELD_HOUR:
      // Wrap hour 0-23
      alarm_hour = (alarm_hour + delta + 24) % 24;
      break;
    case ALARM_FIELD_MINUTE:
      // Wrap minute 0-59
      alarm_minute = (alarm_minute + delta + 60) % 60;
      break;
    case ALARM_FIELD_ENABLED:
      // Toggle on any delta
      alarm_enabled = !alarm_enabled;
      break;
    default:
      break;
  }
}

static void set_callbacks(alarm_callback_t on_10min_before, alarm_callback_t on_5min_before, alarm_callback_t on_alarm) {
  cb_10min_before = on_10min_before;
  cb_5min_before = on_5min_before;
  cb_on_alarm = on_alarm;
}

// Convert RTC 12-hour time to minutes since midnight
static int16_t rtc_to_minutes_since_midnight(RTC_TimeTypeDef* t) {
  int16_t hours = t->Hours;
  if (t->TimeFormat == RTC_HOURFORMAT12_AM) {
    if (hours == 12) hours = 0;  // 12 AM = 0
  } else {
    if (hours != 12) hours += 12;  // PM: 1-11 PM = 13-23, 12 PM stays 12
  }
  return hours * 60 + t->Minutes;
}

static void check_alarm(void) {
  if (!alarm_enabled) return;

  RTC_TimeTypeDef currentTime;
  RTC_DateTypeDef currentDate;
  HAL_RTC_GetTime(&hrtc, &currentTime, RTC_FORMAT_BIN);
  HAL_RTC_GetDate(&hrtc, &currentDate, RTC_FORMAT_BIN);  // Must call after GetTime

  // Skip weekends (RTC WeekDay: 1=Mon..5=Fri are weekdays, 6=Sat, 7=Sun)
  if (currentDate.WeekDay >= 6) return;

  int16_t now = rtc_to_minutes_since_midnight(&currentTime);
  int16_t alarm = alarm_hour * 60 + alarm_minute;
  int16_t ten_before = (alarm - 10 + 1440) % 1440;
  int16_t five_before = (alarm - 5 + 1440) % 1440;

  if (now == ten_before && fired_10min != ten_before && cb_10min_before) {
    cb_10min_before();
    fired_10min = ten_before;
  }
  if (now == five_before && fired_5min != five_before && cb_5min_before) {
    cb_5min_before();
    fired_5min = five_before;
  }
  if (now == alarm && fired_alarm != alarm && cb_on_alarm) {
    cb_on_alarm();
    fired_alarm = alarm;
  }

  // Reset fired flags once we move past the alarm minute window
  if (now != ten_before) fired_10min = -1;
  if (now != five_before) fired_5min = -1;
  if (now != alarm) fired_alarm = -1;
}

static View* init(void) {
  // alarm_hour/alarm_minute/alarm_enabled are not reset here - they're already
  // populated from flash (via Disk's ALARM entry updater) by the time this
  // runs, since Application.config() runs before Application.init().
  view.render = render;
  selected_field = ALARM_FIELD_HOUR;
  anim_frame = 0;
  return &view;
}

const struct alarmview AlarmView = {
    .init = init,
    .set_alarm_hour = set_alarm_hour,
    .set_alarm_minute = set_alarm_minute,
    .set_enabled = set_enabled,
    .is_enabled = is_enabled,
    .get_alarm_hour = get_alarm_hour,
    .get_alarm_minute = get_alarm_minute,
    .set_selected_field = set_selected_field,
    .get_selected_field = get_selected_field,
    .next_field = next_field,
    .adjust_selected = adjust_selected,
    .set_callbacks = set_callbacks,
    .check = check_alarm,
};
