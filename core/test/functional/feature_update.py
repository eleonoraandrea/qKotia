#!/usr/bin/env python3
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""The first start after an update from a version before 28 works without any help from the user.

data/kotia-2.0.27-regtest.tar.gz has a data folder as the official Windows program of 2.0.27 leaves it when it
stops: 14 blocks, a wallet with coins on K and Q addresses, and the addresses of two other nodes. The keys are
only for this test. wallet-bdb6.dat is the same wallet, written by Berkeley DB 6.2."""

from decimal import Decimal
from pathlib import Path
import shutil
import struct
import tarfile

from test_framework.messages import hash256
from test_framework.test_framework import BitcoinTestFramework
from test_framework.test_node import ErrorMatch
from test_framework.util import assert_equal

BEST_BLOCK = "a85bc563a9cadb55ce3945bcb551d59a0e1a9a922d15fbb7966a52ab97240b7f"
BALANCES = {
    "trusted": Decimal("100299.9998"),
    "untrusted_pending": 0,
    "immature": Decimal("1000.0002"),
    "stake": 0,
}
SAVINGS = "TfyWJ7z12C1NU1jLFRKfXpWvJeqSRTLYLo"  # has 100 coins
PQ = "QbyQamWxiJjjwoEKkbVHJTxBY7FhZjrsDS"  # has 50 coins
OTHER_NODES = [("250.1.1.1", 46174, 1), ("250.2.2.2", 46174, 5)]
OLD_VERSION = 2002700  # is in peers.dat for each address

NEW_INDEX = "The block index is from an older version of Kotia"
NEW_WALLET = "Berkeley DB can not use this file"


class UpdateTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser, descriptors=False)

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()
        self.skip_if_no_bdb()

    def setup_network(self):
        self.add_nodes(self.num_nodes)
        # The old version does not have these options, and its blocks are not valid with them
        node = self.nodes[0]
        node.args = [arg for arg in node.args if not arg.startswith(("-testlowdifficulty", "-testlastpowblock"))]

    def put_old_folder(self, *, wallet=None, peers=None):
        """Use the data folder of the old version, with another wallet.dat or peers.dat if there is one"""
        node = self.nodes[0]
        shutil.rmtree(node.chain_path, ignore_errors=True)
        files = {name: content for name, content in self.old_files.items() if name.startswith("regtest/")}
        files["regtest/debug.log"] = b""
        if wallet:
            files["regtest/wallet.dat"] = wallet
        if peers:
            files["regtest/peers.dat"] = peers
        for name, content in files.items():
            path = node.datadir_path / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)

    def check_content(self):
        node = self.nodes[0]
        assert_equal(node.getblockcount(), 14)
        assert_equal(node.getbestblockhash(), BEST_BLOCK)
        assert_equal(node.getbalances()["mine"], BALANCES)
        assert_equal(node.getwalletinfo()["txcount"], 16)
        assert_equal(node.getaddressinfo(SAVINGS)["labels"], ["savings"])
        assert_equal(node.getreceivedbyaddress(SAVINGS), 100)
        assert_equal(node.getreceivedbyaddress(PQ), 50)

    def check_other_nodes(self):
        addresses = self.nodes[0].getrawaddrman()["new"].values()
        assert_equal(sorted((a["address"], a["port"], a["services"]) for a in addresses), OTHER_NODES)

    def new_wallet_warning(self, wallet_path):
        [backup_path] = wallet_path.parent.glob("wallet.dat.*.bak")
        return backup_path, (
            f'The wallet file "{wallet_path}" could not be opened as it was. Everything in it is in a new file now. '
            f'The old file is kept as "{backup_path}", it has the same keys. Please check your balance and your '
            "addresses. If something is missing, restore a backup."
        )

    def run_test(self):
        node = self.nodes[0]
        wallet_path = node.chain_path / "wallet.dat"
        with tarfile.open(Path(__file__).resolve().parent / "data" / "kotia-2.0.27-regtest.tar.gz") as archive:
            self.old_files = {member.name: archive.extractfile(member).read() for member in archive}
        old_wallet = self.old_files["regtest/wallet.dat"]
        old_peers = self.old_files["regtest/peers.dat"]

        self.log.info("Start with the data folder of 2.0.27")
        self.put_old_folder()
        with node.assert_debug_log([NEW_INDEX, "Loaded 2 addresses from peers.dat"], unexpected_msgs=[NEW_WALLET]):
            self.start_node(0)
        self.check_content()
        self.check_other_nodes()

        self.log.info("Start again")
        self.stop_node(0)
        with node.assert_debug_log(["Loaded 2 addresses from peers.dat"], unexpected_msgs=[NEW_INDEX, NEW_WALLET]):
            self.start_node(0)
        self.check_content()

        self.log.info("Spend the coins on the Q address")
        [coin] = node.listunspent(addresses=[PQ])
        txid = node.sendall(recipients=[node.getnewaddress()], inputs=[{"txid": coin["txid"], "vout": coin["vout"]}])["txid"]
        self.generatetoaddress(node, 1, node.getnewaddress())
        assert_equal(node.gettransaction(txid)["confirmations"], 1)
        self.stop_node(0)

        self.log.info("Read the peers.dat of the other old versions")
        for version in [1000000, 1010000]:
            data = old_peers[:-32]
            assert_equal(data.count(struct.pack("<i", OLD_VERSION)), len(OTHER_NODES))
            data = data.replace(struct.pack("<i", OLD_VERSION), struct.pack("<i", version))
            self.put_old_folder(peers=data + hash256(data))
            self.start_node(0)
            self.check_other_nodes()
            self.stop_node(0)

        # Each page of the file begins with the place in the log files of Berkeley DB that has its last change. The program
        # sets it back when it stops
        page_size = struct.unpack_from("<I", old_wallet, 20)[0]
        not_closed = bytearray(old_wallet)
        for page in range(0, len(old_wallet), page_size):
            struct.pack_into("<II", not_closed, page, 5, 12345)
        # The list of the unused pages begins with a page that is in use
        damaged = bytearray(old_wallet)
        struct.pack_into("<I", damaged, 28, 3)

        for name, wallet in {
            "copied while the program was running": bytes(not_closed),
            "written by Berkeley DB 6": self.old_files["wallet-bdb6.dat"],
            "with a small damage": bytes(damaged),
        }.items():
            self.log.info(f"Start with a wallet file that Berkeley DB refuses: {name}")
            self.put_old_folder(wallet=wallet)
            with node.assert_debug_log([NEW_INDEX, NEW_WALLET]):
                self.start_node(0)
            self.check_content()
            backup_path, warning = self.new_wallet_warning(wallet_path)
            assert_equal(backup_path.read_bytes(), wallet)
            self.stop_node(0, expected_stderr=f"Warning: {warning}")
            with node.assert_debug_log([], unexpected_msgs=[NEW_INDEX, NEW_WALLET]):
                self.start_node(0)
            self.check_content()
            self.stop_node(0)

        self.log.info("Load such a file while the node is running")
        self.start_node(0)
        other_path = node.chain_path / "other" / "wallet.dat"
        other_path.parent.mkdir()
        other_path.write_bytes(not_closed)
        result = node.loadwallet("other")
        assert_equal(result["warnings"], [self.new_wallet_warning(other_path)[1]])
        assert_equal(node.get_wallet_rpc("other").getbalances()["mine"], BALANCES)
        self.stop_node(0)

        self.log.info("A wallet file that can not be read stays as it is")
        half = old_wallet[:len(old_wallet) // 2]
        self.put_old_folder(wallet=half)
        node.assert_start_raises_init_error(
            expected_msg=r'Error: ".*wallet\.dat" corrupt\. Try using the wallet tool kotia-wallet to salvage or restoring a backup\. \(.+\)',
            match=ErrorMatch.FULL_REGEX,
        )
        assert_equal(wallet_path.read_bytes(), half)
        assert_equal([path.name for path in node.chain_path.glob("wallet.dat*")], ["wallet.dat"])


if __name__ == '__main__':
    UpdateTest(__file__).main()
