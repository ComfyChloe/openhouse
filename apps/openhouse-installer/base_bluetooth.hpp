// 1.0 base stations' main chip (lhbs or Valve's firmware) over the PC's Bluetooth, the way SteamVR's vivelink does it
// through a VIVE Link Box, without one. HTC's Bluetooth app (2.x) on the station takes the image through its WICED
// upgrade service and writes it to the main chip itself; the station then restarts on it.
//
// The update (from vivelink, see tools/bs_ota.py --mcu):
//   power characteristic 0000cb01 <- 16 04 + the new MCU version as three ASCII digits ("436")
//   control point e3dd50bf <- 0 (start, for the main chip; 1 is the Bluetooth chip's own update)
//                          <- 2 + u32 LE size
//   data 92e86c7a          <- the image, 20 bytes per write
//   control point          <- 3 + u32 LE CRC-32, then 4 (the Bluetooth app writes it to the main chip)
// HTC's app answers a command it took with ATT error 1 ("Invalid Handle") and one it refused with success, and it
// refuses notifications: the write's answer is the result.
//
// Linux: BlueZ over D-Bus (libdbus-1, loaded at runtime). Windows: WinRT (Windows 10 1709 or newer).
#pragma once

#include <functional>
#include <string>
#include <vector>

namespace openhouse::installer {

struct BleStation {
  std::string id;     // Linux: BlueZ device path; Windows: the address as 12 hex digits
  std::string name;   // "HTC BS 7A90F2"
  int rssi = 0;
};

// A Bluetooth adapter that's on (and does Bluetooth LE).
bool BluetoothAvailable();
// The 1.0 base stations heard lately (only 1.0: 2.0 stations advertise as "LHB-..."). Starts scanning on the first
// call and keeps it going until StopBleScan().
std::vector<BleStation> ScanBleStations();
void StopBleScan();

// The MCU version vivelink sends for an image: Valve's "lighthouse_tx_htc_2_0-436-..." names it, lhbs reports 436.
std::string McuVersionFor(const std::string& fileName);

// Uploads image to the station's main chip; progress 0..1. The station restarts on the new firmware by itself a few
// seconds after this returns true.
bool FlashBleStation(const BleStation& station, const std::string& image, const std::string& version,
                     const std::function<void(float)>& progress, std::string* error);

}  // namespace openhouse::installer
