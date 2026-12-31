# The rules of the Kotia chain

These are the rules that decide whether a block of Kotia is valid, all in one place, for everybody who builds a node, a
pool, a wallet or an explorer. This program (qKotia 28.4.0) checks a block by them. Every section names the code.

Where this document says nothing, the rules are those of Bitcoin. Two parts have a document of their own: SegWit, Taproot
and the addresses that start with `qkot1z` are in [p2mr.md](p2mr.md), and [bips.md](bips.md) says which BIPs are in force.

One KOT has 100,000,000 units. All numbers in blocks and transactions are little endian. A *hash* without another name is
SHA256, applied twice.

## Networks

Code: `src/kernel/chainparams.cpp`

| | Main | Testnet | Regtest |
|---|---|---|---|
| Id of the first block | `000008e4586479cd9dc5832b262414a60f152381e371cf7940ffe9f5aa4b80a0` | `0000f268e5ae1e5cc6f2faba70d88d0382e26d438439a61c2f9668daddbc2edf` | as on testnet |
| First bytes of a message | `3d b5 80 00` | `42 56 41 b1` | `3d b5 80 06` |
| Ports: nodes, commands (RPC) | 46174, 46173 | 56174, 56173 | 35714, 18332 |
| Classic address, version byte | `K...`, 46 | `T...`, 66 | as on testnet |
| Script address | `K...`, 45 | `T...`, 65 | as on testnet |
| Q address | `Q...`, 58 | `Q...`, 58 | `Q...`, 58 |
| SegWit and Taproot | `kot1...` | `tkot1...` | `kotrt1...` |
| Q address with SegWit | `qkot1z...` | `tqkot1z...` | `qkotrt1z...` |
| Private key (WIF) | 173 | 239 | 193 |
| Extended keys, public and private | `0488b21e`, `0488ade4` | `043587cf`, `04358394` | as on main |
| Easiest target, mined | `1e0fffff` | `1f00ffff` | `1f00ffff` |
| Easiest target, staked | `1e0fffff` | `1e0fffff` | `1e0fffff` |
| Last mined block before the pause | 1,000,000 | no pause | 1000 |
| Mined blocks again from | 2027-01-01 00:01:00 UTC | no pause | never |
| Confirmations that a coin needs to stake | 20 | 10 | 10 |

The rest of this document has the values of the main network.

## Blocks

Code: `src/primitives/block.h`, `CheckBlock()` and `ContextualCheckBlock()` in `src/validation.cpp`

- A block is its header, its transactions and the signature of the staker, in this order. A mined block has an empty
  signature (one byte, `00`).
- The header has 80 bytes: version (4), id of the block before (32), Merkle root of the transaction ids (32), time (4),
  target (4) and nonce (4).
- The id of a block is the hash of its header. Only the first block has another one: a block with a version of 6 or less
  has its scrypt hash as its id. No other block may have a version below 7, read as a number with a sign.
- The first transaction is the *coinbase*. It has one input that spends no coin, and the script of this input starts with
  the height of the block (BIP 34) and has 2 to 100 bytes.

### Mined and staked blocks

A *coinstake* is a transaction that spends coins and has at least two outputs, the first of them empty: no amount and no
script. **A staked block has exactly one coinstake, as its second transaction.** Every other block is a mined one and has
none.

| Blocks | Can be |
|---|---|
| up to 1,000,000 | mined or staked |
| after 1,000,000 | staked |
| when the median time of the 11 blocks before it has reached 2027-01-01 00:01:00 UTC (`1798761660`) | mined or staked |

From then on the header says which of the two it is: a mined block has bit 27 in its version (`0x08000000`), and a staked
one must not have it. Before that time the bit means nothing.

### Time

