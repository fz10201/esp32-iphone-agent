// Host test for the touch digitizer report packing (src/hid/touch_report.h).
// make -C hardware/tests check-hid
#include <cassert>
#include <cstdio>
#include <cstring>
#include "../hid_bridge/src/hid/touch_report.h"

int main() {
  // abs frame -> digitizer axis: centre lands at 5000, edges clamp
  assert(touch_scale(16384) == 5000);
  assert(touch_scale(0) == 0);
  assert(touch_scale(32767) == 10000);
  assert(touch_scale(-5) == 0);
  assert(touch_scale(40000) == 10000);

  uint8_t r[TOUCH_REPORT_LEN];

  // single finger down at centre: tip=1, id=0, x=y=5000 little-endian, second slot zeroed, count 1
  touch_contact down[] = {{1, 0, 5000, 5000}};
  touch_pack(r, down, 1);
  assert(r[0] == 1 && r[1] == 0);
  assert(r[2] == (5000 & 0xff) && r[3] == (5000 >> 8));
  assert(r[4] == (5000 & 0xff) && r[5] == (5000 >> 8));
  for (int i = 6; i < 12; i++) assert(r[i] == 0);
  assert(r[12] == 1);

  // lift keeps the last position with tip=0, count still 1
  touch_contact lift[] = {{0, 0, 5000, 5000}};
  touch_pack(r, lift, 1);
  assert(r[0] == 0 && r[2] == (5000 & 0xff) && r[12] == 1);

  // empty report: all slots zero, count 0 (sent after the lift)
  touch_pack(r, NULL, 0);
  for (size_t i = 0; i < TOUCH_REPORT_LEN; i++) assert(r[i] == 0);

  // pinch: two contacts, ids 0/1, count 2; axes clamp at 10000
  touch_contact pinch[] = {{1, 0, 12000, 4000}, {1, 1, 3000, 4000}};
  touch_pack(r, pinch, 2);
  assert(r[0] == 1 && r[1] == 0 && r[2] == (10000 & 0xff) && r[3] == (10000 >> 8));
  assert(r[6] == 1 && r[7] == 1 && r[8] == (3000 & 0xff));
  assert(r[12] == 2);

  printf("test_touch_report OK\n");
  return 0;
}
