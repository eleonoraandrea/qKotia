# qKotia 2.0.29 — integration build

This branch is for isolated testing with disposable wallets. Keep the original
wallet and backups offline. No production packages have been published for this build.

Please report bugs here:

  <https://github.com/eleonoraandrea/qKotia/issues>

If it is about security, please do it [in private](/SECURITY.md).

This version has a new base: [Blackcoin More](https://github.com/CoinBlack/blackcoin-more)
28.4.2, which is [Bitcoin Core](https://github.com/bitcoin/bitcoin) 28.4 with
proof of stake. qKotia 2.0.27 was based on Bitcoin Core 0.13.2/0.14. The integration keeps the
qKotia 2.0.29 public version number while using the Blackcoin More 28.4.2 code.
The rules of the Kotia chain are those of qKotia 2.0.27, and for the first time
all of them are written down in one place: [kotia-rules.md](kotia-rules.md).

- [Two gaps](#two-closed-gaps) in the checks of amounts are closed.
- Q addresses (`Q...`) can be used at once, and their coins can stake.
- A new wallet can be made from 12 words.
- SegWit, Taproot and Q addresses with SegWit come later: they start together
  when most of the stakers have updated.

**If you stake, please update soon.** [The final report](kotia-28-report.md) says
how this version was tested.

## Two closed gaps

qKotia 2.0.27 has two gaps in the checks of amounts, and the versions before it are
built on the same code. Somebody who knows the gaps could create coins out of
nothing, and these versions would accept them. This version refuses such a payment
and such a block.

It has checked the whole chain up to block 1,567,685 (2026-12-29). Nobody has used
the gaps until then: every coin comes from a reward.

We do not describe the gaps here, because many nodes still have an older version.
To update is the only protection.

## How to update

1. Make a backup of your wallet, with *File* > *Backup Wallet* or `backupwallet`.
2. Close the old version and wait until it has ended. This can take a few
   minutes.
3. Install the new version: run the setup program (Windows) or unpack the
   archive.
4. Start it. The index of the blocks has another format, so the first start makes
   a new one from the blocks on your disk. Only the blocks after the start of the
   new addresses are downloaded again. This takes a while, and your coins are only
   all there when it is done.
5. Check that all your coins are there. If your wallet has a passphrase, make a
   new backup then, and delete the old ones. The reason is
   [below](#wallets-with-a-passphrase).

### If a message says that your wallet file could not be opened as it was

This is usually harmless. Berkeley DB, the database of the wallet, refuses some
files even though everything is in them, for example a copy that was made while
the old version was running. Then this version writes everything into a new
`wallet.dat`, and keeps the old file beside it as `wallet.dat.<number>.bak`.

The old file has the same keys, so nobody else may get it. When all your coins are
there, make a new backup and delete it. If something is missing, restore an older
backup.

Older versions can not open the wallets that this version makes.

### If your wallet of 2.0.27 has words

qKotia 2.0.27 can show 12 or 24 words for a wallet. **This version can not restore
that wallet from them**, because its words belong to other addresses. Your
`wallet.dat` works as before, with all its coins. So keep a backup of the file,
and keep the words together with a copy of 2.0.27.

If you want a wallet that 12 words restore in this version, make a new one and
send your coins to it.

### If you have received stealth payments

Legacy wallets can create stealth addresses and detect incoming payments while
locked. The scan key remains readable; anyone with the file can identify receipts.
Unlock for spending to import the one-time keys. After creating an address,
make a fresh full backup with `backupwallet`. A mnemonic or text dump cannot
recover these records. Keep wallets containing stealth records in legacy format.

Use `getnewstealthaddress`, `liststealthaddresses`, `sendtostealthaddress`,
`scanforstealthpayments` (wallet transactions) and `getstealthbalance`.
On the Receive page select *Stealth (reusable)*. The Send page accepts one
stealth recipient per transaction.

### Post-quantum multisig and Qt 6

- `createmultisig ... "q-segwit"` creates an `mr(pqmulti_a(...))` descriptor
  with 2 to 14 ML-DSA-44 public keys and a threshold from 1 to the number of
  keys. It returns the `qkot1z...` P2MR address and leaf script.
- `addmultisigaddress` accepts `"q-segwit"` in legacy wallets when given full
  ML-DSA-44 public keys in hex or Q addresses already in the wallet.
  `createpqmultisigaddress` creates new keys in the current unlocked wallet for
  both legacy and descriptor wallets, and File > Create PQ Multisig Address does
  the same in the window.
- Descriptor wallets can import the watch-only `mr(pqmulti_a(...))` form.
  Locally stored keys sign as long as the wallet is unlocked. Externally shared
  signing is not available through PSBT yet; all local keys are required.
- The desktop wallet now builds with Qt 6 instead of Qt 5. The Windows build
  keeps the application C++ runtime static while using the Qt runtime DLLs, and
  the installer manifest/PE import checks verify the shipped DLL and executable
  imports.
- Revision r2 stabilizes the status bar: the sync spinner and the progress bar
  are redrawn only when their content changes, so the icons no longer flicker
  during synchronization, and the staking icon updates in place. The progress
  bar chunk keeps a visible contrast on the dark theme. `test_kotia-qt` checks
  that the spinner advances with new blocks and stays still on repeated
  updates.

### Send options

The Send page has two always-visible choices: *From* selects the wallet address
that funds the payment (including Q addresses with spendable coins), and *Fee
rate* chooses automatic, minimum, normal, fast or a custom rate in sat/vB.
The address book keeps showing every address type after using the message
signing dialog.

### AutoMix / CJ

The toolbar has the CJ button (also in *File* > *CJ — CoinJoin / AutoMix*) and
the dialog lets you select the amount size per transaction among 0.001, 0.01,
0.1, 1 and 10 KOT or type any custom maximum per transaction (at least 0.0002
KOT). The compatibility RPCs `setcoinjoinenabled`, `coinjoininfo` and
`coinjoinmix` perform local transfers between fresh wallet addresses. The
transactions can be linked. There are no independent participants. Each round
deducts fees. Inspect `last_status` and `transactions_created` before retrying
a partial operation. Disabling AutoMix stops future transfers only.

### About links

*Help* > *About* links to <https://kotia.cash> and
<https://liteworlds.quest>.

## Systems

| System | What it needs |
|---|---|
| Linux, 64 bit (x86_64) | glibc 2.34, for the window (`kotia-qt`) 2.35. Debian 12, Ubuntu 22.04 and newer have it. |
| Linux ARM64 / Raspberry Pi 64 bit | Raspberry Pi OS Trixie or newer (glibc 2.39+). The Qt6 package bundles Qt 6.10.2 and ICU and needs the desktop X11/EGL libraries. |
| Linux ARMv7 / Raspberry Pi 32 bit | Raspberry Pi OS Trixie or newer (glibc 2.39+); headless package. |
| Windows, 64 bit | Windows 10 or newer |
| macOS 13+, Apple Silicon (arm64) and Intel (x86_64) | Headless tools and experimental Qt 6.10.2 app bundle (`qKotia.app`). Not notarized or signed with a publisher certificate. |
| Android 10+ | Experimental `qKotia-2.0.29-android-webwallet.apk` wrapper for the non-custodial Web Wallet (`webwallet.kotia.cash`); requires Internet, not a local full node. |

- The programs are not signed, so Windows can show a warning at the first start.
  [Check the package](/contrib/release/README.md#check-a-package) before you run
  it.
- If `kotia-qt` does not start on Linux, a library of the desktop may be missing.
  On Debian and Ubuntu, this command installs all that it needs:

      sudo apt install libfontconfig1 libfreetype6 libxcb1 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render0 libxcb-render-util0 libxcb-shape0 libxcb-shm0 libxcb-sync1 libxcb-xfixes0 libxcb-xkb1 libxkbcommon0 libxkbcommon-x11-0

## What is new

### Wallets from 12 words

- A new wallet can be made from 12 words (BIP 39). They restore all its keys on
  any computer, those of Q addresses included. Labels are not restored.
- The window offers it when you make a wallet. The commands are `createwallet`
  with `mnemonic=true`, `dumpmnemonic` and `restoremnemonic`.
  [mnemonic.md](mnemonic.md) describes the paths.
- A `wallet.dat` of an older version works as before, and you still need backups of
  the file.
- Several wallets can be open at the same time.

### Wallets with a passphrase

Older versions could leave single private keys readable in `wallet.dat` when they
encrypted a wallet. This version writes such a file once again when it opens it
for the first time. Coins, addresses and passphrase stay the same.

**It can not do that with copies of the file.** So make a new backup and delete
the old ones. If somebody else may have got an old copy, send your coins to a new
wallet.

### Q addresses

- Addresses that start with `Q` are safe from quantum computers. You can use them
  at once: *Receive* > *Quantum Q*, or `getnewpqaddress`.
- Every block needs a valid signature for their coins.
- Their coins can stake. The stake and the change stay on Q addresses.
- Coins on `Q...` addresses of qKotia 2.0.27 can be spent and can stake as before.

### New kinds of addresses, with a common start

| Kind | Starts with | Safe from quantum computers |
|---|---|---|
| Q address with SegWit | `qkot1z` | **yes** |
| SegWit | `kot1q` | no |
| Taproot | `kot1p` | no |

Spending from `qkot1z...` takes about a quarter of the space of a `Q...` address,
and so about a quarter of the fee.

A node that does not know SegWit lets anyone take the coins on these addresses. So
on the main network they start together, when enough stakers protect them:

1. The blocks of stakers with this version have a mark. It is decided as soon as
   **750 of the last 1000 staked blocks** have it. This is looked at every 1000
   blocks, from 2027-01-01 on.
2. The start is 10,000 blocks later, after about a week.
   **Whoever stakes with an older version after that loses the blocks.**

Until then the wallet gives out classic addresses (`K...`) and Q addresses
(`Q...`), and it pays to no others. `getdeploymentinfo` and the *Receive* page show
how far it is. [p2mr.md](p2mr.md) has the rules.

### Loading the chain

The files with the blocks stay open while the chain is loaded. Older versions open
and close them for every block, and a virus scanner, like the one in Windows, then
reads them again each time. On the computer where we measured it, that made loading
five times slower.

## For services, pools and scripts

### Pools

After the start, `getblocktemplate` has to be called with
`{"rules": ["segwit"]}`, and a block with SegWit payments needs the
`default_witness_commitment` in its first transaction. The rule can be sent
before the start as well.

### Commands that are gone

| qKotia 2.0.27 | This version |
|---|---|
| `getinfo` | `kotia-cli -getinfo`, or `getblockchaininfo`, `getnetworkinfo` and `getwalletinfo` |
| `generate` | `generatetoaddress` |
| `signrawtransaction` | `signrawtransactionwithwallet` or `signrawtransactionwithkey` |
| Accounts: `getaccount`, `getaccountaddress`, `getaddressesbyaccount`, `getreceivedbyaccount`, `listaccounts`, `listreceivedbyaccount`, `move`, `sendfrom`, `setaccount` | Labels: `getaddressinfo`, `getaddressesbylabel`, `getreceivedbylabel`, `listlabels`, `listreceivedbylabel`, `setlabel`. A label has no balance of its own. |
| `resendwallettransactions` | The wallet sends them again by itself. |
| `estimatefee`, `estimatepriority`, `estimatesmartfee`, `estimatesmartpriority`, `prioritisetransaction` | none |
| `getnormalizedtxid`, `importprunedfunds`, `removeprunedfunds` | none |

### Answers that are different

- Outputs of transactions have `address` instead of the list `addresses`.
  `reqSigs` is gone.
- `validateaddress` knows nothing about the wallet any more. Use
  `getaddressinfo`.
- `label` takes the place of `account`.
- `addmultisigaddress` returns an object with `address` and `redeemScript`.
- `encryptwallet` does not end the program any more.
- `getnetworkhashps` and `networkhashps` in `getmininginfo` count only mined
  blocks. When mined blocks come back, the value is 0 until there are two of them.
- The first value of `getbalance` can only be `"*"`, that of `sendmany` only `""`.

### Options

- These options are gone: `-banscore`, `-blockmaxsize`, `-blockprioritysize`,
  `-fallbackfee`, `-maxtimeadjustment`, `-mintxfee`, `-prune`, `-rescan` (use the
  command `rescanblockchain`), `-salvagewallet` (use `kotia-wallet salvage`),
  `-synctime`, `-sysperms`, `-txconfirmtarget`, `-upgradewallet` (use the command
  `upgradewallet`), `-usehd` and `-zapwallettxes` (use the command
  `abandontransaction`).
- In `kotia.conf` they are ignored. On the command line, the program does not
  start with an option that it does not know.
- For testnet, `addnode`, `bind`, `connect`, `port`, `rpcbind`, `rpcport` and
  `wallet` belong into the section `[test]` of `kotia.conf`. The program does not
  start if they are outside of it.

## What is not included

This version does not have these parts of 2.0.27:

- Multi-party CoinJoin. The compatibility AutoMix commands remain wallet-local
  self-transfers, as described above. Accounts and pruning are also gone.
- The field *From address* of the *Send* page. To send from a certain address,
  choose its coins with *Coin Control*. It can be switched on in *Settings* >
  *Options* > *Wallet*.
- Classic ECDSA multisig wallet creation windows from 2.0.27. Post-quantum
  multisig addresses replace them with `createpqmultisigaddress`, File >
  Create PQ Multisig Address, `createmultisig ... "q-segwit"` and
  `addmultisigaddress ... "q-segwit"`. A descriptor wallet can import a
  watch-only `mr(pqmulti_a(...))`; a local multisig created in a wallet with
  words is not restored by its words and needs a full wallet backup.
- Wallets from 24 words. This version makes and reads 12.
- A menu that shows the words again. The command `dumpmnemonic` does it, also in
  *Window* > *Console*.

## Credits

Thanks to everyone who works on Bitcoin Core, Blackcoin More and Kotia.
