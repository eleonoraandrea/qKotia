#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Stake with the coins of all types of addresses, in wallets with and without words."""

from decimal import Decimal
import shutil
import time

from test_framework.messages import (
    CBlock,
    from_hex,
    hash256,
    msg_block,
    ser_uint256,
)
from test_framework.p2p import P2PInterface
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)

PASSPHRASE = "a passphrase"
# The time of a staked block is a multiple of this
WINDOW = 16
# Coins need as many confirmations to stake
MATURITY = 10
REWARD = 20
# The deployments start with this block, then blocks have their marks: those for the new addresses and for the tests
PERIOD = 144
MARK = 1 << 3 | 1 << 28
# How the last 37 bytes of the coinbase scriptSig of a staked block start on a chain with SegWit
COMMITMENT = "24aa21a9ed"
# What an input has when it spends a coin of this type: length of the scriptSig, elements of the witness
INPUTS = {
    "p2sh-segwit": (23, 2),
    "bech32": (0, 2),
    "bech32m": (0, 1),
    "q-segwit": (0, 3),
}


class WalletStakingTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 2
        self.noban_tx_relay = True
        # All kinds of addresses can be used at once, and the blocks have the mark for their start all the same
        rules = ["-vbparams=newaddresses:0:9223372036854775807", "-testactivationheight=segwit@0", "-testactivationheight=pq@0"]
        self.extra_args = [["-staking=1"] + rules, rules]
        # The wallet that stakes is made below
        self.wallet_names = [False, self.default_wallet_name]

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def set_clocks(self, seconds=0):
        """Go to the next time behind the last block at which a block can be staked, but at least some seconds further"""
        tip = max(node.getblockheader(node.getbestblockhash())["time"] for node in self.nodes)
        self.now = ((max(tip, self.now) + seconds) // WINDOW + 1) * WINDOW
        for node in self.nodes:
            node.setmocktime(self.now)

    def mine(self, blocks, sync_fun=None):
        self.set_clocks(blocks + 2)
        hashes = self.generate(self.nodes[1], blocks, sync_fun=sync_fun)
        self.set_clocks()
        return hashes

    def try_to_stake(self, seconds):
        """Let the wallet look for a stake at the next possible time"""
        height = self.staker.getblockcount()
        self.set_clocks()
        assert_equal(self.staker.staking(True), {"staking": True})
        end = time.time() + seconds
        while self.staker.getblockcount() == height and time.time() < end:
            time.sleep(0.05)
        assert_equal(self.staker.staking(False), {"staking": False})
        return self.staker.getblockcount() - height

    def stake(self):
        """Let the wallet stake one block. Not every coin stakes at every time."""
        for _ in range(100):
            blocks = self.try_to_stake(2)
            if blocks:
                break
        # The clocks stand still, so there is not more than one
        assert_equal(blocks, 1)
        block = self.staker.getblock(self.staker.getbestblockhash(), 2)
        assert_equal(block["flags"], "proof-of-stake")
        assert_equal(block["time"], self.now)
        # A staked block shows that its node knows the rules of the new addresses, and it counts
        assert_equal(block["version"], 0x20000000 | (MARK if block["height"] >= PERIOD else 0))
        if block["height"] > PERIOD:
            info = self.staker.getdeploymentinfo()["deployments"]["newaddresses"]["bip9"]
            assert_equal((info["statistics"]["count"], info["signalling"][-1]), (block["height"] - PERIOD + 1, "#"))
            self.marked += 1
        return block

    def check_no_stake(self):
        for _ in range(5):
            assert_equal(self.try_to_stake(0.5), 0)

    def check_coinstake(self, block, fees=0):
        """All coins of a stake have the same address and stay there"""
        # The other node agrees
        self.sync_blocks()
        coinstake = block["tx"][1]
        coinbase = block["tx"][0]
        assert_equal([txout["value"] for txout in coinbase["vout"]], [0])
        coins = [self.staker.gettransaction(txid=txin["txid"], verbose=True)["decoded"]["vout"][txin["vout"]] for txin in coinstake["vin"]]
        scripts = {coin["scriptPubKey"]["hex"] for coin in coins}
        assert_equal(len(scripts), 1)
        script = scripts.pop()
        assert_equal(sum(txout["value"] for txout in coinstake["vout"]) - sum(coin["value"] for coin in coins), REWARD + fees)

        outputs = coinstake["vout"]
        assert_equal(outputs[0]["scriptPubKey"]["hex"], "")
        block_key = outputs[1]["scriptPubKey"]["hex"]
        kind = self.types.get(script, "legacy")
        # The commitment to the witnesses is at the end of the scriptSig, also in a block without any
        assert_equal(coinbase["vin"][0]["coinbase"][-74:-64], COMMITMENT)
        assert_equal(coinbase["vin"][0]["txinwitness"], ["00" * 32])
        if kind != "legacy" or self.words:
            # The key of the block signature: a compressed public key behind OP_RETURN, a new one for every block
            assert_equal(outputs[1]["value"], 0)
            assert_equal((block_key[:4], len(block_key)), ("6a21", 70))
            assert block_key not in self.block_keys
            self.block_keys.add(block_key)
            assert len(outputs) >= 3
            for txout in outputs[2:]:
                assert_equal(txout["scriptPubKey"]["hex"], script)
            inputs = {(len(txin["scriptSig"]["hex"]) // 2, len(txin.get("txinwitness", []))) for txin in coinstake["vin"]}
            if kind in INPUTS:
                assert_equal(inputs, {INPUTS[kind]})
            else:
                assert all((length > 3500) == (kind == "q-legacy") and elements == 0 for length, elements in inputs)
        else:
            # In wallets without words, a classic address gets its coins back with the public key in the output
            assert_equal((block_key[:2], block_key[-2:], len(block_key)), ("21", "ac", 70))
            assert outputs[1]["value"] > 0
            for txout in outputs[1:]:
                assert_equal(txout["scriptPubKey"]["hex"], block_key)
        return (kind, len(coins))

    def run_test(self):
        self.staker = self.nodes[0]
        self.other = self.nodes[1]
        self.now = int(time.time()) // WINDOW * WINDOW
        self.block_keys = set()
        self.marked = 0
        self.words = self.options.descriptors
        self.types = {}
        self.staker.createwallet(wallet_name=self.default_wallet_name, descriptors=self.words, mnemonic=self.words, load_on_startup=True)
        assert_equal(self.staker.staking(), {"staking": True})
        assert_equal(self.staker.staking(False), {"staking": False})
        assert_equal(self.other.staking(True), {"staking": False, "error": "Staking is disabled for this node"})

        self.test_addresses()
        self.test_segwit()
        self.test_other_types()
        self.test_reserve()
        self.test_encrypted_wallet()
        self.test_spend_stake()
        self.test_orphaned_stake()
        self.test_crash()
        # The checks behind the start of the marks were really made, in wallets with fewer types there are fewer of them
        assert self.marked >= 4

    def new_address(self, address_type):
        address = self.staker.getnewaddress("stake", address_type)
        self.types[self.staker.getaddressinfo(address)["scriptPubKey"]] = address_type
        return address

    def test_addresses(self):
        self.q_address = self.new_address("q-legacy")
        self.segwit_address = self.new_address("q-segwit")
        self.mine(MATURITY + 1)
        for _ in range(12):
            self.other.sendtoaddress(self.q_address, 100)
        self.other.sendtoaddress(self.staker.getnewaddress(), 100)
        self.sync_mempools()
        self.mine(MATURITY - 1)
        assert_equal(self.staker.getbalance(), 1300)
        assert_equal(self.staker.getstakinginfo()["weight"], 0)

        self.log.info("Coins stake once they have ten confirmations")
        self.check_no_stake()
        self.mine(1)
        info = self.staker.getstakinginfo()
        assert_equal((info["enabled"], info["staking"], info["weight"]), (False, False, 1300 * 100000000))

        self.log.info("Q coins and classic coins stake, but not together. Small coins are combined, ten at a time")
        stakes = sorted(self.check_coinstake(self.stake()) for _ in range(3))
        assert_equal(stakes, [("legacy", 1), ("q-legacy", 2), ("q-legacy", 10)])
        # All coins wait for new confirmations
        self.check_no_stake()
        assert_equal(self.staker.getbalances()["mine"]["trusted"], 0)
        assert_equal(self.staker.getbalances()["mine"]["stake"], 1300 + 3 * REWARD)
        self.mine(MATURITY)
        assert_equal(self.staker.getbalance(), 1300 + 3 * REWARD)

    def test_segwit(self):
        self.log.info("Coins of a SegWit address stake with a witness, and the block commits to it")
        coins = self.staker.listunspent()
        self.staker.lockunspent(False, [{"txid": coin["txid"], "vout": coin["vout"]} for coin in coins])
        for _ in range(2):
            self.other.sendtoaddress(self.segwit_address, 100)
        self.sync_mempools()
        self.mine(MATURITY)
        self.disconnect_nodes(0, 1)
        block = self.stake()
        assert_equal(len(block["tx"][1]["vin"]), 2)

        self.log.info("A falsified copy of the block is refused, and the other node still takes the real one")
        raw = self.staker.getblock(block["hash"], 0)
        before = self.other.getbestblockhash()
        peer = self.other.add_p2p_connection(P2PInterface())

        def check_copy(name, change, reason, answer):
            self.log.debug(name)
            copy = from_hex(CBlock(), raw)
            change(copy)
            copy.rehash()
            assert_equal(copy.hash, block["hash"])
            assert copy.serialize().hex() != raw
            with self.other.assert_debug_log([reason]):
                peer.send_message(msg_block(copy))
                peer.sync_with_ping()
            if answer is not None:
                assert_equal(self.other.submitblock(copy.serialize().hex()), answer)
            assert_equal(self.other.getbestblockhash(), before)

        def flip(data, position):
            return data[:position] + bytes([data[position] ^ 1]) + data[position + 1:]

        def change_signature(copy):
            stack = copy.vtx[1].wit.vtxinwit[0].scriptWitness.stack
            stack[0] = flip(stack[0], 2000)

        def remove_witness(copy):
            for tx in copy.vtx:
                tx.wit.vtxinwit = []

        def remove_nonce(copy):
            copy.vtx[0].wit.vtxinwit = []

        check_copy("Another signature in the witness", change_signature, "bad-witness-merkle-match", "bad-witness-merkle-match")
        # submitblock adds the reserved value itself if there is none
        check_copy("No witness at all", remove_witness, "bad-witness-nonce-size", "bad-witness-merkle-match")
        check_copy("No reserved value in the coinbase", remove_nonce, "bad-witness-nonce-size", None)
        check_copy("Another signature of the block", lambda copy: setattr(copy, "vchBlockSig", flip(copy.vchBlockSig, 20)), "bad-blk-signature", "bad-blk-signature")
        check_copy("No signature of the block", lambda copy: setattr(copy, "vchBlockSig", b""), "bad block signature encoding", "bad-signature-encoding")
        # The commitment is that of BIP 141, only its place is another
        copy = from_hex(CBlock(), raw)
        commitment = hash256(ser_uint256(copy.calc_witness_merkle_root()) + bytes(32))
        assert_equal(copy.vtx[0].vin[0].scriptSig[-37:], bytes.fromhex(COMMITMENT) + commitment)
        peer.send_message(msg_block(copy))
        peer.sync_with_ping()
        assert_equal(self.other.getbestblockhash(), block["hash"])
        self.other.disconnect_p2ps()
        self.connect_nodes(0, 1)
        assert_equal(self.check_coinstake(block), ("q-segwit", 2))

        self.log.info("The stake can be spent like every other coin")
        self.mine(MATURITY)
        coin, = self.staker.listunspent()
        assert_equal((coin["address"], coin["amount"]), (self.segwit_address, 200 + REWARD))
        self.staker.sendall([self.other.getnewaddress()])
        self.sync_mempools()
        self.staker.lockunspent(True)
        self.log.info("A payment with a witness in the block of another stake")
        block = self.stake()
        assert_equal((len(block["tx"]), "txinwitness" in block["tx"][2]["vin"][0]), (3, True))
        fee = -self.staker.gettransaction(block["tx"][2]["txid"])["fee"]
        assert self.check_coinstake(block, fee)[0] in ("legacy", "q-legacy")
        self.mine(MATURITY)
        assert_equal(self.staker.getbalance(), 1300 + 4 * REWARD + fee)

    def test_other_types(self):
        self.log.info("Coins of all other types stake as well, and stay in their address")
        balance = self.staker.getbalance()
        others = [{"txid": coin["txid"], "vout": coin["vout"]} for coin in self.staker.listunspent()]
        address_types = ["p2sh-segwit", "bech32"] + ["bech32m"] * self.words
        for address_type in address_types:
            address = self.new_address(address_type)
            self.staker.lockunspent(False, others)
            for _ in range(2):
                self.other.sendtoaddress(address, 100)
            self.sync_mempools()
            self.mine(MATURITY)
            assert_equal(self.staker.getstakinginfo()["weight"], 200 * 100000000)
            assert_equal(self.check_coinstake(self.stake()), (address_type, 2))
            self.mine(MATURITY)
            coin, = self.staker.listunspent()
            assert_equal((coin["address"], coin["amount"]), (address, 200 + REWARD))
            others = [{"txid": coin["txid"], "vout": coin["vout"]}]
        # They are not needed any more
        self.staker.lockunspent(True)
        coins = [{"txid": coin["txid"], "vout": coin["vout"]} for coin in self.staker.listunspent() if self.types.get(coin["scriptPubKey"]) in address_types]
        assert_equal(len(coins), len(address_types))
        self.staker.sendall([self.other.getnewaddress()], inputs=coins)
        self.sync_mempools()
        self.mine(1)
        assert_equal(self.staker.getbalance(), balance)

    def test_reserve(self):
        self.log.info("Reserved coins do not stake")
        assert_equal(self.staker.reservebalance(True, 2000), {"reserve": True, "amount": 2000})
        self.check_no_stake()
        assert_equal(self.staker.reservebalance(False), {"reserve": False, "amount": 0})

        self.log.info("A big stake is divided in two coins")
        self.other.sendtoaddress(self.q_address, 1500)
        self.sync_mempools()
        self.mine(MATURITY)
        self.staker.lockunspent(False, [{"txid": coin["txid"], "vout": coin["vout"]} for coin in self.staker.listunspent() if coin["amount"] != 1500])
        block = self.stake()
        assert_equal(self.check_coinstake(block), ("q-legacy", 1))
        assert_equal([txout["value"] for txout in block["tx"][1]["vout"]], [0, 0, 760, 760])
        self.staker.lockunspent(True)
        self.mine(MATURITY)

    def test_encrypted_wallet(self):
        self.log.info("An encrypted wallet stakes when it has its passphrase")
        balance = self.staker.getbalance()
        self.staker.encryptwallet(PASSPHRASE)
        self.check_no_stake()
        self.staker.walletpassphrase(PASSPHRASE, 1000000, True)
        assert_equal(self.staker.getwalletinfo()["unlocked_staking_only"], True)
        assert_raises_rpc_error(-13, "unlocked for staking only", self.staker.sendtoaddress, self.other.getnewaddress(), 1)
        stakes = {self.check_coinstake(self.stake())[0] for _ in range(4)}
        assert_equal(stakes, {"legacy", "q-legacy"})
        self.staker.walletlock()
        self.mine(MATURITY)
        assert_equal(self.staker.getbalance(), balance + 4 * REWARD)

    def test_spend_stake(self):
        self.log.info("Staked Q coins can be spent, the fee goes to the next stake")
        self.staker.walletpassphrase(PASSPHRASE, 1000000)
        coin = next(coin for coin in self.staker.listunspent(MATURITY) if coin["address"] == self.q_address)
        address = self.other.getnewaddress()
        fee = Decimal("0.01")
        tx = self.staker.createrawtransaction([{"txid": coin["txid"], "vout": coin["vout"]}], {address: 50, self.q_address: coin["amount"] - 50 - fee})
        tx = self.staker.signrawtransactionwithwallet(tx)
        assert_equal(tx["complete"], True)
        self.staker.sendrawtransaction(tx["hex"])
        self.sync_mempools()
        block = self.stake()
        assert_equal(len(block["tx"]), 3)
        self.check_coinstake(block, fee)
        assert_equal(self.other.getreceivedbyaddress(address), 50)

        self.log.info("The fee of a mined block goes to its miner")
        self.other.sendtoaddress(self.q_address, 100)
        self.sync_mempools()
        block = self.other.getblock(self.mine(1)[0], 2)
        assert_equal(block["flags"], "proof-of-work")
        assert_equal(block["tx"][0]["vout"][0]["value"], 100 + sum(tx.get("fee", 0) for tx in block["tx"][1:]))
        assert block["tx"][0]["vout"][0]["value"] > 100
        self.mine(MATURITY)

    def test_orphaned_stake(self):
        self.log.info("The coins of a stake come back when its block is replaced by others")
        balances = self.staker.getbalances()["mine"]
        assert_equal((balances["stake"], balances["untrusted_pending"]), (0, 0))
        coins = sorted((coin["txid"], coin["vout"]) for coin in self.staker.listunspent())
        height = self.staker.getblockcount()
        self.disconnect_nodes(0, 1)
        block = self.stake()
        coinstake = block["tx"][1]
        assert_equal(self.staker.gettransaction(coinstake["txid"])["confirmations"], 1)
        assert self.staker.getbalances()["mine"]["stake"] > 0
        # A payment that spends the stake right away
        amount = coinstake["vout"][-1]["value"]
        address = self.other.getnewaddress()
        tx = self.staker.createrawtransaction([{"txid": coinstake["txid"], "vout": len(coinstake["vout"]) - 1}], {address: amount - Decimal("0.01")})
        tx = self.staker.signrawtransactionwithwallet(tx)
        assert_equal(tx["complete"], True)
        txid = self.staker.sendrawtransaction(tx["hex"])
        assert_equal(self.staker.getrawmempool(), [txid])

        self.mine(2, sync_fun=self.no_op)
        self.connect_nodes(0, 1)
        self.sync_blocks()
        assert_equal(self.staker.getblockcount(), height + 2)
        assert_equal(self.staker.getblockheader(block["hash"])["confirmations"], -1)
        assert_equal(self.staker.getrawmempool(), [])
        self.staker.syncwithvalidationinterfacequeue()
        assert_equal(self.staker.gettransaction(coinstake["txid"])["confirmations"], 0)
        assert_equal(self.staker.getbalances()["mine"], balances)
        assert_equal(sorted((coin["txid"], coin["vout"]) for coin in self.staker.listunspent()), coins)

        self.log.info("They can stake again, also after a restart")
        self.check_coinstake(self.stake())
        self.restart_node(0, extra_args=self.extra_args[0] + [f"-mocktime={self.now}"])
        self.connect_nodes(0, 1)
        self.set_clocks()
        self.staker.staking(False)
        # Below zero once its coins are part of another stake
        assert self.staker.gettransaction(coinstake["txid"])["confirmations"] <= 0
        self.staker.walletpassphrase(PASSPHRASE, 1000000, True)
        self.check_coinstake(self.stake())
        self.mine(MATURITY)
        assert_equal(self.staker.getbalance(), balances["trusted"] + 2 * REWARD)

    def start_staker(self):
        self.start_node(0, extra_args=self.extra_args[0] + [f"-mocktime={self.now}"])
        self.staker.staking(False)
        self.staker.walletpassphrase(PASSPHRASE, 1000000)

    def keep_chain(self):
        """Keep a copy of the chain for go_back_to_kept_chain()"""
        self.stop_node(0)
        for name in ("blocks", "chainstate"):
            shutil.copytree(self.staker.chain_path / name, self.staker.chain_path / f"{name}-kept")
        self.start_staker()

    def go_back_to_kept_chain(self):
        """Start like after a crash: the wallet has written everything, the node its chain a while ago and its mempool not at all"""
        self.stop_node(0)
        for name in ("blocks", "chainstate"):
            shutil.rmtree(self.staker.chain_path / name)
            (self.staker.chain_path / f"{name}-kept").rename(self.staker.chain_path / name)
        (self.staker.chain_path / "mempool.dat").unlink(missing_ok=True)
        self.start_staker()

    def join_nodes(self):
        self.connect_nodes(0, 1)
        self.sync_blocks()
        self.staker.syncwithvalidationinterfacequeue()

    def test_crash(self):
        def unspent():
            return {(coin["txid"], coin["vout"]) for coin in self.staker.listunspent()}

        self.log.info("The coins of a stake come back when its block was lost while the node did not run")
        coins = unspent()
        self.keep_chain()
        stake = self.stake()["tx"][1]
        assert unspent() < coins
        self.go_back_to_kept_chain()
        # The node may still get the block again
        assert_equal(self.staker.gettransaction(stake["txid"])["confirmations"], 0)
        assert unspent() < coins
        self.mine(2, sync_fun=self.no_op)
        self.join_nodes()
        assert_equal(self.staker.gettransaction(stake["txid"])["confirmations"], 0)
        assert_equal(unspent(), coins)

        self.log.info("They also come back when only the wallet was not loaded")
        self.disconnect_nodes(0, 1)
        stake = self.stake()["tx"][1]
        assert unspent() < coins
        self.staker.unloadwallet(self.default_wallet_name)
        self.mine(2, sync_fun=self.no_op)
        self.join_nodes()
        self.staker.loadwallet(self.default_wallet_name)
        self.staker.staking(False)
        self.staker.walletpassphrase(PASSPHRASE, 1000000)
        assert_equal(self.staker.gettransaction(stake["txid"])["confirmations"], 0)
        assert_equal(unspent(), coins)

        self.log.info("But not while the node still has to get the block again, so that payments with its coins stay valid")
        for same_coins in (False, True):
            # The kept chain ends with a block that is lost later, the node has to go back behind it first.
            # This block can have staked the same coins.
            self.disconnect_nodes(0, 1)
            end = self.stake()
            self.keep_chain()
            self.mine(2, sync_fun=self.no_op)
            self.join_nodes()
            assert_equal(self.staker.getblockheader(end["hash"])["confirmations"], -1)
            used = {(txin["txid"], txin["vout"]) for txin in end["tx"][1]["vin"]}
            locked = [{"txid": txid, "vout": vout} for txid, vout in (unspent() - used if same_coins else used)]
            self.staker.lockunspent(False, locked)
            stake = self.stake()["tx"][1]
            self.staker.lockunspent(True, locked)
            assert_equal(used.isdisjoint((txin["txid"], txin["vout"]) for txin in stake["vin"]), not same_coins)
            self.sync_blocks()
            self.mine(MATURITY)
            self.disconnect_nodes(0, 1)
            coin = {"txid": stake["txid"], "vout": len(stake["vout"]) - 1}
            tx = self.staker.createrawtransaction([coin], {self.other.getnewaddress(): stake["vout"][-1]["value"] - Decimal("0.01")})
            payment = self.staker.sendrawtransaction(self.staker.signrawtransactionwithwallet(tx)["hex"])
            self.go_back_to_kept_chain()
            assert_equal(self.staker.getbestblockhash(), end["hash"])
            # Two stakes with the same coins are in conflict, as long as the chain has one of them
            confirmations = [self.staker.gettransaction(txid)["confirmations"] for txid in (stake["txid"], payment)]
            assert_equal(confirmations, [-1, -1] if same_coins else [0, 0])
            self.join_nodes()
            confirmations = [self.staker.gettransaction(txid)["confirmations"] for txid in (stake["txid"], payment)]
            assert_equal(confirmations, [MATURITY + 1, 0])
            assert_equal([detail["abandoned"] for detail in self.staker.gettransaction(payment)["details"]], [False])

            # The wallet sends the payment again within half an hour
            assert_equal(self.staker.getrawmempool(), [])
            self.set_clocks(30 * 60)
            self.mine(1)
            self.staker.syncwithvalidationinterfacequeue()
            self.staker.mockscheduler(60)
            self.wait_until(lambda: self.other.getrawmempool() == [payment])
            self.mine(1)
            assert_equal(self.staker.gettransaction(payment)["confirmations"], 1)


if __name__ == '__main__':
    WalletStakingTest(__file__).main()
