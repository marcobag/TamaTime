# Beeplet

Beeplet and Beeplet Care by Marco Baglivo.

A personal fork of [TamaTime by Stefan Bauwens](https://github.com/StefanBauwens/TamaTime)
for the Beeplet server and Pebble. It uses its own UUID, leaving the original face
and [TE4P](https://github.com/StefanBauwens/Tamagotchi-Emulator-Pebble) intact.
No firmware, personal credentials, watch IDs or game saves are included.

## Beeplet 5.6

If you already use 5.0 through 5.5, update the **Beeplet** watchface in place.
Beeplet Care 5.0 still works. Care 5.4 updates the creator name in the package.
The watchface UUID, profile, AppMessage keys, network
permissions and plugin contract stay the same. Existing weather and scene
settings carry over. The default **Scena** setting is **Automatica**.

Seconds start off on both a new install and the first upgrade from 5.5
or earlier, including before the phone reconnects. To enable them, turn on
**Mostra i secondi** in the watchface settings. The choice persists across
restarts. The switch now controls two smaller digits immediately to the
right of the minutes on all seven platforms. In 12-hour mode AM or PM
shares that column. The pet's status stays centered below the LCD.

For a new installation, install **Beeplet** first, then **Beeplet Care** if you want quick care. Configure
the watchface once. Its bundled phone plugin runs when requested, including
while Care is in the foreground. The watchface still works on its own.

### Sitter on the watch

The shield with a heart means the sitter is active, including during sleep
and with both battery and date hidden. A wrist tap reveals the estimated
end time for five seconds, even in Statico. A manual shift has no deadline.
During the last five minutes the shield shows an exclamation mark and turns
amber on colour screens. A brief silent warning appears once as the watch
enters that window. The shield clears when a shift ends or its data expires.

In Studio and Living World, **In basso → Automatico** shows food in yellow
and happiness in pink, sleep with the pet's wake time, or an approaching
evolution. An unresolved need takes priority. The most recent confirmed
automatic care can briefly replace this strip for six seconds at sync.
The icon moves with existing watch updates. Statico and battery power at
20% or less keep it still. The shield, wrist tap and confirmations add no
polling, periodic timer, vibration or watch storage writes.

Originale uses the lower indicator row for brief messages. Compact faces
use the date area and put hearts in the free margin when space permits.
The shield works with existing v1 context. **Beeplet Server 3.4.5** adds
care confirmations. Updating the watchface leaves Beeplet Care unchanged.

| Project | Role | Pebble targets |
| --- | --- | --- |
| [Beeplet](TamaTime) | Watchface, local animation, charge history and phone plugin | All seven SDK targets |
| [Beeplet Care](TamaCare) | Quick Launch app for confirmed care | Time 2, Round 2, 2 Duo |

Use the [Pebble mobile app with plugin support](https://developer.repebble.com/guides/plugins/preview/)
(2.0 or later) and a Beeplet server with the pet loaded, PEBBLE_ID set and
the /watchface/state and /watchface/quick routes. The server and TE4P keep
their existing configuration. The source directories keep their historical names.

### Updating from 4.x

1. Update the watchface in place, select it, then check its saved connection.
   The watchface and Care keep their UUIDs and AppMessage key assignments.
   The 4.3 profile, display preferences and playback mode carry over.
2. Update Care in place. Grant PetCare and InvokeAction for Beeplet. LaunchApps
   is optional for the TE4P shortcut. Assign Care in Settings → Quick Launch.
   Opening Care clears its obsolete 4.x credentials. If the two apps had
   different accounts, verify the watchface pet before confirming a care.
3. For Dashboard, enable **Condividi con Dashboard** in the watchface settings.
   Select the new Beeplet source (same tama/pet, new provider UUID) and remove
   only the [retired standalone plugin](TamaPlugin) from the phone.

### Sharing and power

The existing watchface profile stays in its per-UUID localStorage on the
phone. Care has no settings page or network access. The plugin holds the
server's one-use revision in secureStorage. A menu ticket expires for writes
after 70 seconds. The provider also discards queued confirmations that have
waited 8.5 seconds and never retries a POST. See [Care](TamaCare) for the
read-only result checks.

Sharing the pet's name and needs with Dashboard and other compatible
consumers is off by default. It resets on account changes. Care uses
separate permissions and works with this switch off. When enabled, the
provider reuses the 13-byte status from a minute sync for requested fields
it can supply. It can reuse a recent Care reading, or request /quick for
missing details, such as a name. Readings expire within 60 seconds. A tile
already displayed by another app may persist until that app refreshes.
No Dashboard timer, Care timer or extra AppMessage is needed to play an
animation. The watchface receives motion directly even if the plugin is idle.

## Reading the dial

The clock and the complete 32 × 16 LCD have independent areas. Changing
the size preserves the last image and its position in the motion sequence.
The following dimensions are the LCD bounds in native screen pixels.

| Platform | Screen | Originale or compact | Large | Studio / Living World |
| --- | --- | --- | --- | --- |
| Aplite, Basalt, Diorite, Flint | 144 × 168 | 96 × 48 | 128 × 64 | — |
| Chalk | 180 × 180 | 96 × 48 | 128 × 64 | — |
| Emery | 200 × 228 | 160 × 80 | 192 × 96 | 160 × 80 or 192 × 96 |
| Gabbro | 260 × 260 | 160 × 80 | 192 × 96 | 192 × 96 or 224 × 112 |

All native layouts use a single LCD buffer. Each uninterrupted horizontal
run uses one fill. Living World draws the landscape first and adds a one-pixel
outline around the lit shape. The LCD becomes white with a black border at
night. There are no extra scene timers or network requests. Reduced-height
views on Time 2 and Round 2 reserve space for the time before showing details.
If a system overlay leaves only ten pixels of height for the clock, the
12-hour display prioritizes AM or PM and temporarily hides seconds.

## Living World on Time 2 and Round 2

Select **Living World** in the watchface settings. **Scena → Automatica**
follows the first Pebble weather location when **Meteo locale** and Location
access are enabled. Any of the ten scenes can be selected explicitly, even
with weather off. This overrides only the condition. Time, seasonal colours,
sleep and lunar phase still follow the clock and pet. The phone shows a
static illustration. The watch draws its own pixel artwork.

| WeatherData byte 0 | Scene |
| --- | --- |
| 0 | Seasonal landscape without reported precipitation |
| 1–3 | Clear, partly cloudy, overcast |
| 4–5 | Sparse drops, dense rain |
| 6–8 | Light snow, heavy snow, rain and snow |
| 9 | Thunderstorm with a small lightning bolt at the side |
| 10 | Fog banks |

The [Pebble weather source](https://developer.repebble.com/guides/plugins/preview/)
defines standard codes through 8 in this mapping. Beeplet also checks the
provider's current condition for explicit thunderstorm and fog descriptions
in English and Italian. Some providers only supply the standard codes. Heavy
rain alone stays heavy rain. Missing weather never causes falling snow in
December. Mountain tops can still be white. Bytes 1–4 remain local sunrise
and sunset minutes, little endian. In byte 5, bits 0–2 hold the estimated
moon phase and bits 3–7 carry the wind code. Values 0–2 are the existing
calm and speed-only levels. Codes 3–18 give two speed levels per source
sector, starting at north and proceeding clockwise. Reserved codes mean calm.
No new message or sensor is needed.

Trees in every season use the first location's current `wind_speed.numericValue`
from the same weather subscription. The phone converts m/s, km/h, mph or knots
to km/h. Trees are still below 6 km/h, sway gently from 6 km/h and bend further
from 20 km/h. These are visual thresholds. Missing, invalid, expired or disabled
wind readings keep the trees still. A manual scene changes the sky only.
Wind changes reach the watch on the next normal update. Pebble supplies
`wind_direction.numericValue` in degrees of origin. An easterly moves clouds
and precipitation left and bends the trees left. North is the far horizon.
A northerly moves clouds towards the foreground and changes the apparent
fall speed. Snow drifts farther than rain. Gravity always points down.
If the bearing is missing only wind strength affects the trees.

Scenery advances with the displayed poses. Awake playback uses elapsed
pose durations quantized to 250 ms. At rest the sky changes with the minute.
Extra motion stops at 20% or less on battery, during pause or out of focus.
The scenery has no separate timer. The existing preference packet can carry the
same six weather bytes to apply a scene change immediately. The next normal
minute sync refreshes the data. A scene change preserves the current pose timer.

Trees, mountain ridges, blossoms, summer foliage and autumn leaves change with
the month. The pet is drawn last with an outline. Its horizontal bounds also
reserve space around the body when placing rain, snow, birds and drifting
particles. A lightning bolt pulses only at its tip.

On clear nights, including nights without a weather report, two stars change
size in turn. A shooting star passes every eight seconds of playback when
there is room beside the pet. To check for motion select **Sempre** and **Sereno** with
an awake, moving pet, then return **Scena** to **Automatica** for live weather.

### Sleep in Living World

The server sends a single inverted LCD during sleep. On Time 2 and Round 2
the watch recognizes the two lights-out Z frames only with confirmed sleep.
It removes the solid background, keeps the original letter positions and
alternates locally. Other LCDs and menus retain their original pixels.
A new walk or a change of state replaces the sleep display immediately.
No extra radio traffic, storage writes or backlight commands are involved.

With clock seconds visible the Z reuses the second tick. With seconds hidden
and **Sempre** on battery, the existing pose timer runs every two seconds.
External power allows one second. Gesture and light modes limit the animation
to four seconds. **Statico**, expired data, loss of focus and battery at or below
20% while unplugged stop the animation. Local Z changes are excluded from
the server's walk-step counter.

## Preferences on all platforms

- Battery icon and percentage, either alone, or neither. Charge history
  has a separate privacy control. Date can be hidden or shown in seven
  formats with Italian or English names. Time supports system, 24-hour
  and 12-hour formats, optional leading zero and seconds.
- Energy saving can suspend the second tick at 20% or less while unplugged.
  It automatically restores the configured tick after charging. This is
  independent of local motion playback.
- The face uses Pebble's [TickTimerService](https://developer.repebble.com/docs/c/Foundation/Event_Service/TickTimerService/).
  In emulator tests a clock correction immediately before enabling seconds
  could delay the first tick. If no real second arrives within 1.25 seconds,
  a temporary display refresh covers the gap for at most 60 seconds. It stops
  on the first second tick, on loss of focus or when seconds are disabled.
  This recovery never requests a sync.

## Additional preferences on Time 2 and Round 2

- Studio and Living World have six accent colors and an automatic,
  heart-first, alerts-only or hidden status line. Originale has two LCD
  sizes and a narrow rim with the eight shared symbols.
  Inactive marks are pre-rendered. The need code lights the corresponding
  tool, an attention request lights the faces, and the five-second stats
  view lights the scale. These are status cues, not interactive buttons.
- Optional Quiet Time indicator, last sync, connection icon or no connection
  marker. Pet alerts, disconnection vibration and the hourly signal are
  independent. The last two default to off. A real disconnection can arm
  one 15-second confirmation check. Reconnecting cancels it. Optional
  short vibrations are rate limited and respect focus and Quiet Time.
- The settings packet appends DialPrefs after WeatherData. Its zero value
  restores previous defaults. It never changes the server protocol. The
  settings preview only uses the most recent local charge and heart readings
  when available. It does not poll the server.

## Setup

Open the compiled PBW in the Pebble mobile app. On iPhone, use AirDrop
or Files → Share → Pebble, then select **Beeplet** and open its settings.
Use your own Beeplet base URL ending in **/watchface** (e.g.
https://example.org/tama-link/watchface) and the same **x-pebble-id** as TE4P.
Use HTTPS. Plain HTTP is limited to private IPv4 addresses and .local hosts. Keep the ID private. The phone stores the ID locally. Only
enter it again when switching servers or replacing it. Leave the address
empty to disconnect. Never use /pebble for a watchface.

- **Al gesto del polso** is the default. A tap or wrist flick starts about
  four seconds of movement. Repeated triggers within eight seconds are
  ignored. Automatic playback stops at 10% charge when unplugged.
- **Alla luce** starts the same four-second playback when the backlight comes
  on. It never turns the light on. This uses the SDK 4.44 BacklightService on
  Time 2, Round 2 and 2 Duo. Older models use the gesture setting instead.
- **Sempre** replays the walk continuously while the face is
  visible, without needing a gesture. This uses more power. It is independent
  of the clock's seconds setting and does not increase network frequency.
- **Statico** displays the still only.
- **Automatico** uses tap or light for up to 12 seconds on a healthy
  battery, tap for four seconds at 20% or less, and still at 10% or less.
  External power enables continuous playback. These three automatic tiers
  use existing events and pose timers. The mode falls back to gesture on
  watches without the backlight service.
- **Originale** frames the LCD with eight indicators on Time 2 and Round 2. **Studio** is the default on
  Time 2 and Round 2. **Living World** adds a native pixel landscape,
  local day/night, approximate lunar phase, seasons and evolution highlights.
  Optional Pebble weather supplies the first location's sky and solar times
  with Location permission. Without it the face uses 06:00 and 18:00.
  No location is sent to Beeplet. Other platforms use a compact high-contrast display.
- **Uno sguardo ai bisogni** shows confirmed food, joy, age and weight on a wrist
  tap for five seconds on Time 2 and Round 2. In Living World, age and weight
  replace the date. With an active sitter the end time uses the lower strip
  or, when a higher-priority message is visible, the header. The landscape
  stays visible throughout the gesture. The phone settings page previews
  the most recent 32 × 16 LCD when available. Design changes apply live.
- **Tamagotchi in grande** enlarges the LCD while keeping the clock readable.
  **Mostra i secondi** is off by default.

The phone fetches on startup, at minute changes and on a new connection.
The watch replays recent LCD poses locally, without running a second game.
A visible change in activity, sleep, takeover, pause or insufficient history
can result in a still at the next sync. Allow a full sync after returning
from the game. An offline message or disconnected phone icon can indicate expired data.
The last picture remains when updates stop for 125 seconds. Originale, Studio and
Living World can show the last valid sync time beside OFFLINE if it was
received today in this session. The time is kept in RAM.
The attention
vibration follows the server flag and respects Quiet Time where supported.
No animation step can generate a vibration.
Legacy Beeplet servers display a still. Configuration uses Italian labels.

## Battery history and playback confirmation

Beeplet 5.6 keeps the watchface UUID and phone profile key from versions 2 to 5.5. **Storico batteria**
defaults to on. Switch it off in the phone settings to omit X-Tama-Power
while continuing to receive motion. No samples are sent on startup, configuration
fetches or retries of a previous image. The watch reads the last OS charge
state during its existing minute request. The companion forwards these
decimal CSV fields in one optional header, without adding a timer or fetch.

| Position | Meaning |
| --- | --- |
| 1 | Protocol 2 (also accepts legacy 1) |
| 2–4 | Reported percentage, charging, cable connected |
| 5–6 | Playback (0 gesture, 1 continuous, 2 still, 3 backlight, 4 automatic), seconds enabled |
| 7 | 1 Emery, 2 Gabbro, 3 Flint, 4 Basalt, 5 Diorite, 6 Chalk, 7 Aplite |
| 8 | Last validated playable steps, excluding the closing step |
| 9–10 | Large LCD, style (0 Original, 1 Studio, 2 Living World) |
| 11 | Number of local playback advances since last queued watch request, saturated at 65535 |

Server version 3.1.0 or later keeps up to seven days on your own server if PEBBLE_ID is
configured. See **Collegamenti Pebble → Batteria Pebble**. Steps describe the
previously accepted packet and advances count local playback operations.
Neither measures screen views. The percentage is for the whole watch and
may stay flat across many samples. For comparisons use the same watch,
layout, LCD size, seconds setting and similar activity. Test each mode
for at least 24 hours, including Statico as a baseline.

## Build and test

Use the [Pebble SDK](https://developer.repebble.com/sdk/) and Node.js.
Tested with SDK 4.44. The repository deliberately includes no personal
hostname. For a personal build, in a private copy replace the tama.example
Internet domain in the watchface manifest with your hostname. Keep the optional
Location permission in TamaTime if you want Pebble weather. Leave the Care
manifest unchanged. Keep personal domains and private IDs out of the public tree.

Approve only your own service. For local network servers see the
[RePebble permissions guide](https://developer.repebble.com/guides/plugins/preview/).
From the repository root run the following commands.

```sh
cd TamaTime
npm ci --ignore-scripts
pebble build
cd ../TamaCare
pebble build
cd ..
node --test test/companion.test.cjs test/plugin.test.cjs test/care.test.cjs
PBW_PATH=TamaTime/build/TamaTime.pbw CARE_PBW_PATH=TamaCare/build/TamaCare.pbw node --test test/*.test.cjs
cc -std=c99 -Wall -Wextra -Werror -pedantic test/landscape_test.c -o /tmp/beeplet-landscape
/tmp/beeplet-landscape
cc -std=c99 -Wall -Wextra -Werror -pedantic test/sleep_test.c TamaTime/src/c/motion.c -o /tmp/beeplet-sleep
/tmp/beeplet-sleep
cc -std=c99 -Wall -Wextra -Werror test/dial_layout_test.c -o /tmp/beeplet-layout
/tmp/beeplet-layout
cc -std=c99 -Wall -Wextra -Werror -pedantic test/clock_test.c -o /tmp/beeplet-clock
/tmp/beeplet-clock
cc -std=c99 -Wall -Wextra -Werror test/indicators_test.c -o /tmp/beeplet-indicators
/tmp/beeplet-indicators
cc -std=c99 -Wall -Wextra -Werror test/dial_prefs_test.c -o /tmp/beeplet-prefs
/tmp/beeplet-prefs
cc -std=c99 -Wall -Wextra -Werror test/motion_test.c TamaTime/src/c/motion.c -o /tmp/tamatime-codec
/tmp/tamatime-codec
cc -std=gnu99 -Wall -Wextra -Werror -Itest/stub test/playback_test.c TamaTime/src/c/motion.c -o /tmp/tamatime-playback
/tmp/tamatime-playback
```

Run `node tools/egg.cjs` with a Node.js build with zlib.crc32 before rebuilding
if you change the glyphs or layout. It generates plates.h, four PNGs and embeds
the same images in the offline settings page. The input masks are compiled
from the user-supplied reference, with no source photo in the repository.

The bundles are TamaTime/build/TamaTime.pbw and TamaCare/build/TamaCare.pbw. The original screenshots, historic
artwork and legacy LCD mapping are from upstream. This fork has no
affiliation with Bandai or Pebble.

## Optional context

GET /watchface/state with X-Tama-Motion and X-Tama-Context set to 1 returns
the legacy motion packet plus 13 context bytes. The watch discards missing
or stale details. Version, food, happiness, age, weight and status flags occupy
bytes 0–5. Flags from low to high are sleep, illness, sitter, pause, grams,
death, egg and stale. Byte 6 is the need code. Bytes 7–8 are the wake hour
and minute on the pet clock. Bytes 9–12 are two little-endian estimates in
minutes for evolution and the end of the current sitter shift. Unknown numeric
values use 255 or 65535. Weather data is added locally on the phone.

The optional top-level `sitterEvent` contains `action`, `at` (epoch milliseconds)
and `ageSec` (0–89). The server reports only a completed automatic action in
the current active shift. A manual care, a lost game or a change in hearts
alone never produces a confirmation. This is a snapshot, so offline or
superseded events can be missed. The phone checks freshness again on each
Bluetooth attempt, with no extra request. Dashboard data stays at 13 bytes.

Only the watch-bound ContextData can grow to 18 bytes. Byte 13 selects
meal, snack, game, clean, medicine, lights or discipline (1 through 7).
Bytes 14–17 carry the low 32 bits of `at`, little-endian. The watch uses
the action and identifier to suppress duplicates within the current session.
The identifier is never written to flash.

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
