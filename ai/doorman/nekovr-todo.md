# NekoVR: fixes and features to do

From the hardware test in `nekovr.md` (read it first). Ranked. 1–4 are small and stand on their own;
5 (done) and 6 (deferred) are the NekoVR feature.

## Fixes

### 1. Pace the Valve-bootloader transfer (the installer can't flash or restore NekoVR today)
* **Where:** `lh::dfu::Flash` in `src/common/nordic_dfu.cpp` (`kSetPrn, 0, 0` and `Dfu::SendObject`),
  reached from `FlashIndexRadio` (`apps/openhouse-installer/radio.cpp`).
* **Today:** PRN 0 with 1024-byte writes. Through NekoVR's hub the radio's USB wedges after the first
  4 KB object.
* **Change:** for the Valve path only, set PRN 1, write 256 bytes, and wait for each `0x60 0x03`
  receipt (offset check), the same as `~/nekoprobe/flash.py`. Nordic dongles keep the fast path.
  Shape: a `paced` flag or a chunk/PRN argument to `Flash`, passed by `FlashIndexRadio`.
* **Also covers:** Doorman *updates* on an Index radio (installer `ui.cpp`, `dongle.IndexRadio()` →
  `FlashIndexRadio`), which take the same path.
* **Check:** flash and restore `03A54FC33C` from the installer on `xpc` (or any NekoVR radio), then
  flash a real Index once to make sure nothing regressed. Measured with `flash.py`: stock 44 s,
  Doorman 12 s.

### 2. Say what to do when the radio stops answering
* `Dfu::Request`/`SendObject` say "the dongle went away" on a failed write or read, but the radio is
  still there, wedged.
* For the Valve path, say: "the radio stopped answering. Unplug the receiver, plug it back in, then
  try again" (it covers restores too).
* A real unplug can stay "went away". Tell them apart by whether the port is still in
  `FindValveBootloaders()`.
* The "power cycle the headset" texts (`ui.cpp`, restore verify; `radio.cpp`) need receiver wording
  for NekoVR (see 5).
* Strings go through `TR`, so update `resources/locales/*/installer.po`.

### 3. Restore on a non-Index radio isn't the original
* The restore writes Valve's Index app from SteamVR's package. On NekoVR the radio comes back as
  `-RYB` with an extra COM port, not `-NYX`.
* Where a restore is offered for a radio that isn't an Index `-RYB`/`-LYM`, say it puts Valve's
  firmware on, not the maker's.
* Optional, only if NekoVR sends their app: "Restore from file" (a `.bin`) through the same flasher.

### 4. `dongle.py` misses Index-build Doorman radios
* `doorman/tools/dongle.py:34` only takes names starting with "Doorman Dongle". The Index build is
  "Doorman Valve Index Radio".
* Fix: match `startswith("Doorman")`. Check the other tools that filter the same way
  (`grep -rn '"Doorman Dongle"' doorman/tools`).
* Side note: the tools use the `hid` PyPI package (`hid.Device`), which needs `hidapi.dll` on
  Windows. `hidapi` (cython) works out of the box there.

## Found in the #206/#207 reviews, not fixed yet

Left out of #207 on purpose (old bug, not NekoVR, or needs a decision). Ranked.

### Fix first
* **A. Installer errors in English.** `FlashIndexRadio` (`apps/openhouse-installer/radio.cpp`, e.g.
  :993 "didn't come up in its bootloader, unplug it…") builds its errors without `TR()`, and
  `j.Fail(error)` shows them as is. Users in ja/ko/ru/tr/zh-Hans see English exactly when a flash fails.
  Wrap them all in `TR()`/`lh::i18n::Fmt` in one PR **after #206 merges** (it edits the same errors).
* **B. Restore texts still promise "back".** On a NekoVR radio Restore puts Valve's firmware on, not
  the original. Still saying otherwise: `ui.cpp` ~1222 "Puts the original firmware back" (Restore
  Firmware subtitle), ~1619 "Puts SteamVR's radio firmware back" (tile), ~2000 "The radio running
  Doorman gets SteamVR's firmware back" (step), ~2169 "The radio gets SteamVR's firmware back" (restore
  popup, right under the NekoVR line). Drop "back"/"original", re-extract, translate the 5 locales.
* **C. `dongle.py flash` can report the wrong dongle.** After the UF2 copy (`doorman/tools/dongle.py`
  ~109) it waits for *any* "Doorman Dongle", and `bank_update`'s reconnect (~220) for any device. With
  two dongles plugged in it prints the other one's info and a failed flash goes unnoticed. Fix: note
  the serial before the reboot and wait for that serial.

### Resolved by item 5
* **D. Is flashing a NekoVR receiver supported?** Yes, from its own page (Doorman > Dongle > NekoVR
  receiver, and Restore Firmware > NekoVR receiver), with its own warning. The Valve Index page no longer
  lists radios behind a NekoVR hub, and its popups lost #207's NekoVR lines.
* **E. Restore popup has no Index-only warning any more.** It has it again ("This is only for the Valve
  Index…"): NekoVR radios restore from their own page, so the line no longer contradicts anything.

### Later
* **F. `dongle.py` commands now reach the Index radio** when it's the only Doorman device (wanted by
  item 4): reset, forget, pair, home, repeater set. `crash-test 1` three times within 10 s of boot
  sends it into Valve's bootloader (28DE:2104), where dongle.py can't see it (power cycle or
  installer restore fixes it). Cheap guard: `crash-test` takes `prefix="Doorman Dongle"`.
* **G. `DONGLE=<Index radio serial> dongle.py dfu|flash|bank-update`** says "dongle app not found"
  instead of saying the Index radio is refused (update it through the installer).
