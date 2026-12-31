#!/usr/bin/env python3
"""Stealth receipts while locked, restart, pre-payment backup, rescan and spend."""
from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error


class WalletStealthTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser, descriptors=False)

    def set_test_params(self):
        self.num_nodes = 2

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        sender, node = self.nodes
        password = "stealth regtest passphrase"
        node.createwallet("receiver", descriptors=False, passphrase=password)
        wallet = node.get_wallet_rpc("receiver")
        assert_raises_rpc_error(-13, "walletpassphrase", wallet.getnewstealthaddress)
        wallet.walletpassphrase(password, 120)
        address = wallet.getnewstealthaddress("reusable")["stealth_address"]
        listed = [{"address": address, "label": "reusable"}]
        assert_equal(wallet.liststealthaddresses(), listed)
        assert_equal(wallet.getwalletinfo()["requires_full_backup"], True)
        assert_raises_rpc_error(-4, "stealth view keys", wallet.dumpwallet, node.datadir_path / "partial.txt")
        wallet.walletlock()
        backup = node.datadir_path / "stealth.bak"
        wallet.backupwallet(backup)
        assert_raises_rpc_error(-5, "Invalid stealth address", sender.sendtostealthaddress, address[:-1], 1)
        txids = [sender.sendtostealthaddress(address, amount) for amount in (Decimal("3.00000001"), 5)]
        self.sync_mempools()
        self.generate(sender, 1)

        def verify(w, spendable):
            assert_equal(w.liststealthaddresses(), listed)
            coins = w.listunspent()
            assert_equal(len(coins), 2)
            assert_equal(len({c["scriptPubKey"] for c in coins}), 2)
            for txid in txids:
                coin, = [c for c in coins if c["txid"] == txid]
                assert_equal(coin["spendable"], spendable)
                assert_equal(w.scanforstealthpayments(txid), {"found": True, "outputs": [coin["vout"]]})
            assert_equal(w.getstealthbalance(), Decimal("8.00000001") if spendable else 0)

        verify(wallet, False)
        self.restart_node(1)
        self.connect_nodes(0, 1)
        if "receiver" not in node.listwallets():
            node.loadwallet("receiver")
        wallet = node.get_wallet_rpc("receiver")
        verify(wallet, False)
        wallet.walletpassphrase(password, 120)
        verify(wallet, True)
        wallet.unloadwallet()
        node.restorewallet("restored", backup)
        restored = node.get_wallet_rpc("restored")
        height = node.getblockcount()
        # Rescanning an encrypted wallet requires the passphrase so one-time
        # stealth keys can be persisted while scanning.
        assert_raises_rpc_error(-13, "walletpassphrase", restored.rescanblockchain, height, height)
        restored.walletpassphrase(password, 120)
        assert_equal(restored.rescanblockchain(height, height)["stop_height"], height)
        verify(restored, True)
        spend = restored.sendtoaddress(sender.getnewaddress(), 7)
        assert_equal(sorted(v["txid"] for v in node.getrawtransaction(spend, True)["vin"]), sorted(txids))
        self.sync_mempools()
        self.generate(sender, 1)
        assert_equal(restored.getstealthbalance(), 0)


if __name__ == "__main__":
    WalletStealthTest(__file__).main()
