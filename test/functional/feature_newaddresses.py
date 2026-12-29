#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""The staked blocks decide when SegWit, Taproot and P2MR addresses start.

Nodes without the rules for these addresses let anyone take the coins on them. So all of these rules start
together, and not before most of the stakers have them: at the end of a period, 108 of the last 144 blocks
(on the main network 750 of 1000) must have the mark of a version that knows the rules. Mined blocks do not
count. Then there is time to update: one more period (on the main network ten).

Addresses that start with Q do not wait. The rule that protects their coins is in force in every block."""

from decimal import Decimal

from test_framework.address import (
    address_to_scriptpubkey,
    base58_to_byte,
    program_to_witness,
)
from test_framework.blocktools import (
    create_block,
    create_coinbase,
)
from test_framework.messages import (
    COIN,
    COutPoint,
    CBlockHeader,
    CInv,
    CTransaction,
    CTxIn,
    CTxOut,
    MSG_BLOCK,
    MSG_WITNESS_FLAG,
    NODE_NETWORK,
    NODE_WITNESS,
    msg_getdata,
    tx_from_hex,
)
from test_framework.p2p import (
    P2PDataStore,
    P2PInterface,
    p2p_lock,
)
from test_framework.script import (
    CScript,
    OP_1,
    OP_2,
    OP_NOP4,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

PERIOD = 144
THRESHOLD = 108
# The height where it is decided, and the first block with the new rules
LOCKED_IN = 4 * PERIOD
START = 5 * PERIOD
MARK = 1 << 3
OLD_VERSION = 0x20000000
NEW_VERSION = OLD_VERSION | MARK
# The mark of a mined block. The other one does not count here.
MINED_VERSION = NEW_VERSION | 1 << 27
# What every other deployment of the test chain does
TESTDUMMY = 1 << 28

NOT_YET = f"SegWit, Taproot and qkotrt1z... addresses can not be used before most of the network protects the coins on them. At least {THRESHOLD} of the last {PERIOD} staked blocks have to come from nodes that do."
FROM_START = f"SegWit, Taproot and qkotrt1z... addresses can be used from block {START} on. Before it, anyone could take the coins."
ONE_OF_THEM = ["segwit", "taproot"]
Q_ADDRESS_BYTE = 58
# Nobody has keys for these, and without the rules nobody needs them
KEY_HASH = bytes(19) + b"\x01"
ROOT = bytes(31) + b"\x01"


def is_q_address(address):
    return base58_to_byte(address)[1] == Q_ADDRESS_BYTE


class NewAddressesTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 4
        # As on the main network
        self.rules = ["-vbparams=newaddresses:0:9223372036854775807"]
        self.extra_args = [
            self.rules,
            self.rules + [f"-blockversion={OLD_VERSION}"],
            self.rules + [f"-blockversion={MINED_VERSION}"],
            self.rules,
        ]
        self.wallet_names = [False]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def setup_network(self):
        self.setup_nodes()
        # The last node comes late
        self.connect_nodes(1, 0)
        self.connect_nodes(2, 0)

    def make(self, blocks, node=0):
        """Blocks of a new version (node 0) or an old one (1), or mined ones (2)"""
        return self.generate(self.nodes[node], blocks, sync_fun=lambda: self.sync_all(self.nodes[:3]))

    def restart(self, n=0, extra_args=None):
        """Every block is at least a second younger than the one before, so this chain soon is minutes ahead of the
        real time, and a node does not start if it is more than ten. It needs the time of the others from the beginning."""
        extra_args = self.nodes[n].extra_args if extra_args is None else extra_args
        clock = [f"-mocktime={self._clock()}"] if self._clock_offset else []
        self.restart_node(n, extra_args=extra_args + clock)

    def deployments(self):
        return self.node.getdeploymentinfo()["deployments"]

    def check_state(self, status, count=None, height=None):
        """The state for the next block"""
        deployments = self.deployments()
        info = deployments["newaddresses"]
        assert_equal((info["type"], info["active"], info["bip9"]["status_next"], info.get("height")), ("bip9", status == "active", status, height))
        if count is not None:
            assert_equal((info["bip9"]["statistics"]["count"], info["bip9"]["signalling"].count("#"), len(info["bip9"]["signalling"])), (count, count, PERIOD))
        expected = {"type": "newaddresses", "active": status == "active"}
        if height is not None:
            expected["height"] = height
        for name in ONE_OF_THEM:
            assert_equal(deployments[name], expected)
        assert_equal(deployments["pq"], {"type": "buried", "active": True, "height": 0})
        assert_equal(self.version(), OLD_VERSION | TESTDUMMY * self.testdummy() | MARK * (status in ["started", "locked_in"]))

    def testdummy(self):
        return self.deployments()["testdummy"]["bip9"]["status_next"] in ["started", "locked_in"]

    def version(self):
        return self.node.getblocktemplate({"rules": ["segwit"]})["version"]

    def check_closed(self, reason):
        """The wallet neither gives such an address out nor pays to one"""
        for address_type in self.address_types:
            assert_raises_rpc_error(-8, reason, self.node.getnewaddress, "", address_type)
        assert_raises_rpc_error(-8, reason, self.node.getnewpqaddress, "", "q-segwit")
        for address in self.foreign:
            assert_equal(self.node.validateaddress(address)["isvalid"], True)
            assert_raises_rpc_error(-6, reason, self.node.sendtoaddress, address, 1)
        for address in (self.node.getnewaddress(), self.node.getnewaddress("", "q-legacy"), self.node.getnewpqaddress()):
            assert_equal(self.node.getaddressinfo(address)["ismine"], True)

    def spend_q_coin(self):
        """The change of a coin on a Q address goes to a Q address, before the start and after it"""
        coin = [coin for coin in self.node.listunspent() if coin["address"] in self.q_addresses][0]
        txid = self.node.send(outputs={self.foreign_k: 1}, inputs=[{"txid": coin["txid"], "vout": coin["vout"]}], add_inputs=False)["txid"]
        self.make(1)
        assert_equal(self.node.gettransaction(txid)["confirmations"], 1)
        outputs = [txout["scriptPubKey"]["address"] for txout in self.node.gettransaction(txid=txid, verbose=True)["decoded"]["vout"]]
        change, = [address for address in outputs if address != self.foreign_k]
        assert is_q_address(change)
        assert_equal(self.node.getaddressinfo(change)["ismine"], True)
        # Wallets with 12 words have Q addresses for change. In other wallets it goes back to where it came from.
        assert_equal(change != coin["address"], self.words)

    def change_of(self, coin, **options):
        """The address that gets the change if this coin pays for something"""
        raw = self.node.createrawtransaction([{"txid": coin["txid"], "vout": coin["vout"]}], {self.foreign_k: 1})
        funded = self.node.fundrawtransaction(raw, {"add_inputs": False, **options})
        return self.node.decoderawtransaction(funded["hex"])["vout"][funded["changepos"]]["scriptPubKey"]["address"]

    def run_test(self):
        self.node = self.nodes[0]
        self.words = self.options.descriptors
        self.node.createwallet(wallet_name=self.default_wallet_name, descriptors=self.words, mnemonic=self.words, load_on_startup=True)
        self.address_types = ["q-segwit", "bech32", "p2sh-segwit"] + ["bech32m"] * self.words

        self.log.info("Addresses that start with Q can be used at once")
        self.generatetoaddress(self.node, 20, self.node.getnewaddress(), sync_fun=self.no_op)
        self.make(10)
        self.q_addresses = [self.node.getnewpqaddress() for _ in range(3)]
        for address in self.q_addresses:
            self.node.sendtoaddress(address, 10)
        self.make(1)
        self.foreign = [program_to_witness(0, KEY_HASH), program_to_witness(1, ROOT), program_to_witness(2, ROOT)]
        self.foreign_k = self.nodes[1].get_deterministic_priv_key().address

        self.log.info("The first period: nobody asks yet")
        self.check_state("defined")
        self.check_closed(NOT_YET)
        self.fund_thefts()
        self.make(PERIOD - 2 - self.node.getblockcount())
        self.check_state("defined")
        self.make(1)
        self.check_state("started")
        self.check_closed(f"{NOT_YET} Now it is 0.")

        self.log.info("Mined blocks do not count")
        self.make(PERIOD, node=2)
        self.check_state("started", 0)
        assert_equal(self.node.getblockheader(self.node.getbestblockhash())["version"], MINED_VERSION)

        self.log.info(f"{THRESHOLD - 1} of the last {PERIOD} others are not enough")
        self.make(PERIOD - THRESHOLD + 1, node=1)
        self.check_state("started", 0)
        # It says how many there are, after every block and also after a restart
        self.make(10)
        self.check_state("started", 10)
        self.check_closed(f"{NOT_YET} Now it is 10.")
        self.restart()
        self.check_closed(f"{NOT_YET} Now it is 10.")
        self.connect_nodes(1, 0)
        self.connect_nodes(2, 0)
        self.make(THRESHOLD - 1 - 10)
        assert_equal(self.node.getblockcount(), 3 * PERIOD - 1)
        self.check_state("started", THRESHOLD - 1)

        self.log.info("One more is, but only at the end of a period")
        self.make(1)
        self.check_state("started", THRESHOLD)
        self.test_old_peers(welcome=True)
        self.make(PERIOD - 2, node=2)
        self.check_state("started", THRESHOLD)
        self.check_closed(f"{NOT_YET} Now it is {THRESHOLD}.")
        self.make(1, node=2)
        assert_equal(self.node.getblockcount(), LOCKED_IN - 1)
        self.check_state("locked_in", THRESHOLD, height=START)
        self.check_closed(FROM_START)
        self.test_reorg()
        self.test_old_peers(welcome=False)

        self.log.info("Now it is decided, whatever the next blocks say")
        self.test_change_before_start()
        self.make(START - 2 - self.node.getblockcount(), node=1)
        self.check_state("locked_in", height=START)
        self.test_restart()

        self.log.info("The last block before the start: nobody checks the coins on SegWit addresses yet")
        self.check_closed(FROM_START)
        self.test_theft_in_mempool()
        self.test_thefts(start=False)
        assert_equal(self.node.getblockcount(), START - 1)

        self.log.info("The first block with the new rules")
        self.check_state("active", height=START)
        assert_equal([rule for rule in ["pq", "!segwit", "newaddresses"] if rule in self.node.getblocktemplate({"rules": ["segwit"]})["rules"]], ["pq", "!segwit", "newaddresses"])
        self.test_theft_in_mempool()
        self.test_thefts(start=True)
        self.test_wallet_after_start()
        self.test_blocks_for_old_peers()

        self.log.info("Who comes later finds out the same")
        self.connect_nodes(3, 0)
        self.sync_blocks()
        assert_equal(self.nodes[3].getdeploymentinfo(), self.node.getdeploymentinfo())
        assert "WITNESS" in self.nodes[3].getnetworkinfo()["localservicesnames"]
        for option in [[], ["-reindex"]]:
            self.restart(3, extra_args=self.rules + option)
            self.wait_until(lambda: self.nodes[3].getblockcount() == self.node.getblockcount())
            assert_equal(self.nodes[3].getdeploymentinfo(), self.node.getdeploymentinfo())

    def test_change_before_start(self):
        self.log.info("The change of coins on Q addresses goes to Q addresses, that of others only if somebody wants it")
        q_coin = next(coin for coin in self.node.listunspent() if is_q_address(coin["address"]))
        other_coin = next(coin for coin in self.node.listunspent() if not is_q_address(coin["address"]))
        assert is_q_address(self.change_of(q_coin))
        assert not is_q_address(self.change_of(other_coin))
        q_address = self.q_addresses[0]
        assert_equal(self.change_of(q_coin, changeAddress=q_address), q_address)
        assert_equal(self.change_of(other_coin, changeAddress=q_address), q_address)
        for coin in (q_coin, other_coin):
            assert_raises_rpc_error(-4, FROM_START, self.change_of, coin, changeAddress=self.foreign[0])
        self.restart(extra_args=self.rules + ["-changetype=q-legacy"])
        assert is_q_address(self.change_of(q_coin))
        if self.words:
            assert is_q_address(self.change_of(other_coin))
        else:
            assert_raises_rpc_error(-4, "No q-legacy addresses available", self.change_of, other_coin)
        self.restart()
        self.connect_nodes(1, 0)
        self.connect_nodes(2, 0)
        self.spend_q_coin()

    def test_restart(self):
        self.log.info("A restart does not change that")
        self.restart()
        self.check_state("locked_in", height=START)
        self.check_closed(FROM_START)
        self.connect_nodes(1, 0)
        self.connect_nodes(2, 0)

    def test_reorg(self):
        self.log.info("If the block that decided is replaced, it is open again")
        last = self.node.getbestblockhash()
        self.node.invalidateblock(last)
        self.node.syncwithvalidationinterfacequeue()
        self.check_state("started", THRESHOLD)
        self.check_closed(f"{NOT_YET} Now it is {THRESHOLD}.")
        self.node.reconsiderblock(last)
        self.node.syncwithvalidationinterfacequeue()
        self.check_state("locked_in", THRESHOLD, height=START)
        self.check_closed(FROM_START)

    def fund_thefts(self):
        """Coins that belong to nobody: on SegWit addresses, the first half for before the start, and one on a Q address"""
        scripts = [CScript([0, KEY_HASH]), CScript([OP_1, ROOT]), CScript([OP_2, ROOT])] * 2 + [CScript([KEY_HASH, OP_NOP4])]
        coin = max(self.node.listunspent(), key=lambda coin: coin["amount"])
        tx = tx_from_hex(self.node.createrawtransaction([{"txid": coin["txid"], "vout": coin["vout"]}], {self.node.getnewaddress(): coin["amount"] - 8}))
        tx.vout += [CTxOut(COIN, script) for script in scripts]
        tx = tx_from_hex(self.node.signrawtransactionwithwallet(tx.serialize().hex())["hex"])
        tx.rehash()
        self.generateblock(self.node, output="raw(51)", transactions=[tx.serialize().hex()], sync_fun=lambda: self.sync_all(self.nodes[:3]))
        self.thefts = []
        for n in range(1, 1 + len(scripts)):
            theft = CTransaction()
            theft.nTime = tx.nTime
            theft.vin = [CTxIn(COutPoint(tx.sha256, n))]
            theft.vout = [CTxOut(COIN // 2, CScript([OP_1]))]
            theft.rehash()
            self.thefts.append(theft)
        self.q_theft = self.thefts.pop()
        # The second half at once, but this time the output is one that the nodes relay
        self.no_witness = CTransaction()
        self.no_witness.nTime = tx.nTime
        self.no_witness.vin = [theft.vin[0] for theft in self.thefts[len(self.thefts) // 2:]]
        self.no_witness.vout = [CTxOut(2 * COIN, address_to_scriptpubkey(self.foreign_k))]
        self.no_witness.rehash()
        # A coin of the wallet, but the signature is wrong
        coin = [coin for coin in self.node.listunspent() if coin["address"] in self.q_addresses][-1]
        self.stolen = {"txid": coin["txid"], "vout": coin["vout"]}
        tx = tx_from_hex(self.node.signrawtransactionwithwallet(self.node.createrawtransaction([self.stolen], {self.foreign_k: coin["amount"] - 1}))["hex"])
        # First there is the public key, 1312 bytes in three parts. The signature begins after 1324 bytes.
        script_sig = tx.vin[0].scriptSig
        tx.vin[0].scriptSig = script_sig[:1400] + bytes([script_sig[1400] ^ 1]) + script_sig[1401:]
        tx.rehash()
        self.wrong_signature = tx
        assert_equal(self.node.lockunspent(False, [self.stolen], True), True)

    def generate_with(self, tx):
        return self.generateblock(self.node, output="raw(51)", transactions=[tx.serialize().hex()], sync_fun=lambda: self.sync_all(self.nodes[:3]))

    def test_theft_in_mempool(self):
        self.log.info("A node that passes on a wrong signature of a Q address is cut off")
        # A witness can get lost on the way to us, so a missing one alone is never a reason
        for tx, cut_off in [(self.wrong_signature, True), (self.no_witness, False)]:
            result, = self.node.testmempoolaccept([tx.serialize().hex()])
            assert_equal((result["allowed"], result["reject-reason"].split(" (")[0]), (False, "mandatory-script-verify-flag-failed"))
            peer = self.node.add_p2p_connection(P2PDataStore())
            peer.send_txs_and_test([tx], self.node, success=False, expect_disconnect=cut_off)
            self.node.disconnect_p2ps()

    def test_thefts(self, start):
        half = len(self.thefts) // 2
        for tx in [self.q_theft, self.wrong_signature] + self.thefts[half:] * start:
            assert_raises_rpc_error(-25, "testBlockValidity failed", self.generate_with, tx)
        if start:
            return
        # One block for all of them, for there is only one left
        self.generateblock(self.node, output="raw(51)", transactions=[tx.serialize().hex() for tx in self.thefts[:half]], sync_fun=lambda: self.sync_all(self.nodes[:3]))
        for tx in self.thefts[:half]:
            assert_equal(self.node.gettxout(tx.hash, 0)["value"], Decimal("0.5"))

    def test_wallet_after_start(self):
        self.log.info("The wallet uses all kinds of addresses now")
        self.spend_q_coin()
        addresses = {self.node.getnewaddress("", address_type): 2 for address_type in ["q-legacy"] + self.address_types}
        self.node.sendmany("", addresses)
        for foreign in self.foreign:
            self.node.sendtoaddress(foreign, 1)
        self.make(1)
        coins = [coin for coin in self.node.listunspent() if coin["address"] in addresses]
        assert_equal(len(coins), len(addresses))
        self.payment = self.node.sendall([self.foreign_k], inputs=[{"txid": coin["txid"], "vout": coin["vout"]} for coin in coins])["txid"]
        self.block_with_witnesses, = self.make(1)
        assert_equal(self.node.gettransaction(self.payment)["confirmations"], 1)
        assert_equal(self.node.lockunspent(True, [self.stolen]), True)

    def test_old_peers(self, welcome):
        """Older versions do not have NODE_WITNESS"""
        self.log.info("As long as nothing is decided, older nodes are as good as others" if welcome else "Now connections to newer ones are better")
        peer = self.node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=0, services=NODE_NETWORK, wait_for_disconnect=not welcome)
        if welcome:
            peer.sync_with_ping()
            peer.peer_disconnect()
            peer.wait_for_disconnect()
        peer = self.node.add_outbound_p2p_connection(P2PInterface(), p2p_idx=1, services=NODE_NETWORK | NODE_WITNESS)
        peer.sync_with_ping()
        peer.peer_disconnect()
        peer.wait_for_disconnect()

    def test_blocks_for_old_peers(self):
        self.log.info("Older nodes get blocks that they understand")
        peer = self.node.add_p2p_connection(P2PInterface(), services=NODE_NETWORK)

        def get_block(block_hash, inv_type):
            with p2p_lock:
                peer.last_message.pop("block", None)
            peer.send_message(msg_getdata([CInv(inv_type, int(block_hash, 16))]))
            peer.wait_for_block(int(block_hash, 16))
            return peer.last_message["block"].block

        height = self.node.getblockheader(self.block_with_witnesses)["height"]
        assert height > START
        for block_hash, has_witnesses in [(self.node.getblockhash(LOCKED_IN), False), (self.node.getblockhash(START - 1), False), (self.block_with_witnesses, True)]:
            raw = self.node.getblock(block_hash, 0)
            new = get_block(block_hash, MSG_BLOCK | MSG_WITNESS_FLAG)
            old = get_block(block_hash, MSG_BLOCK)
            assert_equal(new.serialize().hex(), raw)
            assert_equal(old.serialize(with_witness=False).hex(), old.serialize().hex())
            assert_equal(len(old.serialize()) < len(new.serialize()), has_witnesses)
            assert_equal([tx.rehash() for tx in old.vtx], [tx.rehash() for tx in new.vtx])

        self.log.info("Their own blocks are complete only from the time before the start")
        peer_id = self.node.getpeerinfo()[-1]["id"]
        for previous, complete in [(START - 2, True), (START - 1, False)]:
            previous_hash = self.node.getblockhash(previous)
            block = create_block(int(previous_hash, 16), create_coinbase(previous + 1), self.node.getblockheader(previous_hash)["time"] + 1, version=OLD_VERSION)
            block.solve()
            self.node.submitheader(CBlockHeader(block).serialize().hex())
            if complete:
                assert_equal(self.node.getblockfrompeer(block.hash, peer_id), {})
            else:
                assert_raises_rpc_error(-1, "Pre-SegWit peer", self.node.getblockfrompeer, block.hash, peer_id)
        self.node.disconnect_p2ps()


if __name__ == '__main__':
    NewAddressesTest(__file__).main()
