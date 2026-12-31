# qKotia 2.0.27 — Scrypt hashrate candidate

This build corrects the Scrypt network hashrate estimate in `kotiad`, `kotia-cli`
and the Core wallet's RPC console. It does not change consensus rules, the
activation threshold, or the wallet format.

- During the proof-of-work pause, `getnetworkhashps` and `getmininginfo.networkhashps`
  return a historical estimate in H/s. Proof-of-stake blocks do not update that
  estimate.
- Once Scrypt resumes, the estimate uses only blocks mined after reactivation.
  The RPCs return zero until two new PoW block timestamps are available.
- Height-specific queries still let callers retrieve estimates from before the
  pause. The regtest suite covers the transition and confirms that PoS blocks
  do not contribute to the estimate.

On mainnet, Scrypt reactivation still uses a chain median time of
2027-01-01 00:01 UTC. The explorer labels the estimate as historical while
mining is paused.

## Downloads

- Linux x86-64: headless, Qt5 desktop, and Qt6 desktop (`.tar.gz`).
- Windows x86-64: headless and experimental Qt5 desktop (`.zip`).
- macOS Apple Silicon and Intel: headless and experimental Qt5 desktop (`.tar.gz`).

The Windows and macOS builds are cross-compiled. They have not been run on
those operating systems. The release is not publisher-signed, and the macOS
builds are not notarized. Verify archive integrity using `SHA256SUMS-assets.txt`.

See the [previous candidate notes](release-notes-2026-12-27.md) for the
stealth and CoinJoin changes included in these builds.
