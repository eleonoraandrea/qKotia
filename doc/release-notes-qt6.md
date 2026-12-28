# qKotia 2.0.27 — Qt6 candidate

Qt6 is the only supported toolkit for new desktop builds. The command-line
programs are also available in headless packages. This update changes the
desktop toolkit and packaging; it keeps the Scrypt hashrate correction in the
[previous candidate](release-notes-scrypt-hashrate.md).

| Platform | Desktop | Headless |
|---|---|---|
| Linux x86-64 | Qt 6.10.2 archive, built on Ubuntu 26.04 | x86-64 archive |
| Windows x64 | Qt 6.10.1 standalone installer | x64 ZIP |
| macOS 13+ | Qt 6.10.2 app bundles for Apple Silicon and Intel (experimental) | Apple Silicon and Intel archives |

The Windows installer includes the Qt libraries, platform and TLS plugins,
OpenSSL 3.5.5, the MinGW runtime, and `kotiad`, `kotia-cli` and `kotia-tx`.
Replacing Qt 5.9.9 removes the old certificate-loading crash with OpenSSL 3.
Under Wine 10 the installed wallet loaded the system certificate store,
generated a Q address on regtest, responded to RPC and shut down cleanly.
Installation, standalone node RPC and uninstallation also passed under Wine.
Native Windows testing is still pending. The installer is unsigned.

The macOS desktop packages include the Qt6 frameworks and Cocoa plugin, plus
the command-line tools. They were cross-compiled from
[`6e9d0e1`](https://github.com/eleonoraandrea/qKotia/commit/6e9d0e1).
The Mach-O architecture and bundled libraries were checked for both packages.
They have not yet been run on native macOS and are not notarized or signed
with a publisher certificate.

The Linux packages and standalone headless archives are carried forward from
the Scrypt hashrate candidate. The earlier Qt5 desktop packages are archived
with their original releases. Check downloads with `SHA256SUMS-assets.txt`.