* **H. Linux DFU port has no write timeout.** The DFU serial port opens blocking with no write timeout
  (Windows has 2 s), so a hub wedge mid-transfer can hang the job instead of failing. Fix (O_NONBLOCK +
  poll, tcflush before close) needs a Linux hardware test.
* **H. Empty product string.** The driver (`src/transport/usb/doorman_dongle.cpp:129`) takes a dongle
  whose product string is empty; `dongle.py`'s `dongles()` doesn't. Match the driver or note it in
  `dongle-fw.md`.

## NekoVR feature

### 5. A "NekoVR receiver" entry in the installer (done)
* **Finding radios:** `FindNekoVrRadios()` (`apps/openhouse-installer/radio.cpp`). Every radio, in every
  state, sits directly behind the receiver's hub (`1A86:8091` 4 radios, `1A86:809E` 7); hub port = radio
  number. `lh::dfu::NekoVrHubPort` (`src/common/nordic_dfu.cpp`) finds the parent hub (Windows:
  `CM_Locate_DevNode` → `CM_Get_Parent`, port from the last `USB(n)` of the location path; Linux: the sysfs
  device dir's parent, port from the dir name's last `.n`). The parsing, `ParseNekoVrHubPort`, has a unit test.
  States: NekoVR app (`-<port>YX`), Valve app (`28DE:2102 -RYB`), bootloader (`28DE:2104`), Doorman (`6767:0727`).
* **UI** (`ui.cpp`, `DongleStep::NekoWarning` / `Neko`): a tile next to Valve Index and one in Restore
  Firmware (restore only). A warning with an "I understand" checkbox (Doorman devices only; NekoVR's
  firmware can't be put back; 4 radios kept in step), then one section per receiver with a row per radio,
  Flash / Restore per radio and Flash all / Restore all. Flash skips radios already on the packaged
  Doorman; Restore takes Doorman and bootloader radios only, and Restore all leaves bootloader radios out
  (one parked there after a failed flash usually still holds NekoVR's app, and a replug brings it back:
  nekovr.md 14:14; one still in its bootloader after a replug has no app left: 14:22, image type 255). A
  muted line under the all-buttons says so when a receiver has one: replug, then use that radio's own Restore.
  `1A86:8091` is also the generic CH334 hub, so only Index-build Doorman dongles count behind it, and a hub
  (either id) counts as a receiver only with at least 3 radios behind it (a headset has at most 2).
* **Job** (`FlashNekoVrRadios`): one radio at a time through `FlashIndexRadio`, each verified by its hub
  port (Doorman at the packaged version, or Valve's app) within 20 s. It stops at the first failure and
  says the rest weren't touched.
* **Also fixed:** the Index restore check looks for that radio, not "no Doorman Index radio anywhere";
  the dongle updater checks the flashed radio's serial, and points a NekoVR radio to its page on failure.
  The Index page keeps its one-Doorman-radio rule, but radios behind a NekoVR hub don't count.
* **Not checked on hardware yet:** the whole page (written after the test of 2026-12-04), tracking through
  a Doorman NekoVR radio, and several `6767:0727` radios at once in the driver (`host.md`).

### 6. Board descriptor `doorman/boards/nekovr.json` (deferred)
* `kind: index_radio`, own id and display name "NekoVR receiver", `pair_page 0xDF000`, no LED or FEM
  (unknown, and Doorman drives none).
* The firmware stays the idx image. Only the name and id change, so the manager and the installer's
  home show "NekoVR receiver" instead of "Valve Index".
* Follow `doorman/boards/ADDING_DEVICES.md`.
* Deferred: 5 verifies each radio by its hub port, so it needs no board id. Until this lands, flashed
  NekoVR radios show as "Valve Index" in the dongle manager.

### 7. Single-radio NekoVR dongles (deferred: needs a probe first)
* NekoVR also sells single-radio dongles. They're probably not behind a WCH hub, so the NekoVR page
  (`FindNekoVrRadios`, hub + port) never finds them.
* On NekoVR's firmware they show nowhere. On Valve's `-RYB` firmware they show on the Valve Index page.
* Before supporting them, probe a real one with `snap.ps1` in each state: VID:PID, USB serial, parent device.
  Support would likely mean recognising `-<digit>YX` without a hub, plus another post-flash check (no hub port).

### 8. Kotletka-Dongle 2.0 could pass as a NekoVR receiver (open: needs a check)
* nekovr.md:50 says NekoVR's board sync is what the open-hardware Kotletka-Dongle 2.0 calls "Tundra SW".
* If such a board names its radios `-<n>YX` (or `-RYB`) behind a WCH `1A86:8091`/`809E` hub with 3+ radios,
  `FindNekoVrRadios` lists it as a NekoVR receiver and Flash all overwrites its firmware.
* Check a Kotletka board's USB serials and hub before relying on the current rule.

### Not now
* **Wired board sync (P0.26/P1.05), LED pin, TX power parity in the firmware:** Doorman's
  over-the-air "dongles in step" (`protocol.md`) already lines up radios that hear each other.
  Revisit only if a two-radio test on one board shows loss.
* **Backing up NekoVR's app:** impossible over USB (no read opcode). SWD only.

## Question behind 5–6

5 was built anyway (host side only, behind a warning that says all of this). The two hardware checks below
are still open.

Doorman pairs only with devices running Doorman radio firmware: Vive Tracker 1.0 and Index
controllers (Tracker 3.0 / Tundra share the layout, untested). Most NekoVR owners use stock
trackers. Build 5–6 when Doorman supports the trackers NekoVR users have, or when there are users
with Index controllers who want it.

Before building, on hardware:
1. Pair a Doorman device through a NekoVR radio and check it tracks.
2. Put 2 radios of one board on Doorman and compare loss against 1.
