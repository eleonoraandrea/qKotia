#!/usr/bin/env python3
# Copyright (c) 2017-2022 The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test a pre-segwit node upgrading to segwit consensus"""

import os

from test_framework.blocktools import COINBASE_MATURITY
from test_framework.messages import (
    COutPoint,
    CTransaction,
    CTxIn,
    CTxOut,
)
from test_framework.script import (
    CScript,
    OP_TRUE,
)
from test_framework.script_util import script_to_p2wsh_script
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    softfork_active,
)
from test_framework.wallet import MiniWallet


class SegwitUpgradeTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.extra_args = [["-testactivationheight=segwit@30"]]

    def generate_block_with(self, tx):
        self.generateblock(self.nodes[0], output="raw(51)", transactions=[tx.serialize().hex()])

    def run_test(self):
        """A pre-segwit node with insufficiently validated blocks needs to redownload blocks"""

        self.log.info("Testing upgrade behaviour for pre-segwit node to segwit rules")
        node = self.nodes[0]
        wallet = MiniWallet(node)

        # Node hasn't been used or connected yet
        assert_equal(node.getblockcount(), 0)

        assert not softfork_active(node, "segwit")

        self.log.info("Before the activation anyone can take the coin of a witness output, block 17 does so")
        self.generate(wallet, COINBASE_MATURITY + 1)
        fund = wallet.create_self_transfer()["tx"]
        fund.vout[0].scriptPubKey = script_to_p2wsh_script(CScript([OP_TRUE]))
        fund.rehash()
        self.generate_block_with(fund)
        self.generate(node, 4)
        theft = CTransaction()
        theft.vin = [CTxIn(COutPoint(fund.sha256, 0))]
        theft.vout = [CTxOut(fund.vout[0].nValue, CScript([OP_TRUE]))]
        assert_equal(node.getblockcount(), 16)
        self.generate_block_with(theft)
        self.generate(node, 3)
        assert_equal(node.getblockcount(), 20)

        self.stop_node(0)
        # Restarting the node (with segwit activation height set to 15) should result in a shutdown
        # because the blockchain consists of 6 insufficiently validated blocks per segwit consensus rules.
        node.assert_start_raises_init_error(
            extra_args=["-testactivationheight=segwit@15"],
            expected_msg=": Witness data for blocks after height 15 requires "
            f"validation. Please restart with -reindex..{os.linesep}"
            "Please restart with -reindex or -reindex-chainstate to recover.",
        )

        # As directed, the user restarts the node with -reindex
        self.start_node(0, extra_args=["-reindex", "-testactivationheight=segwit@15"])

        # With the segwit consensus rules, the node is able to validate only up to block 16
        assert_equal(node.getblockcount(), 16)
        assert "invalid" in [tip["status"] for tip in node.getchaintips()]

        # The upgraded node should now have segwit activated
        assert softfork_active(node, "segwit")

        self.log.info("The upgraded node goes on, and its blocks commit to their witnesses")
        block = node.getblock(self.generate(node, 1)[0], 2)
        assert_equal(node.getblockcount(), 17)
        assert block["tx"][0]["vout"][1]["scriptPubKey"]["hex"].startswith("6a24aa21a9ed")


if __name__ == '__main__':
    SegwitUpgradeTest(__file__).main()
