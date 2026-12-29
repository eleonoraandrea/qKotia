#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Outputs that pay to the Merkle root of a tree of scripts (P2MR, doc/p2mr.md).

The scripts of this test have Schnorr keys. wallet_p2mr.py is about ML-DSA-44 keys."""

from test_framework.blocktools import (
    COINBASE_MATURITY,
    add_witness_commitment,
    create_block,
    create_coinbase,
)
from test_framework.key import (
    compute_xonly_pubkey,
    generate_privkey,
    sign_schnorr,
)
from test_framework.messages import (
    COIN,
    COutPoint,
    CTransaction,
    CTxIn,
    CTxInWitness,
    CTxOut,
    sha256,
)
from test_framework.script import (
    ANNEX_TAG,
    CScript,
    OP_0,
    OP_1,
    OP_2,
    OP_2DUP,
    OP_CHECKLOCKTIMEVERIFY,
    OP_CHECKSIG,
    OP_CHECKSIGADD,
    OP_CHECKSIGVERIFY,
    OP_CODESEPARATOR,
    OP_DROP,
    OP_EQUAL,
    OP_NUMEQUAL,
    OP_RETURN,
    OP_SHA256,
    P2MRSignatureHash,
    SIGHASH_ALL,
    SIGHASH_ANYONECANPAY,
    SIGHASH_DEFAULT,
    SIGHASH_NONE,
    SIGHASH_SINGLE,
    TaprootSignatureHash,
    p2mr_construct,
)
from test_framework.script_util import script_to_p2sh_script
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal
from test_framework.wallet import MiniWallet

# The first block with the rules of SegWit
SEGWIT_HEIGHT = COINBASE_MATURITY + 60
AMOUNT = COIN
FEE = 100000
PREIMAGE = b"a secret"
OP_SUCCESS = b"\x50"
UNKNOWN_LEAF_VERSION = 0xc2


class P2MRTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.noban_tx_relay = True
        # Without threads for the scripts the node tells the exact reason why it refuses a block
        self.extra_args = [[f"-testactivationheight=segwit@{SEGWIT_HEIGHT}", "-par=1"], [f"-testactivationheight=segwit@{SEGWIT_HEIGHT}"]]

    def submit(self, txs, *, commitment=True, reason=None):
        """Mine these transactions. With a reason: the block has to be refused for it."""
        node = self.nodes[0]
        tip = node.getblockheader(node.getbestblockhash())
        coinbase = create_coinbase(tip["height"] + 1)
        block = create_block(int(tip["hash"], 16), coinbase, max([tip["time"] + 1] + [tx.nTime for tx in txs]), txlist=txs)
        if commitment:
            add_witness_commitment(block)
        block.solve()
        if reason is None:
            assert_equal(node.submitblock(block.serialize().hex()), None)
            self.sync_blocks()
            assert_equal(node.getbestblockhash(), block.hash)
        else:
            with node.assert_debug_log([reason]):
                assert node.submitblock(block.serialize().hex()) is not None
            assert_equal(node.getbestblockhash(), tip["hash"])

    def fund(self, *scripts):
        """Make a coin for each of the scripts, in a block. The coins are not standard before the rules are in force."""
        utxo = self.wallet.get_utxo(confirmed_only=True)
        tx = CTransaction()
        tx.version = 2
        tx.vin = [CTxIn(COutPoint(int(utxo["txid"], 16), utxo["vout"]))]
        tx.vout = [CTxOut(AMOUNT, script) for script in scripts]
        change = int(utxo["value"] * COIN) - AMOUNT * len(scripts) - FEE
        tx.vout.append(CTxOut(change, self.wallet.get_scriptPubKey()))
        tx.nTime = self.nodes[0].getblockheader(self.nodes[0].getbestblockhash())["time"] + 1
        self.wallet.sign_tx(tx)
        self.submit([tx], commitment=self.nodes[0].getblockcount() + 1 >= SEGWIT_HEIGHT)
        self.wallet.scan_tx(self.nodes[0].decoderawtransaction(tx.serialize().hex()))
        return [(COutPoint(tx.sha256, i), CTxOut(AMOUNT, script)) for i, script in enumerate(scripts)]

    def spend(self, *coins, outputs=1, locktime=0):
        """A transaction without signatures that spends these coins"""
        tx = CTransaction()
        tx.version = 2
        tx.nLockTime = locktime
        tx.nTime = self.nodes[0].getblockheader(self.nodes[0].getbestblockhash())["time"]
        tx.vin = [CTxIn(outpoint, nSequence=0xfffffffe) for outpoint, _ in coins]
        tx.vout = [CTxOut((AMOUNT * len(coins) - FEE) // outputs, self.wallet.get_scriptPubKey()) for _ in range(outputs)]
        tx.wit.vtxinwit = [CTxInWitness() for _ in coins]
        tx.rehash()
        return tx

    def sign(self, tx, coins, input_index, leaf, key, hash_type=SIGHASH_DEFAULT, signature_hash=P2MRSignatureHash, **kwargs):
        if signature_hash == TaprootSignatureHash:
            kwargs["scriptpath"] = True
        message = signature_hash(tx, [txout for _, txout in coins], hash_type, input_index, leaf_script=leaf.script, **kwargs)
        return sign_schnorr(key, message) + (bytes([hash_type]) if hash_type else b"")

    def set_witness(self, tx, input_index, stack, leaf, annex=None):
        tx.wit.vtxinwit[input_index].scriptWitness.stack = stack + [bytes(leaf.script), leaf.control_block] + ([annex] if annex is not None else [])
        tx.rehash()

    def check_mempool(self, tx, reason=None):
        answer, = self.nodes[0].testmempoolaccept([tx.serialize().hex()])
        assert_equal(answer.get("reject-reason"), reason)
        assert_equal(answer["allowed"], reason is None)

    def run_test(self):
        self.wallet = MiniWallet(self.nodes[0])
        self.generate(self.wallet, SEGWIT_HEIGHT - 5)
        self.keys = [generate_privkey() for _ in range(3)]
        self.pubkeys = [compute_xonly_pubkey(key)[0] for key in self.keys]
        self.tree = p2mr_construct([
            ("one key", CScript([self.pubkeys[0], OP_CHECKSIG])),
            [
                ("two of three keys", CScript([self.pubkeys[0], OP_CHECKSIG, self.pubkeys[1], OP_CHECKSIGADD, self.pubkeys[2], OP_CHECKSIGADD, OP_2, OP_NUMEQUAL])),
                ("a key after some time", CScript([SEGWIT_HEIGHT + 20, OP_CHECKLOCKTIMEVERIFY, OP_DROP, self.pubkeys[1], OP_CHECKSIG])),
            ],
            ("a secret", CScript([OP_SHA256, sha256(PREIMAGE), OP_EQUAL])),
            ("many signatures", CScript([self.pubkeys[0]] + [OP_2DUP, OP_CHECKSIGVERIFY] * 4 + [OP_CHECKSIG])),
            ("too many signatures", CScript([self.pubkeys[0]] + [OP_2DUP, OP_CHECKSIGVERIFY] * 5 + [OP_CHECKSIG])),
            ("a separator", CScript([OP_CODESEPARATOR, self.pubkeys[0], OP_CHECKSIG])),
            ("unknown opcode", CScript(OP_SUCCESS)),
            ("unknown key", CScript([b"\x45" + self.pubkeys[0], OP_CHECKSIG])),
            ("unknown version", CScript([OP_RETURN]), UNKNOWN_LEAF_VERSION),
        ])

        self.test_activation()
        self.test_scripts()
        self.test_hash_types()
        self.test_wrong_witness()
        self.test_not_standard()
        self.test_other_outputs()

    def test_activation(self):
        node = self.nodes[0]
        script = self.tree.scriptPubKey
        leaf = self.tree.leaves["one key"]

        self.log.info("Before the activation anyone can spend the output, and no block may have a witness")
        coins = self.fund(script, script, script)
        assert_equal(node.getdeploymentinfo()["deployments"]["segwit"], {"type": "buried", "active": False, "height": SEGWIT_HEIGHT})
        signed = self.spend(coins[1])
        self.set_witness(signed, 0, [self.sign(signed, coins[1:2], 0, leaf, self.keys[0])], leaf)
        self.check_mempool(signed, "no-witness-yet")
        self.submit([signed], reason="unexpected-witness")
        self.submit([signed], commitment=False, reason="unexpected-witness")
        stolen = [self.spend(coin) for coin in (coins[0], coins[2])]
        self.submit(stolen[:1], commitment=False)
        assert_equal(node.gettxout(coins[0][0].to_hex() if hasattr(coins[0][0], "to_hex") else f"{coins[0][0].hash:064x}", 0), None)

        self.log.info("From the first block of SegWit on only the scripts of the tree can")
        self.generate(node, SEGWIT_HEIGHT - 1 - node.getblockcount())
        assert_equal(node.getdeploymentinfo()["deployments"]["segwit"]["active"], True)
        stolen[1].nTime = signed.nTime = node.getblockheader(node.getbestblockhash())["time"]
        stolen[1].rehash()
        self.check_mempool(stolen[1], "mandatory-script-verify-flag-failed (Witness program was passed an empty witness)")
        self.submit(stolen[1:], reason="Witness program was passed an empty witness")
        self.set_witness(signed, 0, [self.sign(signed, coins[1:2], 0, leaf, self.keys[0])], leaf)
        self.submit([signed], commitment=False, reason="unexpected-witness")
        self.check_mempool(signed)
        self.submit([signed])
        assert_equal(node.getblockcount(), SEGWIT_HEIGHT)

    def test_scripts(self):
        self.log.info("Spend with each of the scripts, through the mempool of both nodes")
        node = self.nodes[0]
        names = ["one key", "two of three keys", "a key after some time", "a secret", "many signatures", "a separator"]
        coins = self.fund(*[self.tree.scriptPubKey] * len(names))

        def make(tx, tx_coins, i, name):
            leaf = self.tree.leaves[name]
            sign = lambda key, **kwargs: self.sign(tx, tx_coins, i, leaf, self.keys[key], **kwargs)
            stack = {
                "one key": lambda: [sign(0)],
                "two of three keys": lambda: [sign(2), b"", sign(0)],
                "a key after some time": lambda: [sign(1)],
                "a secret": lambda: [PREIMAGE],
                "many signatures": lambda: [sign(0)],
                "a separator": lambda: [sign(0, codeseparator_pos=0)],
            }[name]()
            self.set_witness(tx, i, stack, leaf)

        too_early = self.spend(coins[2])
        make(too_early, coins[2:3], 0, names[2])
        self.check_mempool(too_early, "mandatory-script-verify-flag-failed (Locktime requirement not satisfied)")
        too_early = self.spend(coins[2], locktime=SEGWIT_HEIGHT + 20)
        make(too_early, coins[2:3], 0, names[2])
        self.check_mempool(too_early, "non-final")
        self.generate(self.wallet, SEGWIT_HEIGHT + 20 - node.getblockcount())

        tx = self.spend(*coins, locktime=SEGWIT_HEIGHT + 20)
        for i, name in enumerate(names):
            make(tx, coins, i, name)
        txid = node.sendrawtransaction(tx.serialize().hex())
        assert_equal(txid, tx.hash)
        self.sync_mempools()
        info = self.nodes[1].getrawtransaction(txid, True)
        assert info["hash"] != txid
        assert_equal(info["vin"][3]["txinwitness"][0], PREIMAGE.hex())
        block = self.nodes[1].getblock(self.generate(self.nodes[1], 1)[0])
        assert_equal(block["tx"][1:], [txid])

        self.log.info("The witness pays for its signature checks")
        coins = self.fund(self.tree.scriptPubKey)
        tx = self.spend(*coins)
        leaf = self.tree.leaves["too many signatures"]
        signature = self.sign(tx, coins, 0, leaf, self.keys[0])
        self.set_witness(tx, 0, [signature], leaf)
        self.check_mempool(tx, "mandatory-script-verify-flag-failed (Too much signature validation relative to witness weight)")
        self.submit([tx], reason="Too much signature validation relative to witness weight")

    def test_hash_types(self):
        self.log.info("All types of signatures")
        hash_types = [SIGHASH_DEFAULT] + [a | b for a in (SIGHASH_ALL, SIGHASH_NONE, SIGHASH_SINGLE) for b in (0, SIGHASH_ANYONECANPAY)]
        leaf = self.tree.leaves["one key"]
        coins = self.fund(*[self.tree.scriptPubKey] * len(hash_types))
        tx = self.spend(*coins, outputs=len(coins))
        for i, hash_type in enumerate(hash_types):
            self.set_witness(tx, i, [self.sign(tx, coins, i, leaf, self.keys[0], hash_type)], leaf)
        self.check_mempool(tx)
        # The time of the transaction is part of all of them
        for i, hash_type in enumerate(hash_types):
            tx.nTime += 1
            for j, other in enumerate(hash_types):
                if i != j:
                    self.set_witness(tx, j, [self.sign(tx, coins, j, leaf, self.keys[0], other)], leaf)
            self.check_mempool(tx, "mandatory-script-verify-flag-failed (Invalid Schnorr signature)")
            self.set_witness(tx, i, [self.sign(tx, coins, i, leaf, self.keys[0], hash_type)], leaf)
            self.check_mempool(tx)
        self.submit([tx])

    def test_wrong_witness(self):
        self.log.info("What a witness has to be")
        leaf, other_leaf = self.tree.leaves["one key"], self.tree.leaves["a secret"]
        coins = self.fund(self.tree.scriptPubKey)
        tx = self.spend(*coins)
        signature = self.sign(tx, coins, 0, leaf, self.keys[0])
        script, control = bytes(leaf.script), leaf.control_block
        mismatch = "Witness program hash mismatch"
        for name, stack, reason, policy in (
            ("no script", [signature], mismatch, "bad-witness-nonstandard"),
            ("only a script", [script], mismatch, "bad-witness-nonstandard"),
            ("no control block", [signature, script], "Invalid P2MR control block", None),
            ("an empty control block", [signature, script, b""], "Invalid P2MR control block", "bad-witness-nonstandard"),
            ("the lowest bit not set", [signature, script, bytes([control[0] & 0xfe]) + control[1:]], "Invalid P2MR control block", None),
            ("a control block of another length", [signature, script, control + b"\x00"], "Invalid P2MR control block", None),
            ("the control block of Taproot", [signature, script, control[:1] + self.pubkeys[0] + control[1:]], mismatch, None),
            ("too many steps", [signature, script, control[:1] + bytes(32 * 129)], "Invalid P2MR control block", None),
            ("another version", [signature, script, bytes([control[0] ^ 2]) + control[1:]], mismatch, None),
            ("a path of another script", [signature, script, other_leaf.control_block], mismatch, None),
            ("another script", [signature, script[:-1] + b"\xad", control], mismatch, None),
            ("no signature", [b"", script, control], "Script evaluated without error but finished with a false/empty top stack element", None),
            ("one element too few", [script, control], "Operation not valid with the current stack size", None),
            ("one element too much", [b"\x01", signature, script, control], "Stack size must be exactly one after execution", None),
            ("a short signature", [signature[:-1], script, control], "Invalid Schnorr signature size", None),
            ("a hash type that does not exist", [signature + b"\x04", script, control], "Invalid Schnorr signature hash type", None),
            ("the hash type of the default", [signature + b"\x00", script, control], "Invalid Schnorr signature hash type", None),
            ("another hash type", [signature + b"\x01", script, control], "Invalid Schnorr signature", None),
            ("a signature of another key", [self.sign(tx, coins, 0, leaf, self.keys[1]), script, control], "Invalid Schnorr signature", None),
            ("a signature of Taproot", [self.sign(tx, coins, 0, leaf, self.keys[0], signature_hash=TaprootSignatureHash), script, control], "Invalid Schnorr signature", None),
        ):
            self.log.debug(f"A witness with {name}")
            tx.wit.vtxinwit[0].scriptWitness.stack = stack
            tx.rehash()
            self.check_mempool(tx, policy or f"mandatory-script-verify-flag-failed ({reason})")
            self.submit([tx], reason=f"({reason})")
        self.set_witness(tx, 0, [signature], leaf)
        self.submit([tx])

    def test_not_standard(self):
        self.log.info("Allowed in a block, but not in the mempool")
        coins = self.fund(*[self.tree.scriptPubKey] * 5)
        annex = bytes([ANNEX_TAG]) + b"something"
        for coin, name, reason in zip(coins, ("annex", "unknown opcode", "unknown key", "unknown version", "big element"), (
            "bad-witness-nonstandard",
            "non-mandatory-script-verify-flag (OP_SUCCESSx reserved for soft-fork upgrades)",
            "non-mandatory-script-verify-flag (Public key version reserved for soft-fork upgrades)",
            "non-mandatory-script-verify-flag (Taproot version reserved for soft-fork upgrades)",
            "bad-witness-nonstandard",
        )):
            tx = self.spend(coin)
            if name == "annex":
                leaf = self.tree.leaves["one key"]
                self.set_witness(tx, 0, [self.sign(tx, [coin], 0, leaf, self.keys[0])], leaf, annex)
                self.submit([tx], reason="Invalid Schnorr signature")
                self.set_witness(tx, 0, [self.sign(tx, [coin], 0, leaf, self.keys[0], annex=annex)], leaf, annex)
            elif name == "big element":
                self.set_witness(tx, 0, [bytes(81)], self.tree.leaves["unknown opcode"])
            else:
                self.set_witness(tx, 0, [b"\x01"], self.tree.leaves[name])
            self.check_mempool(tx, reason)
            self.submit([tx])

    def test_other_outputs(self):
        self.log.info("Outputs without rules: anyone can spend them, so the mempool does not take payments to them")
        root = bytes(self.tree.scriptPubKey)[2:]
        taproot = CScript([OP_1, self.pubkeys[0]])
        short, long, wrapped = CScript([OP_2, root[:31]]), CScript([OP_2, root + b"\x00"]), script_to_p2sh_script(self.tree.scriptPubKey)
        scripts = {"Taproot": taproot, "31 bytes": short, "33 bytes": long, "version 3": CScript([3, root]), "P2SH": wrapped}
        for name, script in scripts.items():
            utxo = self.wallet.get_utxo(mark_as_spent=False)
            tx = self.wallet.create_self_transfer(utxo_to_spend=utxo)["tx"]
            tx.vout[0].scriptPubKey = script
            tx.rehash()
            # The mempool can not know what is behind the hash of a script
            self.check_mempool(tx, None if name == "P2SH" else "scriptpubkey")
        for coin in self.fund(*scripts.values()):
            tx = self.spend(coin)
            if coin[1].scriptPubKey == wrapped:
                tx.vin[0].scriptSig = CScript([bytes(self.tree.scriptPubKey)])
                tx.rehash()
            self.submit([tx])

        self.log.info("Version 0 has rules, and its signatures have the time of the transaction in them")
        info = self.nodes[0].decodescript(CScript([OP_0, root[:20]]).hex())
        assert_equal(info["type"], "witness_v0_keyhash")
        info = self.nodes[0].decodescript(self.tree.scriptPubKey.hex())
        assert_equal((info["type"], info["address"][:7]), ("witness_v2_p2mr", "kotrt1z"))
        assert_equal(self.nodes[0].validateaddress(info["address"])["scriptPubKey"], self.tree.scriptPubKey.hex())


if __name__ == '__main__':
    P2MRTest(__file__).main()
