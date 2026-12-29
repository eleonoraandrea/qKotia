# qKotia version 28.4.0

The packages and their checksums (`SHA256SUMS`) are here:

  <https://github.com/eleonoraandrea/qKotia/releases>

Please report bugs here:

  <https://github.com/eleonoraandrea/qKotia/issues>

This version has a new base: [Blackcoin More](https://github.com/CoinBlack/blackcoin-more)
28.4.2, which is [Bitcoin Core](https://github.com/bitcoin/bitcoin) 28.4 with
proof of stake. qKotia 2.0.27 was based on Bitcoin Core 0.13.2/0.14. From now on
the number of a version starts with that of Bitcoin Core. The rules of the Kotia
chain are those of qKotia 2.0.27.

New are wallets from 12 words, staking with the coins of Q addresses, and more
kinds of addresses. The new addresses start together, and only when most of the
stakers have updated. **If you stake, please update soon.**

## How to update

1. Make a backup of your wallet, with *File* > *Backup Wallet* or `backupwallet`.
2. Close the old version and wait until it has ended. This can take a few
   minutes.
3. Install the new version: run the setup program (Windows) or unpack the
   archive.
4. Start it **once** with `-reindex`, because the index of the blocks has another
   format. `kotia-qt` offers it by itself (*Do you want to rebuild the block
   database now?*). Without it, `kotiad` stops with *Error loading block
   database*. The blocks on disk are kept. Only those after the start of the new
   addresses are downloaded again. This first start takes a while, and your coins
   are only all there when it is done.
5. Check that all your coins are there. If your wallet has a passphrase, make a
   new backup then, and delete the old ones. The reason is
   [below](#wallets-with-a-passphrase).

Older versions can not open the wallets that this version makes.

## Systems

| System | What it needs |
|---|---|
| Linux, 64 bit (x86_64) | glibc 2.34, for the window (`kotia-qt`) 2.35. Debian 12, Ubuntu 22.04 and newer have it. |
| Windows, 64 bit | Windows 10 or newer |
| macOS | There is no package yet. [build-osx.md](build-osx.md) describes how to build it. |

- The programs are not signed, so Windows can show a warning at the first start.
  Compare the checksum of the package before you run it.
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
- A `wallet.dat` of an older version works as before. It has no words, so you
  still need backups of the file.
- Several wallets can be open at the same time.

### Wallets with a passphrase

Older versions could leave single private keys readable in `wallet.dat` when they
encrypted a wallet. This version writes such a file once again when it opens it
for the first time. Coins, addresses and passphrase stay the same.

**It can not do that with copies of the file.** So make a new backup and delete
the old ones. If somebody else may have got an old copy, send your coins to a new
wallet.

### Q addresses

- Their coins can stake. The stake and the change stay on Q addresses.
- Coins on `Q...` addresses of qKotia 2.0.27 can be spent as before.
- The wallet gives out new Q addresses only after the start that is described
  next. Please do not send more coins to the old ones before it.

### New kinds of addresses, with a common start

| Kind | Starts with | Safe from quantum computers |
|---|---|---|
| Q address | `Q` | **yes** |
| Q address with SegWit | `qkot1z` | **yes** |
| SegWit | `kot1q` | no |
| Taproot | `kot1p` | no |

Nodes of older versions let anyone take the coins on these addresses. So on the
main network they start together, when enough stakers protect them:

1. The blocks of stakers with this version have a mark. It is decided as soon as
   **750 of the last 1000 staked blocks** have it. This is looked at every 1000
   blocks, from 2027-01-01 on.
2. The start is 10,000 blocks later, after about a week.
   **Whoever stakes with an older version after that loses the blocks.**

Until then the wallet gives out only classic addresses, which start with `K`, and
does not pay to others. `getdeploymentinfo` and the *Receive* page show how far it
is. [p2mr.md](p2mr.md) has the rules.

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
| `coinjoininfo`, `coinjoinmix`, `setcoinjoinenabled`, `getnewstealthaddress`, `getstealthbalance`, `liststealthaddresses`, `scanforstealthpayments`, `sendtostealthaddress` | none |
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

This version does not have the CoinJoin page, stealth addresses, accounts,
pruning, and the field *From address* of the *Send* page. To send from a certain
address, choose its coins with *Coin Control*. It can be switched on in
*Settings* > *Options* > *Wallet*.

## Credits

Thanks to everyone who works on Bitcoin Core, Blackcoin More and Kotia.
