#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""SegWit starts at a known block. Before it, nobody may use the addresses that need it.

Anyone could take the coins of such an address as long as no block has to follow the rules of
SegWit. So the wallet does not give one out and does not pay to one, and the node does not relay
a payment to one. All types start together."""

from test_framework.address import program_to_witness
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

START = 120
NOT_YET = f" addresses can be used from block {START} on"
PUBKEY = "0279be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798"


class WalletSegwitStartTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1
        self.extra_args = [[f"-testactivationheight=segwit@{START}"]]
        # The wallet is made below
        self.wallet_names = [False]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        self.node = self.nodes[0]
        self.words = self.options.descriptors
        self.node.createwallet(wallet_name=self.default_wallet_name, descriptors=self.words, mnemonic=self.words, load_on_startup=True)
        self.address_types = ["p2sh-segwit", "bech32"] + ["bech32m"] * self.words + ["q-segwit"]
        # Addresses of somebody else. The last one is SegWit as well, but nobody can see that.
        self.foreign = [program_to_witness(0, bytes(20)), program_to_witness(0, bytes(32)), program_to_witness(1, bytes.fromhex(PUBKEY[2:])), program_to_witness(2, bytes(32))]
        self.hidden = self.node.deriveaddresses(self.node.getdescriptorinfo(f"sh(wpkh({PUBKEY}))")["descriptor"])[0]
        self.generatetoaddress(self.node, 30, self.node.getnewaddress())

        self.log.info("Long before the start")
        self.check_not_yet()
        self.test_options()
        self.log.info("The last block before it")
        self.generate(self.node, START - 2 - self.node.getblockcount())
        self.check_not_yet()
        self.log.info("From now on, the next block has the rules")
        self.generate(self.node, 1)
        assert_equal(self.node.getdeploymentinfo()["deployments"]["segwit"], {"type": "buried", "active": True, "height": START})
        self.test_started()
        self.test_reorg()

    def check_not_yet(self):
        node = self.node
        assert_equal(node.getdeploymentinfo()["deployments"]["segwit"], {"type": "buried", "active": False, "height": START})
        coins = node.listunspent()
        coin = {"txid": coins[0]["txid"], "vout": coins[0]["vout"]}

        self.log.debug("The wallet gives no address out")
        for address_type in self.address_types:
            assert_raises_rpc_error(-8, NOT_YET, node.getnewaddress, "", address_type)
            assert_raises_rpc_error(-8, NOT_YET, node.getrawchangeaddress, address_type)
        assert_raises_rpc_error(-8, NOT_YET, node.getnewpqaddress, "", "q-segwit")
        for address_type in ["p2sh-segwit", "bech32"]:
            assert_raises_rpc_error(-8, NOT_YET, node.createmultisig, 1, [PUBKEY], address_type)
            if not self.words:
                assert_raises_rpc_error(-8, NOT_YET, node.addmultisigaddress, 1, [PUBKEY], "", address_type)
        # The others are as good as ever
        for address_type in ["legacy", "q-legacy"]:
            assert_equal(node.getaddressinfo(node.getnewaddress("", address_type))["ismine"], True)
        assert_equal(node.createmultisig(1, [PUBKEY])["address"], node.createmultisig(1, [PUBKEY], "legacy")["address"])

        self.log.debug("It pays to none")
        for address in self.foreign:
            assert_equal(node.validateaddress(address)["isvalid"], True)
            assert_raises_rpc_error(-6, NOT_YET, node.sendtoaddress, address, 1)
            assert_raises_rpc_error(-6, NOT_YET, node.sendmany, "", {self.hidden: 1, address: 1})
            assert_raises_rpc_error(-4, NOT_YET, node.send, {address: 1})
            assert_raises_rpc_error(-4, NOT_YET, node.walletcreatefundedpsbt, [], {address: 1})
            assert_raises_rpc_error(-4, NOT_YET, node.fundrawtransaction, node.createrawtransaction([], {address: 1}))
            assert_raises_rpc_error(-8, NOT_YET, node.sendall, [address])
            assert_raises_rpc_error(-4, NOT_YET, node.fundrawtransaction, node.createrawtransaction([], {self.hidden: 1}), {"changeAddress": address})
        assert_raises_rpc_error(-8, NOT_YET, node.fundrawtransaction, node.createrawtransaction([], {self.hidden: 1}), {"change_type": "bech32"})

        self.log.debug("The node does not relay what another program made")
        for address in self.foreign:
            tx = node.signrawtransactionwithwallet(node.createrawtransaction([coin], {address: coins[0]["amount"] - 1}))
            assert_equal(tx["complete"], True)
            result, = node.testmempoolaccept([tx["hex"]], maxfeerate=0)
            assert_equal((result["allowed"], result["reject-reason"]), (False, "scriptpubkey"))
        assert_equal(node.getrawmempool(), [])
        assert_equal(node.listunspent(), coins)

    def change_of(self, txid):
        """The type of the address that got the change of a payment to a script address"""
        outputs = [txout["scriptPubKey"]["address"] for txout in self.node.gettransaction(txid=txid, verbose=True)["decoded"]["vout"]]
        change, = [address for address in outputs if address != self.hidden]
        return self.node.getaddressinfo(change)["desc"].split("(")[0]

    def test_options(self):
        self.log.info("With other default types the wallet is still of use")
        node = self.node
        # A script address is a likely sign for SegWit, then the change would like to have the same type
        for address_type, change in [("p2sh-segwit", "pkh"), ("bech32", "pkh"), ("q-segwit", "pqkh" if self.words else "pkh")] + [("bech32m", "pkh")] * self.words:
            self.restart_node(0, extra_args=self.extra_args[0] + [f"-addresstype={address_type}"])
            assert_raises_rpc_error(-8, NOT_YET, node.getnewaddress)
            assert_equal(node.getaddressinfo(node.getnewaddress("", "legacy"))["ismine"], True)
            assert_equal(self.change_of(node.sendtoaddress(self.hidden, 1)), change)
        # This is an order that does not allow anything else
        self.restart_node(0, extra_args=self.extra_args[0] + ["-changetype=bech32"])
        assert_raises_rpc_error(-6, NOT_YET, node.sendtoaddress, self.hidden, 1)
        self.restart_node(0)
        self.generate(node, 1)
        assert_equal(node.getrawmempool(), [])

    def test_started(self):
        node = self.node
        addresses = {address_type: node.getnewaddress("", address_type) for address_type in self.address_types}
        for address_type in ["p2sh-segwit", "bech32"]:
            assert_equal(node.validateaddress(node.createmultisig(1, [PUBKEY], address_type)["address"])["isvalid"], True)
        for address in self.foreign:
            node.sendtoaddress(address, 1)
        txid = node.sendmany("", {address: 10 for address in addresses.values()})
        block = node.getblock(self.generate(node, 1)[0])
        assert_equal((block["height"], txid in block["tx"]), (START, True))
        coins = [coin for coin in node.listunspent() if coin["address"] in addresses.values()]
        assert_equal((len(coins), {coin["amount"] for coin in coins}), (len(addresses), {10}))
        self.payment = node.sendall([node.getnewaddress()], inputs=[{"txid": coin["txid"], "vout": coin["vout"]} for coin in coins])["txid"]
        self.generate(node, 1)
        assert_equal(node.gettransaction(self.payment)["confirmations"], 1)

    def test_reorg(self):
        self.log.info("If the last block before the start is replaced, the addresses have to wait again")
        node = self.node
        fork = node.getblockhash(START - 1)
        node.invalidateblock(fork)
        assert_equal(node.getblockcount(), START - 2)
        node.syncwithvalidationinterfacequeue()
        assert_raises_rpc_error(-8, NOT_YET, node.getnewaddress, "", "bech32")
        node.reconsiderblock(fork)
        assert_equal(node.getblockcount(), START + 1)
        node.syncwithvalidationinterfacequeue()
        assert_equal(node.getaddressinfo(node.getnewaddress("", "bech32"))["ismine"], True)
        assert_equal(node.gettransaction(self.payment)["confirmations"], 1)


if __name__ == '__main__':
    WalletSegwitStartTest(__file__).main()
