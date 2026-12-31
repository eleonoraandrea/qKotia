#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Receive and spend coins of SegWit addresses that have an ML-DSA-44 key (P2MR, doc/p2mr.md).

feature_p2mr.py is about the rules, wallet_pqaddress.py about the other addresses of these keys. Like that
one, this test is for both kinds of wallets that have them: legacy wallets and descriptor wallets with words."""

from decimal import Decimal
from math import ceil

from test_framework.address import (
    base58_to_byte,
    byte_to_base58,
)
from test_framework.blocktools import (
    add_witness_commitment,
    create_block,
    create_coinbase,
)
from test_framework.messages import (
    sha256,
    tx_from_hex,
)
from test_framework.script import hash160, p2mr_construct
from test_framework.segwit_addr import encode_segwit_address
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

Q_ADDRESS_BYTE = 58
PUBKEY_SIZE = 1312
SIGNATURE_SIZE = 2420
# Three elements: the key with the signature, the script, the control block
WITNESS_SIZE = 1 + 3 + PUBKEY_SIZE + SIGNATURE_SIZE + 1 + 35 + 1 + 1
INPUT_SIZE = 41
# An output that pays to a normal address, and one that pays to an address of these keys
OUTPUT_SIZE = 34
P2MR_OUTPUT_SIZE = 43
# The same for a coin of a Q address, which has no witness
Q_INPUT_SIZE = 3799
FEE_PER_BYTE = Decimal("0.0000001")
PASSPHRASE = "a passphrase"


def transaction_size(inputs, outputs, q_inputs=0, change=False):
    """The virtual size. An input without a witness still needs the byte that says so."""
    size = 4 + 4 + 1 + inputs * INPUT_SIZE + q_inputs * Q_INPUT_SIZE + 1 + outputs * OUTPUT_SIZE + change * P2MR_OUTPUT_SIZE + 4
    return ceil((size * 4 + 2 + inputs * WITNESS_SIZE + q_inputs) / 4)


class WalletP2MRTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.num_nodes = 2
        self.noban_tx_relay = True
        # Without threads for the scripts the node tells the exact reason why it refuses a block
        self.extra_args = [[], ["-par=1"]]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def confirm(self):
        self.sync_mempools()
        self.generate(self.nodes[0], 1)

    def new_address(self, label="", wallet=None):
        address = (wallet or self.wallet).getnewpqaddress(label, "q-segwit")
        assert_equal(address[:8], "qkotrt1z")
        return address

    def receive(self, address, amount):
        """Send coins to an address of the wallet and return them"""
        txid = self.funder.sendtoaddress(address, amount)
        self.confirm()
        coin, = [coin for coin in self.wallet.listunspent() if coin["txid"] == txid]
        assert_equal((coin["address"], coin["amount"], coin["solvable"], coin["spendable"], coin["safe"]), (address, amount, True, True, True))
        return {"txid": txid, "vout": coin["vout"]}

    def check_payment(self, txid, inputs, outputs, q_inputs=0, change=False):
        """The wallet knows the size before it signs. It keeps room for the type of each new signature, which is one byte of the witness"""
        tx = self.node.getrawtransaction(txid, True)
        assert_equal((len(tx["vin"]), len(tx["vout"]), tx["vsize"]), (inputs + q_inputs, outputs + change, transaction_size(inputs, outputs, q_inputs, change)))
        assert_equal(sorted(len(txin.get("txinwitness", [])) for txin in tx["vin"]), [0] * q_inputs + [3] * inputs)
        fee = (tx["weight"] + inputs + 3) // 4 * FEE_PER_BYTE
        assert_equal(self.wallet.gettransaction(txid)["fee"], -fee)
        return fee

    def check_change(self, address, coin_address):
        """The change goes to a new address of the same type, or back to the same one in wallets without words"""
        if not self.words:
            assert_equal(address, coin_address)
            return
        info = self.wallet.getaddressinfo(address)
        purpose = 360 if coin_address.startswith("qkotrt1z") else 204
        assert_equal((info["ismine"], info["ischange"], info["hdkeypath"]), (True, True, f"m/{purpose}h/1h/0h/1h/{self.change_index[purpose]}h"))
        self.change_index[purpose] += 1

    def run_test(self):
        self.funder, self.node = self.nodes
        self.words = self.options.descriptors
        self.change_index = {204: 0, 360: 0}
        self.node.createwallet(wallet_name="q", mnemonic=self.words)
        self.wallet = self.node.get_wallet_rpc("q")
        self.test_address()
        self.test_both_addresses_of_a_key()
        self.test_receive_and_spend()
        self.test_change()
        self.test_signatures()
        self.test_psbt()
        self.test_many_coins()
        self.test_watch_only()
        self.test_encryption_and_backup()
        if self.words:
            self.test_words()
            self.test_default_type()
        self.test_other_wallets()

    def test_address(self):
        self.log.info("What is known about the address")
        self.address = self.new_address("savings")
        info = self.wallet.getaddressinfo(self.address)
        assert_equal((info["ismine"], info["solvable"], info["iswatchonly"], info["ischange"], info["labels"]), (True, True, False, False, ["savings"]))
        assert_equal((info["iswitness"], info["witness_version"], info["algorithm"]), (True, 2, "ML-DSA-44"))
        assert_equal(info.get("hdkeypath"), "m/360h/1h/0h/0h/0h" if self.words else None)
        self.pubkey = bytes.fromhex(info["pubkey"])
        assert_equal(len(self.pubkey), PUBKEY_SIZE)
        # The address made from the public key alone
        tree = p2mr_construct([("key", bytes([33, 0x44]) + sha256(self.pubkey) + b"\xac")])
        script = bytes(tree.scriptPubKey)
        assert_equal((info["scriptPubKey"], info["witness_program"]), (script.hex(), script[2:].hex()))
        assert_equal(encode_segwit_address("qkotrt", 2, script[2:]), self.address)
        self.descriptor = info["desc"]
        assert_equal(self.descriptor.split("#")[0], f"mr(pqk({self.pubkey.hex()}))")
        assert_equal(self.node.deriveaddresses(self.descriptor), [self.address])
        assert_equal(self.wallet.getaddressesbylabel("savings"), {self.address: {"purpose": "receive"}})

        info = self.node.validateaddress(self.address)
        assert_equal((info["isvalid"], info["scriptPubKey"], info["iswitness"], info["witness_version"], info["witness_program"]), (True, script.hex(), True, 2, script[2:].hex()))
        info = self.node.decodescript(script.hex())
        assert_equal((info["type"], info["address"]), ("witness_v2_p2mr", self.address))
        assert "p2sh" not in info

        self.log.info("Wrong types of addresses")
        for address_type in ("legacy", "bech32", "bech32m", "p2sh-segwit", "q"):
            assert_raises_rpc_error(-5, f"Unknown address type '{address_type}'", self.wallet.getnewpqaddress, "", address_type)
        if not self.words:
            assert_raises_rpc_error(-3, "use backupwallet", self.wallet.dumpprivkey, self.address)
        assert_raises_rpc_error(-3, "Address does not refer to key", self.wallet.signmessage, self.address, "message")

    def test_both_addresses_of_a_key(self):
        q_address = byte_to_base58(hash160(self.pubkey), Q_ADDRESS_BYTE)
        info = self.wallet.getaddressinfo(q_address)
        other = self.wallet.getnewpqaddress()
        pubkey = self.wallet.getaddressinfo(other)["desc"][len("pqkh("):][:PUBKEY_SIZE * 2]
        address = self.node.deriveaddresses(self.node.getdescriptorinfo(f"mr(pqk({pubkey}))")["descriptor"])[0]
        if self.words:
            self.log.info("Every type of address has keys of its own")
            assert_equal((info["ismine"], self.wallet.getaddressinfo(address)["ismine"]), (False, False))
            q_address, address = other, self.address
        else:
            self.log.info("Coins can be sent to either address of a key")
            assert_equal((info["ismine"], info["desc"].split("#")[0], info["labels"]), (True, f"pqkh({self.pubkey.hex()})", []))
            assert_equal(self.wallet.getaddressinfo(address)["ismine"], True)
        self.receive(q_address, 2)
        self.receive(address, 3)

        self.log.info("Coins of both types can be spent together")
        assert_equal(self.wallet.getbalance(), 5)
        txid = self.wallet.sendtoaddress(self.funder.getnewaddress(), 5, subtractfeefromamount=True)
        self.check_payment(txid, 1, 1, q_inputs=1)
        self.confirm()
        assert_equal(self.wallet.getbalance(), 0)

    def test_receive_and_spend(self):
        self.log.info("Receive coins and spend them")
        received = self.wallet.getreceivedbyaddress(self.address)
        self.receive(self.address, 100)
        assert_equal(self.wallet.getreceivedbyaddress(self.address), received + 100)
        txid = self.wallet.sendtoaddress(self.funder.getnewaddress(), 10)
        fee = self.check_payment(txid, 1, 1, change=True)
        # About a quarter of the 3878 bytes that a coin of a Q address would need
        assert_equal(self.node.getrawtransaction(txid, True)["vsize"], 1076)
        self.confirm()
        assert_equal(self.wallet.getbalance(), 90 - fee)
        coin, = self.wallet.listunspent()
        self.check_change(coin["address"], self.address)

        self.log.info("Pay from one address to another and empty the wallet")
        other = self.new_address()
        assert other != self.address
        self.wallet.sendall([other])
        self.confirm()
        coin, = self.wallet.listunspent()
        assert_equal(coin["address"], other)
        self.check_payment(self.wallet.sendall([self.funder.getnewaddress()])["txid"], 1, 1)
        self.confirm()
        assert_equal(self.wallet.getbalance(), 0)

    def spend(self, coins, amount, **options):
        """Pay with exactly these coins and return the address of the change"""
        receiver = self.funder.getnewaddress()
        txid = self.wallet.send({receiver: amount}, inputs=coins, add_inputs=False, **options)["txid"]
        self.confirm()
        change, = [out["scriptPubKey"]["address"] for out in self.node.getrawtransaction(txid, True)["vout"] if out["scriptPubKey"]["address"] != receiver]
        return change

    def test_change(self):
        self.log.info("The change goes to the type of address of the largest coin with an ML-DSA-44 key")
        q_address = self.wallet.getnewpqaddress()
        normal = self.wallet.getnewaddress(address_type="bech32")
        for first, second, expected in ((3, 4, self.address), (4, 3, q_address)):
            coins = [self.receive(q_address, first), self.receive(self.address, second), self.receive(normal, 5)]
            self.check_change(self.spend(coins, 11), expected)
        self.log.info("Change of other coins does not, and neither does it if the user says so")
        assert_equal(self.wallet.getaddressinfo(self.spend([self.receive(normal, 5)], 1)).get("algorithm"), None)
        assert_equal(self.spend([self.receive(self.address, 5)], 1, change_type="bech32")[:7], "kotrt1q")
        self.wallet.sendall([self.funder.getnewaddress()])
        self.confirm()

    def submit(self, tx):
        """Put a transaction into a block and return the answer of the node"""
        tip = self.node.getblockheader(self.node.getbestblockhash())
        block = create_block(int(tip["hash"], 16), create_coinbase(tip["height"] + 1), max(tip["time"] + 1, tx.nTime), txlist=[tx])
        add_witness_commitment(block)
        block.solve()
        return self.node.submitblock(block.serialize().hex())

    def test_signatures(self):
        self.log.info("Only the key of the address can sign")
        coin = self.receive(self.address, 50)
        raw = self.node.createrawtransaction([coin], {self.funder.getnewaddress(): Decimal("49.99")})
        for answer in (self.funder.signrawtransactionwithwallet(raw), self.node.signrawtransactionwithkey(raw, [])):
            assert_equal(answer["complete"], False)
            # This one tells a bit more than nothing: there is no witness yet
            assert_equal(answer["errors"][0]["error"], "Witness program was passed an empty witness")
        signed = self.wallet.signrawtransactionwithwallet(raw)
        assert_equal(signed["complete"], True)
        assert_equal(self.node.decoderawtransaction(signed["hex"])["vsize"], transaction_size(1, 1))
        assert_equal(self.node.testmempoolaccept([signed["hex"]])[0]["allowed"], True)
        for hash_type in ("DEFAULT", "NONE", "ALL|ANYONECANPAY", "SINGLE|ANYONECANPAY"):
            other = self.wallet.signrawtransactionwithwallet(raw, [], hash_type)
            assert_equal(other["complete"], True)
            element = tx_from_hex(other["hex"]).wit.vtxinwit[0].scriptWitness.stack[0]
            assert_equal(len(element), PUBKEY_SIZE + SIGNATURE_SIZE + (hash_type != "DEFAULT"))
            assert_equal(self.node.testmempoolaccept([other["hex"]])[0]["allowed"], True)

        self.log.info("A wrong signature is refused, in the mempool and in a block")
        other = self.receive(self.new_address(), 1)
        foreign = self.wallet.signrawtransactionwithwallet(self.node.createrawtransaction([other], {self.funder.getnewaddress(): Decimal("0.99")}))
        foreign = tx_from_hex(foreign["hex"]).wit.vtxinwit[0].scriptWitness.stack
        best_block = self.node.getbestblockhash()

        def change_element(change, index=0):
            def change_tx(tx):
                stack = tx.wit.vtxinwit[0].scriptWitness.stack
                stack[index] = change(stack[index])
            return change_tx

        def flip(position):
            return change_element(lambda element: element[:position] + bytes([element[position] ^ 1]) + element[position + 1:])

        signature, pubkey, size, hash_type = ("Invalid ML-DSA-44 signature", "The ML-DSA-44 public key is not the one that the script asks for",
                                              "Invalid ML-DSA-44 signature size", "Invalid ML-DSA-44 signature hash type")
        for name, change, reason in (
            ("Another public key", flip(700), pubkey),
            ("The first byte of the signature", flip(PUBKEY_SIZE), signature),
            ("The last byte of the signature", flip(PUBKEY_SIZE + SIGNATURE_SIZE - 1), signature),
            ("The signature of another key", change_element(lambda _: foreign[0]), pubkey),
            ("The signature of another key for this one", change_element(lambda element: element[:PUBKEY_SIZE] + foreign[0][PUBKEY_SIZE:]), signature),
            ("Another amount", lambda tx: setattr(tx.vout[0], "nValue", tx.vout[0].nValue - 1), signature),
            ("Another receiver", lambda tx: setattr(tx.vout[0], "scriptPubKey", tx.vout[0].scriptPubKey[:-3] + b"\x00" + tx.vout[0].scriptPubKey[-2:]), signature),
            ("Another time", lambda tx: setattr(tx, "nTime", tx.nTime + 1), signature),
            ("Another locktime", lambda tx: setattr(tx, "nLockTime", 1), signature),
            ("Another version", lambda tx: setattr(tx, "version", 3 - tx.version), signature),
            ("Another sequence", lambda tx: setattr(tx.vin[0], "nSequence", 0), signature),
            ("Another hash type", change_element(lambda element: element + b"\x01"), signature),
            ("The hash type of the default", change_element(lambda element: element + b"\x00"), hash_type),
            ("A hash type that does not exist", change_element(lambda element: element + b"\x04"), hash_type),
            ("A byte too few", change_element(lambda element: element[:-1]), size),
            ("Two bytes too much", change_element(lambda element: element + b"\x01\x01"), "Push value size limit exceeded"),
        ):
            self.log.debug(name)
            tx = tx_from_hex(signed["hex"])
            change(tx)
            tx.rehash()
            assert tx.serialize().hex() != signed["hex"]
            answer, = self.node.testmempoolaccept([tx.serialize().hex()])
            # Long elements of another size are not standard
            assert_equal(answer["reject-reason"], "bad-witness-nonstandard" if " size" in reason else f"mandatory-script-verify-flag-failed ({reason})")
            assert_equal(self.submit(tx), f"mandatory-script-verify-flag-failed ({reason})")
        assert_equal(self.node.getbestblockhash(), best_block)

        assert_equal(self.submit(tx_from_hex(signed["hex"])), None)
        self.sync_blocks()
        assert_equal(self.wallet.getbalance(), 1)

    def test_psbt(self):
        self.log.info("Sign a PSBT")
        coin = self.receive(self.address, 30)
        psbt = self.wallet.walletcreatefundedpsbt([coin], {self.funder.getnewaddress(): 20})
        assert_equal(psbt["fee"], (transaction_size(1, 1, change=True) + 1) * FEE_PER_BYTE)  # with room for the type of the signature
        self.check_change(self.node.decodepsbt(psbt["psbt"])["tx"]["vout"][psbt["changepos"]]["scriptPubKey"]["address"], self.address)
        assert_equal(self.funder.walletprocesspsbt(psbt["psbt"])["complete"], False)
        signed = self.wallet.walletprocesspsbt(psbt["psbt"])
        assert_equal(signed["complete"], True)
        assert_equal(self.node.finalizepsbt(signed["psbt"])["hex"], signed["hex"])
        self.node.sendrawtransaction(signed["hex"])
        self.confirm()

    def test_many_coins(self):
        self.log.info("Up to 101 coins fit into one payment. Of a Q address it would be 26")
        self.wallet.sendall([self.funder.getnewaddress()])
        addresses = [self.new_address() for _ in range(110)]
        self.funder.sendmany("", {address: 1 for address in addresses})
        self.confirm()
        assert_equal((self.wallet.getbalance(), len(self.wallet.listunspent())), (110, 110))
        assert_raises_rpc_error(-6, "The inputs size exceeds the maximum weight", self.wallet.sendtoaddress, self.funder.getnewaddress(), 102)
        txid = self.wallet.sendtoaddress(self.funder.getnewaddress(), Decimal("100.5"))
        fee = self.check_payment(txid, 101, 1, change=True)
        change, = [out["scriptPubKey"]["address"] for out in self.node.getrawtransaction(txid, True)["vout"] if out["scriptPubKey"]["type"] == "witness_v2_p2mr"]
        if self.words:
            self.check_change(change, change)
        else:
            assert change in addresses
        self.confirm()
        assert_equal(self.wallet.gettransaction(txid)["confirmations"], 1)
        assert_equal(self.wallet.getbalance(), Decimal("9.5") - fee)

    def test_watch_only(self):
        self.log.info("Watch the address without its key")
        self.receive(self.address, 7)
        if not self.words:
            self.node.createwallet(wallet_name="watch-legacy", disable_private_keys=True)
            watch = self.node.get_wallet_rpc("watch-legacy")
            watch.importaddress(self.address)
            assert_equal(watch.getbalances()["watchonly"]["trusted"], 7)
            info = watch.getaddressinfo(self.address)
            assert_equal((info["ismine"], info["iswatchonly"], info["solvable"]), (False, True, False))
            assert_raises_rpc_error(-4, "Private keys are disabled", watch.getnewpqaddress, "", "q-segwit")
            watch.unloadwallet()
        self.node.createwallet(wallet_name="watch", disable_private_keys=True, descriptors=True)
        watch = self.node.get_wallet_rpc("watch")
        assert_equal(watch.importdescriptors([{"desc": self.descriptor, "timestamp": "now"}]), [{"success": True}])
        assert_equal(watch.getbalance(), 7)
        info = watch.getaddressinfo(self.address)
        assert_equal((info["ismine"], info["solvable"], info["desc"]), (True, True, self.descriptor))
        assert_equal(self.node.scantxoutset("start", [self.descriptor])["total_amount"], 7)

        self.log.info("It makes the payment, with the change back to the address. The wallet with the key signs it")
        psbt = watch.walletcreatefundedpsbt([], {self.funder.getnewaddress(): 3})
        assert_equal(self.node.decodepsbt(psbt["psbt"])["tx"]["vout"][psbt["changepos"]]["scriptPubKey"]["address"], self.address)
        assert_equal(watch.walletprocesspsbt(psbt["psbt"])["complete"], False)
        signed = self.wallet.walletprocesspsbt(psbt["psbt"])
        assert_equal(signed["complete"], True)
        assert_equal(psbt["fee"], (self.node.decoderawtransaction(signed["hex"])["weight"] + 1 + 3) // 4 * FEE_PER_BYTE)
        self.node.sendrawtransaction(signed["hex"])
        self.confirm()
        assert_equal(watch.getbalance(), 4 - psbt["fee"])
        watch.unloadwallet()

    def test_encryption_and_backup(self):
        backup = self.node.datadir_path / "q.bak"
        self.wallet.backupwallet(backup)
        later = self.new_address()

        self.log.info("The addresses in an encrypted wallet")
        self.wallet.encryptwallet(PASSPHRASE)
        if self.words:
            # Some addresses are prepared
            self.receive(self.new_address(), 1)
        else:
            assert_raises_rpc_error(-13, "Please enter the wallet passphrase", self.wallet.getnewpqaddress, "", "q-segwit")
        coin = self.receive(self.address, 4)
        raw = self.node.createrawtransaction([coin], {self.address: Decimal("3.99")})
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase", self.wallet.signrawtransactionwithwallet, raw)
        self.wallet.walletpassphrase(PASSPHRASE, 600)
        self.node.sendrawtransaction(self.wallet.signrawtransactionwithwallet(raw)["hex"])
        encrypted = self.new_address()
        for address in (later, encrypted):
            coin = self.receive(address, 3)
            raw = self.node.createrawtransaction([coin], {self.address: Decimal("2.99")})
            self.node.sendrawtransaction(self.wallet.signrawtransactionwithwallet(raw)["hex"])
            self.confirm()
        self.wallet.walletlock()
        self.balance = self.wallet.getbalance()

        self.log.info("All of it is there again after a restart, before the wallet has its passphrase")
        self.restart_node(1)
        self.connect_nodes(0, 1)
        self.node.loadwallet("q")
        self.wallet = self.node.get_wallet_rpc("q")
        assert_equal(self.wallet.getbalance(), self.balance)
        for address in (self.address, later, encrypted):
            info = self.wallet.getaddressinfo(address)
            assert_equal((info["ismine"], info["solvable"]), (True, True))
        coin = self.receive(encrypted, 2)
        self.wallet.walletpassphrase(PASSPHRASE, 600)
        raw = self.node.createrawtransaction([coin], {self.address: Decimal("1.99")})
        self.node.sendrawtransaction(self.wallet.signrawtransactionwithwallet(raw)["hex"])
        self.confirm()
        self.balance += Decimal("1.99")
        assert_equal(self.wallet.getbalance(), self.balance)

        self.log.info("Restore the backup")
        self.node.restorewallet("copy", backup)
        copy = self.node.get_wallet_rpc("copy")
        assert_equal([copy.getaddressinfo(address)["ismine"] for address in (self.address, later, encrypted)], [True, self.words, self.words])
        coin = [coin for coin in copy.listunspent() if coin["address"] == self.address][0]
        raw = self.node.createrawtransaction([{"txid": coin["txid"], "vout": coin["vout"]}], {later: coin["amount"] - Decimal("0.01")})
        self.node.sendrawtransaction(copy.signrawtransactionwithwallet(raw)["hex"])
        self.confirm()
        self.balance -= Decimal("0.01")
        assert_equal(self.wallet.getbalance(), self.balance)
        copy.unloadwallet()

    def test_words(self):
        self.log.info("The words of a wallet bring these addresses back, too")
        self.node.createwallet(wallet_name="words", mnemonic=True)
        wallet = self.node.get_wallet_rpc("words")
        words = wallet.dumpmnemonic()
        addresses = [self.new_address(wallet=wallet) for _ in range(5)]
        self.funder.sendtoaddress(addresses[0], 1)
        self.funder.sendtoaddress(addresses[4], 2)
        self.confirm()
        assert_equal(wallet.getbalance(), 3)
        wallet.unloadwallet()

        self.node.restoremnemonic("again", words)
        again = self.node.get_wallet_rpc("again")
        assert_equal(again.getbalance(), 3)
        known = [entry["address"] for entry in again.listreceivedbyaddress(0, True)]
        assert addresses[0] in known and addresses[4] in known
        txid = again.sendtoaddress(self.funder.getnewaddress(), 3, subtractfeefromamount=True)
        assert_equal(self.node.getrawtransaction(txid, True)["vsize"], transaction_size(2, 1))
        self.confirm()
        # The next address is a new one
        assert_equal(again.getaddressinfo(self.new_address(wallet=again))["hdkeypath"], "m/360h/1h/0h/0h/5h")
        again.unloadwallet()

    def test_default_type(self):
        self.log.info("The change of all coins can go to these addresses")
        self.restart_node(1, extra_args=["-changetype=q-segwit"])
        self.connect_nodes(0, 1)
        self.node.loadwallet("q")
        self.wallet = self.node.get_wallet_rpc("q")
        self.wallet.walletpassphrase(PASSPHRASE, 600)
        address = self.wallet.getnewaddress()
        assert_equal(base58_to_byte(address)[1], 66)
        change = self.spend([self.receive(address, 5)], 1)
        self.check_change(change, self.address)
        self.balance += self.wallet.getreceivedbyaddress(change)
        assert_equal(self.wallet.getbalance(), self.balance)

        self.log.info("A wallet without them does not send its change elsewhere then")
        self.node.createwallet(wallet_name="none", descriptors=True)
        none = self.node.get_wallet_rpc("none")
        self.funder.sendtoaddress(none.getnewaddress(), 5)
        self.confirm()
        assert_raises_rpc_error(-6, "No q-segwit addresses available", none.sendtoaddress, self.address, 2)
        self.restart_node(1)
        self.connect_nodes(0, 1)
        self.node.loadwallet("q")
        self.wallet = self.node.get_wallet_rpc("q")

    def test_other_wallets(self):
        self.log.info("Descriptor wallets without words have no such addresses, but they can pay to one")
        self.node.createwallet(wallet_name="descriptors", descriptors=True)
        descriptors = self.node.get_wallet_rpc("descriptors")
        assert_raises_rpc_error(-4, "This wallet can not have Q addresses", descriptors.getnewpqaddress, "", "q-segwit")
        self.funder.sendtoaddress(descriptors.getnewaddress(), 5)
        self.confirm()
        descriptors.sendtoaddress(self.address, 2)
        self.confirm()
        assert_equal(self.wallet.getbalance(), self.balance + 2)


if __name__ == '__main__':
    WalletP2MRTest(__file__).main()
