#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Create a wallet with words, encrypt it, lose its file and restore it from the words."""

import subprocess

from decimal import Decimal
from itertools import combinations

from test_framework.descriptors import descsum_create
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_greater_than,
    assert_raises_rpc_error,
)

TEST_WORDS = "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about"
# The fingerprint of the master key of TEST_WORDS, as other programs show it
TEST_FINGERPRINT = "73c5da0a"
# The paths and the first addresses of TEST_WORDS on this test chain. The addresses come from an independent implementation.
TEST_ADDRESSES = {
    "legacy": ("m/44h/1h/0h/0/{}", [
        "TecRPfULwuzhJob9iLjAUaWzZwRvVRpVvA",
        "TtcTChBWTeAWLDU1CuBTqSQK7m4N2oy93k",
        "TgFceoxnjqG354aLXYd454pgkGp1yY28GV",
    ]),
    "p2sh-segwit": ("m/49h/1h/0h/0/{}", [
        "TEf7dyVeUBcWftULQZyRfociLeBa3B9zk9",
        "TMok5qhPvDSJYuPMTWydECwRTLB1de4hJE",
        "TS4JqU6iKGDENYxKNWg4XnUAss8PyNW8rt",
    ]),
    "bech32": ("m/84h/1h/0h/0/{}", [
        "kotrt1q6rz28mcfaxtmd6v789l9rrlrusdprr9prvwecz",
        "kotrt1qd7spv5q28348xl4myc8zmh983w5jx32c3rextr",
        "kotrt1qxdyjf6h5d6qxap4n2dap97q4j5ps6ua8nts6kk",
    ]),
    "q-legacy": ("m/204h/1h/0h/0h/{}h", [
        "QZDy1Sg8PRGwLYcPQMA8vmLpURXW9h8Cw8",
        "QQakxY7W9JBhreq562Dj1xGwkjFm1W9i8e",
        "QgiDzUxriBRa9C4MjgVabHVREpz2gKvs55",
    ]),
    "q-segwit": ("m/360h/1h/0h/0h/{}h", [
        "qkotrt1zlhamrhsmrf5vmp65wc8ew66xsgj4lgcs2qj2xch0n9vzgzv6ntqs8t0nhd",
        "qkotrt1zh4mpkr0y56ed6gd2xg6tpa4uvrd0j0mjr4z0sz6tuh8t2sanjcxq4z5m5c",
        "qkotrt1z9rsdggfk0hq2m38aunkhmh6t70ugx0zs9r0yvnhedesc02v96hes6r50hq",
    ]),
}
PASSPHRASE = "a passphrase"
FEE_PER_BYTE = Decimal("0.0000001")
SCAN_WARNING = "Almost all prepared Q addresses of this wallet are used. Unlock the wallet once and then load it again, so that no payment is missed."


