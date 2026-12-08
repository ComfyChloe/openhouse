# Link keys: only a device's own dongle reaches it over the air

A device radio and the dongle it's paired to share a 128-bit key (`doorman/common/ohauth.h`). Once a device has
one, every downlink frame it takes (feature reports and commands for its main MCU, its own updater `Y`/`Z`/`[`/`R`)
must come in a POLL tagged with that key. So nobody else can reach the device, its main MCU or its firmware over
the air: not a second dongle, not a stray nRF. Over USB nothing changes. Radio updates aren't signed: whoever has
the dongle can flash any build to the devices paired to it.

## Keys
* The dongle has one secret (32 bytes, after the pairing list in the pairing page, `KMAGIC`), made once from the RNG.
  A device's key is BLAKE2s(secret, "ohdk" id epoch); the epoch (pairing entry `key`, bits 0-14) goes up with every
  exchange, so an exchange with an impostor only yields a key the real device never gets. Bit 15: the device has
  shown it holds the current key (its `N` tag).
* The device keeps its key twice (gen + key + check, magic written last): the top of the app area and the top of
  staging (Tracker 1.0: 0xF800 and 0x1F400, `STAGE_MAX` 0xF400; Index family: 0xF000 and 0x1E000, `STAGE_MAX`
  0xE000, which also keeps staging off the page with Valve's record at 0x1F800). At boot the newer whole copy wins
  and both are rewritten. **To check on hardware**: after a wireless radio update the device should still say
  keyed (flag 1 in its `N`). If a stock bootloader erased both pages, it would come back without a key.

## One dongle at a time
A device with a key belongs to the dongle it's from: it keeps that dongle's network base with the key and answers
only its beacons (`join_mine`), and stays only once that dongle proves it has the key: a tagged frame within 3 s of
joining (the dongle sends a tagged `k` when the device's `N` checks out). Otherwise it leaves and keeps looking for its
own. So another dongle that still lists it can't take it, and if its dongle is gone the user pairs it again (pairing
lets it join any dongle with pairing open, and the exchange there replaces the key). A device without a key joins any
dongle that lists it, and gets that dongle's key in its first exchange.

Updates: a wireless radio update keeps the key (two copies, outside what an install writes); a device that comes back
without one gets a new key from its dongle on its own (an exchange whenever it has none: the dongle's kept key only
changes once the device proves it has the new one, so a fake "no key" changes nothing). Dongle updates keep the
secret (pairing page). A dongle downgraded to firmware without link keys and back loses it: its devices then pair
again.

## Confirmation
A device's new key is locked (no more exchanges, outside pairing) only once its dongle confirms it: the dongle saves
the key when the device's tagged `N` checks out and then sends a tagged `k`; the device marks its flash copies
confirmed (one word to 0, no erase). Until then it still takes an exchange, so a dongle that lost the exchange (the
device rejoined while saving the key, which stalls its radio) just runs another. The dongle also keeps each entry's
pending epoch across sessions (RAM), so a rejoin right after the exchange still confirms it.

## Exchange (X25519, ~0.3 s on the nRF51, on its own stack above the firmware's RAM)
A device takes one while it has no key or for 60 s after it paired. The dongle offers one to any device that says it
has no key (at most every 30 s once it had one; every exchange uses an epoch never used before, reserved 16 at a
time in flash) and keeps the new key pending until the device's tagged `N` shows it has it.

| Frame (air updater, `0xF0`) | Direction | |
|---|---|---|
| `N` nonce[8] flags [tag8] | device | at every join, on `n`, a second after a refused POLL. Flags: 1 keyed (tag = SipHash(key, "ohN1" nonce flags)), 2 takes an exchange, 4 its exchange key is ready, 8 refused a POLL |
| `n` | dongle | say `N` |
| `e` pub[32] | dongle | an exchange: the dongle's X25519 key (from its secret) |
| `d` pub[32] | device | its X25519 key (made fresh for each exchange) |
| `w` wrapped[16] | dongle | the key XOR BLAKE2s(shared, "ohk1" e d id) |
| `k` | dongle | tagged, nothing else: proves to a keyed device that this is its dongle |

The dongle tags everything once `w` is acked; the device keeps the key (flash) once a tagged POLL checks out with
it, and says `N` keyed. The dongle marks it confirmed.

## Tagged POLLs
First frame `[13][0xF1][ctr u32][tag8]`, tag = SipHash-2-4(key, "ohD1" nonce ctr slot frames-after-it). The nonce
is the device's, new at every join; ctr counts up from 1 per session, a resend keeps its ctr. A keyed device takes
an untagged POLL only if every frame is `n`, or `e`/`w` while it takes an exchange; anything else (an empty one
too) isn't taken or acked. The dongle holds downlink for 600 ms after a join until the device's `N` (radios without
link keys never send one: untagged after that).

## Tests
* `doorman/test/auth_pentest.py`: the radio firmware in Unicorn (both families) against a reference dongle written
  from this spec: the first exchange, untagged refused, replays, counters, every bit flipped, frames added, other
  slots and keys, small-order keys, exchanges outside the window, key copies at boot, 4000 random POLLs, stack use.
* `doorman/test/auth_host_test.py`: SipHash (the paper's vectors), BLAKE2s (hashlib, RFC 7693), X25519 and the wrap,
  under ASan/UBSan.
* `doorman/test/hop_test.c` `test_link_keys`: the dongle's side (link.c), impostor `N`/`d` included.
