# 12 words: how a Kotia wallet makes its keys and addresses

This is for everybody who builds a wallet or a service for Kotia. A program that follows it finds all coins of a wallet
that this program made with 12 words, and this program finds all coins of the other one.

## From the words to the root key

- A wallet has **12 words** of the English list of [BIP 39][]: 128 bits of entropy and 4 bits of checksum. The program
  makes and accepts no other number of words.
- The *seed* is the one of BIP 39: PBKDF2-HMAC-SHA512 of the words, with one space between them, and the salt `mnemonic`,
  2048 rounds. There is no extra passphrase. The passphrase of a wallet protects its file and does not change any key.
- The *root key* is the one of [BIP 32][].

## Paths

| Type of address | Path on the main chain | Starts with | Keys | Safe from quantum computers |
|---|---|---|---|---|
| Classic | `m/44'/10'/0'/c/i` | `K` | secp256k1 | no |
| SegWit inside of a script address | `m/49'/10'/0'/c/i` | `K` | secp256k1 | no |
| SegWit | `m/84'/10'/0'/c/i` | `kot1q` | secp256k1 | no |
| Taproot | `m/86'/10'/0'/c/i` | `kot1p` | secp256k1 | no |
| Q address | `m/204'/10'/0'/c'/i'` | `Q` | ML-DSA-44 | **yes** |
| Q address with SegWit | `m/360'/10'/0'/c'/i'` | `qkot1z` | ML-DSA-44 | **yes** |

- `c` is 0 for addresses to receive coins and 1 for change.
- `i` counts from 0. Each of the twelve chains counts on its own.
- The coin type is 10 on the main chain and 1 on the testnet and on regtest.
- 44, 49, 84 and 86 are the numbers of the BIPs for these addresses. 204 and 360 were chosen for Kotia: ML-DSA is the
  standard FIPS 204, and the outputs behind `qkot1z` are those of BIP 360 (see [p2mr.md](p2mr.md)).

