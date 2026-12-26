# Beeplet Care

Native quick care for Pebble Time 2, Round 2 and 2 Duo. Install alongside
Beeplet. The two apps have separate settings and UUIDs. In the mobile
app, set the same HTTPS URL ending in `/watchface` and the same private
`x-pebble-id` as your existing setup. The game keeps its own `/pebble` URL.

The meal, play, cleaning and medicine actions in 4.2 use the matching
Beeplet LCD silhouettes. The confirmation flow and server API are unchanged.

## Using the app

1. On the watch go to **Settings → Quick Launch** and assign Beeplet Care to a button.
2. Hold that button from the watchface. The bowl and heart indicators show
   current food and happiness. Each has four segments.
3. Pick an action with Up and Down or swipe on a touch-enabled watch. A dash
   indicates an unavailable action. Select or tap the highlighted row, then
   choose **Conferma** on the next screen. Back cancels before confirmation.
4. Choose **Aggiorna** for current readings. **Tata per 1 ora** requests a
   one-hour sitter shift. **Gioca** asks the server to play one round.
   **Apri TE4P** opens the full game on the watch, after a fresh check for
   conflicting control. This requires the TE4P app in the user's locker, a
   compatible mobile app and permission to launch apps. If unavailable, open
   TE4P via the watch's launcher or a second Quick Launch button.

An action already confirmed can finish on the server after you leave.
Wait for the result or check Beeplet. An uncertain result does not mean
it is safe to repeat the operation. The companion never retries a POST.

## Battery and data flow

Opening the app performs a GET to the configured URL plus `/quick`. The app
stays idle until selection. An approved care uses one POST with a one-use
revision. Only the server can decide which actions are currently safe.
A short series of spaced GETs checks the actual result during care. There
are at most eleven checks and no independent animation timer. The menu gets
only status fields and a short-lived display ticket, with no server ID,
session revision or save state. The TE4P shortcut uses the built-in Watch
State plugin's `launch_app` action. It requests no app inventory.

## Build and verification

In a personal build, add an Internet permission for only your own server
hostname to `pebble.usesPermissions` alongside the existing optional
`LaunchApps` permission. See the [RePebble guide](https://developer.repebble.com/guides/plugins/preview/).
Keep that hostname out of public commits. With SDK 4.44, run from this directory:

```sh
npm ci --ignore-scripts
pebble build
node --test ../test/care.test.cjs
CARE_PBW_PATH=build/TamaCare.pbw node --test ../test/care.test.cjs
```

The tests use isolated local fixtures. Never send test care commands to a live pet.

The pinned IDs refer to the [Watch State plugin](https://github.com/coredevices/mobileapp/blob/e806799acd4e7ccc86c890c1245eab5eba7e9dea/libpebble3/src/commonMain/kotlin/io/rebble/libpebblecommon/plugin/BuiltInPlugins.kt)
and [TE4P](https://github.com/StefanBauwens/Tamagotchi-Emulator-Pebble/blob/master/Tamagotchi/package.json).
