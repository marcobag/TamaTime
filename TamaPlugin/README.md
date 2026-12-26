# Standalone plugin retired in Beeplet 5.0

The provider now ships [inside the watchface](../TamaTime/plugin.js). Build
and install the watchface, then optionally [Beeplet Care](../TamaCare).
There is no third PBW to build or configure.

For an existing Dashboard tile, enable **Condividi con Dashboard** in the
watchface settings and select its **tama/pet** source. The provider now
uses the watchface UUID `6a5604e6-3c50-4762-a960-8f4af9c508fb`.
Remove only the old phone plugin 1.1 with UUID
`7207a7d5-5c41-42a9-a45e-e2f721deb0a1`. Its separate connection is no
longer used. Keep the updated watchface installed for Care.

See [the upgrade instructions](../README.md#updating-from-4x).
