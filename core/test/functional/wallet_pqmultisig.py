#!/usr/bin/env python3
"""Create, receive and spend ML-DSA-44 multisig P2MR addresses in isolated wallets."""
from decimal import Decimal

from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal, assert_raises_rpc_error


class WalletPQMultisigTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.num_nodes = 2

    def skip_test_if_missing_module(self):
        self.skip_if_no_wallet()

    def run_test(self):
        funder, node = self.nodes
        # Local keys in a legacy wallet: create, receive, spend and inspect the P2MR witness.
        node.createwallet("pqmultilegacy", descriptors=False, passphrase="test passphrase only")
        legacy = node.get_wallet_rpc("pqmultilegacy")
        assert_raises_rpc_error(-4, "Unlock the wallet", legacy.createpqmultisigaddress, 2, 3, "team")
        legacy.walletpassphrase("test passphrase only", 120)
        result = legacy.createpqmultisigaddress(2, 3, "team")
        address, script_hex = result["address"], result["witnessScript"]
        assert address.startswith("qkotrt1z")
        info = legacy.getaddressinfo(address)
        assert_equal((info["ismine"], info["solvable"], info["iswitness"], info["algorithm"]), (True, True, True, "ML-DSA-44"))
        assert_equal(info["desc"].split("#")[0].startswith("mr(pqmulti_a(2,"), True)
        assert_equal(len(script_hex), len(bytes.fromhex(script_hex)) * 2)
        assert_equal(len(bytes.fromhex(script_hex)), 3 * 35 + 2)
        funder.sendtoaddress(address, 5)
        self.generate(funder, 1)
        assert_equal(legacy.getbalance(), 5)
        spend = legacy.sendtoaddress(funder.getnewaddress(), 4)
        self.sync_mempools()
        tx = node.getrawtransaction(spend, True)
        witness = tx["vin"][0]["txinwitness"]
        assert_equal(len(witness), 5)
        assert_equal(sorted(len(bytes.fromhex(x)) for x in witness[:3]), [0, 3732, 3732])
        assert_equal(witness[3], script_hex)
        assert_equal(witness[4], "c1")
        self.generate(funder, 1)
        assert_equal(legacy.getbalance(), Decimal("1") + legacy.gettransaction(spend)["fee"])

        # Shared/public keys: descriptor watch-only import and mr(pqmulti_a(...)) derivation.
        keys = []
        for _ in range(3):
            qaddr = legacy.getnewpqaddress("", "q-segwit")
            keys.append(legacy.getaddressinfo(qaddr)["pubkey"])
        shared = funder.createmultisig(2, keys, "q-segwit")
        assert shared["address"].startswith("qkotrt1z")
        assert shared["descriptor"].split("#")[0].startswith("mr(pqmulti_a(2,")
        assert_equal(funder.deriveaddresses(shared["descriptor"]), [shared["address"]])
        assert_raises_rpc_error(-8, "2 to 14", funder.createmultisig, 2, keys[:1], "q-segwit")
        assert_raises_rpc_error(-5, "ML-DSA-44", funder.createmultisig, 2, ["00", keys[1], keys[2]], "q-segwit")

        # addmultisigaddress with local Q addresses is spendable in a legacy wallet.
        legacy_keys = [legacy.getnewpqaddress("", "q-segwit") for _ in range(3)]
        imported = legacy.addmultisigaddress(2, legacy_keys, "shared-local", "q-segwit")
        assert imported["address"].startswith("qkotrt1z")
        assert_equal(legacy.getaddressinfo(imported["address"])["ismine"], True)

        # A descriptor wallet with words can create and spend a local PQ multisig;
        # the words do not restore it, so a full wallet backup is required.
        node.createwallet("pqmultidesc", descriptors=True, mnemonic=True)
        desc_wallet = node.get_wallet_rpc("pqmultidesc")
        local = desc_wallet.createpqmultisigaddress(2, 3, "words-team")
        funder.sendtoaddress(local["address"], 2)
        self.generate(funder, 1)
        assert_equal(desc_wallet.getbalance(), 2)
        desc_spend = desc_wallet.sendtoaddress(funder.getnewaddress(), 1)
        self.sync_mempools()
        assert_equal(len(node.getrawtransaction(desc_spend, True)["vin"][0]["txinwitness"]), 5)
        self.generate(funder, 1)
        # The imported descriptor and PQ keys survive a reload, and PSBT signing works.
        desc_wallet.unloadwallet()
        node.loadwallet("pqmultidesc")
        desc_wallet = node.get_wallet_rpc("pqmultidesc")
        funder.sendtoaddress(local["address"], 2)
        self.generate(funder, 1)
        psbt = desc_wallet.walletcreatefundedpsbt([], [{funder.getnewaddress(): 1}])
        processed = desc_wallet.walletprocesspsbt(psbt["psbt"])
        assert_equal(processed["complete"], True)
        psbt_spend = desc_wallet.sendrawtransaction(processed["hex"])
        self.sync_mempools()
        assert_equal(len(node.getrawtransaction(psbt_spend, True)["vin"][0]["txinwitness"]), 5)
        self.generate(funder, 1)

        # Non-active watch-only descriptor import sees the output.
        node.createwallet("pqwatch", descriptors=True, disable_private_keys=True)
        watch = node.get_wallet_rpc("pqwatch")
        imported = watch.importdescriptors([{"desc": shared["descriptor"], "timestamp": 0}])
        assert_equal(imported[0]["success"], True)
        imported_info = watch.getaddressinfo(shared["address"])
        assert_equal((imported_info["ismine"], imported_info["solvable"]), (True, True))
        funder.sendtoaddress(shared["address"], 1)
        self.generate(funder, 1)
        coins = watch.listunspent()
        assert any(c["address"] == shared["address"] and c["solvable"] for c in coins)


if __name__ == "__main__":
    WalletPQMultisigTest(__file__).main()
