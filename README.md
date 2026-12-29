# Kotia Cash (KOT)

**Kotia Cash** is a hybrid **PoW (scrypt) + PoS** blockchain. This repository
has the node (`kotiad`), its command line client (`kotia-cli`), a tool for
wallet files (`kotia-wallet`) and the wallet with a window (`kotia-qt`).

The source code is based on [Blackcoin More](https://github.com/CoinBlack/blackcoin-more)
28.4.2, which is [Bitcoin Core](https://github.com/bitcoin/bitcoin) 28.4 with
proof of stake. The rules of the Kotia chain are those of qKotia 2.0.27, which
was based on Bitcoin Core 0.13.2/0.14. What is new are more
[kinds of addresses](#new-kinds-of-addresses), and they need a common start.

## The chain

| | |
|---|---|
| **Consensus** | Scrypt up to block 1,000,000, then proof of stake only until the time of the chain reaches `2027-01-01 00:01 UTC`, then scrypt and proof of stake |
| **Rewards** | mined block: 100 KOT (block 1: 100,000 KOT) · staked block: 20 KOT |
| **Block time** | target of 2 minutes for each kind of block |
| **Staking** | coins need 20 confirmations |
| **Ports** | P2P `46174` · RPC `46173` (testnet `56174`/`56173`, regtest `35714`/`18332`) |
| **Addresses** | Base58, starting with `K`, and the [new kinds](#new-kinds-of-addresses). The format `kotia:q…` is understood as well. |
| **Keys** | WIF with prefix 173 · BIP32 with xprv/xpub |
| **Genesis** | `000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0` |

### New kinds of addresses

| Kind | Starts with | Safe from quantum computers |
|---|---|---|
| Q address | `Q` | **yes** |
| Q address with SegWit, costs about a quarter to spend from | `qkot1z` | **yes** |
| SegWit | `kot1q` (older form: `K`) | no |
| Taproot | `kot1p` | no |

Nodes of older versions let anyone take the coins on these addresses. So on the
main network they all start together, and only when most of the stakers have a
version that protects them:

1. The stakers update. Their blocks have a mark then. It is decided as soon as
   **750 of the last 1000 staked blocks** have it.
2. Everybody else has another 10,000 blocks (about a week) to update.
   **Whoever stakes with an older version after that loses the blocks.**
3. From the start block on, all wallets can use the new addresses.

Until then the wallet gives out only classic addresses. The *Receive* page and
`getdeploymentinfo` show how far it is. The rules are in
[doc/p2mr.md](doc/p2mr.md). On testnet and regtest all kinds can be used at once.

Q addresses belong to ML-DSA-44 keys, a signature scheme that is meant to
withstand quantum computers. Use `getnewpqaddress` or the *Receive* page to
create one.

- OpenSSL **3.5 or later** with ML-DSA-44 is needed. The program tests it at
  every start and stops if it does not work.
- A signature with its key has about 3,800 bytes. One payment can spend at
  most 26 coins of `Q...` addresses.
- Wallets with 12 words and wallets of the old format can have Q addresses.
  Their coins can stake, and they stay in their address.
- Who has coins on `Q...` addresses of qKotia 2.0.27 can spend and stake them as
  before, but should not send more to them before the start.

### Wallets

- A new wallet can be made from **12 words** (BIP39). The words restore all
  keys, those of Q addresses included. [doc/mnemonic.md](doc/mnemonic.md)
  describes the paths. Wallets without words work as before.
- Files of older versions (`wallet.dat`) can be used as they are. Make a
  backup before the first start of a new version.
- `backupwallet` saves everything. `dumpwallet` and `dumpprivkey` do not
  export the keys of Q addresses.
- Wallets with words are descriptor wallets (SQLite). Descriptor wallets
  without words have no Q addresses.

## Update from qKotia 2.0.27 or older

The index of the blocks has another format. Start the new version **once** with
`-reindex`; the window offers it by itself. The blocks on disk are kept. Only
those after the start of the new addresses are downloaded again.

Not included at the moment: the CoinJoin page, stealth addresses and accounts.

## Building

```bash
./autogen.sh
./configure
make -j$(nproc)
```

You need a compiler for C++20, Boost, libevent, **OpenSSL 3.5 or later**,
Berkeley DB (legacy wallets), SQLite (descriptor wallets) and Qt 5 for the
window. Some options: `--without-gui` (no window), `--disable-wallet`,
`--disable-tests`, `--disable-bench`.

`--with-incompatible-bdb` is for every version of Berkeley DB other than 5.3,
which is the version of qKotia 2.0.27. Wallet files can become unreadable for
programs that were built with an older version of Berkeley DB, so make a backup
first. For legacy wallets that you encrypt, use the Berkeley DB of `depends/` and
not a package of your system, see
[doc/build-unix.md](doc/build-unix.md#berkeley-db).

The recipes in [depends/](depends/README.md) build all these libraries in fixed
versions and link them into the programs. Release builds are made this way. The
programs for Windows are built on Linux.

See [doc/build-unix.md](doc/build-unix.md),
[doc/build-osx.md](doc/build-osx.md) and
[doc/build-windows.md](doc/build-windows.md) for more.

## Tests

```bash
make check                                  # unit tests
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
