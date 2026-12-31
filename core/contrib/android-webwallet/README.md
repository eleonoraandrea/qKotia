# Kotia Wallet Android (webwallet wrapper)

Lightweight Android 10+ WebView application for the non-custodial Kotia Web
Wallet at `https://webwallet.kotia.cash/`. Keys and signed transactions are
handled by the web application; BIP39/JSON backups can be imported with the
system file picker and exported to `Download/`.

This APK is **not** a native Android full node and does not include staking,
CoinJoin/AutoMix, stealth payments or local `wallet.dat` support. It requires
Internet access to the webwallet service.

Build with the Android SDK (platform 35, build-tools 35.0.0) using `aapt2`,
`javac`, `d8`, `zipalign` and `apksigner`.
