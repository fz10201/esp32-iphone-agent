#pragma once
// The BLE HID Touch Screen digitizer report (Report ID 4 in the Bluetooth map, ble_hid.cpp): two contacts,
// axes 0..10000, contact count — the IceScreenTouch layout verified on iOS 27 with Accessibility Zoom on at 1x
// (upstream issue #277: real UITouch events, 0px error single tap, pinch/rotate clean). Pure, for the host
// tests (hardware/tests/test_touch_report.cpp).
//
// Commands take the absolute mouse's frame (0..32767 across the screen, as `abs`) and scale down to the
// digitizer axes, so the same coordinate paths drive either pointer.
#include <stdint.h>
#include <stddef.h>

static const int TOUCH_CONTACTS = 2;
static const int TOUCH_AXIS_MAX = 10000;
static const int TOUCH_ABS_FULL = 32767;               // the abs mouse's frame
static const size_t TOUCH_REPORT_LEN = 6 * TOUCH_CONTACTS + 1;  // tip+id+x+y per slot, then contact count

struct touch_contact {
  uint8_t tip;       // 1 down, 0 up
  uint8_t id;        // contact identifier (stable across a drag)
  uint16_t x, y;     // digitizer axes, 0..TOUCH_AXIS_MAX
};

// abs frame -> digitizer axis, clamped (never negative, never past the edge)
static inline uint16_t touch_scale(long v) {
  if (v < 0) v = 0;
  if (v > TOUCH_ABS_FULL) v = TOUCH_ABS_FULL;
  return (uint16_t)(v * TOUCH_AXIS_MAX / TOUCH_ABS_FULL);
}

// Pack the input report: every slot always present (unused slots zeroed), the trailing byte counts the
// populated slots. A lift is tip=0 at the finger's LAST position — lifting at (0,0) makes iOS see the finger
// jump to the top-left corner first (#277, IceScreenTouch poc).
static inline void touch_pack(uint8_t *out, const touch_contact *contacts, int n) {
  int i;
  for (i = 0; i < TOUCH_CONTACTS; i++) {
    uint8_t *s = out + 6 * i;
    if (i < n) {
      uint16_t x = contacts[i].x > TOUCH_AXIS_MAX ? TOUCH_AXIS_MAX : contacts[i].x;
      uint16_t y = contacts[i].y > TOUCH_AXIS_MAX ? TOUCH_AXIS_MAX : contacts[i].y;
      s[0] = contacts[i].tip ? 1 : 0;
      s[1] = contacts[i].id;
      s[2] = (uint8_t)(x & 0xff);
      s[3] = (uint8_t)(x >> 8);
      s[4] = (uint8_t)(y & 0xff);
      s[5] = (uint8_t)(y >> 8);
    } else {
      s[0] = s[1] = s[2] = s[3] = s[4] = s[5] = 0;
    }
  }
  out[6 * TOUCH_CONTACTS] = (uint8_t)(n < 0 ? 0 : n > TOUCH_CONTACTS ? TOUCH_CONTACTS : n);
}
