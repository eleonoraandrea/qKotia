# P2MR: coins in a tree of scripts, with ML-DSA-44 keys

This is the rule for outputs of witness version 2 on the Kotia chain, written for everybody who builds a node, a wallet
or a service. It is SegWit with the idea of Taproot, but without the part of Taproot that a quantum computer could
break. An output names the Merkle root of a tree of scripts and nothing else. The scripts can use Schnorr keys and
ML-DSA-44 keys, the keys of the Q addresses.

It follows version 0.13.0 of [BIP 360][] (*Pay-to-Merkle-Root*), and with it large parts of [BIP 141][], [BIP 341][] and
[BIP 342][]. [What is different](#differences-from-the-bips) is listed at the end. Where this document says nothing,
these BIPs apply.

## Status

SegWit (witness versions 0 and 2) has one activation height. In a block at this height or above both rules are in force.

| Chain | Height |
|---|---|
| Main | **not active** |
| Testnet | 1 |
| Regtest | 0 (`-testactivationheight=segwit@N` changes it) |

On the main chain nobody checks the witness of an input today, so **anyone could take coins that somebody sends to such
an address there**. The program neither creates nor accepts such addresses on a chain without SegWit. To activate the
rule on the main chain is a decision of the project. It needs a height, and all nodes, pools and wallets have to know it
before that.

Taproot (witness version 1) is not in use on any chain. Its key path would be open to a quantum computer.

## Output and address

    OP_2 <32 bytes: Merkle root>          5220...

A Bech32m address ([BIP 350][]) with version 2, so it starts with `kot1z` on the main chain, `tkot1z` on the testnet and
`kotrt1z` on regtest. A program of version 2 with another size than 32 bytes has no rule yet, and neither has an output
of version 2 inside of P2SH. The wallet does not send to either of them.

## Spending

The scriptSig is empty. The witness of the input is

    [elements for the script ...] <script> <control block> [annex]

1. If there are at least two elements and the first byte of the last one is `0x50`, this last one is the *annex*. It is
   removed and only counts for the signature hash.
2. At least two elements have to be left. The last one is the *control block*, the one before it the *script*.
3. The control block has 1 + 32 * m bytes, with m from 0 to 128. The lowest bit of its first byte has to be 1. The other
   7 bits of this byte are the *leaf version*: `v = c[0] & 0xfe`.
4. The Merkle root is computed as in BIP 341:

       k = tagged_hash("TapLeaf", v || compact_size(size of script) || script)
       for each 32 bytes e of the rest of the control block:
           k = tagged_hash("TapBranch", min(k, e) || max(k, e))

   where `tagged_hash(tag, x) = SHA256(SHA256(tag) || SHA256(tag) || x)`. If k is not the program of the output, the
   input is invalid. There is no output key and no tweak.
5. With leaf version `0xc0` the script runs by the rules below. With any other leaf version the input is valid. Nodes do
   not relay it.

## Scripts

A script runs by the rules of BIP 342, with these additions:

- An element of the initial stack can have up to **3733 bytes** instead of 520. A push in the script is still limited to
  520 bytes.
- An element with more than 520 bytes can not be copied: `OP_DUP`, `OP_2DUP`, `OP_3DUP`, `OP_OVER`, `OP_2OVER`, `OP_TUCK`
  and `OP_PICK` fail if one of the elements they copy has more than 520 bytes. `OP_VERIFY`, `OP_IFDUP`, `OP_RIPEMD160`,
  `OP_SHA1`, `OP_SHA256`, `OP_HASH160` and `OP_HASH256` fail if their operand has more than 520 bytes. A few bytes of
  script could otherwise make every node copy or hash thousands of bytes, over and over again. All other opcodes treat
  big elements like any other. Those that only change the place of an element (`OP_2ROT`, `OP_ROLL`, `OP_TOALTSTACK` and
  so on) should be programmed without a copy.
- At the end exactly one element has to be left, and it has to be true, as in BIP 342. An element with more than 520 bytes
  is no exception there.
- `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` and `OP_CHECKSIGADD` know one more kind of public key:

  | Public key | Meaning |
  |---|---|
  | 0 bytes | the script fails |
  | 32 bytes | Schnorr key (BIP 340) |
  | 33 bytes, the first one is `0x44` | ML-DSA-44 key: the other 32 bytes are the SHA256 of the public key (1312 bytes) |
  | anything else | no rule yet, every signature that is not empty is valid. Nodes do not relay it. |

- An empty signature means "no signature", as in BIP 342: `OP_CHECKSIG` gives an empty element, `OP_CHECKSIGADD` does not
  count it, `OP_CHECKSIGVERIFY` fails. Every other signature has to be valid, or the script fails.
- The *signature of an ML-DSA-44 key* is one element of the stack:

      public key (1312 bytes) || signature (2420 bytes) || [hash type (1 byte)]

  So it has 3732 bytes for `SIGHASH_DEFAULT` (everything is signed), or 3733 bytes. A hash type of `0x00` in the 3733rd
  byte is not allowed. The SHA256 of the public key has to be the one in the script. The signature is that of FIPS 204
  (pure ML-DSA-44) with an empty context, and the message is the 32-byte signature hash below.
- The budget for signatures is the one of BIP 342: the size of the serialized witness of the input + 50. A signature that
  is not empty costs 50 for a Schnorr key and for a key without a rule, and **2000 for an ML-DSA-44 key**. If the budget
  becomes negative, the script fails. The bytes of an ML-DSA-44 signature always pay for its check.

The usual script has one key:

    0x21 0x44 <SHA256 of the public key> OP_CHECKSIG          2144...ac, 35 bytes

An address with this script alone has the hash of this leaf as its program, and the control block is the single byte
`0xc1`. The input then has 41 bytes and 3774 bytes of witness, together 985 vB. A coin of a Q address (`OP_NOP4`) needs
3799 bytes.

Two of three keys, or a Schnorr key together with an ML-DSA-44 key:

    0x44<A> OP_CHECKSIG 0x44<B> OP_CHECKSIGADD 0x44<C> OP_CHECKSIGADD OP_2 OP_NUMEQUAL
    <Schnorr key> OP_CHECKSIGVERIFY 0x44<A> OP_CHECKSIG

Only the signatures that are used stand in the witness. The keys of the others stay unknown.

## Signature hash

For Schnorr and for ML-DSA-44 keys. It is the *common signature message* of BIP 341 with the extension of BIP 342, but
the transactions of Kotia have a time, and it is signed as well. That is why the hash has a tag of its own.

    tagged_hash("KotiaP2MRSighash", 0x00 || message)

The message, all numbers in little endian:

| Bytes | Content | |
|---|---|---|
| 1 | hash type | `0x00`, `0x01`, `0x02`, `0x03`, `0x81`, `0x82`, `0x83`, anything else is invalid |
| 4 | version of the transaction | |
| 4 | **time of the transaction** | |
| 4 | lock time | |
| 32 | SHA256 of all outpoints | not with `ANYONECANPAY` (`0x80`) |
| 32 | SHA256 of the amounts of all coins that are spent (8 bytes each) | not with `ANYONECANPAY` |
| 32 | SHA256 of the scripts of these coins (each one with its compact size) | not with `ANYONECANPAY` |
| 32 | SHA256 of the sequences of all inputs | not with `ANYONECANPAY` |
| 32 | SHA256 of all outputs | not with `NONE` (`2`) and `SINGLE` (`3`) |
| 1 | 2, or 3 if there is an annex | |
| 36 + 8 + script + 4 | outpoint, amount, script (with its compact size) and sequence of this input | only with `ANYONECANPAY` |
| 4 | index of this input | not with `ANYONECANPAY` |
| 32 | SHA256 of the annex (with its compact size) | only if there is one |
| 32 | SHA256 of the output with the index of this input. Without such an output the signature is invalid. | only with `SINGLE` |
| 32 | hash of the leaf (`k` before the loop above) | |
| 1 | `0x00` | |
| 4 | position of the last `OP_CODESEPARATOR` that was executed, `0xffffffff` if there was none | |

Witness version 0 has the hash of [BIP 143][], with the time of the transaction (4 bytes) after its version.

## Transactions and blocks

- A transaction with a witness has the marker `0x00` and the flag `0x01` behind its time: version (4), time (4), `00 01`,
  inputs, outputs, witnesses, lock time (4). The transaction id covers everything but `00 01` and the witnesses.
- The weight of a block is 3 * its size without witnesses + its whole size. The limit is 4,000,000.
- A **mined** block commits to its witnesses in an output of its coinbase, as in BIP 141:
  `OP_RETURN 0x24 0xaa21a9ed <32 bytes>`.
- The coinbase of a **staked** block has exactly one output, and it is empty. That is a rule of all versions of the
  program. A staked block therefore commits to its witnesses in the **last 37 bytes of the scriptSig of its coinbase**:

      0x24 0xaa21a9ed <32 bytes>

  The scriptSig still starts with the height of the block, and its limit is still 100 bytes. Something that looks like a
  commitment in an output of a staked block, or in the scriptSig of a mined one, is none.
- The 32 bytes are `SHA256d(witness root || reserved value)`. The *witness root* is the Merkle root of the witness ids of
  all transactions. The coinbase counts with 32 zero bytes, the coinstake with its id like all others. The *reserved
  value* is the only element in the witness of the coinbase, and it has 32 bytes.
- A block without a commitment is valid as long as no transaction in it has a witness.

With these rules a block with SegWit is a valid block for programs that do not know it: they see an output that anyone
could spend, and it is spent. The other way round, a node that knows SegWit needs at least one peer that knows it too:
from the activation on it asks only peers with the service `NODE_WITNESS` for blocks, because the others send them without
the witnesses.

## Staking

Coins of a P2MR address can stake, and the coinstake spends them like every other transaction. The signature of a staked
block is an ECDSA signature, though. As with Q addresses, the wallet makes a new ECDSA key for the block and names it in
the second output of the coinstake, which has no amount: `OP_RETURN <public key>`. The signature of the coinstake covers
this output, so nobody can put in another key and make another block with the same coins.

## Relay

Not a part of the rule. Nodes relay and mine an output of this kind on a chain with SegWit, and an input only if

- it has no annex and its leaf version is `0xc0`,
- every element for the script has at most 80 bytes, or it has 3732 or 3733 bytes,
- the script has no key of an unknown kind and no `OP_SUCCESSx`.

An output below 0.0003081 KOT is dust: to spend it would cost more.

## Wallet and commands

- `getnewpqaddress "label" "q-segwit"` gives an address with one ML-DSA-44 key, the *Receive* page has it as *Quantum Q
  (SegWit)*. Without the second argument it is a Q address.
- In a wallet with 12 words, both types of addresses have keys of their own: `m/204'/10'/0'/0'/i'` those that start with Q
  and `m/360'/10'/0'/0'/i'` these (with `1'` instead of `10'` on test chains, and `1'` instead of the last `0'` for change).
  The private key of the last step is the 32-byte seed of ML-DSA-44. All steps are hardened, because an ECDSA public key
  that others know would tell a quantum computer all keys below it.
- In a legacy wallet, every ML-DSA-44 key has both addresses, and the wallet finds coins on both of them.
- The descriptor of such an address is `mr(pqk(<public key in hex>))`, see [descriptors.md](descriptors.md). A
  descriptor wallet without private keys can watch the address with it.
- Trees with more than one script and scripts with more than one key are valid, but the wallet neither makes nor signs
  them yet.

## Differences from the BIPs

| | BIPs | Kotia |
|---|---|---|
| Signature hash | tag `TapSighash`, no time | tag `KotiaP2MRSighash`, with the time of the transaction |
| Post-quantum keys | open (BIP 360 leaves them to later BIPs) | 33 bytes `0x44 \|\| SHA256(public key)`, with the public key in the signature element |
| Elements of the initial stack | up to 520 bytes | up to 3733 bytes, but no copies and no hashes of more than 520 |
| Budget per signature | 50 | 50, for ML-DSA-44 2000 |
| Commitment of a staked block | - | in the scriptSig of its coinbase |
| Witness version 1 | Taproot | not in use |

## Test vectors

[src/test/data/p2mr_vectors.json](/src/test/data/p2mr_vectors.json) has keys, scripts, trees, addresses, signature
hashes and signed transactions. `src/test/p2mr_tests.cpp` reads this file and tests every rule above.

[BIP 141]: https://github.com/bitcoin/bips/blob/master/bip-0141.mediawiki
[BIP 143]: https://github.com/bitcoin/bips/blob/master/bip-0143.mediawiki
[BIP 341]: https://github.com/bitcoin/bips/blob/master/bip-0341.mediawiki
[BIP 342]: https://github.com/bitcoin/bips/blob/master/bip-0342.mediawiki
[BIP 350]: https://github.com/bitcoin/bips/blob/master/bip-0350.mediawiki
[BIP 360]: https://github.com/bitcoin/bips/blob/master/bip-0360.mediawiki
