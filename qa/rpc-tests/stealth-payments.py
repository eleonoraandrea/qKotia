#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying COPYING file.

"""Exercise stealth payments with standard relay, a locked wallet and a rescan."""

import os
import shutil
from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    JSONRPCException,
    assert_equal,
    assert_raises_message,
    bitcoind_processes,
    connect_nodes_bi,
    start_node,
    start_nodes,
    sync_blocks,
    sync_mempools,
)


class StealthPaymentsTest(BitcoinTestFramework):
    def __init__(self):
        super().__init__()
        self.num_nodes = 2
        self.setup_clean_chain = True
        self.flags = [
            "-conf=bitcoin.conf",
            "-acceptnonstdtxn=0",
            "-staking=0",
            "-txindex=1",
            "-maxtipage=2147483647",
        ]

    def setup_network(self):
        os.environ.setdefault("BITCOIND", os.path.join(self.options.srcdir, "kotiad"))
        self.nodes = start_nodes(2, self.options.tmpdir, [self.flags] * 2, timewait=600)
        connect_nodes_bi(self.nodes, 0, 1)

    def restart_receiver(self, backup=None):
        self.stop_node(1)
        if backup:
            shutil.copyfile(backup, os.path.join(self.options.tmpdir, "node1", "regtest", "wallet.dat"))
        self.nodes[1] = start_node(1, self.options.tmpdir,
                                   self.flags + (["-rescan"] if backup else []), timewait=600)
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)
        return self.nodes[1]

    def run_test(self):
        sender, receiver = self.nodes
        passphrase = "regtest wallet passphrase"
        receiver.encryptwallet(passphrase)
        # encryptwallet shuts the node down.
        bitcoind_processes.pop(1).wait(timeout=60)
        self.nodes[1] = start_node(1, self.options.tmpdir, self.flags, timewait=600)
        receiver = self.nodes[1]
        connect_nodes_bi(self.nodes, 0, 1)

        assert_raises_message(JSONRPCException, "walletpassphrase", receiver.getnewstealthaddress)
        receiver.walletpassphrase(passphrase, 60)
        address = receiver.getnewstealthaddress("reusable")["stealth_address"]
        listed = [{"address": address, "label": "reusable"}]
        assert_equal(receiver.liststealthaddresses(), listed)
        dump = os.path.join(self.options.tmpdir, "incomplete-stealth-dump.txt")
        assert_raises_message(JSONRPCException, "stealth view keys", receiver.dumpwallet, dump)
        receiver.walletlock()
        backup = os.path.join(self.options.tmpdir, "stealth-backup.dat")
        receiver.backupwallet(backup)

        assert_equal(len(sender.generate(11, 3000000)), 11)
        sync_blocks(self.nodes)
        assert_raises_message(JSONRPCException, "Invalid stealth address",
                              sender.sendtostealthaddress, address[:-1], 1)
        payments = [
            sender.sendtostealthaddress(address, Decimal("3.00000001")),
            sender.sendtostealthaddress(address, 5),
        ]
        sync_mempools(self.nodes)
        assert_equal(len(sender.generate(1, 3000000)), 1)
        sync_blocks(self.nodes)

        def check_payments(wallet, spendable):
            scripts = []
            for payment in payments:
                scan = wallet.scanforstealthpayments(payment)
                assert_equal(scan["found"], True)
                assert_equal(len(scan["outputs"]), 1)
                assert_equal(wallet.scanforstealthpayments(payment), scan)
                tx = wallet.gettransaction(payment, True)
                assert tx["confirmations"] > 0
                outputs = [out for out in wallet.listunspent() if out["txid"] == payment]
                assert_equal(len(outputs), 1)
                assert_equal(outputs[0]["vout"], scan["outputs"][0])
                assert_equal(outputs[0]["spendable"], spendable)
                scripts.append(outputs[0]["scriptPubKey"])
            assert scripts[0] != scripts[1]

        # Both receipts are discovered automatically while locked.
        for payment in payments:
            assert receiver.gettransaction(payment, True)["confirmations"] > 0
        check_payments(receiver, False)
        receiver = self.restart_receiver()
        assert_equal(receiver.liststealthaddresses(), listed)
        check_payments(receiver, False)
        receiver.walletpassphrase(passphrase, 60)
        assert_equal(receiver.getbalance(), Decimal("8.00000001"))
        assert_equal(receiver.getstealthbalance(), Decimal("8.00000001"))
        check_payments(receiver, True)

        # The backup predates both receipts and contains no one-time keys.
        receiver = self.restart_receiver(backup)
        assert_equal(receiver.liststealthaddresses(), listed)
        for payment in payments:
            assert receiver.gettransaction(payment, True)["confirmations"] > 0
        check_payments(receiver, False)
        receiver.walletpassphrase(passphrase, 60)
        assert_equal(receiver.getbalance(), Decimal("8.00000001"))
        spend = receiver.sendtoaddress(sender.getnewaddress(), 7)
        sync_mempools(self.nodes)
        tx = receiver.getrawtransaction(spend, 1)
        assert_equal(sorted(vin["txid"] for vin in tx["vin"]), sorted(payments))
        assert_equal(len(sender.generate(1, 3000000)), 1)
        sync_blocks(self.nodes)
        assert sender.gettransaction(spend)["confirmations"] > 0
        assert_equal(receiver.getstealthbalance(), 0)


if __name__ == "__main__":
    StealthPaymentsTest().main()
