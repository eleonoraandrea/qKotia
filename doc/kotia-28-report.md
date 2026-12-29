# qKotia 28.4.0: final report

2026-12-29

| | |
|---|---|
| Base | [Blackcoin More](https://github.com/CoinBlack/blackcoin-more) 28.4.2 (`307c844edf`), which is Bitcoin Core 28.4 with proof of stake |
| Rules of the chain | those of qKotia 2.0.27 ([kotia-rules.md](kotia-rules.md)), with [two gaps](release-notes.md#two-closed-gaps) closed |
| Q addresses (`Q...`) | in force in every block, can be used at once |
| SegWit, Taproot, `qkot1z...` | start together, 10,000 blocks after 750 of the last 1000 staked blocks came from nodes that have their rules |
| Packages | Linux and Windows, 64 bit, [built by GitHub](/contrib/release/README.md) with a signed proof |

## What was built

- **The new base.** qKotia 2.0.27 stands on Bitcoin Core 0.13.2/0.14. This version stands on 28.4, with nearly ten years of work on
  the network, the storage and the wallet.
- **All rules of Kotia on top of it.** They were read line by line in the code of 2.0.27, built into the new base and written down.
- **Wallets from 12 words** ([mnemonic.md](mnemonic.md)), Q addresses included.
- **Staking with the coins of Q addresses.** They stay on Q addresses, and so does change.
- **New kinds of addresses** ([p2mr.md](p2mr.md)): Q addresses with SegWit, SegWit and Taproot, with a start that the stakers decide.
- **The look and the pages of qKotia** for the window of the new base.
- **Fixed libraries.** The programs bring their own OpenSSL 3.5.10, Qt 5.15.14, SQLite 3.38.5, Berkeley DB 5.3.28, Boost 1.81.0,
  libevent 2.1.12 and ZeroMQ 4.3.5.

## What was closed

- **Two gaps in the checks of amounts**, with which coins could be created out of nothing. The whole chain up to block 1,567,685
  passes the new checks, so nobody has used them. We keep the details, and one test that would show them, until most nodes have
  updated.
- **Readable keys in wallets with a passphrase.** Older versions could leave single private keys readable in the file when they
  encrypted a wallet. This version does not, and it repairs old files when it opens them for the first time.

## How it was tested

These tests ran from 2026-12-26 to 2026-12-29.

| Test | Result |
|---|---|
| Unit tests | 673 of 674 good. One needs a set of files that is not part of the source code. |
| Tests of the window | 28 of 28 good |
| All functional tests, 301 runs | 284 good. 13 could not run, because they need older versions of the program, a build with tracing or special network addresses. 4 failed because of mistakes in the tests. They were corrected and are good since then. |
| Random input for three parts of the code | 9,000 inputs, no crash |
| The whole main chain from files | 1,566,053 blocks with all signatures and amounts, none refused. 79,644 coins with 65,667,358.9991 KOT |
| The whole main chain over the network | this version loaded it from 2.0.27, and 2.0.27 loaded it from this version. Both had the same coins at the end. |
| The same for a new node, with the final settings | 1,567,685 blocks from 2.0.27 in 67 minutes, with at most 1 GB of memory |
| Valid and invalid blocks for both versions | 3,968 blocks. 16 had different results, [explained below](#where-both-versions-differ) |
| 2.0.27 and this version in one network, after the start of the new addresses | 2.0.27 follows every block and can spend the coins that it gets from the new addresses |
| A test network of 7 nodes, in real time and with real difficulty | 160 blocks and 246 payments in two and a half hours, with a crash, a split network and nodes that come late. All nodes had the same coins at the end, and every wallet was right to the last digit. |
| Crashes while the coins are written | 40 rounds with 100,000 payments and 29 crashes. All nodes had the same coins afterwards. |
| Wallet files of 2.0.27, some with a passphrase | addresses, coins, payments and signatures as before |
| Encryption of wallets | no readable key in any file afterwards, on Linux and Windows. 4 of 6 files that 2.0.27 had encrypted had readable keys, and none after the first start of this version |
| Packages for Linux, made with the same recipes | tried on Debian 12, Ubuntu 22.04 and Arch Linux: all good |
| Packages for Windows, made with the same recipes | tried with Wine: all good |

The last changes came after that: `Q...` addresses at once, the hash rate of the miners, the update without questions and the faster
loading on Windows ([below](#what-the-first-trials-on-windows-found)), and the texts. Since then GitHub builds the packages, and with
every build it runs all unit tests, all tests of the window, the functional tests of the parts that are different in Kotia, and a trial
of the finished packages on Linux and on Windows Server 2025. A package gets its proof only if all of them are good.

### Where both versions differ

- Two of the 16 blocks use one of the gaps. This version refuses them, as it should.
- Four have a block signature in an unusual form. 2.0.27 refuses them as well when they come from another node, but not from its own
  command `submitblock`.
- Ten have a script with more commands after the check of a Q address. No address makes such a script and the chain has none. This version
  does what the code of qKotia does since `ae52100` (2026-12-26). The packages of 2.0.27 from before that differ.

### What the tests found

Besides mistakes in the tests themselves:

- After a crash, the coin of a lost staked block could stay locked for a while. It is free again after the next start.
- A payment that had dropped out of the waiting list was sent again only after 12 to 36 hours. Now it takes at most 30 minutes, as in 2.0.27.
- A long hint on the *Receive* page was cut off in a small window.
- The readable keys in encrypted wallets, see above.

All of this is fixed.

### What the first trials on Windows found

The first package from GitHub was tried on a Windows computer that had an older version. It refused the old wallet file, and it did not
stay connected to the nodes whose names are in the source code. Our tests had missed both, because their data folders were made without
any connection and were always closed properly. We made the update again with data folders of six older packages and with one from the
main network. These things were in the way:

- **`wallet.dat`:** Berkeley DB refuses a copy that was made while the program was running, and files from Berkeley DB 6 or later. Older
  versions ignored the result of this check. Now everything in such a file is written into a new one, and the old one is kept.
- **`peers.dat`:** the older versions of Kotia write a version number in it that this version did not expect. So it stopped at every file
  with addresses.
- **The index of the blocks:** `kotiad` stopped and `kotia-qt` asked, instead of making a new one.
- **The first connections:** one name was missing, two were of no use, and a new node left these nodes again as soon as it had the
  addresses of others. Now it stays connected to `node1.kotia.cash` and `liteworlds.quest`.

All of this is fixed. `feature_update.py` starts with a data folder from the official Windows program of 2.0.27, and so does the trial of
the packages on Linux and Windows.

The next package started without trouble on the same computer, but it loaded only 45 to 80 blocks per second, so the whole chain would
have taken 10 hours or more. As in 2.0.27 and in Bitcoin Core, the files with the blocks were opened and closed for every block, and the
virus scanner of Windows then read the whole file again. When the scanner left out the data folder, it was more than 200 blocks per
second. Now these files stay open, and a block that was just stored is read through the same open file. The unit tests check that on
Linux and Windows.

## What is not tested

- **The window on a real Windows computer.** It was only tried for a short time there, and longer with Wine. On GitHub's Windows only the
  node, the wallet commands, the setup program and the unit tests run.
- **macOS.** There is no package yet.
- **The start of the new addresses on the main network.** It can only be tried on private chains before it happens there.
- **Old stealth payments.** We have read in the code how 2.0.27 stores their keys, but not tried it with real payments.
- **A review by somebody from outside.** It has not taken place yet. Everybody is welcome to do one:
  [kotia-rules.md](kotia-rules.md) names the code for every rule, and [SECURITY.md](/SECURITY.md) says how to report what you find.

## Check it yourself

- [Check a package](/contrib/release/README.md#check-a-package), or
  [build one yourself](/contrib/release/README.md#build-one-on-your-own-computer).
- `src/test/test_kotia` runs the unit tests, and `test/functional/test_runner.py` the functional tests. [test/README.md](/test/README.md)
  describes both.
- `kotiad -reindex` checks the whole chain on your disk again. `kotia-cli gettxoutsetinfo` then shows the sum of all coins.
