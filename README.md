# Kotia Cash (KOT)

**Kotia Cash** is a hybrid **PoW (scrypt) + PoS** blockchain. This repository
has the node (`kotiad`), its command line client (`kotia-cli`), a tool for
wallet files (`kotia-wallet`) and the wallet with a window (`kotia-qt`).

The source code is based on [Blackcoin More](https://github.com/CoinBlack/blackcoin-more)
28.4.2, which is [Bitcoin Core](https://github.com/bitcoin/bitcoin) 28.4 with
proof of stake. The rules of the Kotia chain are those of qKotia 2.0.27, which
was based on Bitcoin Core 0.13.2/0.14.

## The chain

| | |
|---|---|
| **Consensus** | Scrypt up to block 1,000,000, then proof of stake only until the time of the chain reaches `2027-01-01 00:01 UTC`, then scrypt and proof of stake |
| **Rewards** | mined block: 100 KOT (block 1: 100,000 KOT) · staked block: 20 KOT |
| **Block time** | target of 2 minutes for each kind of block |
| **Staking** | coins need 20 confirmations |
| **Ports** | P2P `46174` · RPC `46173` (testnet `56174`/`56173`, regtest `35714`/`18332`) |
| **Addresses** | Base58, starting with `K`, and Q addresses, starting with `Q`. The format `kotia:q…` is understood as well. |
| **Keys** | WIF with prefix 173 · BIP32 with xprv/xpub |
| **Genesis** | `000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0` |

### Q addresses

Q addresses belong to ML-DSA-44 keys, a signature scheme that is meant to
withstand quantum computers. The rule for them (`OP_NOP4`) is active since the
first block. Use `getnewpqaddress` or the *Receive* page to create one.

- Every node, wallet, pool and service must run a version that knows the rule.
- OpenSSL **3.5 or later** with ML-DSA-44 is needed. The program tests it at
  every start and stops if it does not work.
- A signature with its key has about 3,800 bytes. One payment can spend at
  most 26 Q coins.
- Q addresses need a legacy wallet (Berkeley DB). They can be used for staking.
- On testnet and regtest the same keys also have SegWit addresses (`tkot1z...`
  and `kotrt1z...`). To spend from them costs about a quarter. The rule is
  described in [doc/p2mr.md](doc/p2mr.md). It is **not active on the main
  network**.

### Wallets

- A new wallet can be made from **12 words** (BIP39). The words restore all
  keys, those of Q addresses included. Wallets without words work as before.
- Files of older versions (`wallet.dat`) can be used as they are. Make a
  backup before the first start of a new version.
- `backupwallet` saves everything. `dumpwallet` and `dumpprivkey` do not
  export the keys of Q addresses.
- Descriptor wallets (SQLite) are available for normal addresses.

## Update from qKotia 2.0.27 or older

The index of the blocks has another format. Start the new version **once** with
`-reindex`; the window offers it by itself. The blocks on disk are kept, nothing
is downloaded again.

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
first.

The recipes in `depends/` do not have OpenSSL yet. They can not be used for
release builds before it is added and verified.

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
NovaCoin and Qtum (all MIT).
