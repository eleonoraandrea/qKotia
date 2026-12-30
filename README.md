# Kotia Cash (KOT)

**Kotia Cash** is a hybrid **PoW (scrypt) + PoS** blockchain. This repository
has the node (`kotiad`), its command line client (`kotia-cli`), a tool for
wallet files (`kotia-wallet`) and the wallet with a window (`kotia-qt`).

The source code is based on [Blackcoin More](https://github.com/CoinBlack/blackcoin-more)
28.4.2, which is [Bitcoin Core](https://github.com/bitcoin/bitcoin) 28.4 with
proof of stake. The rules of the Kotia chain are those of qKotia 2.0.27, which
was based on Bitcoin Core 0.13.2/0.14.

| Read this | for |
|---|---|
| [Release notes](doc/release-notes.md) | what is new, how to update, what is different for services |
| [Rules of the chain](doc/kotia-rules.md) | everybody who builds a node, a pool, a wallet or an explorer |
| [Final report](doc/kotia-28-report.md) | what was built, how it was tested and what was not |
| [Packages](contrib/release/README.md) | how they are built, and how to check one before you run it |
| [Security](SECURITY.md) | how to report a problem in private |

## The chain

| | |
|---|---|
| **Consensus** | Scrypt up to block 1,000,000, then proof of stake only until the time of the chain reaches `2027-01-01 00:01 UTC`, then scrypt and proof of stake |
| **Rewards** | mined block: 100 KOT (block 1: 100,000 KOT) · staked block: 20 KOT |
| **Block time** | target of 2 minutes for each kind of block |
| **Staking** | coins need 20 confirmations |
| **Ports** | P2P `46174` · RPC `46173` (testnet `56174`/`56173`, regtest `35714`/`18332`) |
| **Addresses** | classic `K...`, [safe from quantum computers](#q-addresses) `Q...`, and [three more kinds](#more-kinds-of-addresses) that start later. The format `kotia:q…` is understood as well. |
| **Keys** | WIF with prefix 173 · BIP32 with xprv/xpub |
| **Genesis** | `000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0` |

### Q addresses

Addresses that start with `Q` belong to ML-DSA-44 keys, a signature scheme that is
meant to withstand quantum computers. Every block needs a valid signature for
their coins. Use the *Receive* page or `getnewpqaddress` to create one.

- OpenSSL **3.5 or later** with ML-DSA-44 is needed. The program tests it at
  every start and stops if it does not work.
- A signature with its key has about 3,800 bytes. One payment can spend at
  most 26 coins of `Q...` addresses.
- Wallets with 12 words and wallets of the old format can have Q addresses.
  Their coins can stake, and they stay in their address.
- Coins on `Q...` addresses of qKotia 2.0.27 can be spent and can stake as before.

### More kinds of addresses

| Kind | Starts with | Safe from quantum computers |
|---|---|---|
| Q address with SegWit, costs about a quarter to spend from | `qkot1z` | **yes** |
| SegWit | `kot1q` (older form: `K`) | no |
| Taproot | `kot1p` | no |

A node that does not know SegWit lets anyone take the coins on these addresses. So
on the main network they all start together, and only when most of the stakers have
a version that protects them:

1. The stakers update. Their blocks have a mark then. It is decided as soon as
   **750 of the last 1000 staked blocks** have it.
2. Everybody else has another 10,000 blocks (about a week) to update.
   **Whoever stakes with an older version after that loses the blocks.**
3. From the start block on, all wallets can use these addresses.

Until then the wallet gives out only classic and `Q...` addresses. The *Receive*
page and `getdeploymentinfo` show how far it is. The rules are in
[doc/p2mr.md](doc/p2mr.md). On testnet and regtest all kinds can be used at once.

### Wallets

- A new wallet can be made from **12 words** (BIP39). The words restore all
  keys, those of Q addresses included. [doc/mnemonic.md](doc/mnemonic.md)
  describes the paths. Wallets without words work as before.
- Files of older versions (`wallet.dat`) can be used as they are. Make a
  backup before the first start of a new version.
- If Berkeley DB refuses such a file, for example a copy that was made while the
  program was running, the wallet writes everything in it into a new file. The
  old one stays beside it (`wallet.dat.<number>.bak`) and has the same keys.
- `backupwallet` saves everything. `dumpwallet` and `dumpprivkey` do not
  export the keys of Q addresses.
- Wallets with words are descriptor wallets (SQLite). Descriptor wallets
  without words have no Q addresses.

## Update from qKotia 2.0.27 or older

Close the old version, install the new one and start it. It uses the same data
folder. The index of the blocks has another format, so the first start makes a new
one from the blocks on disk. This takes a while. Only the blocks after the start of
the addresses with SegWit are downloaded again.

Two things to know before you change, both explained in the
[release notes](doc/release-notes.md#how-to-update): words of qKotia 2.0.27 do not
bring back its coins in this version (its `wallet.dat` does), and coins from
stealth payments need a wallet that was unlocked once in 2.0.27.

Not included at the moment: the CoinJoin page, stealth addresses, accounts and the
windows for multisig.

## Building

```bash
./autogen.sh
./configure
make -j$(nproc)
```

You need a compiler for C++20, Boost, libevent, **OpenSSL 3.5 or later**,
Berkeley DB (legacy wallets), SQLite (descriptor wallets) and Qt 6 (6.2 or
later) for the window. Some options: `--without-gui` (no window), `--disable-wallet`,
`--disable-tests`, `--disable-bench`.

`--with-incompatible-bdb` is for every version of Berkeley DB other than 5.3,
which is the version of qKotia 2.0.27. Wallet files can become unreadable for
programs that were built with an older version of Berkeley DB, so make a backup
first. For legacy wallets that you encrypt, use the Berkeley DB of `depends/` and
not a package of your system, see
[doc/build-unix.md](doc/build-unix.md#berkeley-db).

The recipes in [depends/](depends/README.md) build all these libraries in fixed
versions and link them into the programs. The packages are made this way: GitHub
Actions builds them from this repository, the ones for Windows on Linux.
[contrib/release/README.md](contrib/release/README.md) describes how to check a
package, and how to build the same one on your own computer.

See [doc/build-unix.md](doc/build-unix.md),
[doc/build-osx.md](doc/build-osx.md) and
[doc/build-windows.md](doc/build-windows.md) for more.

## Tests

```bash
src/test/test_kotia                        # unit tests
test/functional/test_runner.py              # tests with running nodes
test/functional/wallet_staking.py --legacy-wallet
```

See [src/test/README.md](src/test/README.md) and [test/README.md](test/README.md).
Changes should come with tests, and somebody else than the author should try
them. This is software for money: a mistake can cost people a lot of it.

## License

kotia is released under the terms of the MIT license, see [COPYING](COPYING).
Derived from Bitcoin Core and Blackcoin More, with parts from Peercoin,
NovaCoin and Qtum (all MIT). The release programs contain OpenSSL, see
[share/licenses/OpenSSL.txt](share/licenses/OpenSSL.txt).