- A block is younger than the one before it.
- A node takes a block only when the time of the block is at most 15 seconds ahead of its own clock.
- The time of a staked block can be divided by 16, and its coinstake has the same time.
- The coinbase is at most 15 seconds older than the block.
- No transaction is younger than its block, and none is older than a coin that it spends. The time of a coin is the time of
  the transaction that made it.

### Difficulty

Code: `src/pow.cpp`

Mined and staked blocks have a difficulty of their own, and each kind aims at one block in two minutes. The target changes
with every block of its kind:

    t = seconds between the last two blocks of this kind, at most 1200
    new target = target of the last block of this kind * (480 + 2 * t) / 720

The numbers have 256 bits, and the multiplication comes first. The result gets the compact form of Bitcoin and is never
easier than the easiest target. The first two blocks of each kind have the easiest target. When mined blocks come back, the
first one follows from the last two mined ones before the pause.

A **mined** block needs a scrypt hash (N = 1024, r = 1, p = 1) of its header that is not above the target.

### Rewards

Code: `GetBlockSubsidy()` and `ConnectBlock()` in `src/validation.cpp`

| Block | Reward |
|---|---|
| Block 1 | 100,000 KOT |
| Every other mined block | 100 KOT |
| Every staked block | 20 KOT |

- The coinbase of a mined block can have outputs up to the reward and the fees of the block.
- In a staked block the coinbase has exactly one output, and it is empty. The outputs of the coinstake can have up to the
  reward and the fees more than its inputs.
- For every block: all its outputs together are never more than all its inputs and the reward.
- The rewards stay the same for ever, there is no last coin.

### Size