Classic addresses and those that start with `Q` can be used at once. The other four types start with the same block. On the
main chain the stakers decide when that is, see [p2mr.md](p2mr.md#start). **Anyone could take coins that are sent to them
before it.**

## Keys of Q addresses

1. Derive the private key of the path with BIP 32. All steps are hardened, so nothing but HMAC-SHA512 and an addition is
   needed.
2. Its 32 bytes are the seed (ξ) of the key generation of ML-DSA-44 in FIPS 204. With OpenSSL 3.5:
   `openssl genpkey -algorithm ML-DSA-44 -pkeyopt hexseed:<64 hex digits>`
3. The public key has 1312 bytes.
   - `Q...` is Base58Check of the version 58 and `RIPEMD160(SHA256(public key))`. The output of such an address is
     `0x14 <these 20 bytes> 0xb3`.
   - `qkot1z...` names the script `0x21 0x44 <SHA256(public key)> 0xac`. How the address comes from the script is in
     [p2mr.md](p2mr.md).

**Never show or store the secp256k1 public key of the root, or of a node on these two paths, together with its chain
code.** A quantum computer could find the private key of this node, and with the chain code all keys below it. That is why
all steps are hardened. An extended public key can therefore not be used to make Q addresses. A wallet or a shop without
private keys needs a list of addresses.

## To find the coins of a wallet

- Search all six types, to receive and for change. The user may have used any of them.
- Search from the first block. The words do not tell how old the wallet is.
- This program gives out as many unused addresses in a row as the user wants. When it restores a wallet, it always looks
  1000 addresses ahead of the last one that was used, in every chain. Other programs should look at least 20 ahead and let
  the user raise the number.
- Labels, imported keys and multisig addresses can not be restored from words.

## What else a wallet should do

- Change of coins on a Q address belongs on a Q address (`c'` = `1'` of the same path). On any other address it would lose
  its protection.
- An address that starts with `K` or `kot1` is not protected, and the user should see that. The small `q` in `kot1q` is
  only the sign for version 0 of SegWit.
- Q coins can stake and stay in their address, see [p2mr.md](p2mr.md#staking).
- There is no path for multisig yet that this program uses on its own. [BIP 48][] fits for SegWit:
  `m/48'/10'/0'/2'/c/i`.

## Commands

    kotia-cli -named createwallet wallet_name=savings mnemonic=true
    kotia-cli -rpcwallet=savings dumpmnemonic
    kotia-cli -stdin restoremnemonic restored

The last command reads the words from its input, so they do not end up in the history of the shell. A wallet with words is
a descriptor wallet (SQLite).

A `wallet.dat` of an older version has no words of this kind, it still needs a backup of the file. qKotia 2.0.27 can make 12
or 24 words for such a file, but its keys are on other paths (`m/0'/0'/k'`). Entered here, these words give other addresses
and do not bring back its coins. Open the file itself instead: it works as before.

## Values to check a program with

Everybody has these words, so **never send coins to the addresses**:

    abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about

Seed:

    5eb00bbddcf069084889a8ab9155568165f5c453ccb85e70811aaed6f6da5fc1
    9a5ac40b389cd370d086206dec8aa6c43daea6690f20ad3d8d48b2d2ce9e38e4

Main chain:

| Path | Address |
|---|---|
| `m/44'/10'/0'/0/0` | `KfL5ovW2RTWdrEbquFdzVPCEDyrHgZ8ivB` |
| `m/44'/10'/0'/0/1` | `Kq8cSod1XGQQcbzT3WUnS7KotFkUc7NFar` |
| `m/44'/10'/0'/1/0` | `KcTG7Lu5n4G1sjMJ2Vh8T9G33pFgzcibCJ` |
| `m/49'/10'/0'/0/0` | `KMmHRo6xCsJMSP57ZfBkqzkJ4JAoREM35a` |
| `m/49'/10'/0'/0/1` | `K8RWz8kdQfhmziMGQBQ5k9fA1hherX1TXn` |
| `m/49'/10'/0'/1/0` | `KQBVoQGBvkWiphuj5Zbk3U2NjvY4wHqUVd` |
| `m/84'/10'/0'/0/0` | `kot1ql27pg0ttv2pvdcqe06dw220epn5yxj64a92t9w` |
| `m/84'/10'/0'/0/1` | `kot1qv28myrgwsj7n8zue56h3lprl92vf96lxkn4x20` |
| `m/84'/10'/0'/1/0` | `kot1qke827wuf7xasenn03epm99wg0v5z2lzdek47ne` |
| `m/86'/10'/0'/0/0` | `kot1ppl7kwghetjyxgt5kerr8x0y5m50m4yazkfd5zmq0k9wtugaa23dqc55ugs` |
| `m/86'/10'/0'/0/1` | `kot1pchj6y026dqc3l958t54eh4n2gvj9xscaxt4jke5vr9h3073e9ykqg3pkrk` |
| `m/86'/10'/0'/1/0` | `kot1p0fa8n2pw0kpggwtzj8gudn4ft8uvghnh8xestejdtar877mujzsq5kwp2h` |
| `m/204'/10'/0'/0'/0'` | `QRJVdHw5wrm4u4c3Ydo9pNVs7TKjhaNcCT` |
| `m/204'/10'/0'/0'/1'` | `QM7b1qN6TzKwGt8q3d6DLuR6qn6bsBUV3f` |
| `m/204'/10'/0'/1'/0'` | `QgxVjmBwr17K8utJhmGkZ6r4pZYUnfipTa` |
| `m/360'/10'/0'/0'/0'` | `qkot1zatszj097mjr6dh7wzga526qdpk5xy3hxhh7awtwhsr037mag2yzs7kj37p` |
| `m/360'/10'/0'/0'/1'` | `qkot1zw5rtsjsqs74cc5d8n3u4pwsz00sycmg44c5kn4rucfr6sfmfy9mqe53sjk` |
| `m/360'/10'/0'/1'/0'` | `qkot1zyk73mzf8g7pxqkyad0xrqfwyl82huqnn9sx9lgny82p5hr9k7txs027jtt` |

Testnet:

| Path | Address |
|---|---|
| `m/44'/1'/0'/0/0` | `TecRPfULwuzhJob9iLjAUaWzZwRvVRpVvA` |
| `m/49'/1'/0'/0/0` | `TEf7dyVeUBcWftULQZyRfociLeBa3B9zk9` |
| `m/84'/1'/0'/0/0` | `tkot1q6rz28mcfaxtmd6v789l9rrlrusdprr9pgd5lkp` |
| `m/86'/1'/0'/0/0` | `tkot1p8wpt9v4frpf3tkn0srd97pksgsxc5hs52lafxwru9kgeephvs7rqu5gvq4` |
| `m/204'/1'/0'/0'/0'` | `QZDy1Sg8PRGwLYcPQMA8vmLpURXW9h8Cw8` |
| `m/360'/1'/0'/0'/0'` | `tqkot1zlhamrhsmrf5vmp65wc8ew66xsgj4lgcs2qj2xch0n9vzgzv6ntqssnhss8` |

Keys of the Q addresses, with the seed of the ML-DSA-44 key and the SHA256 of its public key:

    m/204'/10'/0'/0'/0'
        seed        e7d97e2905490ac3538995d1cb66fae486551f2b30022d0ac253d5a6f118a61d
        public key  f9ba2a10acd1e53d62a84d3b379b8334b1e300a92871d8cfac720c8f42e7c559
    m/204'/10'/0'/0'/1'
        seed        d300f7727079f648a9c0a551f76c483741b57fe43424ba6ac1307b9604db6474
        public key  d3db8e5ef8e1db1396dcecfd2f2998b1a49d2be85adb920a8673eeac9dff4f4d
    m/204'/10'/0'/1'/0'
        seed        d368ed17e349c4057edf8574b7db27e91f8cc1579bacec5639a524dab6256dd1
        public key  9ec4e017b7ba374ae552a5fa2abf903ed01c60c5cf3852ae9a9165984dd5e4e8
    m/360'/10'/0'/0'/0'
        seed        5c2c80c689ca2dfe93ac29de0786e3ed438601fef94056887c5d11559f862c26
        public key  97842a64bafb1403e59a5dbab80230505e8d43c0ef3f157fd6743eef21da6a4c
    m/360'/10'/0'/0'/1'
        seed        522d920b6ab1e14a857f98352662488353e028f5195d424c138d95cbdae16916
        public key  72e9a302278636db094d538d733628080c19a26ecbcc5bcab517ba5c866c23f6
    m/360'/10'/0'/1'/0'
        seed        be9d68f6a7168b9c86207036024f26d387d17134e17249d720313d0ad9a9424a
        public key  a18118c0b86a02a2544d53c373eb38f7b38c9a00f7703ad5fd7c17df4afbbf18
    m/204'/1'/0'/0'/0'
        seed        4918510bf4290db561b148e3a91578fe81a997e51b94642cf26020701b9f0043
        public key  8fc177dd8cbcdb1c23ef0e53db55fc3cffb289a709b56639bd59fac14324848d
    m/360'/1'/0'/0'/0'
        seed        b08c731dfe48f7558a8cb47180d469c47cd09368159b23296e5baf23df4b80d4
        public key  3e2d4cf8940c7527a78c15fea8f2fe5e750288bb2fa46fa8311a70fbe9c4348e

`src/wallet/test/mnemonic_tests.cpp` and `test/functional/wallet_mnemonic.py` test these paths.

[BIP 32]: https://github.com/bitcoin/bips/blob/master/bip-0032.mediawiki
[BIP 39]: https://github.com/bitcoin/bips/blob/master/bip-0039.mediawiki
[BIP 48]: https://github.com/bitcoin/bips/blob/master/bip-0048.mediawiki
