#pragma once
#include <Arduino.h>

// The PHONE's battery level, read over the live BLE HID link: iOS serves the
// Bluetooth Battery Service (0x180F / Battery Level 0x2A19) system-wide, and
// ATT is symmetric — once bonded, the peripheral may query the central's GATT
// server on the same connection. 0-100, or -1 when unreadable (no BLE link,
// service absent, read refused, timeout).
int phone_battery_level();
// For the command table: "ok 87" or "err <why>".
String phone_battery_reply();
