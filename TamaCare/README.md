# Beeplet Care 5.4

By Marco Baglivo. This update changes the package attribution. The 5.0
connection, actions and permissions stay the same.

Quick care for Pebble Time 2, Round 2 and 2 Duo. Beeplet Care is an optional
watchapp. The plugin bundled with the Beeplet 5 watchface handles its server
connection, even while the watch is displaying the care menu.

## Setup and migration

1. Install or update the **Beeplet 5** watchface first. Open its settings in
   Pebble and confirm the existing connection, or connect there once.
2. Install or update **Beeplet Care**. Approve its two permissions for
   Beeplet (PetCare and InvokeAction) in the Pebble mobile app.
   LaunchApps is optional and is only needed to open the full TE4P game.
3. On the watch, assign Beeplet Care to a button in **Settings → Quick Launch**.

Care 5 retains the watchapp UUID. It has no settings form or Internet
permission. On first run it clears the obsolete Care 4.x connection on the
phone. If you previously used different accounts, check the pet shown in
Beeplet before confirming a care. All Care requests use the account connected
to the watchface. The old standalone Dashboard plugin cannot supply those
requests.

If the watch asks for permission, approve it on the phone and select
**Aggiorna**. If it asks for Beeplet 5, verify that the watchface is installed
and the Pebble mobile app supports plugins. Configure the watchface when the
account is missing.

## Using the app

- Hold the assigned button from the watchface. The food and happiness gauges
  have four segments each. Select **Aggiorna** to refresh the menu.
- Choose an action with Up and Down or swipe on a touch-enabled watch.
  A dash indicates an unavailable action. Select or tap the highlighted row,
  then choose **Conferma** on the next screen. Back cancels before confirmation.
- **Tata per 1 ora** requests a one-hour sitter shift. **Gioca** asks the
  server to play one round. **Apri TE4P** opens the full game on the watch
  after a fresh check for conflicting control. This requires TE4P in your
  locker and permission to launch apps.

A confirmed care can finish on the server after you leave. If the outcome is
uncertain, reopen Beeplet or refresh the status before deciding how to proceed.

## Battery and data flow

Opening the menu invokes the bundled plugin's **care_status** action. The menu
then remains idle. The phone retains the opaque offer. Only a short-lived
numeric menu stamp and selected display fields reach the watch. The original
server revision and private ID stay out of Care. Reserved AppMessage key names
remain for wire compatibility.

A confirmed care invokes **care_apply** once. At most eleven spaced, read-only
**care_status** checks use the same offer to bind the result to the original
account. There is no independent animation timer. A lost response stops the
operation with an uncertain result. Bluetooth may retry a display update once.
It cannot replay the care request.

The TE4P shortcut uses the built-in Watch State plugin's **launch_app** action
and requests no app inventory.

## Build and verification

Use the [RePebble plugin guide](https://developer.repebble.com/guides/plugins/preview/)
for SDK and mobile requirements. From this directory, run the following
commands with the Pebble SDK available.

```sh
pebble build
node --test ../test/care.test.cjs
CARE_PBW_PATH=build/TamaCare.pbw node --test ../test/care.test.cjs
```

All test fixtures are synthetic and use in-memory plugin replies. Never send
test care commands to a live pet.

The pinned IDs refer to the [Watch State plugin](https://github.com/coredevices/mobileapp/blob/e806799acd4e7ccc86c890c1245eab5eba7e9dea/libpebble3/src/commonMain/kotlin/io/rebble/libpebblecommon/plugin/BuiltInPlugins.kt)
and [TE4P](https://github.com/StefanBauwens/Tamagotchi-Emulator-Pebble/blob/master/Tamagotchi/package.json).
