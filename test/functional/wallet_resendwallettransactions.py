#!/usr/bin/env python3
# Copyright (c) 2017-2022 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test that the wallet resends transactions periodically."""
import time

from test_framework.blocktools import (
    create_block,
    create_coinbase,
)
from test_framework.messages import DEFAULT_MEMPOOL_EXPIRY_HOURS
from test_framework.p2p import P2PTxInvStore
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

# Payments that wait are sent again at a random time within this interval
RESEND_INTERVAL = 30 * 60

class ResendWalletTransactionsTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.num_nodes = 1

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        node = self.nodes[0]  # alias

        peer_first = node.add_p2p_connection(P2PTxInvStore())

        self.log.info("Create a new transaction and wait until it's broadcast")
        parent_utxo, indep_utxo = node.listunspent()[:2]
        addr = node.getnewaddress()
        txid = node.send(outputs=[{addr: 1}] + [{node.getnewaddress(): 1} for _ in range(9)], inputs=[parent_utxo])["txid"]

        # Can take a few seconds due to transaction trickling
        peer_first.wait_for_broadcast([txid])

        # Add a second peer since txs aren't rebroadcast to the same peer (see m_tx_inventory_known_filter)
        peer_second = node.add_p2p_connection(P2PTxInvStore())

        self.log.info("Without a new block there is no reason to send it again")
        now = int(time.time()) + RESEND_INTERVAL
        with node.assert_debug_log([], unexpected_msgs=["unconfirmed transactions"]):
            node.setmocktime(now)
            node.mockscheduler(60)  # Tell scheduler to call MaybeResendWalletTxs now
            node.syncwithvalidationinterfacequeue()
        assert_equal(int(txid, 16) in peer_second.get_invs(), False)

        self.log.info("Create a block")
        # Create and submit a block without the transaction.
        # Transactions are only rebroadcast if there has been a block at least five minutes
        # after they were received.
        block = create_block(int(node.getbestblockhash(), 16), create_coinbase(node.getblockcount() + 1), now)
        block.solve()
        node.submitblock(block.serialize().hex())

        # Set correct m_best_block_time, which is used in ResubmitWalletTransactions
        node.syncwithvalidationinterfacequeue()

        self.log.info("Bump time & check that transaction is rebroadcast")
        with node.assert_debug_log(['resubmit 1 unconfirmed transactions']):
            node.setmocktime(now + RESEND_INTERVAL)
            # Tell scheduler to call MaybeResendWalletTxs now.
            node.mockscheduler(60)
        # Give some time for trickle to occur
        node.setmocktime(now + RESEND_INTERVAL + 600)
        peer_second.wait_for_broadcast([txid])

        self.log.info("Chain of unconfirmed not-in-mempool txs are rebroadcast")
        # This tests that the node broadcasts the parent transaction before the child transaction.
        # To test that scenario, we need a method to reliably get a child transaction placed
        # in mapWallet positioned before the parent. We cannot predict the position in mapWallet,
        # but we can observe it using listreceivedbyaddress and other related RPCs.
        #
        # So we will create the child transaction, use listreceivedbyaddress to see what the
        # ordering of mapWallet is, if the child is not before the parent, we will create another
        # child, until we get the ordering of child before parent.
        children = []
        for output in node.gettransaction(txid=txid, verbose=True)["decoded"]["vout"]:
            if output["value"] != 1:  # the change
                continue
            children.append(node.sendall(recipients=[addr], inputs=[{"txid": txid, "vout": output["n"]}])["txid"])
            txids = node.listreceivedbyaddress(minconf=0, address_filter=addr)[0]["txids"]
            if txids.index(children[-1]) < txids.index(txid):
                break
        else:
            raise AssertionError("No child is before its parent")
        child_txid = children[-1]
        entry_time = node.getmempoolentry(child_txid)["time"]

        block_time = entry_time + 6 * 60
        node.setmocktime(block_time)
        block = create_block(int(node.getbestblockhash(), 16), create_coinbase(node.getblockcount() + 1), block_time)
        block.solve()
        node.submitblock(block.serialize().hex())
        # Set correct m_best_block_time, which is used in ResubmitWalletTransactions
        node.syncwithvalidationinterfacequeue()

        evict_time = block_time + 60 * 60 * DEFAULT_MEMPOOL_EXPIRY_HOURS + 5
        # Flush out currently scheduled resubmit attempt now so that there can't be one right between eviction and check.
        with node.assert_debug_log([f'resubmit {1 + len(children)} unconfirmed transactions']):
            node.setmocktime(evict_time)
            node.mockscheduler(60)

        # Evict these txs from the mempool
        indep_send = node.send(outputs=[{node.getnewaddress(): 1}], inputs=[indep_utxo])
        node.getmempoolentry(indep_send["txid"])
        assert_raises_rpc_error(-5, "Transaction not in mempool", node.getmempoolentry, txid)
        assert_raises_rpc_error(-5, "Transaction not in mempool", node.getmempoolentry, child_txid)

        # Rebroadcast and check that parent and child are both in the mempool
        with node.assert_debug_log([f'resubmit {1 + len(children)} unconfirmed transactions']):
            node.setmocktime(evict_time + RESEND_INTERVAL)
            node.mockscheduler(60)
        node.getmempoolentry(txid)
        node.getmempoolentry(child_txid)

        self.log.info("A payment is rebroadcast that left the mempool because the chain became shorter")
        # The wallet locks a payment to the height of the chain. Other blocks with more work can replace the last ones,
        # then the payment has to wait until the new chain has this height as well.
        self.generate(node, 3)
        assert_equal(node.getrawmempool(), [])
        height = node.getblockcount()
        coin = max(node.listunspent(), key=lambda utxo: utxo["confirmations"])
        txid = node.send(outputs=[{addr: 1}], inputs=[coin], locktime=height)["txid"]
        assert_equal(node.getrawmempool(), [txid])
        node.invalidateblock(node.getblockhash(height - 1))
        assert_equal(node.getblockcount(), height - 2)
        assert_equal(node.getrawmempool(), [])
        node.bumpmocktime(6 * 60)
        self.generate(node, 3)
        assert_equal(node.getblockcount(), height + 1)
        assert_equal(node.getrawmempool(), [])
        with node.assert_debug_log(['resubmit 1 unconfirmed transactions']):
            node.bumpmocktime(RESEND_INTERVAL)
            node.mockscheduler(60)
        assert_equal(node.getrawmempool(), [txid])
        self.generate(node, 1)
        assert_equal(node.gettransaction(txid)["confirmations"], 1)


if __name__ == '__main__':
    ResendWalletTransactionsTest(__file__).main()
