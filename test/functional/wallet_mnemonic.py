#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Create a wallet with words, encrypt it, lose its file and restore it from the words."""

from test_framework.descriptors import descsum_create
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_greater_than,
    assert_raises_rpc_error,
)

TEST_WORDS = "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about"
# The master key of TEST_WORDS, as BIP39 names it
TEST_KEY = "xprv9s21ZrQH143K3GJpoapnV8SFfukcVBSfeCficPSGfubmSFDxo1kuHnLisriDvSnRRuL2Qrg5ggqHKNVpxR86QEC8w35uxmGoggxtQTPvfUu"
# The first address of TEST_WORDS on a test chain. Older versions and other programs find the same one.
FIRST_ADDRESS = "TecRPfULwuzhJob9iLjAUaWzZwRvVRpVvA"
PASSPHRASE = "a passphrase"
SCAN_WARNING = "Almost all prepared addresses of this wallet are used. Unlock the wallet once and then load it again, so that no payment is missed."


class WalletMnemonicTest(BitcoinTestFramework):
    def add_options(self, parser):
        # Only the legacy wallet can have words
        self.add_wallet_options(parser, descriptors=False)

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
        assert_equal(info["hdkeypath"], path)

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
        words = self.test_new_wallet()
        self.test_restore(words)
        self.test_wrong_words()
        self.test_known_words()
        self.test_many_addresses()

    def test_wallets_without_words(self):
        self.log.info("Wallets without words stay as they are")
        node = self.nodes[1]
        node.createwallet(wallet_name="old")
        old = node.get_wallet_rpc("old")
        assert_equal(old.getwalletinfo()["mnemonic"], False)
        self.check_path(old, old.getnewaddress(), "m/0'/0'/0'")
        assert_raises_rpc_error(-4, "This wallet was created without words", old.dumpmnemonic)
        node.unloadwallet("old")

        self.log.info("Only a wallet with its own private keys can have words")
        for option in ("disable_private_keys", "blank", "descriptors"):
            assert_raises_rpc_error(-4, "Only a legacy wallet with private keys can have words, and it can not be blank",
                                    node.createwallet, wallet_name=option, mnemonic=True, **{option: True})
            assert option not in [wallet["name"] for wallet in node.listwalletdir()["wallets"]]

    def test_new_wallet(self):
        self.log.info("Create a wallet with words")
        node = self.nodes[1]
        node.createwallet(wallet_name="words", mnemonic=True)
        wallet = node.get_wallet_rpc("words")
        info = wallet.getwalletinfo()
        assert_equal(info["mnemonic"], True)
        words = wallet.dumpmnemonic()
        assert_equal(len(words.split(" ")), 12)
        # Every wallet gets its own words
        node.createwallet(wallet_name="others", mnemonic=True)
        assert words != node.get_wallet_rpc("others").dumpmnemonic()
        node.unloadwallet("others")

        self.addresses = [wallet.getnewaddress() for _ in range(5)]
        for i, address in enumerate(self.addresses):
            self.check_path(wallet, address, f"m/44'/1'/0'/0/{i}")
        self.check_path(wallet, wallet.getrawchangeaddress(), "m/44'/1'/0'/1/0")

        self.log.info("Prepared Q keys do not count as Q addresses")
        wallet.dumpwallet(node.datadir_path / "dump.txt")
        self.q_addresses = [wallet.getnewpqaddress() for _ in range(3)]
        assert_equal(len(set(self.q_addresses)), 3)
        assert_raises_rpc_error(-4, "does not include Q keys", wallet.dumpwallet, node.datadir_path / "dump2.txt")

        self.log.info("Receive on addresses that are not next to each other, and send with change")
        self.miner.sendtoaddress(self.addresses[1], 10)
        self.miner.sendtoaddress(self.addresses[4], 20)
        self.miner.sendtoaddress(self.q_addresses[2], 5)
        self.confirm()
        txid = wallet.sendtoaddress(self.miner.getnewaddress(), 12)
        self.confirm()
        change = [out["scriptPubKey"]["address"] for out in wallet.gettransaction(txid=txid, verbose=True)["decoded"]["vout"]
                  if wallet.getaddressinfo(out["scriptPubKey"]["address"])["ismine"]]
        assert_equal(len(change), 1)
        self.check_path(wallet, change[0], "m/44'/1'/0'/1/1")
        assert_greater_than(wallet.getbalance(), 22)

        self.log.info("Encrypting the wallet keeps the words and the keys")
        wallet.encryptwallet(PASSPHRASE)
        assert_raises_rpc_error(-13, "walletpassphrase", wallet.dumpmnemonic)
        self.check_path(wallet, wallet.getnewaddress(), "m/44'/1'/0'/0/5")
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

        self.log.info("Payments to the encrypted wallet are found, too")
        self.locked_address = wallet.getnewaddress()
        self.check_path(wallet, self.locked_address, "m/44'/1'/0'/0/6")
        self.q_addresses.append(wallet.getnewpqaddress())
        wallet.walletlock()
        self.miner.sendtoaddress(self.locked_address, 7)
        self.miner.sendtoaddress(self.q_addresses[3], 3)
        self.confirm()
        self.balance = wallet.getbalance()
        assert_greater_than(self.balance, 32)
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
        self.check_path(wallet, wallet.getnewaddress(), "m/44'/1'/0'/0/7")
        assert wallet.getnewpqaddress() not in self.q_addresses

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
            ("", "words"),
            (TEST_WORDS + " about", "words entered"),
            (TEST_WORDS.replace("about", "abandon"), "do not belong together"),
            (TEST_WORDS.replace("about", "aboot"), "Word 12 is not in the word list"),
        ]:
            assert_raises_rpc_error(-8, message, node.restoremnemonic, "wrong", words)
        assert "wrong" not in [wallet["name"] for wallet in node.listwalletdir()["wallets"]]
        assert "wrong" not in node.listwallets()

    def test_known_words(self):
        self.log.info("Restore a wallet from words of another program")
        node = self.nodes[1]
        self.miner.sendtoaddress(FIRST_ADDRESS, 11)
        self.confirm()
        # Case and additional spaces do not matter
        node.restoremnemonic("known", "  " + TEST_WORDS.upper().replace(" ", "  ") + "\n")
        wallet = node.get_wallet_rpc("known")
        assert_equal(wallet.dumpmnemonic(), TEST_WORDS)
        assert_equal(wallet.getbalance(), 11)
        self.check_path(wallet, FIRST_ADDRESS, "m/44'/1'/0'/0/0")
        # Coins that come later are seen as well
        self.miner.sendtoaddress(wallet.getnewpqaddress(), 1)
        self.confirm()
        assert_equal(wallet.getbalance(), 12)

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
        assert_equal(wallet.getbalance(), 12)

    def test_many_addresses(self):
        self.log.info("Another wallet with the same words hands out so many addresses that a locked wallet runs out of keys")
        node = self.nodes[1]
        wallet = node.get_wallet_rpc("known")
        balance = wallet.getbalance()
        others = node.deriveaddresses(descsum_create(f"pkh({TEST_KEY}/44h/1h/0h/0/*)"), [0, 1019])
        assert_equal(others[0], FIRST_ADDRESS)
        self.check_path(wallet, others[999], "m/44'/1'/0'/0/999")
        self.lose("known")
        node.restoremnemonic(wallet_name="locked", words=TEST_WORDS, passphrase=PASSPHRASE)
        wallet = node.get_wallet_rpc("locked")
        # The wallet has 1000 addresses behind the last one that got coins
        last = max(i for i, address in enumerate(others) if wallet.getaddressinfo(address)["ismine"])
        assert_equal(last, 1000)
        self.miner.sendtoaddress(others[last - 5], 2)
        self.miner.sendtoaddress(others[last + 5], 3)
        self.confirm()
        assert_equal(wallet.getbalance(), balance + 2)

        self.log.info("It says so, and looks again once it had its passphrase")
        assert_equal(node.unloadwallet("locked"), {})
        assert_equal(node.loadwallet("locked"), {"name": "locked", "warnings": [SCAN_WARNING]})
        assert_equal(wallet.getbalance(), balance + 2)
        self.generate(self.miner, 1)
        wallet.walletpassphrase(PASSPHRASE, 1000000)
        node.unloadwallet("locked")
        assert_equal(node.loadwallet("locked"), {"name": "locked"})
        assert_equal(wallet.getbalance(), balance + 5)
        assert_equal(wallet.gettransaction(wallet.listtransactions(count=1)[0]["txid"])["confirmations"], 2)


if __name__ == '__main__':
    WalletMnemonicTest(__file__).main()
