#!/usr/bin/env python3
# Copyright (c) 2014-2022 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test spending coinbase transactions.

The rules of Kotia do not ask for a number of confirmations:
the coinbase of the last block can be spent in the next one.
Only the wallet waits until a reward is mature.
This test makes sure such a spend is accepted, and that it
leaves the memory pool if the block of the reward is taken back.
"""

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error
from test_framework.wallet import MiniWallet


class MempoolSpendCoinbaseTest(BitcoinTestFramework):
    def set_test_params(self):
        self.num_nodes = 1

    def run_test(self):
        node = self.nodes[0]
        wallet = MiniWallet(node)

        self.log.info("The youngest reward can be spent, neither the mempool nor a block asks for its maturity")
        # The last blocks before this height paid to the miniwallet
        chain_height = 198
        node.invalidateblock(node.getblockhash(chain_height + 1))
        assert_equal(chain_height, node.getblockcount())
        coinbase_txid = node.getblock(node.getblockhash(chain_height))['tx'][0]
        spend = wallet.send_self_transfer(from_node=node, utxo_to_spend=wallet.get_utxo(txid=coinbase_txid))
        assert_equal(node.getrawmempool(), [spend["txid"]])
        self.generate(node, 1)
        assert_equal(node.getrawmempool(), [])

        self.log.info("Taking back the block with the payment drops it, but it can be sent again")
        node.invalidateblock(node.getbestblockhash())
        assert_equal(node.getrawmempool(), [])
        assert_equal(node.sendrawtransaction(spend["hex"]), spend["txid"])
        assert_equal(node.getrawmempool(), [spend["txid"]])

        self.log.info("Without the block of the reward there is nothing left to spend")
        node.invalidateblock(node.getbestblockhash())
        assert_equal(chain_height - 1, node.getblockcount())
        assert_equal(node.getrawmempool(), [])
        assert_raises_rpc_error(-25, "bad-txns-inputs-missingorspent", node.sendrawtransaction, spend["hex"])


if __name__ == '__main__':
    MempoolSpendCoinbaseTest(__file__).main()
