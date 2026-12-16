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

// The job and its semaphore live in static storage (qunkong Batch D FW-4): NimBLE's host task can
// call onRead after the waiter timed out and returned — the old stack-frame job was then freed
// memory and its semaphore already deleted, so a late callback crashed the board (Guru Panic).
// `gen` stamps the in-flight read; the callback receives it as its arg and may touch s_job only
// while it is still the current generation. The semaphore is created once and never deleted.
static ReadJob s_job;
static uint32_t s_gen;          // generation of the in-flight read; 0 = none
static portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;

// ble_gatt_attr_fn: one call per matching attribute, then a final call with
// attr == NULL (error->status BLE_HS_EDONE when all went well).
int onRead(uint16_t, const ble_gatt_error *error, ble_gatt_attr *attr, void *arg) {
    uint32_t gen = (uint32_t)(uintptr_t)arg;
    SemaphoreHandle_t done = nullptr;
    portENTER_CRITICAL(&s_lock);
    if (gen && gen == s_gen) {
        if (attr == nullptr) {
            if (error != nullptr && error->status != BLE_HS_EDONE && s_job.level < 0) {
                s_job.error = error->status;
            }
            done = s_job.done;
        } else if (attr->om != nullptr && s_job.level < 0) {
            uint8_t v = 0;
            if (os_mbuf_copydata(attr->om, 0, 1, &v) == 0 && v <= 100) {
                s_job.level = v;
            }
        }
    }
    portEXIT_CRITICAL(&s_lock);
    if (done) xSemaphoreGive(done);
    return 0;
}

}  // namespace

int phone_battery_level() {
    if (!hid_ble()) return -1;  // USB input mode: no BLE link to read over
    int handle = BleHidTarget::peer(ble_hid_session());
    if (handle < 0) return -1;  // phone not on the BLE link right now

    portENTER_CRITICAL(&s_lock);
    s_job.level = -1;
    s_job.error = 0;
    if (!s_job.done) s_job.done = xSemaphoreCreateBinary();
    uint32_t gen = ++s_gen ? s_gen : ++s_gen;  // never 0; wraps only after 4e9 reads
    SemaphoreHandle_t done = s_job.done;
    portEXIT_CRITICAL(&s_lock);
    if (!done) return -1;
    xSemaphoreTake(done, 0);  // drop a give that arrived after a previous read timed out

    // Read Using Characteristic UUID over the full range: one ATT round trip,
    // no service discovery dance. iOS resolves 2A19 to its own battery level.
    // (BLE_UUID16_DECLARE fails in C++: address of rvalue; init at runtime.)
    ble_uuid16_t u{};
    u.u.type = BLE_UUID_TYPE_16;
    u.value = 0x2A19;
    int rc = ble_gattc_read_by_uuid((uint16_t)handle, 1, 0xffff,
                                    (const ble_uuid_t *)&u, onRead, (void *)(uintptr_t)gen);
    int out = -1;
    if (rc == 0 && xSemaphoreTake(done, pdMS_TO_TICKS(1500)) == pdTRUE) {
        portENTER_CRITICAL(&s_lock);
        out = s_job.level;
        portEXIT_CRITICAL(&s_lock);
    }
    // Close this generation: a late callback now finds s_gen != gen and touches nothing.
    portENTER_CRITICAL(&s_lock);
    if (s_gen == gen) s_gen = 0;
    portEXIT_CRITICAL(&s_lock);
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
