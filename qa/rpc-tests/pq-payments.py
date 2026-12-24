#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying COPYING file.

"""Exercise immediate Q payments and Q-key persistence on regtest."""

import os
import shutil

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    JSONRPCException,
    assert_equal,
    assert_raises_message,
    connect_nodes_bi,
    start_node,
    start_nodes,
    sync_blocks,
    sync_mempools,
)


class PQPaymentsTest(BitcoinTestFramework):
    def __init__(self):
        super().__init__()
        self.num_nodes = 2
        self.setup_clean_chain = True
        # Enforce normal relay policy to exercise the same transaction checks
        # as mainnet.
        self.flags = [
            "-conf=bitcoin.conf",
            "-acceptnonstdtxn=0",
            "-staking=0",
            "-maxtipage=2147483647",
        ]

    def setup_network(self):
        os.environ.setdefault("BITCOIND", os.path.join(self.options.srcdir, "kotiad"))
        self.nodes = start_nodes(2, self.options.tmpdir, [self.flags] * 2, timewait=600)
        connect_nodes_bi(self.nodes, 0, 1)

    def run_test(self):
        sender, receiver = self.nodes
        for node in self.nodes:
            assert_equal(node.getblockchaininfo()["bip9_softforks"]["pq"]["status"], "active")
        q_address = receiver.getnewpqaddress("quantum-test")
        assert_equal(receiver.validateaddress(q_address)["ismine"], True)

        # Regtest maturity is 10 blocks; mine enough spendable coins for the
        # sender. Q addresses are already active at genesis.
        assert_equal(len(sender.generate(11, 3000000)), 11)
        sync_blocks(self.nodes)

        # Each amount fits and parses individually, but their total overflows.
        oversized = {sender.getnewaddress(): 9000000000 for _ in range(11)}
        assert_raises_message(JSONRPCException, "Invalid amount for send", sender.sendmany, "", oversized)

        # Wallets without Q keys can still use the legacy dump format.
        classical_dump = os.path.join(self.options.tmpdir, "classical-dump.txt")
        sender.dumpwallet(classical_dump)
        assert os.path.isfile(classical_dump)

        payment = sender.sendtoaddress(q_address, 5)
        sync_mempools(self.nodes)
        assert_equal(len(sender.generate(1, 3000000)), 1)
        sync_blocks(self.nodes)

        # A legacy text dump must not silently omit Q keys. A full wallet
        # backup, restored after shutdown, must preserve the private Q seed.
        dump_path = os.path.join(self.options.tmpdir, "incomplete-dump.txt")
        assert_raises_message(JSONRPCException, "does not include Q keys", receiver.dumpwallet, dump_path)
        assert not os.path.exists(dump_path)
        assert_raises_message(JSONRPCException, "Q private keys cannot be exported", receiver.dumpprivkey, q_address)
        backup_path = os.path.join(self.options.tmpdir, "q-wallet-backup.dat")
        receiver.backupwallet(backup_path)
        assert os.path.isfile(backup_path)
        self.stop_node(1)
        shutil.copyfile(backup_path, os.path.join(self.options.tmpdir, "node1", "regtest", "wallet.dat"))
        self.nodes[1] = start_node(1, self.options.tmpdir, self.flags, timewait=600)
        connect_nodes_bi(self.nodes, 0, 1)
        sync_blocks(self.nodes)
        receiver = self.nodes[1]
        assert_equal(receiver.validateaddress(q_address)["ismine"], True)
        q_outputs = [out for out in receiver.listunspent() if out["txid"] == payment]
        assert_equal(len(q_outputs), 1)

        # Receiver owns no classical funds, so this must spend the Q output.
        spend = receiver.sendtoaddress(sender.getnewaddress(), 4)
        sync_mempools(self.nodes)
        decoded = receiver.getrawtransaction(spend, 1)
        assert_equal(decoded["vin"][0]["txid"], payment)
        assert len(decoded["vin"][0]["scriptSig"]["hex"]) > 7000
        assert_equal(len(sender.generate(1, 3000000)), 1)
        sync_blocks(self.nodes)
        assert_equal(sender.gettransaction(spend)["confirmations"] > 0, True)


if __name__ == "__main__":
    PQPaymentsTest().main()
