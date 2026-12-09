#pragma once

namespace lh::openvr {
// SteamVR hides a controller or tracker whose pose is invalid; settings.json "hideLostDevices" (on
// by default) reports a lost one that way, off holds it where it was last seen. A tracker that reacquires mostly
// does so within 0.1 s (report 2026-12-09, two Vive wands as body trackers: 28 losses, 2-98 ms,
// median 46 ms), and hiding it at once made it blink out where stock, coasting, only drifts a
// little. "lostGraceMs" (0 = off, the default) keeps a lost device valid, held where it was last
// seen, that long first. Monado and WiVRn show an invalid pose at the origin, so there it is always
// held; the headset always is too (SteamVR shows its grey tracking-lost screen otherwise).
// hide: the host hides invalid poses (SteamVR) and "hideLostDevices" is on.
inline bool LostPoseValid(bool hmd, bool hide, double lostFor, double grace) {
  return hmd || !hide || lostFor < grace;
}
}  // namespace lh::openvr
