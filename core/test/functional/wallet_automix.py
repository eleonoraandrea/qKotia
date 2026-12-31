#!/usr/bin/env python3
"""Check per-wallet AutoMix, repeat-round inputs and limits on Regtest."""
from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error


class WalletAutoMixTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.num_nodes = 1

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        node = self.nodes[0]
        node.createwallet("mix", descriptors=self.options.descriptors)
        wallet = node.get_wallet_rpc("mix")
        funder = node.get_wallet_rpc(self.default_wallet_name)
        funder.sendtoaddress(wallet.getnewaddress(), 2)
        self.generate(node, 1)
        assert_raises_rpc_error(-4, "disabled", wallet.coinjoinmix, 1, 2, 1)
        assert_equal(wallet.setcoinjoinenabled(True), {"enabled": True})
        assert_equal(funder.coinjoininfo()["enabled"], False)
        wallet.unloadwallet()
        node.loadwallet("mix")
        assert_equal(wallet.coinjoininfo()["enabled"], True)
        assert_raises_rpc_error(-4, "1000 transactions", wallet.coinjoinmix, Decimal("0.001"), 2, 1)
        assert_equal(node.getrawmempool(), [])
        result = wallet.coinjoinmix(1, 2, 1)
        self.log.info(result)
        assert_equal(result["transactions_created"], 2)
        assert_equal(result["rounds_completed"], 2)
        assert_equal(result["last_status"], "Complete")
        assert result["total_fees"] > 0
        pool = node.getrawmempool(True)
        parent, = [txid for txid, info in pool.items() if not info["depends"]]
        child, = [txid for txid, info in pool.items() if info["depends"] == [parent]]
        inputs = node.getrawtransaction(child, True)["vin"]
        assert_equal([i["txid"] for i in inputs], [parent, parent])
        self.generate(node, 1)
        assert_equal(wallet.getbalance(), 2 - result["total_fees"])
        assert_equal(wallet.setcoinjoinenabled(False), {"enabled": False})
        # A custom maximum per transaction (not only the preset values) is accepted.
        assert_equal(wallet.setcoinjoinenabled(True), {"enabled": True})
        assert_raises_rpc_error(-4, "maximum per transaction", wallet.coinjoinmix, Decimal("0.0001"), 1, Decimal("0.5"))
        result = wallet.coinjoinmix(Decimal("0.25"), 1, Decimal("0.5"))
        assert_equal(result["transactions_created"], 2)
        assert_equal(result["rounds_completed"], 1)
        assert_equal(result["last_status"], "Complete")
        assert result["total_fees"] > 0
        assert_equal(wallet.setcoinjoinenabled(False), {"enabled": False})


if __name__ == "__main__":
    WalletAutoMixTest(__file__).main()
