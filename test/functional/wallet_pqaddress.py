#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Receive and spend coins of Q addresses, which are protected by an ML-DSA-44 signature.

There are two kinds of wallets with Q addresses. In legacy wallets, every address has a random key of its
own. In descriptor wallets with words, the keys come from the words (see also wallet_mnemonic.py)."""

from decimal import Decimal
import subprocess

from test_framework.address import (
    base58_to_byte,
    byte_to_base58,
)
from test_framework.blocktools import (
    create_block,
    create_coinbase,
)
from test_framework.messages import tx_from_hex
from test_framework.script import (
    CScript,
    hash160,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

# The first byte of a Q address, the same on all chains
Q_ADDRESS_BYTE = 58
# The public key and the signature are longer than a stack element may be, so they come in pieces
KEY_PARTS = [520, 520, 272]
SIGNATURE_PARTS = [520, 520, 520, 520, 340]
# Outpoint, length of the scriptSig, scriptSig (each piece with an opcode and two bytes of length), sequence
INPUT_SIZE = 36 + 3 + sum(KEY_PARTS) + sum(SIGNATURE_PARTS) + 8 * 3 + 4
# An output that pays to a normal address, and one that pays to a Q address
OUTPUT_SIZE = 34
Q_OUTPUT_SIZE = 31
FEE_PER_BYTE = Decimal("0.0000001")
PASSPHRASE = "a passphrase"


def transaction_size(inputs, outputs, q_outputs=0):
    """Version, time, number of inputs, inputs, number of outputs, outputs, locktime"""
    return 4 + 4 + 1 + inputs * INPUT_SIZE + 1 + outputs * OUTPUT_SIZE + q_outputs * Q_OUTPUT_SIZE + 4


def flip_bit(tx, part):
    parts = list(CScript(tx.vin[0].scriptSig))
    parts[part] = parts[part][:7] + bytes([parts[part][7] ^ 1]) + parts[part][8:]
    tx.vin[0].scriptSig = CScript(parts)


class WalletPQAddressTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.num_nodes = 2
        self.noban_tx_relay = True

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()
        self.skip_if_no_wallet_tool()

    def confirm(self):
        self.sync_mempools()
        self.generate(self.nodes[0], 1)

    def new_address(self, label=""):
        self.addresses.append(self.wallet.getnewpqaddress(label))
        return self.addresses[-1]

    def receive(self, address, amount):
        """Send coins to an address of the wallet and return them"""
        txid = self.funder.sendtoaddress(address, amount)
        self.confirm()
        coin, = [coin for coin in self.wallet.listunspent() if coin["txid"] == txid]
        assert_equal((coin["address"], coin["amount"]), (address, amount))
        return {"txid": txid, "vout": coin["vout"]}

    def check_change(self, address, coin_address):
        """The change of a coin on a Q address goes to a new Q address, or back to the same one in wallets without words"""
        assert_equal(base58_to_byte(address)[1], Q_ADDRESS_BYTE)
        if not self.words:
            assert_equal(address, coin_address)
            return
        info = self.wallet.getaddressinfo(address)
        assert_equal((info["ismine"], info["ischange"], info["hdkeypath"]), (True, True, f"m/204h/1h/0h/1h/{self.change_index}h"))
        self.change_index += 1

    def run_test(self):
        self.funder, self.node = self.nodes
        self.words = self.options.descriptors
        self.node.createwallet(wallet_name="q", mnemonic=self.words)
        self.wallet = self.node.get_wallet_rpc("q")
        self.addresses = []
        self.change_index = 0
        self.test_address()
        self.test_receive_and_spend()
        self.test_change()
        self.test_signatures()
        self.test_psbt()
        self.test_many_coins()
        self.test_watch_only()
        self.test_encryption_and_backup()
        if not self.words:
            self.test_no_migration()
        self.test_default_type()
        self.test_other_wallets()

    def test_address(self):
        self.log.info("What is known about a Q address")
        self.address = self.new_address("savings")
        payload, version = base58_to_byte(self.address)
        assert_equal((version, len(payload)), (Q_ADDRESS_BYTE, 20))
        script = f"14{payload.hex()}b3"

        info = self.wallet.getaddressinfo(self.address)
        assert_equal((info["ismine"], info["solvable"], info["iswatchonly"], info["ischange"]), (True, True, False, False))
        assert_equal((info["scriptPubKey"], info["labels"]), (script, ["savings"]))
        assert_equal(info.get("hdkeypath"), "m/204h/1h/0h/0h/0h" if self.words else None)
        self.descriptor = info["desc"]
        pubkey = bytes.fromhex(self.descriptor[len("pqkh("):self.descriptor.index(")")])
        assert_equal((len(pubkey), hash160(pubkey)), (sum(KEY_PARTS), payload))
        assert_equal(self.node.deriveaddresses(self.descriptor), [self.address])
        assert_equal(self.wallet.getaddressesbylabel("savings"), {self.address: {"purpose": "receive"}})

        info = self.node.validateaddress(self.address)
        assert_equal((info["isvalid"], info["scriptPubKey"], info["isscript"], info["iswitness"], info["algorithm"]), (True, script, False, False, "ML-DSA-44"))
        for wrong in (byte_to_base58(payload, Q_ADDRESS_BYTE + 1), byte_to_base58(payload[1:], Q_ADDRESS_BYTE), self.address[:-1]):
            assert_equal(self.node.validateaddress(wrong)["isvalid"], False)

        info = self.node.decodescript(script)
        assert_equal((info["type"], info["address"], info["asm"]), ("pqkeyhash", self.address, f"{payload.hex()} OP_NOP4"))
        assert "p2sh" not in info
        assert self.new_address() != self.address
        # The other command for new addresses can make them, too
        address = self.wallet.getnewaddress("", "q-legacy")
        assert_equal((base58_to_byte(address)[1], self.wallet.getaddressinfo(address)["ismine"]), (Q_ADDRESS_BYTE, True))
        self.addresses.append(address)

        self.log.info("What a Q key can not be used for")
        assert_raises_rpc_error(-3, "Address does not refer to key", self.wallet.signmessage, self.address, "message")
        assert_raises_rpc_error(-3, "Address does not refer to key", self.node.verifymessage, self.address, "", "message")
        key = self.funder.getaddressinfo(self.funder.getnewaddress())["pubkey"]
        assert_raises_rpc_error(-5, "createmultisig cannot create Q multisig addresses", self.node.createmultisig, 1, [key], "q-legacy")
        if not self.words:
            assert_raises_rpc_error(-3, "use backupwallet", self.wallet.dumpprivkey, self.address)
            assert_raises_rpc_error(-4, "use backupwallet", self.wallet.dumpwallet, self.node.datadir_path / "dump.txt")
            assert_raises_rpc_error(-5, "does not refer to a key", self.wallet.addmultisigaddress, 1, [self.address])
            assert_raises_rpc_error(-5, "Q multisig addresses cannot be created", self.wallet.addmultisigaddress, 1, [key], "", "q-legacy")
            assert_raises_rpc_error(-12, "No q-legacy addresses available", self.wallet.getrawchangeaddress, "q-legacy")

    def test_receive_and_spend(self):
        self.log.info("Receive coins and spend them")
        self.receive(self.address, 100)
        assert_equal(self.wallet.getbalance(), 100)
        coin, = self.wallet.listunspent()
        assert_equal((coin["label"], coin["spendable"], coin["solvable"], coin["safe"]), ("savings", True, True, True))
        assert_equal(self.wallet.getreceivedbyaddress(self.address), 100)

        txid = self.wallet.sendtoaddress(self.funder.getnewaddress(), 10)
        tx = self.node.getrawtransaction(txid, True)
        assert_equal([len(part) for part in CScript(bytes.fromhex(tx["vin"][0]["scriptSig"]["hex"]))], KEY_PARTS + SIGNATURE_PARTS)
        assert_equal((tx["size"], tx["vsize"]), (transaction_size(1, 1, q_outputs=1),) * 2)
        # The wallet knows the size before it signs, so the fee is exact
        fee = tx["size"] * FEE_PER_BYTE
        assert_equal(self.wallet.gettransaction(txid)["fee"], -fee)
        self.confirm()
        assert_equal(self.wallet.getbalance(), 90 - fee)
        coin, = self.wallet.listunspent()
        assert_equal(coin["amount"], 90 - fee)
        self.check_change(coin["address"], self.address)

        self.log.info("Pay from one Q address to another and empty the wallet")
        other = self.new_address()
        self.wallet.sendall([other])
        self.confirm()
        coin, = self.wallet.listunspent()
        assert_equal(coin["address"], other)
        self.wallet.sendall([self.funder.getnewaddress()])
        self.confirm()
        assert_equal(self.wallet.getbalance(), 0)

    def spend(self, coins, amount, **options):
        """Pay with exactly these coins and return the address of the change, or nothing"""
        receiver = self.funder.getnewaddress()
        txid = self.wallet.send({receiver: amount}, inputs=coins, add_inputs=False, **options)["txid"]
        self.confirm()
        tx = self.node.getrawtransaction(txid, True)
        assert_equal(len(tx["vin"]), len(coins))
        # The signature of a normal coin can be one byte shorter than expected
        assert -self.wallet.gettransaction(txid)["fee"] / FEE_PER_BYTE - tx["size"] in (0, 1)
        change = [out["scriptPubKey"]["address"] for out in tx["vout"] if out["scriptPubKey"]["address"] != receiver]
        assert len(change) <= 1
        return change[0] if change else None

    def test_change(self):
        self.log.info("Coins of Q addresses stay on Q addresses, whatever they are spent with")
        normal = self.wallet.getnewaddress(address_type="legacy")
        other = self.new_address()
        self.check_change(self.spend([self.receive(self.address, 3), self.receive(normal, 20)], 22), self.address)
        # The address of the largest coin
        self.check_change(self.spend([self.receive(self.address, 3), self.receive(other, 4)], 5), other)
        self.check_change(self.spend([self.receive(other, 3), self.receive(self.address, 4)], 5), self.address)

        self.log.info("Change of other coins does not, and neither does it if the user says so")
        coins = [self.receive(self.address, 3) for _ in range(3)]
        for address in (self.spend([self.receive(normal, 5)], 1), self.spend([coins[0]], 1, change_type="legacy")):
            assert_equal(base58_to_byte(address)[1], 66)
            assert_equal(self.wallet.getaddressinfo(address)["ischange"], True)
        assert_equal(self.spend([coins[1]], 1, change_address=normal), normal)

        self.log.info("No Q address is used up if there is no change")
        assert_equal(self.spend([coins[2]], 3, subtract_fee_from_outputs=[0]), None)
        if self.words:
            self.check_change(self.wallet.getrawchangeaddress("q-legacy"), None)
        self.wallet.sendall([self.funder.getnewaddress()])
        self.confirm()

    def submit(self, tx):
        """Put a transaction into a block and return the answer of the node"""
        tip = self.node.getblockheader(self.node.getbestblockhash())
        block = create_block(int(tip["hash"], 16), create_coinbase(tip["height"] + 1), max(tip["time"] + 1, tx.nTime), txlist=[tx])
        block.solve()
        return self.node.submitblock(block.serialize().hex())

    def test_signatures(self):
        self.log.info("Only the key of the address can sign")
        coin = self.receive(self.address, 50)
        raw = self.node.createrawtransaction([coin], {self.funder.getnewaddress(): Decimal("49.99")})
        for answer in (self.funder.signrawtransactionwithwallet(raw), self.node.signrawtransactionwithkey(raw, [])):
            assert_equal(answer["complete"], False)
            assert "possibly missing key" in answer["errors"][0]["error"]
        signed = self.wallet.signrawtransactionwithwallet(raw)
        assert_equal((signed["complete"], len(signed["hex"]) // 2), (True, transaction_size(1, 1)))
        assert_equal(self.node.testmempoolaccept([signed["hex"]])[0]["allowed"], True)

        self.log.info("A wrong signature is refused, in the mempool and in a block")
        other = self.receive(self.new_address(), 1)
        foreign = self.wallet.signrawtransactionwithwallet(self.node.createrawtransaction([other], {self.funder.getnewaddress(): Decimal("0.99")}))
        foreign = tx_from_hex(foreign["hex"]).vin[0].scriptSig

        def parts(tx):
            return list(CScript(tx.vin[0].scriptSig))

        def set_parts(tx, parts):
            tx.vin[0].scriptSig = CScript(parts)

        def change_receiver(tx):
            output = tx.vout[0]
            script = bytearray(output.scriptPubKey)
            script[-3] ^= 1
            output.scriptPubKey = bytes(script)

        best_block = self.node.getbestblockhash()
        for name, change in {
            "public key": lambda tx: flip_bit(tx, 1),
            "signature": lambda tx: flip_bit(tx, 5),
            "signature of another key": lambda tx: setattr(tx.vin[0], "scriptSig", foreign),
            "amount": lambda tx: setattr(tx.vout[0], "nValue", tx.vout[0].nValue - 1),
            "receiver": change_receiver,
            "time": lambda tx: setattr(tx, "nTime", tx.nTime + 1),
            "locktime": lambda tx: setattr(tx, "nLockTime", 1),
            "version": lambda tx: setattr(tx, "version", 3 - tx.version),
            "sequence": lambda tx: setattr(tx.vin[0], "nSequence", 0),
        }.items():
            self.log.debug(f"Another {name}")
            tx = tx_from_hex(signed["hex"])
            change(tx)
            assert tx.serialize().hex() != signed["hex"]
            answer, = self.node.testmempoolaccept([tx.serialize().hex()])
            assert_equal(answer["reject-reason"], "mandatory-script-verify-flag-failed (Script evaluated without error but finished with a false/empty top stack element)")
            assert_equal(self.submit(tx), "block-validation-failed")
        for name, change in {
            "no signature": lambda tx: set_parts(tx, []),
            "a missing piece": lambda tx: set_parts(tx, parts(tx)[:-1]),
            "a piece too much": lambda tx: set_parts(tx, [b"x"] + parts(tx)),
            "pieces of other sizes": lambda tx: set_parts(tx, [parts(tx)[0], parts(tx)[1] + parts(tx)[2][:0], parts(tx)[2][:-1], parts(tx)[2][-1:] + parts(tx)[3][:-1]] + parts(tx)[4:]),
        }.items():
            self.log.debug(f"With {name}")
            tx = tx_from_hex(signed["hex"])
            change(tx)
            answer, = self.node.testmempoolaccept([tx.serialize().hex()])
            assert_equal(answer["reject-reason"], "bad-txns-nonstandard-inputs")
            assert_equal(self.submit(tx), "block-validation-failed")
        assert_equal(self.node.getbestblockhash(), best_block)

        assert_equal(self.submit(tx_from_hex(signed["hex"])), None)
        self.sync_blocks()
        assert_equal(self.wallet.getbalance(), 1)

    def test_psbt(self):
        self.log.info("Sign a PSBT")
        coin = self.receive(self.address, 30)
        psbt = self.wallet.walletcreatefundedpsbt([coin], {self.funder.getnewaddress(): 20})
        assert_equal(psbt["fee"], transaction_size(1, 1, q_outputs=1) * FEE_PER_BYTE)
        self.check_change(self.node.decodepsbt(psbt["psbt"])["tx"]["vout"][psbt["changepos"]]["scriptPubKey"]["address"], self.address)
        assert_equal(self.funder.walletprocesspsbt(psbt["psbt"])["complete"], False)
        signed = self.wallet.walletprocesspsbt(psbt["psbt"])
        assert_equal(signed["complete"], True)
        assert_equal(self.node.finalizepsbt(signed["psbt"])["hex"], signed["hex"])
        self.node.sendrawtransaction(signed["hex"])
        self.confirm()

    def test_many_coins(self):
        self.log.info("Not more than 26 coins of Q addresses fit into one payment")
        self.wallet.sendall([self.funder.getnewaddress()])
        self.funder.sendmany("", {self.new_address(): 1 for _ in range(30)})
        self.confirm()
        assert_equal((self.wallet.getbalance(), len(self.wallet.listunspent())), (30, 30))
        assert_raises_rpc_error(-6, "The inputs size exceeds the maximum weight", self.wallet.sendtoaddress, self.funder.getnewaddress(), 26)
        txid = self.wallet.sendtoaddress(self.funder.getnewaddress(), 25)
        tx = self.node.getrawtransaction(txid, True)
        assert_equal((len(tx["vin"]), tx["size"]), (26, transaction_size(26, 1, q_outputs=1)))
        assert_equal(self.wallet.gettransaction(txid)["fee"], -tx["size"] * FEE_PER_BYTE)
        change, = [out["scriptPubKey"]["address"] for out in tx["vout"] if out["scriptPubKey"]["type"] == "pqkeyhash"]
        if self.words:
            self.check_change(change, None)
        else:
            assert change in self.addresses[-30:]
        self.confirm()
        assert_equal(self.wallet.gettransaction(txid)["confirmations"], 1)
        self.wallet.sendall([self.funder.getnewaddress()])
        self.confirm()

    def test_watch_only(self):
        self.log.info("Watch a Q address without its key")
        self.receive(self.address, 7)
        self.node.createwallet(wallet_name="watch", disable_private_keys=True)
        watch = self.node.get_wallet_rpc("watch")
        if self.words:
            assert_equal(watch.importdescriptors([{"desc": self.descriptor, "timestamp": "now"}]), [{"success": True}])
            balance = watch.getbalances()["mine"]["trusted"]
            expected = (True, False, True)
            error = "This wallet can not have Q addresses"
        else:
            watch.importaddress(self.address)
            balance = watch.getbalances()["watchonly"]["trusted"]
            expected = (False, True, False)
            error = "Private keys are disabled"
        assert_equal(balance, 7)
        info = watch.getaddressinfo(self.address)
        assert_equal((info["ismine"], info["iswatchonly"], info["solvable"]), expected)
        assert_raises_rpc_error(-4, error, watch.getnewpqaddress)
        assert_equal(self.node.scantxoutset("start", [self.descriptor])["total_amount"], 7)
        watch.unloadwallet()

    def secrets(self, *, encrypted):
        """Unload the wallet, read the secrets of the Q keys from its file, load it again"""
        self.wallet.unloadwallet()
        files = {}
        # The wallet tool can read a file of Berkeley DB with it or on its own
        for option in ([], ["-withinternalbdb"])[:1 if self.words else 2]:
            dump = self.node.datadir_path / "records.txt"
            dump.unlink(missing_ok=True)
            subprocess.run([self.options.bitcoinwallet, f"-datadir={self.node.datadir_path}", f"-chain={self.chain}",
                            "-wallet=q", f"-dumpfile={dump}", *option, "dump"], check=True, capture_output=True)
            files[len(option)] = sorted(dump.read_text().splitlines()[2:-1])
        assert_equal(files[0], files.get(1, files[0]))
        self.node.loadwallet("q")
        # The names of the records, and the size of a secret in clear text
        if self.words:
            records = {b"cmnemonic": 0, b"pqchainckey": 0} if encrypted else {b"mnemonic": 16, b"pqchainkey": 64}
        else:
            records = {b"pqcKey": 0} if encrypted else {b"pqkey": 32}
        return [bytes.fromhex(value)[1:1 + size] for name, size in records.items() for key, value in (line.split(",") for line in files[0])
                if bytes.fromhex(key).startswith(bytes([len(name)]) + name)]

    def check_files(self, secrets):
        """Not one of the secrets is in clear text in a file of the wallet"""
        for file in (self.node.chain_path / "q").rglob("*"):
            if file.is_file():
                content = file.read_bytes()
                assert not any(secret[:32] in content for secret in secrets), file

    def test_encryption_and_backup(self):
        self.log.info("A backup has all Q addresses that existed then. The words have all later ones, too")
        backup = self.node.datadir_path / "q.bak"
        self.wallet.backupwallet(backup)
        later = self.new_address()

        self.log.info("Q keys in an encrypted wallet")
        # The words and four chains of Q addresses, or a key for each address
        expected = 5 if self.words else len(self.addresses)
        secrets = self.secrets(encrypted=False)
        assert_equal(len(set(secrets)), expected)
        assert all(len(secret) >= 16 for secret in secrets)
        self.wallet.encryptwallet(PASSPHRASE)
        # While the wallet is open, there are more files than wallet.dat
        self.check_files(secrets)
        assert_equal(self.secrets(encrypted=False), [])
        assert_equal(len(self.secrets(encrypted=True)), expected)
        self.check_files(secrets)
        if self.words:
            # Some addresses are prepared
            self.receive(self.new_address(), 1)
        else:
            assert_raises_rpc_error(-13, "Please enter the wallet passphrase", self.wallet.getnewpqaddress)
        assert_raises_rpc_error(-13, "Please enter the wallet passphrase", self.wallet.sendtoaddress, self.address, 1)
        assert_raises_rpc_error(-14, "The wallet passphrase entered was incorrect", self.wallet.walletpassphrase, "wrong", 60)
        self.wallet.walletpassphrase(PASSPHRASE, 600)
        encrypted = self.new_address()
        for address in (later, encrypted):
            coin = self.receive(address, 3)
            raw = self.node.createrawtransaction([coin], {self.address: Decimal("2.99")})
            self.node.sendrawtransaction(self.wallet.signrawtransactionwithwallet(raw)["hex"])
            self.confirm()
        self.balance = self.wallet.getbalance()

        self.log.info("All of it is there again after a restart")
        self.restart_node(1)
        self.connect_nodes(0, 1)
        self.node.loadwallet("q")
        self.wallet = self.node.get_wallet_rpc("q")
        assert_equal(self.wallet.getbalance(), self.balance)
        for address in (self.address, later, encrypted):
            assert_equal(self.wallet.getaddressinfo(address)["ismine"], True)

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

    def test_no_migration(self):
        self.log.info("A descriptor wallet can not hold Q keys, so the wallet can not become one")
        folder = self.node.chain_path / "q"
        files = sorted(folder.iterdir())
        assert_raises_rpc_error(-4, "This wallet has Q addresses", self.wallet.migratewallet)
        assert_equal(self.wallet.getbalance(), self.balance)
        self.wallet.unloadwallet()
        assert_raises_rpc_error(-4, "This wallet has Q addresses", self.node.migratewallet, "q")
        self.node.loadwallet("q")
        assert_equal((self.wallet.getwalletinfo()["descriptors"], self.wallet.getbalance()), (False, self.balance))
        assert_equal(sorted(folder.iterdir()), files)

    def test_default_type(self):
        self.log.info("Every new address can be a Q address, and the change of all coins can go to one if the wallet has Q addresses for change")
        self.restart_node(1, extra_args=["-addresstype=q-legacy"])
        self.connect_nodes(0, 1)
        self.node.loadwallet("q")
        self.wallet = self.node.get_wallet_rpc("q")
        if not self.words:
            assert_raises_rpc_error(-12, "Unlock the wallet to create a Q address", self.wallet.getnewaddress)
        self.wallet.walletpassphrase(PASSPHRASE, 600)
        assert_equal(base58_to_byte(self.wallet.getnewaddress())[1], Q_ADDRESS_BYTE)
        change = self.spend([self.receive(self.wallet.getnewaddress(address_type="legacy"), 5)], 1)
        self.balance += 4 - Decimal(self.wallet.listtransactions(count=1)[0]["fee"]).copy_abs()
        if self.words:
            self.check_change(change, None)
        else:
            assert_equal(base58_to_byte(change)[1], 66)
        assert_equal(self.wallet.getbalance(), self.balance)
        self.restart_node(1)
        self.connect_nodes(0, 1)
        self.node.loadwallet("q")
        self.wallet = self.node.get_wallet_rpc("q")

    def test_other_wallets(self):
        self.log.info("Descriptor wallets have Q addresses only if they have words")
        self.node.createwallet(wallet_name="descriptors", descriptors=True)
        descriptors = self.node.get_wallet_rpc("descriptors")
        assert_raises_rpc_error(-4, "This wallet can not have Q addresses", descriptors.getnewpqaddress)
        assert_raises_rpc_error(-12, "No q-legacy addresses available", descriptors.getnewaddress, "", "q-legacy")
        # But they can pay to one
        self.funder.sendtoaddress(descriptors.getnewaddress(), 5)
        self.confirm()
        descriptors.sendtoaddress(self.address, 2)
        self.confirm()
        assert_equal(self.wallet.getbalance(), self.balance + 2)


if __name__ == '__main__':
    WalletPQAddressTest(__file__).main()
