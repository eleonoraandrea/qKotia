#!/usr/bin/env python3
# Copyright (c) 2023 The Bitcoin Core developers
# Copyright (c) 2026 The Kotia developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test validateaddress for main chain"""

from test_framework.address import byte_to_base58, b58chars
from test_framework.segwit_addr import (
    Encoding,
    bech32_encode,
    encode_segwit_address,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import assert_equal

# The first bytes of the addresses
PUBKEY_ADDRESS = 46
SCRIPT_ADDRESS = 45
Q_ADDRESS = 58
HASH = bytes.fromhex("751e76e8199196d454941c45d1b3a323f1433bd6")
# 2027-01-01 00:00:00 UTC
START_TIME = 1798761600


def address_with(start: str) -> str:
    """A very high Base58 address that starts with these characters"""
    number = 0
    for c in start.ljust(34, b58chars[-1]):
        number = number * 58 + b58chars.index(c)
    # One less, as the checksum could otherwise lead to the next character
    data = ((number >> 32) - 1).to_bytes(21, "big")
    address = byte_to_base58(data[1:], data[0])
    assert address.startswith(start)
    return address


class ValidateAddressMainTest(BitcoinTestFramework):
    def set_test_params(self):
        self.setup_clean_chain = True
        self.chain = ""  # main
        self.num_nodes = 1

    def check_valid(self, addr, spk):
        info = self.nodes[0].validateaddress(addr)
        assert_equal(info["isvalid"], True)
        assert_equal(info["scriptPubKey"], spk)
        assert "error" not in info
        assert "error_locations" not in info
        return info

    def check_invalid(self, addr, error_str, error_locations=()):
        res = self.nodes[0].validateaddress(addr)
        assert_equal(res["isvalid"], False)
        assert_equal(res["error"], error_str)
        assert_equal(res["error_locations"], list(error_locations))

    def test_base58(self):
        for version, start, spk in (
            (PUBKEY_ADDRESS, "K", f"76a914{HASH.hex()}88ac"),
            (SCRIPT_ADDRESS, "K", f"a914{HASH.hex()}87"),
            (Q_ADDRESS, "Q", f"14{HASH.hex()}b3"),
        ):
            address = byte_to_base58(HASH, version)
            assert_equal(address[0], start)
            info = self.check_valid(address, spk)
            assert_equal((info["address"], info["iswitness"]), (address, False))
            self.check_invalid(address[:-1] + ("p" if address[-1] != "p" else "q"), "Invalid checksum or length of Base58 address (P2PKH or P2SH)")

        # Bitcoin, and the addresses of the test network
        for version in (0, 5, 66, 65, 111):
            self.check_invalid(byte_to_base58(HASH, version), "Invalid or unsupported Base58-encoded address.")

        # Addresses that look like the start of a SegWit address in another case
        for start in ("Kot1", "KoT1"):
            address = address_with(start)
            info = self.nodes[0].validateaddress(address)
            assert_equal((info["isvalid"], info["address"], info["scriptPubKey"][:6]), (True, address, "76a914"))

    def test_cashaddr(self):
        # Another spelling of the normal addresses. It is only read.
        info = self.check_valid("kotia:qq2zhf736hzf7qdfs0u2ajep87wvwpm3gu5uspt2nh", "76a914142ba7d1d5c49f01a983f8aecb213f9cc707714788ac")
        assert_equal(info["address"], "KYPQ75Bb8Y6AXDe67wUZxuDHFGYWP2Vqmx")
        info = self.check_valid("kotia:pq2zhf736hzf7qdfs0u2ajep87wvwpm3guredwvfg2", "a914142ba7d1d5c49f01a983f8aecb213f9cc707714787")
        assert_equal(info["address"], "K93o7xtJRMdHhnW16X9FUmwVcmHZdsJCzJ")
        self.check_invalid("kotia:qq2zhf736hzf7qdfs0u2ajep87wvwpm3gu5uspt2nq", "Invalid length, character or checksum of the address after \"kotia:\"")

    def test_segwit(self):
        for version, program, script in (
            (0, HASH, "0014"),
            (0, bytes(32), "0020"),
            (1, bytes([0x79]) * 32, "5120"),
            (2, bytes([0x42]) * 32, "5220"),
        ):
            prefix, other = ("qkot", "kot") if version == 2 else ("kot", "qkot")
            address = encode_segwit_address(prefix, version, program)
            for spelling in (address, address.upper()):
                info = self.check_valid(spelling, script + program.hex())
                assert_equal((info["address"], info["iswitness"], info["witness_version"], info["witness_program"]), (address, True, version, program.hex()))
            self.check_invalid(encode_segwit_address(other, version, program), f"Invalid prefix for a Segwit (Bech32) address of version {version} (expected {prefix}, got {other}).")
        for version, program in ((3, bytes([0x42]) * 32), (16, bytes(2))):
            self.check_invalid(encode_segwit_address("kot", version, program), f"Unsupported Bech32 witness version {version} (only v0, v1 and v2 are known)")

        # Nobody can use them yet. The staked blocks decide when that changes. The addresses that start with Q do not wait.
        deployments = self.nodes[0].getdeploymentinfo()["deployments"]
        for name in ("segwit", "taproot"):
            assert_equal(deployments[name], {"type": "newaddresses", "active": False})
        assert_equal(deployments["pq"], {"type": "buried", "active": True, "height": 0})
        start = deployments["newaddresses"]
        assert_equal((start["active"], start["bip9"]["status"], start["bip9"]["start_time"]), (False, "defined", START_TIME))
        assert_equal(start["bip9"]["timeout"], 0x7fffffffffffffff)

        self.check_invalid(bech32_encode(Encoding.BECH32, "kot", []), "Empty Bech32 data section")
        address = encode_segwit_address("kot", 0, HASH)
        self.check_invalid(address[:-1] + ("q" if address[-1] != "q" else "p"), "Invalid Bech32 checksum", [len(address) - 1])
        self.check_invalid(encode_segwit_address("tkot", 0, HASH), "Invalid or unsupported Segwit (Bech32) or Base58 encoding.")
        self.check_invalid(encode_segwit_address("tqkot", 2, bytes(32)), "Invalid or unsupported Segwit (Bech32) or Base58 encoding.")
        info = self.nodes[0].decodescript("0014" + HASH.hex())
        assert_equal((info["type"], info["address"]), ("witness_v0_keyhash", address))

    def run_test(self):
        self.test_base58()
        self.test_cashaddr()
        self.test_segwit()


if __name__ == "__main__":
    ValidateAddressMainTest(__file__).main()