class WalletMnemonicTest(BitcoinTestFramework):
    def add_options(self, parser):
        # Only descriptor wallets can have words
        self.add_wallet_options(parser, legacy=False)

    def set_test_params(self):
        self.num_nodes = 2
        self.noban_tx_relay = True

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def confirm(self):
        self.sync_mempools()
        self.generate(self.nodes[0], 1)

    def check_path(self, wallet, address, path):
        info = wallet.getaddressinfo(address)
        assert_equal(info["ismine"], True)
        assert_equal(info["solvable"], True)
        assert_equal(info["hdkeypath"], path)
        return info

    def lose(self, name):
        """Take the wallet away, as if its file was lost"""
        self.nodes[1].unloadwallet(name)
        self.rename_wallet(name)

    def rename_wallet(self, name):
        node = self.nodes[1]
        # A data directory with the prepared chain has no directory for the wallets
        path = (node.wallets_path if node.wallets_path.is_dir() else node.chain_path) / name
        self.lost_wallets += 1
        path.rename(path.with_name(f"lost_wallet_{self.lost_wallets}"))

    def run_test(self):
        self.miner = self.nodes[0]
        self.lost_wallets = 0
        self.test_wallets_without_words()
        self.test_known_addresses()
        words = self.test_new_wallet()
        self.test_restore(words)
        self.test_wrong_words()
        self.test_known_words()
        self.test_other_descriptors()
        self.test_many_addresses()
        self.test_wallet_tool()

    def test_wallets_without_words(self):
        self.log.info("Wallets without words stay as they are")
        node = self.nodes[1]
        kinds = [("descriptors", True, "m/44h/1h/0h/0/0")]
        if self.is_bdb_compiled():
            kinds.append(("legacy", False, "m/0'/0'/0'"))
        for name, descriptors, path in kinds:
            node.createwallet(wallet_name=name, descriptors=descriptors)
            wallet = node.get_wallet_rpc(name)
            info = wallet.getwalletinfo()
            assert_equal((info["mnemonic"], info["descriptors"]), (False, descriptors))
            assert "mnemonic_scan_needed" not in info
            self.check_path(wallet, wallet.getnewaddress(), path)
            assert_raises_rpc_error(-4, "This wallet was created without words", wallet.dumpmnemonic)
            node.unloadwallet(name)

        self.log.info("Only a descriptor wallet with its own private keys can have words")
        for option in ("disable_private_keys", "blank"):
            assert_raises_rpc_error(-4, "Only a descriptor wallet with private keys can have words, and it can not be blank",
                                    node.createwallet, wallet_name=option, mnemonic=True, **{option: True})
        assert_raises_rpc_error(-8, "Only a descriptor wallet can have words", node.createwallet, wallet_name="legacy_words", mnemonic=True, descriptors=False)
        for name in ("disable_private_keys", "blank", "legacy_words"):
            assert name not in [wallet["name"] for wallet in node.listwalletdir()["wallets"]]

    def test_known_addresses(self):
        self.log.info("The words give the same addresses in every program")
        node = self.nodes[1]
        node.restoremnemonic("addresses", TEST_WORDS)
        wallet = node.get_wallet_rpc("addresses")
        info = wallet.getwalletinfo()
        assert_equal((info["mnemonic"], info["mnemonic_scan_needed"], info["descriptors"], info["format"]), (True, False, True, "sqlite"))
        for address_type, (path, addresses) in TEST_ADDRESSES.items():
            for i, address in enumerate(addresses):
                assert_equal(wallet.getnewaddress(address_type=address_type), address)
                info = self.check_path(wallet, address, path.format(i))
                assert_equal((info["hdmasterfingerprint"], info["ischange"]), (TEST_FINGERPRINT, False))
            change = wallet.getrawchangeaddress(address_type)
            path = path.replace("/0/{}", "/1/0").replace("/0h/{}h", "/1h/0h")
            assert_equal(self.check_path(wallet, change, path)["ischange"], True)

        self.log.info("The descriptors of the normal addresses do as well")
        listed = {entry["desc"][:entry["desc"].index("]") + 1]: entry for entry in wallet.listdescriptors()["descriptors"] if not entry["internal"]}
        assert_equal(len(listed), 4)
        for address_type, start in (("legacy", "pkh([73c5da0a/44h/1h/0h]"), ("p2sh-segwit", "sh(wpkh([73c5da0a/49h/1h/0h]"), ("bech32", "wpkh([73c5da0a/84h/1h/0h]")):
            entry = listed[start]
            assert_equal((entry["active"], entry["next"]), (True, 3))
            assert_equal(node.deriveaddresses(entry["desc"], [0, 2]), TEST_ADDRESSES[address_type][1])
        # With the private keys one can move to another program, but without the Q addresses
        private = wallet.listdescriptors(True)["descriptors"]
        assert_equal(len(private), 8)
        assert all("prv" in entry["desc"] for entry in private)
        assert_equal(len(wallet.gethdkeys()), 4)
        self.lose("addresses")

    def test_new_wallet(self):
        self.log.info("Create a wallet with words")
        node = self.nodes[1]
        node.createwallet(wallet_name="words", mnemonic=True)
        wallet = node.get_wallet_rpc("words")
        info = wallet.getwalletinfo()
        assert_equal((info["mnemonic"], info["mnemonic_scan_needed"], info["descriptors"]), (True, False, True))
        words = wallet.dumpmnemonic()
        assert_equal(len(words.split(" ")), 12)
        # Every wallet gets its own words
        node.createwallet(wallet_name="others", mnemonic=True)
        assert words != node.get_wallet_rpc("others").dumpmnemonic()
        node.unloadwallet("others")

        self.addresses = [wallet.getnewaddress() for _ in range(5)]
        for i, address in enumerate(self.addresses):
            self.check_path(wallet, address, f"m/44h/1h/0h/0/{i}")
        self.check_path(wallet, wallet.getrawchangeaddress(), "m/44h/1h/0h/1/0")
        self.q_addresses = [wallet.getnewpqaddress() for _ in range(3)]
        for i, address in enumerate(self.q_addresses):
            self.check_path(wallet, address, f"m/204h/1h/0h/0h/{i}h")

        self.log.info("Receive on addresses that are not next to each other, and send with change")
        txid = self.miner.sendtoaddress(self.addresses[1], 10)
        self.miner.sendtoaddress(self.addresses[4], 20)
        self.miner.sendtoaddress(self.q_addresses[2], 5)
        self.confirm()
        coin = {"txid": txid, "vout": [out["vout"] for out in wallet.gettransaction(txid)["details"]][0]}
        txid = wallet.send({self.miner.getnewaddress(): 7}, inputs=[coin], add_inputs=False)["txid"]
        self.confirm()
        change = [out["scriptPubKey"]["address"] for out in wallet.gettransaction(txid=txid, verbose=True)["decoded"]["vout"]
                  if wallet.getaddressinfo(out["scriptPubKey"]["address"])["ismine"]]
        assert_equal(len(change), 1)
        self.check_path(wallet, change[0], "m/44h/1h/0h/1/1")
        assert_greater_than(wallet.getbalance(), 27)

        self.log.info("Encrypting the wallet keeps the words and the keys")
        assert "The words of this wallet stay valid" in wallet.encryptwallet(PASSPHRASE)
        assert_raises_rpc_error(-13, "walletpassphrase", wallet.dumpmnemonic)
        self.check_path(wallet, wallet.getnewaddress(), "m/44h/1h/0h/0/5")
        wallet.walletpassphrase(PASSPHRASE, 1000000)
        assert_equal(wallet.dumpmnemonic(), words)
        wallet.walletlock()
        wallet.walletpassphrase(PASSPHRASE, 1000000, True)
        assert_raises_rpc_error(-13, "for staking only", wallet.dumpmnemonic)
        wallet.walletlock()
        node.unloadwallet("words")
        node.loadwallet("words")
        assert_raises_rpc_error(-13, "walletpassphrase", wallet.dumpmnemonic)
        wallet.walletpassphrase(PASSPHRASE, 1000000)
        assert_equal(wallet.dumpmnemonic(), words)
        wallet.walletlock()

        self.log.info("Payments to the encrypted wallet are found, too. It has new addresses of both kinds without its passphrase")
        self.locked_address = wallet.getnewaddress()
        self.check_path(wallet, self.locked_address, "m/44h/1h/0h/0/6")
        self.q_addresses.append(wallet.getnewpqaddress())
        self.check_path(wallet, self.q_addresses[3], "m/204h/1h/0h/0h/3h")
        self.miner.sendtoaddress(self.locked_address, 7)
        self.miner.sendtoaddress(self.q_addresses[3], 3)
        self.confirm()
        self.balance = wallet.getbalance()
        assert_greater_than(self.balance, 37)
        return words

    def test_restore(self, words):
        self.log.info("The file is lost: restore the wallet from the words")
        node = self.nodes[1]
        self.lose("words")
        node.restoremnemonic("restored", words)
        wallet = node.get_wallet_rpc("restored")
        assert_equal(wallet.getwalletinfo()["mnemonic"], True)
        assert_equal(wallet.getbalance(), self.balance)
        assert_equal(wallet.dumpmnemonic(), words)

        self.log.info("Used addresses are listed and are not handed out again")
        known = [entry["address"] for entry in wallet.listreceivedbyaddress(0, True)]
        for address in (self.addresses[1], self.addresses[4], self.q_addresses[2], self.q_addresses[3], self.locked_address):
            assert address in known, address
        # The ones before them were handed out, too. A payment to them may still come
        for address in self.addresses + self.q_addresses:
            assert address in known, address
        self.check_path(wallet, wallet.getnewaddress(), "m/44h/1h/0h/0/7")
        self.check_path(wallet, wallet.getnewpqaddress(), "m/204h/1h/0h/0h/4h")

        self.log.info("All coins can be spent, also those of the Q addresses")
        wallet.sendtoaddress(address=self.miner.getnewaddress(), amount=self.balance, subtractfeefromamount=True)
        self.confirm()
        assert_equal(wallet.getbalance(), 0)
        assert_equal(wallet.listunspent(), [])

        self.log.info("An existing wallet is not replaced")
        assert_raises_rpc_error(-4, "Database already exists", node.restoremnemonic, "restored", words)
        self.lose("restored")

        self.log.info("Restore into an encrypted wallet")
        node.restoremnemonic(wallet_name="restored_encrypted", words=words, passphrase=PASSPHRASE)
        wallet = node.get_wallet_rpc("restored_encrypted")
        assert_equal(wallet.getbalance(), 0)
        assert_equal(len(wallet.listtransactions(count=100)), 7)
        assert_equal(wallet.getwalletinfo()["unlocked_until"], 0)
        assert_raises_rpc_error(-13, "walletpassphrase", wallet.dumpmnemonic)
        self.lose("restored_encrypted")

    def test_wrong_words(self):
        self.log.info("Wrong words are refused before there is a wallet")
        node = self.nodes[1]
        for words, message in [
            ("", "0 words entered. A wallet has 12 words."),
            (TEST_WORDS + " about", "13 words entered. A wallet has 12 words."),
            (TEST_WORDS + " " + TEST_WORDS, "24 words entered. A wallet has 12 words."),
            (TEST_WORDS.replace("about", "abandon"), "do not belong together"),
            (TEST_WORDS.replace("about", "aboot"), "Word 12 is not in the word list"),
        ]:
            assert_raises_rpc_error(-8, message, node.restoremnemonic, "wrong", words)
        assert "wrong" not in [wallet["name"] for wallet in node.listwalletdir()["wallets"]]
        assert "wrong" not in node.listwallets()

    def test_known_words(self):
        self.log.info("Restore a wallet from words of another program, with coins on addresses of all kinds")
        node = self.nodes[1]
        amount = 11
        for _, addresses in TEST_ADDRESSES.values():
            self.miner.sendtoaddress(addresses[0], amount)
        self.confirm()
        # Case and additional spaces do not matter
        node.restoremnemonic("known", "  " + TEST_WORDS.upper().replace(" ", "  ") + "\n")
        wallet = node.get_wallet_rpc("known")
        assert_equal(wallet.dumpmnemonic(), TEST_WORDS)
        assert_equal(wallet.getbalance(), amount * len(TEST_ADDRESSES))
        for address_type, (_, addresses) in TEST_ADDRESSES.items():
            assert_equal(wallet.getreceivedbyaddress(addresses[0]), amount)
            assert_equal(wallet.getnewaddress(address_type=address_type), addresses[1])

        self.log.info("The fee fits the size of the signed transaction, whatever kinds of coins it spends")
        coins = [{"txid": coin["txid"], "vout": coin["vout"]} for coin in wallet.listunspent()]
        assert_equal(len(coins), len(TEST_ADDRESSES))
        for number in range(1, len(coins) + 1):
            for inputs in combinations(coins, number):
                tx = wallet.send({self.miner.getnewaddress(): amount * number}, inputs=inputs, add_inputs=False, subtract_fee_from_outputs=[0], add_to_wallet=False)
                assert_equal(tx["complete"], True)
                tx = node.decoderawtransaction(tx["hex"])
                assert_equal((len(tx["vin"]), len(tx["vout"])), (number, 1))
                spare = (amount * number - tx["vout"][0]["value"]) / FEE_PER_BYTE - tx["vsize"]
                # A signature can be one byte shorter than expected
                assert 0 <= spare <= 2, spare

        # Coins that come later are seen as well
        self.miner.sendtoaddress(wallet.getnewpqaddress(), 1)
        self.confirm()
        balance = amount * len(TEST_ADDRESSES) + 1
        assert_equal(wallet.getbalance(), balance)

        self.log.info("Restore before the blocks are there: the coins appear while they are loaded")
        self.stop_node(1)
        for name in ("blocks", "chainstate", "indexes"):
            path = node.chain_path / name
            if path.exists():
                path.rename(path.with_name(name + ".old"))
        self.rename_wallet("known")
        self.start_node(1)
        assert_equal(node.getblockcount(), 0)
        node.restoremnemonic("known", TEST_WORDS)
        wallet = node.get_wallet_rpc("known")
        assert_equal(wallet.getbalance(), 0)
        self.connect_nodes(0, 1)
        self.sync_blocks()
        node.syncwithvalidationinterfacequeue()
        assert_equal(wallet.getbalance(), balance)

        self.log.info("All of it is there again after a restart")
        self.restart_node(1)
        self.connect_nodes(0, 1)
        node.loadwallet("known")
        wallet = node.get_wallet_rpc("known")
        assert_equal(wallet.getbalance(), balance)
        assert_equal(wallet.dumpmnemonic(), TEST_WORDS)
        self.check_path(wallet, wallet.getnewpqaddress(), "m/204h/1h/0h/0h/3h")

    def test_other_descriptors(self):
        self.log.info("New addresses of the wallet always come from its words")
        node = self.nodes[1]
        wallet = node.get_wallet_rpc("known")
        node.createwallet(wallet_name="source")
        source = node.get_wallet_rpc("source")
        # Another kind of key would be the only one of its kind, and nobody would restore it
        descriptors = {entry["desc"][:3]: entry["desc"] for entry in source.listdescriptors(True)["descriptors"] if not entry["internal"]}
        request = {"desc": descriptors["wpk"], "timestamp": "now", "range": [0, 5]}
        result, = wallet.importdescriptors([{**request, "active": True}])
        assert_equal((result["success"], result["error"]["code"]), (False, -8))
        assert "New addresses of this wallet have to come from its words" in result["error"]["message"]
        own = [entry for entry in wallet.listdescriptors(True)["descriptors"] if entry["desc"].startswith("wpkh") and not entry["internal"]][0]
        result, = wallet.importdescriptors([{"desc": own["desc"], "timestamp": "now", "range": [0, 5], "active": False}])
        assert_equal(result["success"], False)
        assert "This descriptor comes from the words of this wallet, it can not be changed" in result["error"]["message"]
        assert_raises_rpc_error(-4, "This wallet already has the addresses of all types from its words", wallet.createwalletdescriptor, "bech32")

        self.log.info("Other keys can be imported, with a warning")
        result, = wallet.importdescriptors([request])
        assert_equal(result["success"], True)
        assert "The words of this wallet do not restore this descriptor. Make a new backup with backupwallet" in result["warnings"]
        address = source.getnewaddress(address_type="bech32")
        balance = wallet.getbalance()
        self.miner.sendtoaddress(address, 2)
        self.confirm()
        assert_equal(wallet.getbalance(), balance + 2)
        self.check_path(wallet, wallet.getnewaddress(address_type="bech32"), "m/84h/1h/0h/0/1")
        wallet.sendall([self.miner.getnewaddress()], inputs=[{"txid": coin["txid"], "vout": coin["vout"]} for coin in wallet.listunspent() if coin["address"] == address])
        self.confirm()
        assert_equal(wallet.getbalance(), balance)
        node.unloadwallet("source")

        self.log.info("Descriptors of single Q addresses only watch them, so they stay out of wallets with keys")
        desc = descsum_create(f"pqkh({'11' * 1312})")
        result, = wallet.importdescriptors([{"desc": desc, "timestamp": "now"}])
        assert_equal((result["success"], result["error"]["message"]), (False, "Cannot import descriptor without private keys to a wallet with private keys enabled"))

    def test_many_addresses(self):
        self.log.info("Another wallet with the same words hands out so many Q addresses that a locked wallet runs out of them")
        node = self.nodes[1]
        other = node.get_wallet_rpc("known")
        balance = other.getbalance()
        node.restoremnemonic(wallet_name="locked", words=TEST_WORDS, passphrase=PASSPHRASE)
        wallet = node.get_wallet_rpc("locked")
        assert_equal(wallet.getbalance(), balance)
        addresses = [other.getnewpqaddress() for _ in range(1010)]
        first = int(other.getaddressinfo(addresses[0])["hdkeypath"].split("/")[-1][:-1])
        # The wallet has 1000 addresses behind the last one that got coins
        last = max(i for i, address in enumerate(addresses) if wallet.getaddressinfo(address)["ismine"])
        used = max(int(entry["path"]) for entry in [{"path": wallet.getaddressinfo(coin["address"])["hdkeypath"].split("/")[-1].rstrip("h")}
                                                    for coin in wallet.listunspent() if coin["address"].startswith("Q")])
        assert_equal(first + last, used + 1000)
        self.miner.sendtoaddress(addresses[last - 5], 2)
        self.miner.sendtoaddress(addresses[last + 5], 3)
        self.confirm()
        assert_equal(wallet.getbalance(), balance + 2)

        self.log.info("It says so, and looks again once it had its passphrase")
        assert_equal(wallet.getwalletinfo()["mnemonic_scan_needed"], True)
        assert_equal(node.unloadwallet("locked"), {})
        assert_equal(node.loadwallet("locked"), {"name": "locked", "warnings": [SCAN_WARNING]})
        assert_equal(wallet.getbalance(), balance + 2)
        self.generate(self.miner, 1)
        wallet.walletpassphrase(PASSPHRASE, 1000000)
        node.unloadwallet("locked")
        assert_equal(node.loadwallet("locked"), {"name": "locked"})
        assert_equal(wallet.getbalance(), balance + 5)
        assert_equal(wallet.gettransaction(wallet.listtransactions(count=1)[0]["txid"])["confirmations"], 2)
        assert_equal(wallet.getwalletinfo()["mnemonic_scan_needed"], False)

        self.log.info("Normal addresses never run out")
        for _ in range(25):
            address = other.getnewaddress()
        self.miner.sendtoaddress(address, 1)
        self.confirm()
        assert_equal(wallet.getbalance(), balance + 6)
        assert_equal(wallet.getwalletinfo()["mnemonic_scan_needed"], False)

    def test_wallet_tool(self):
        if not self.is_wallet_tool_compiled():
            return
        self.log.info("The wallet tool can write such a wallet to a text file, and make a wallet of it again")
        node = self.nodes[1]
        wallet = node.get_wallet_rpc("known")
        balance = wallet.getbalance()
        node.unloadwallet("known")

        def tool(*args):
            return subprocess.run([self.options.bitcoinwallet, f"-datadir={node.datadir_path}", f"-chain={self.chain}", *args],
                                  check=True, capture_output=True, text=True).stdout
        assert "Descriptors: yes" in tool("-wallet=known", "info")
        dump = node.datadir_path / "known.dump"
        tool("-wallet=known", f"-dumpfile={dump}", "dump")
        tool("-wallet=copy", f"-dumpfile={dump}", "createfromdump")
        node.loadwallet("known")
        node.loadwallet("copy")
        copy = node.get_wallet_rpc("copy")
        assert_equal(copy.dumpmnemonic(), TEST_WORDS)
        assert_equal(copy.getbalance(), balance)
        for address_type in TEST_ADDRESSES:
            assert_equal(copy.getnewaddress(address_type=address_type), wallet.getnewaddress(address_type=address_type))


if __name__ == '__main__':
    WalletMnemonicTest(__file__).main()
