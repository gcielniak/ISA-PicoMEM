// Boards without btstack: Bluetooth is reported as unavailable.
#include "pm_bluetooth_scan.h"

bool pm_bluetooth_scan_init(void) { return false; }
bool pm_bluetooth_scan_start(void) { return false; }
bool pm_bluetooth_connect_device(uint8_t device_index) { (void)device_index; return false; }
const char *pm_bluetooth_mouse_status(void) { return "Not available"; }
const char *pm_bluetooth_slot_status(pm_bluetooth_slot_t slot) { (void)slot; return "Not available"; }
const char *pm_bluetooth_slot_name(pm_bluetooth_slot_t slot) { (void)slot; return ""; }
