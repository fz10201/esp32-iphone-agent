#include "phone_battery.h"

#ifdef HID_TRANSPORT_BLE
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "ble_hid.h"           // ble_hid_session()
#include "ble_hid_target.h"    // BleHidTarget::peer()
#include "hid_mode.h"          // hid_ble()
#include "nimble/nimble/host/include/host/ble_hs.h"
#include "nimble/nimble/host/include/host/ble_gatt.h"
#include "nimble/nimble/host/include/host/ble_uuid.h"
#include "nimble/porting/nimble/include/os/os_mbuf.h"

namespace {

struct ReadJob {
    SemaphoreHandle_t done;
    int level;   // 0-100 once read, else -1
    int error;   // BLE_HS status when the procedure failed
};

// ble_gatt_attr_fn: one call per matching attribute, then a final call with
// attr == NULL (error->status BLE_HS_EDONE when all went well).
int onRead(uint16_t, const ble_gatt_error *error, ble_gatt_attr *attr, void *arg) {
    ReadJob *job = static_cast<ReadJob *>(arg);
    if (attr == nullptr) {
        if (error != nullptr && error->status != BLE_HS_EDONE && job->level < 0) {
            job->error = error->status;
        }
        xSemaphoreGive(job->done);
        return 0;
    }
    if (attr->om != nullptr && job->level < 0) {
        uint8_t v = 0;
        if (os_mbuf_copydata(attr->om, 0, 1, &v) == 0 && v <= 100) {
            job->level = v;
        }
    }
    return 0;
}

}  // namespace

int phone_battery_level() {
    if (!hid_ble()) return -1;  // USB input mode: no BLE link to read over
    int handle = BleHidTarget::peer(ble_hid_session());
    if (handle < 0) return -1;  // phone not on the BLE link right now

    ReadJob job{};
    job.level = -1;
    job.done = xSemaphoreCreateBinary();
    if (job.done == nullptr) return -1;

    // Read Using Characteristic UUID over the full range: one ATT round trip,
    // no service discovery dance. iOS resolves 2A19 to its own battery level.
    // (BLE_UUID16_DECLARE fails in C++: address of rvalue; init at runtime.)
    ble_uuid16_t u{};
    u.u.type = BLE_UUID_TYPE_16;
    u.value = 0x2A19;
    int rc = ble_gattc_read_by_uuid((uint16_t)handle, 1, 0xffff,
                                    (const ble_uuid_t *)&u, onRead, &job);
    int out = -1;
    if (rc == 0 && xSemaphoreTake(job.done, pdMS_TO_TICKS(1500)) == pdTRUE) {
        out = job.level;
    }
    vSemaphoreDelete(job.done);
    return out;
}

String phone_battery_reply() {
    if (!hid_ble()) return "err no Bluetooth HID link (USB input mode)";
    int lvl = phone_battery_level();
    if (lvl < 0) return "err phone battery unreadable (no link, or the phone does not serve it)";
    return "ok " + String(lvl);
}

#else

int phone_battery_level() { return -1; }
String phone_battery_reply() { return "err this build has no Bluetooth HID"; }

#endif
