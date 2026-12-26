# TamaTime Link

A personal fork of [TamaTime by Stefan Bauwens](https://github.com/StefanBauwens/TamaTime)
for Tama Link 2.7.0 and Pebble. It uses its own UUID, leaving the original face
and [TE4P](https://github.com/StefanBauwens/Tamagotchi-Emulator-Pebble) intact.
No firmware, personal credentials, watch IDs or game saves are included.

## Setup

Open the compiled PBW in the Pebble mobile app. On iPhone, use AirDrop
or Files → Share → Pebble, then select **TamaTime Link** and open its settings.
Use your own Tama Link base URL ending in **/watchface** (e.g.
https://example.org/tama-link/watchface) and the same **x-pebble-id** as TE4P.
Prefer HTTPS. Keep the ID private. The phone stores the ID locally. Only
enter it again when switching servers or replacing it. Leave the address
empty to disconnect. Never use /pebble for a watchface.

- **Al gesto del polso** is the default. A tap or wrist flick starts about
  four seconds of movement. Repeated triggers within eight seconds are
  ignored. Automatic playback stops at 10% charge when unplugged.
- **Alla luce** starts the same four-second playback when the backlight comes
  on. It never turns the light on. This uses the SDK 4.44 BacklightService on
  Time 2, Round 2 and 2 Duo. Older models use the gesture setting instead.
- **Sempre in movimento** replays the walk continuously while the face is
  visible, without needing a gesture. This uses more power. It is independent
  of the clock's seconds setting and does not increase network frequency.
- **Statico** displays the still only.
- **Stile Studio** defaults to a dedicated high-contrast face on Time 2 and
  Round 2. It shows local date and time, battery level, the LCD and status,
  with a compact layout when Timeline Peek leaves less room. Turn it off
  to restore the classic artwork. Other platforms keep their original face.
- **Tamagotchi in grande** enlarges the LCD or swaps the two classic displays.
  **Mostra i secondi** is off by default.

The phone fetches on startup, at minute changes and on a new connection.
The watch replays recent LCD poses locally, without running a second game.
A visible change in activity, sleep, takeover, pause or insufficient history
can result in a still at the next sync. Allow a full sync after returning
from the game. OFFLINE or a circled exclamation indicates unavailable or expired data.
The last picture remains when updates stop for 125 seconds. The attention
vibration follows the server flag and respects Quiet Time where supported.
No animation step can generate a vibration.
Legacy Tama Link servers display a still. Configuration uses Italian labels.

## Battery history and playback confirmation

Version 3.0 keeps the Link 2.0 UUID and settings key. **Storico batteria**
defaults to on. Switch it off in the phone settings to omit X-Tama-Power
while continuing to receive motion. No samples are sent on startup, configuration
fetches or retries of a previous image. The watch reads the last OS charge
state during its existing minute request. The companion forwards these
decimal CSV fields in one optional header, without adding a timer or fetch.

| Position | Meaning |
| --- | --- |
| 1 | Protocol version 1 |
| 2–4 | Reported percentage, charging, cable connected |
| 5–6 | Playback (0 gesture, 1 continuous, 2 still, 3 backlight), seconds enabled |
| 7 | 1 Emery, 2 Gabbro, 3 Flint, 4 Basalt, 5 Diorite, 6 Chalk, 7 Aplite |
| 8 | Last validated playable steps, excluding the closing step |
| 9–10 | Large LCD, Studio layout |
| 11 | Number of local playback advances since last queued watch request, saturated at 65535 |

Tama Link 2.7.0 keeps up to seven days on your own server if PEBBLE_ID is
configured. See **Personalizza → Batteria Pebble**. Steps describe the
previously accepted packet and advances count local playback operations.
Neither measures screen views. The percentage is for the whole watch and
may stay flat across many samples. For comparisons use the same watch,
layout, LCD size, seconds setting and similar activity. Test each mode
for at least 24 hours, including Statico as a baseline.

## Build and test

Use the [Pebble SDK](https://developer.repebble.com/sdk/) and Node.js.
Tested with SDK 4.44. The repository deliberately includes no personal
hostname. For a personal build, add this entry inside the pebble object
in a private copy of TamaTime/package.json, replacing example.org with
your own hostname. Only include the hostname. Keep that copy local.

```json
{
  "manifestVersion": 2,
  "usesPermissions": [{
    "name": "Internet",
    "parameters": { "domains": ["example.org"] },
    "reason": "Receive my pet from Tama Link and optionally send watch battery status.",
    "required": true
  }]
}
```

With a configurable server, the phone may prompt for a new domain on first
use. Approve only your own service. For local network servers see the
[RePebble permissions guide](https://developer.repebble.com/guides/plugins/preview/).
From the repository root run the following commands.

```sh
cd TamaTime
npm ci --ignore-scripts
pebble build
cd ..
node --test test/companion.test.cjs
PBW_PATH=TamaTime/build/TamaTime.pbw node --test test/companion.test.cjs
cc -std=c99 -Wall -Wextra -Werror test/motion_test.c TamaTime/src/c/motion.c -o /tmp/tamatime-codec
/tmp/tamatime-codec
cc -std=gnu99 -Wall -Wextra -Werror -Itest/stub test/playback_test.c TamaTime/src/c/motion.c -o /tmp/tamatime-playback
/tmp/tamatime-playback
```

The bundle is TamaTime/build/TamaTime.pbw. The classic artwork, layout,
clock font and legacy LCD mapping are from upstream. This fork has no
affiliation with Bandai or Pebble.

## Motion protocol v1

The phone adds X-Tama-Motion: 1 to GET /watchface/state with x-pebble-id
and forwards the JSON motion byte array to the watch. Each response stands
alone. The 70–448 byte packet uses the following offsets.

| Bytes | Meaning |
| --- | --- |
| 0 | Version 1 |
| 1 | Attention, stale and paused in bits 0–2 |
| 2–3 | Edition (0 unknown, 1 P1, 2 P2), stage (255 unknown) |
| 4–67 | 32 × 16 still, row major, most significant bit first |
| 68–69 | Sprite count (0–8) and step count (0–160) |
| 70 onward | Each sprite has one byte each for width and height, then tightly packed pixels in row-major order, least significant bit first. Each step is a little-endian 16-bit value with x in bits 0–4, y in 5–8, sprite index in 9–11 and duration in 12–15 (add one and multiply by 50 ms). |

The first and final steps match the still. The last is a closure marker
and has no playback delay. Invalid optional motion falls back to the still.
Malformed headers cannot replace the last valid display.
