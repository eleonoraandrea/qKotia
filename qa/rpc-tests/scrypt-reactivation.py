#!/usr/bin/env python3
# Distributed under the MIT software license, see the accompanying COPYING file.

"""Check the Scrypt/PoS transition with real blocks and a fresh syncing node."""

import json
import os
import subprocess
from decimal import Decimal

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
        values = {(utxo["txid"], utxo["vout"]): utxo["amount"] for utxo in miner.listunspent()}
        inputs = [{"txid": txid, "vout": index} for txid, index in values]
        assert inputs
        first_slot = (earliest + 15) & ~15
        for timestamp in range(first_slot, first_slot + 16 * 128, 16):
            set_node_times(self.nodes, timestamp)
            result = miner.checkkernel(inputs, True)
            if result["found"]:
                break
        else:
            raise AssertionError("No staking kernel found in 128 slots")

        assert_equal(result["kernel"]["time"], timestamp)
        assert_equal(result["blocktemplatefees"], 0)
        # The template header must use the same timestamp as the kernel.
        template = bytes.fromhex(result["blocktemplate"])
        assert_equal(int.from_bytes(template[68:72], "little"), timestamp)
        cli_result = json.loads(subprocess.check_output([
            os.path.join(self.options.srcdir, "kotia-cli"),
            "-conf=bitcoin.conf",
            "-datadir=" + os.path.join(self.options.tmpdir, "node0"),
            "checkkernel", json.dumps(inputs), "false",
        ]))
        assert_equal(cli_result["kernel"], result["kernel"])

        self.restart_miner(timestamp, staking=True)
        assert wait_until(lambda: self.nodes[0].getblockcount() == height, timeout=30)
        tip = self.nodes[0].getblock(self.nodes[0].getbestblockhash())
        assert_equal(tip["flags"], "proof-of-stake")
        assert_equal(tip["version"] & SCRYPT_VERSION_BIT, 0)
        stake = self.nodes[0].getrawtransaction(tip["tx"][1], 1)
        input_value = sum(values[(txin["txid"], txin["vout"])] for txin in stake["vin"])
        assert_equal(sum(output["value"] for output in stake["vout"]) - input_value, Decimal("20"))
        self.restart_miner(timestamp, staking=False)
        sync_blocks(self.nodes)
        assert_equal(self.nodes[0].getbestblockhash(), tip["hash"])
        assert_equal(self.nodes[1].getbestblockhash(), tip["hash"])
        spent = [{"txid": txin["txid"], "vout": txin["vout"]} for txin in stake["vin"]]
        set_node_times(self.nodes, timestamp + 16)
        assert_equal(self.nodes[0].checkkernel(spent)["found"], False)
        return tip

    def run_test(self):
        miner = self.nodes[0]
        set_node_times(self.nodes, ACTIVATION - 7200)
        assert_equal(miner.generate(1, 0), [])
        assert_equal(miner.getblockcount(), 0)
        assert_raises_message(JSONRPCException, "must be non-negative", miner.generate, -1)
        assert_raises_message(JSONRPCException, "must be non-negative", miner.generate, 1, -1)
        assert_equal(len(miner.generate(11, 12000000)), 11)
        set_node_times(self.nodes, ACTIVATION)
        assert_equal(len(miner.generate(5, 12000000)), 5)
        sync_blocks(self.nodes)
        assert_equal(miner.getblockcount(), LEGACY_LIMIT)
        first_coinbase = miner.getblock(miner.getblockhash(1))["tx"][0]
        assert_equal(miner.getrawtransaction(first_coinbase, 1)["vout"][0]["value"], Decimal("100000"))
        miner.reservebalance(True, miner.getbalance() - Decimal("0.50"))
        assert_equal(miner.getstakinginfo()["weight"], 0)
        miner.reservebalance(False)
        assert miner.getstakinginfo()["weight"] > 0

        # Five recent timestamps are already at/after the threshold; the median is still below it.
        info = miner.getmininginfo()
        assert_equal(info["scryptreactivationtime"], ACTIVATION)
        assert_equal(info["powallowed"], False)
        set_node_times(self.nodes, ACTIVATION + 120)
        for rpc in (miner.getblocktemplate, lambda: miner.generate(1)):
            assert_raises_message(JSONRPCException, "Proof of work is not active", rpc)

        hashrate_before_stake = miner.getnetworkhashps()
        assert hashrate_before_stake > 0
        assert_equal(info["networkhashps"], hashrate_before_stake)
        first_stake = self.stake_one(ACTIVATION + 16)
        miner = self.nodes[0]
        assert_equal(miner.getmininginfo()["scryptreactivated"], True)
        assert_equal(miner.getnetworkhashps(), 0)
        assert_equal(miner.getnetworkhashps(120, LEGACY_LIMIT), hashrate_before_stake)
        set_node_times(self.nodes, first_stake["time"] + 1)
        template = miner.getblocktemplate()
        assert_equal(template["height"], LEGACY_LIMIT + 2)
        assert_equal(template["version"] & SCRYPT_VERSION_BIT, SCRYPT_VERSION_BIT)
        assert_equal(template["vbrequired"], SCRYPT_VERSION_BIT)
        assert_equal(template["coinbasevalue"], 10000000000)

        pow_hash, = miner.generatetoaddress(1, miner.getnewaddress(), 2000000)
        block = miner.getblock(pow_hash)
        assert_equal(block["flags"], "proof-of-work")
        assert_equal(block["version"] & SCRYPT_VERSION_BIT, SCRYPT_VERSION_BIT)
        assert_equal(block["time"], first_stake["time"] + 1)
        assert_equal(miner.getnetworkhashps(), 0)
        sync_blocks(self.nodes)
        last_stake = self.stake_one(block["time"] + 1)
        set_node_times(self.nodes, last_stake["time"] + 1)
        second_pow_hash, = miner.generatetoaddress(1, miner.getnewaddress(), 2000000)
        second_pow = miner.getblock(second_pow_hash)
        hashrate = miner.getnetworkhashps()
        assert hashrate > 0
        assert_equal(hashrate, miner.getnetworkhashps(1))
        assert_equal(miner.getmininginfo()["networkhashps"], hashrate)
        assert_equal(miner.getnetworkhashps(120, last_stake["height"]), 0)
        sync_blocks(self.nodes)

        # A node starting with only genesis must learn the mixed proof types from headers.
        flags = self.flags + ["-mocktime={}".format(second_pow["time"])]
        fresh = start_node(2, self.options.tmpdir, flags, timewait=RPC_TIMEOUT)
        self.nodes.append(fresh)
        first_block = miner.getblock(miner.getblockhash(1), False)
        assert_equal(fresh.getblocktemplate({"mode": "proposal", "data": first_block}), None)
        assert_equal(fresh.submitblock(first_block), None)
        connect_nodes_bi(self.nodes, 0, 2)
        sync_blocks(self.nodes)
        assert_equal(fresh.getblock(pow_hash)["flags"], "proof-of-work")
        assert_equal(fresh.getblock(last_stake["hash"])["flags"], "proof-of-stake")
        assert_equal(fresh.verifychain(4, 0), True)

        # The decision follows the selected branch even if the current time is already past the fork.
        fresh.invalidateblock(first_stake["hash"])
        assert_equal(fresh.getmininginfo()["powallowed"], False)
        fresh.reconsiderblock(first_stake["hash"])
        assert_equal(fresh.getbestblockhash(), second_pow["hash"])
        assert_equal(fresh.getmininginfo()["scryptreactivated"], True)


if __name__ == "__main__":
    ScryptReactivationTest().main()
