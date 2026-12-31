# qKotia 2.0.27 — Qt6 candidate R2

For Windows x64, download `qKotia-2.027-windows-x64-Qt6-runtime-fix-setup.exe`
(SHA-256 `ecad6bbefaf2284744284f8fd6d561ec6e16aeba80498a313f813ba3a6da631d`).
The R2 multi-platform archive includes the same installer. Other standalone
packages are unchanged from the first Qt6 candidate.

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
The original installer (SHA-256
`f94cad93a15c6c5ce4cf64dfd5dc6bb17fc04bcf23d8f1ff3a962b258bb1cd8d`)
fails on Windows 10 despite passing a Wine smoke test. All four programs
import `_ZSt21ios_base_library_initv` from a DLL that lacks it. Rebuild
using the [updated Windows instructions](build-windows.md) and keep the Qt6
runtime together. Qt5 is retired. Native Windows verification of the rebuilt
installer is pending. The installer is unsigned.

The rebuilt x64 package passed the import check after extraction. Under Wine
the installed GUI loaded 113 system root certificates, served Regtest RPC,
created a Q address and shut down normally. The installed daemon, CLI,
transaction tool and uninstaller also passed the smoke test.
Two Windows daemons under Wine completed a Regtest payment to a Q address,
restart, backup restore and a 99.99 KOT spend to a classical address. Both
rejected a modified signature and agreed on the block hash at height 13.

In the archived Qt5 `kotia-qt.exe` (SHA-256
`1787eda2906c74f2a91d8f88f58cb7684d870566afa211583ff0754c08594814`),
both reported offsets, `0x6FFF32` and `0x6FFFA2`, map to
`QSslCertificatePrivate::QSslCertificate_from_X509`. This locates the
code in that build; the WER offsets alone cannot establish the cause or
diagnose a Qt6 crash.

The macOS desktop packages include the Qt6 frameworks and Cocoa plugin, plus
the command-line tools. They were cross-compiled from
[`6e9d0e1`](https://github.com/eleonoraandrea/qKotia/commit/6e9d0e1).
The Mach-O architecture and bundled libraries were checked for both packages.
They have not yet been run on native macOS and are not notarized or signed
with a publisher certificate.

The Linux packages and standalone headless archives are carried forward from
the Scrypt hashrate candidate. The earlier Qt5 desktop packages are archived
with their original releases. Check downloads with `SHA256SUMS-assets.txt`.
