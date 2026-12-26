# Tama Link for Pebble

This phone-side plugin exposes a single `tama/pet` source to Dashboard and
other compatible consumers. It works independently of the TamaTime watchface.
Its PBW contains only the manifest, JavaScript provider and local settings page.

## Build and connect

1. Use Pebble SDK 4.44. In your private build, replace `tama.example` in
   `package.json` with the actual hostname of your Tama Link server. Keep
   personal domains and credentials out of the public tree.
2. Run `pebble build` from this folder. Open `build/TamaPlugin.pbw` with
   the Pebble mobile app. The plugin API is available by default in mobile
   version 2.0.0, according to the [RePebble plugin guide](https://developer.repebble.com/guides/plugins/preview/).
3. Open **Apps → Plugins → Tama Link**. Enter the URL ending in
   `/watchface` and your TE4P ID. Choose **Verifica e salva**. The plugin
   checks the connection before replacing working credentials. Use HTTPS
   whenever possible. HTTP is limited to private IPv4 addresses and mDNS
   names on a trusted local network.
4. Pick **Tama Link** as the source for a Dashboard tile or compatible
   complication. The optional **Scollega** action in settings removes
   the plugin connection and cached readings without changing game state.

## Readings

| Property | Reading |
| --- | --- |
| `name`, `scheda`, `profilo` | Name, name with age, ROM profile |
| `stato`, `bisogno`, `salute` | Overall state, care request, health |
| `sazieta`, `felicita` | Food and happiness gauges from 0 to 4 |
| `eta`, `peso` | Age in years and weight in P1 ounces or P2 grams |
| `sonno`, `risveglio` | Sleep state and wake time on the pet clock |
| `evoluzione` | Estimated minutes to the next evolution, when known |
| `sitter`, `fine_sitter` | Sitter state and optional end time in UTC seconds |

Unavailable readings are omitted. A stale snapshot withholds live gauges.
All readings share one GET to `/watchface/quick`, with a 60-second cache
for subscribers and no polling timer. Pebble decides when to request a refresh.
The plugin stores the connection in `Pebble.secureStorage` and caches only
the public tile readings in local storage. Connected apps may read the pet
name and status. Neither the TE4P ID nor any action tokens are exposed.

## Offline checks

Run `npm test` in this folder. To test the packaged code and manifest, run
`PLUGIN_PBW=build/TamaPlugin.pbw npm test`. Fixtures are synthetic. No live
server, Pebble account, or watch is needed.
