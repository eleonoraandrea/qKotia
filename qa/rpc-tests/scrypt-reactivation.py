#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying COPYING file.

"""Check the Scrypt/PoS transition with real blocks and a fresh syncing node."""

import os

from test_framework.mininode import wait_until
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    JSONRPCException,
    assert_equal,
    assert_raises_message,
    connect_nodes_bi,
    set_node_times,
    start_node,
    start_nodes,
    sync_blocks,
)


ACTIVATION = 1798761660
LEGACY_LIMIT = 16
SCRYPT_VERSION_BIT = 1 << 27
RPC_TIMEOUT = 600  # The legacy blocks are mined with real Scrypt work.


class ScryptReactivationTest(BitcoinTestFramework):
    def __init__(self):
        super().__init__()
        self.num_nodes = 3
        self.setup_clean_chain = True
        self.flags = [
            "-conf=bitcoin.conf",
            "-regtestpowfork={}:{}".format(LEGACY_LIMIT, ACTIVATION),
            "-staking=0",
            "-maxtipage=2147483647",
        ]

    def setup_network(self):
        os.environ.setdefault("BITCOIND", os.path.join(self.options.srcdir, "kotiad"))
        self.nodes = start_nodes(2, self.options.tmpdir, [self.flags] * 2, timewait=RPC_TIMEOUT)
        connect_nodes_bi(self.nodes, 0, 1)

    def restart_miner(self, timestamp, staking):
        self.stop_node(0)
        flags = self.flags + ["-mocktime={}".format(timestamp), "-staking={}".format(int(staking))]
        self.nodes[0] = start_node(0, self.options.tmpdir, flags, timewait=RPC_TIMEOUT)
        connect_nodes_bi(self.nodes, 0, 1)

    def stake_one(self, earliest):
        miner = self.nodes[0]
        height = miner.getblockcount() + 1
        inputs = [{"txid": utxo["txid"], "vout": utxo["vout"]} for utxo in miner.listunspent()]
        assert inputs
        first_slot = (earliest + 15) & ~15
        for timestamp in range(first_slot, first_slot + 16 * 128, 16):
            set_node_times(self.nodes, timestamp)
            if miner.checkkernel(inputs)["found"]:
                break
        else:
            raise AssertionError("No staking kernel found in 128 slots")

        self.restart_miner(timestamp, staking=True)
        assert wait_until(lambda: self.nodes[0].getblockcount() == height, timeout=30)
        tip = self.nodes[0].getblock(self.nodes[0].getbestblockhash())
        assert_equal(tip["flags"], "proof-of-stake")
        assert_equal(tip["version"] & SCRYPT_VERSION_BIT, 0)
        self.restart_miner(timestamp, staking=False)
        sync_blocks(self.nodes)
        return tip

    def run_test(self):
        miner = self.nodes[0]
        set_node_times(self.nodes, ACTIVATION - 7200)
        assert_equal(len(miner.generate(11, 12000000)), 11)
        set_node_times(self.nodes, ACTIVATION)
        assert_equal(len(miner.generate(5, 12000000)), 5)
        sync_blocks(self.nodes)
        assert_equal(miner.getblockcount(), LEGACY_LIMIT)

        # Five recent timestamps are already at/after the threshold; the median is still below it.
        info = miner.getmininginfo()
        assert_equal(info["scryptreactivationtime"], ACTIVATION)
        assert_equal(info["powallowed"], False)
        set_node_times(self.nodes, ACTIVATION + 120)
        for rpc in (miner.getblocktemplate, lambda: miner.generate(1)):
            assert_raises_message(JSONRPCException, "Proof of work is not active", rpc)

        first_stake = self.stake_one(ACTIVATION + 16)
        miner = self.nodes[0]
        assert_equal(miner.getmininginfo()["scryptreactivated"], True)
        set_node_times(self.nodes, first_stake["time"] + 1)
        template = miner.getblocktemplate()
        assert_equal(template["height"], LEGACY_LIMIT + 2)
        assert_equal(template["version"] & SCRYPT_VERSION_BIT, SCRYPT_VERSION_BIT)
        assert_equal(template["vbrequired"], SCRYPT_VERSION_BIT)
        assert_equal(template["coinbasevalue"], 10000000000)

        pow_hash, = miner.generate(1, 2000000)
        block = miner.getblock(pow_hash)
        assert_equal(block["flags"], "proof-of-work")
        assert_equal(block["version"] & SCRYPT_VERSION_BIT, SCRYPT_VERSION_BIT)
        assert_equal(block["time"], first_stake["time"] + 1)
        sync_blocks(self.nodes)
        last_stake = self.stake_one(block["time"] + 1)

        # A node starting with only genesis must learn the mixed proof types from headers.
        flags = self.flags + ["-mocktime={}".format(last_stake["time"])]
        fresh = start_node(2, self.options.tmpdir, flags)
        self.nodes.append(fresh)
        connect_nodes_bi(self.nodes, 0, 2)
        sync_blocks(self.nodes)
        assert_equal(fresh.getblock(pow_hash)["flags"], "proof-of-work")
        assert_equal(fresh.getblock(last_stake["hash"])["flags"], "proof-of-stake")

        # The decision follows the selected branch even if the current time is already past the fork.
        fresh.invalidateblock(first_stake["hash"])
        assert_equal(fresh.getmininginfo()["powallowed"], False)
        fresh.reconsiderblock(first_stake["hash"])
        assert_equal(fresh.getbestblockhash(), last_stake["hash"])
        assert_equal(fresh.getmininginfo()["scryptreactivated"], True)


if __name__ == "__main__":
    ScryptReactivationTest().main()