- Without witnesses a block has at most 1,000,000 bytes. With them its weight is at most 4,000,000, see
  [p2mr.md](p2mr.md#transactions-and-blocks).
- A block has at most 20,000 signature checks, counted as in Bitcoin. A coin on a `Q...` address counts as 100.

## Staking

Code: `src/pos.cpp`

A coin can make the next block at a certain time if

    hash(modifier || time of the coin || transaction id || number of the output || time of the block) <= target * amount

- The amount is counted in units. So the chance of a coin grows with its amount and not with its age.
- The transaction id and the number are those of the coin, with 32 and 4 bytes as in an input. The times have 4 bytes.
- The *modifier* (32 bytes) is that of the block before. Every block has one: `hash(x || modifier of the block before)`. In
  a staked block, `x` is the transaction id of the coin above, in a mined one the id of the block. The first block has 32
  zero bytes.
- The first input of the coinstake spends this coin, and the coin needs 20 confirmations: the new block is at least 20
  blocks above the one with the coin.
- The signature of the block is an ECDSA signature of its id, in strict DER form with a low S and with nothing behind it. The
  second output of the coinstake names the key for it, either as `<public key> OP_CHECKSIG` or as `OP_RETURN <public key>`.
  The second form is for coins that have no such key, like those on Q addresses. The coinstake itself is signed like every
  other transaction, so nobody can put in another key.

## Transactions

Code: `src/consensus/tx_check.cpp`, `src/consensus/tx_verify.cpp`

- **Every transaction has a time.** Its format is version (4), time (4), inputs, outputs, lock time (4). The version does
  not matter for this. With a witness, two more bytes follow the time, see [p2mr.md](p2mr.md#transactions-and-blocks).
- What is signed has the time in the same place, behind the version.
- An amount, and also the sum of all amounts of a transaction, has 0 to 2^63 - 1 units. A transaction does not spend more
  than it has. Only a coinstake gets more, see [Rewards](#rewards).
- An empty output is only allowed in the coinbase and in a coinstake.
- An output that is empty or that starts with `OP_RETURN` is not a coin, and nobody can spend it.
- No transaction has the id of an older one that still has coins (BIP 30).
- A lock time is compared with the height and the time of the block itself, not with a median.
- There is no lowest fee, and no rule how old a reward has to be before it is spent. The wallet waits for 20
  confirmations, because a block can still be replaced, and other wallets should do the same.

These rules for scripts are in force since the first block: script addresses (BIP 16), strict signatures (BIP 66) with a low
S, public keys of 33 or 65 bytes in the usual form, `OP_CHECKLOCKTIMEVERIFY` (BIP 65), `OP_CHECKSEQUENCEVERIFY` (BIP 112)
and the empty element of `OP_CHECKMULTISIG` (BIP 147). BIP 68 is not in force: **a relative lock time does not protect
coins.**

## Q addresses

Code: `OP_NOP4` in `src/script/interpreter.cpp`, `src/pqkey.cpp`

Coins on addresses that start with `Q` belong to an ML-DSA-44 key (FIPS 204). **Every block needs a valid signature for
them.** This rule waits for nothing.

    Output:  0x14 <RIPEMD160(SHA256(public key))> OP_NOP4
    Input:   <key 1> <key 2> <key 3> <signature 1> ... <signature 5>

- The public key has 1312 bytes and comes in three elements of 520, 520 and 272 bytes. The signature has 2420 bytes and
  comes in five elements: four of 520 bytes and one of 340. A script can not have bigger elements.
- `OP_NOP4` needs exactly these eight elements and the 20 bytes on its stack, or the script fails. Then it leaves true or
  false.
- The message is the hash that `OP_CHECKSIG` would check for a signature with `SIGHASH_ALL`. In a script with more commands
  it covers them all, from the last `OP_CODESEPARATOR` to the end.
- The signature is that of pure ML-DSA-44 with an empty context, and no hash type follows it.

## SegWit, Taproot and the addresses with `qkot1z`

They start together, and the stakers decide when: as soon as 750 of the last 1000 staked blocks come from nodes that have
their rules, and 10,000 blocks later. [p2mr.md](p2mr.md#start) has the details and [p2mr.md](p2mr.md) all their rules.

## Which chain counts

- The chain with the most work. The work of a block is `2^256 / (target + 1)`, for both kinds. The target of the staked
  blocks is much harder to reach, so a staked block weighs thousands of times as much as a mined one.
- A node does not take a block that is 500 or more blocks below the end of its own chain, whatever its chain weighs.
- A new node wants to see at least the work that the chain had at block 1,567,000 (`nMinimumChainWork`). It counts the
  work of all headers before it keeps them.

## What nodes pass on

These are no rules of the chain. A miner or a staker can put other transactions into a block. Code: `src/policy/`

| | |
|---|---|
| Fee | at least 0.0001 KOT for 1000 bytes |
| Size | up to 100,000 bytes, which is enough for 26 coins on `Q...` addresses |
| Data | `OP_RETURN` with a script of up to 15,000 bytes. More than one is possible if at least half of the outputs are others. |
| Smallest output | 0.0000546 KOT on a classic address, 0.001149 KOT on a `Q...` address: less would cost more than it is worth |
| Version | 1 or 2 |
| Replacement | never. The first of two payments with the same coin stays. |

## Differences from qKotia 2.0.27

- SegWit, Taproot and the addresses with `qkot1z` are new. They need the start that is described above.
- Two gaps in the checks of amounts are closed, see the [release notes](release-notes.md#two-closed-gaps).
- In scripts with more commands after `OP_NOP4`, the signature covers these commands as well. The code of qKotia does this
  since `ae52100` (2026-12-26), the packages of 2.0.27 from before that do not. No address makes such a script, and the chain
  has none.
- Everything else is the same: this program has checked the whole chain from the first block, and
  [the report](kotia-28-report.md#how-it-was-tested) says how both versions were compared.

## Tests

`src/test/kotia_tests.cpp` has a test for most of these rules, with real blocks of the chain. The others are in
`src/test/p2mr_tests.cpp`, `src/test/versionbits_tests.cpp`, `test/functional/feature_newaddresses.py`,
`test/functional/wallet_pqaddress.py` and `test/functional/wallet_staking.py`.
