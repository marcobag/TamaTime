# TamaTime Link

A personal fork of [TamaTime by Stefan Bauwens](https://github.com/StefanBauwens/TamaTime)
for Tama Link 2.6.0 and Pebble. It uses its own UUID, leaving the original face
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
- **Sempre in movimento** replays the walk continuously while the face is
  visible, without needing a gesture. This uses more power. It is independent
  of the clock's seconds setting and does not increase network frequency.
- **Statico** displays the still only.
- **Tamagotchi in grande** swaps the two displays. **Mostra i secondi**
  is off by default.

The phone fetches on startup, at minute changes and on a new connection.
The watch replays recent LCD poses locally, without running a second game.
A visible change in activity, sleep, takeover, pause or insufficient history
can result in a still at the next sync. Allow a full sync after returning
from the game. A circled exclamation indicates unavailable or expired data.
The last picture remains when updates stop for 125 seconds. The attention
vibration is derived from the server flag, never from a playback step.
Legacy Tama Link servers display a still. Configuration uses Italian labels.

## Build and test

Use the [Pebble SDK](https://developer.repebble.com/sdk/) and Node.js.
From the repository root run the following commands.

```sh
cd TamaTime
npm ci --ignore-scripts
pebble build
cd ..
node --test test/companion.test.cjs
cc -std=c99 -Wall -Wextra -Werror test/motion_test.c TamaTime/src/c/motion.c -o /tmp/tamatime-codec
/tmp/tamatime-codec
cc -std=gnu99 -Wall -Wextra -Werror -Itest/stub test/playback_test.c TamaTime/src/c/motion.c -o /tmp/tamatime-playback
/tmp/tamatime-playback
```

The bundle is TamaTime/build/TamaTime.pbw. The original artwork, layout,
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
