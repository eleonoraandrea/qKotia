#!/usr/bin/env python3
# Copyright (c) 2020-present The Bitcoin Core developers
# Distributed under the MIT software license, see the accompanying
# file COPYING or http://www.opensource.org/licenses/mit-license.php.
"""Test error messages for 'getaddressinfo' and 'validateaddress' RPC commands."""

from test_framework.segwit_addr import (
    Encoding,
    bech32_encode,
    convertbits,
    encode_segwit_address,
)
from test_framework.test_framework import BitcoinTestFramework
from test_framework.util import (
    assert_equal,
    assert_raises_rpc_error,
)


def segwit_address(version: int, program: bytes, encoding=None, hrp=None) -> str:
    if encoding is None:
        encoding = Encoding.BECH32 if version == 0 else Encoding.BECH32M
    if hrp is None:
        hrp = "qkotrt" if version == 2 else "kotrt"
    data = [version] + convertbits(program, 8, 5)
    return bech32_encode(encoding, hrp, data)


P2WPKH_PROGRAM = bytes.fromhex("751e76e8199196d454941c45d1b3a323f1433bd6")
P2WSH_PROGRAM = bytes.fromhex("1863143c14c5166804bd19203356da136c985678cd4d27a1b8c6329604903262")
P2MR_PROGRAM = bytes.fromhex("79be667ef9dcbbac55a06295ce870b07029bfcdb2dce28d959f2815b16f81798")

BASE58_VALID = 'TccTshqiCZWHQBr7Dr9Z2CPHUsK93Ja7wr'
BASE58_INVALID_PREFIX = '17VZNX1SN5NtKa8UQFxwQbFeFc3iqRYhem'
BASE58_INVALID_CHECKSUM = 'TccTshqiCZWHQBr7Dr9Z2CPHUsK93JJ7wr'
BASE58_INVALID_LENGTH = '2VKf7XKMrp4bVNVmuRbyCewkP8FhGLP2E54LHDPakr9Sq5mtU2'

INVALID_ADDRESS = 'asfah14i8fajz0123f'
INVALID_ADDRESS_2 = '1q049ldschfnwystcqnsvyfpj23mpsg3jcedq9xv'


class InvalidAddressErrorMessageTest(BitcoinTestFramework):
    def add_options(self, parser):
        self.add_wallet_options(parser)

    def set_test_params(self):
        self.setup_clean_chain = True
        self.num_nodes = 1

    def check_valid(self, addr):
        info = self.nodes[0].validateaddress(addr)
        assert info['isvalid']
        assert 'error' not in info
        assert 'error_locations' not in info

    def check_invalid(self, addr, error_str, error_locations):
        res = self.nodes[0].validateaddress(addr)
        assert not res['isvalid']
        assert_equal(res['error'], error_str)
        assert_equal(res['error_locations'], error_locations)

    def test_validateaddress(self):
        valid_v0 = encode_segwit_address("kotrt", 0, P2WPKH_PROGRAM)
        valid_v0_wsh = encode_segwit_address("kotrt", 0, P2WSH_PROGRAM)
        valid_v1 = encode_segwit_address("kotrt", 1, P2MR_PROGRAM)
        valid_v2 = encode_segwit_address("qkotrt", 2, P2MR_PROGRAM)

        # Invalid Bech32/Bech32m
        self.check_invalid(
            segwit_address(16, bytes([0x11]) * 41),
            "Unsupported Bech32 witness version 16 (only v0, v1 and v2 are known)",
            [],
        )
        self.check_invalid(
            segwit_address(14, bytes([0x42]) * 32),
            "Unsupported Bech32 witness version 14 (only v0, v1 and v2 are known)",
            [],
        )
        self.check_invalid(
            segwit_address(2, bytes([0x42]) * 2),
            "Invalid Bech32 v2 address program size (2 bytes), expected 32",
            [],
        )
        self.check_invalid(
            segwit_address(2, bytes([0x42]) * 40),
            "Invalid Bech32 v2 address program size (40 bytes), expected 32",
            [],
        )
        self.check_invalid(
            segwit_address(1, bytes([0x42]) * 2),
            "Invalid Bech32 v1 address program size (2 bytes), expected 32",
            [],
        )
        self.check_invalid(
            segwit_address(1, bytes([0x42]) * 40),
            "Invalid Bech32 v1 address program size (40 bytes), expected 32",
            [],
        )
        # Version 2, the SegWit form of Q addresses, has a beginning of its own
        self.check_invalid(
            segwit_address(2, P2MR_PROGRAM, hrp="kotrt"),
            "Invalid prefix for a Segwit (Bech32) address of version 2 (expected qkotrt, got kotrt).",
            [],
        )
        self.check_invalid(
            segwit_address(0, P2WPKH_PROGRAM, hrp="qkotrt"),
            "Invalid prefix for a Segwit (Bech32) address of version 0 (expected kotrt, got qkotrt).",
            [],
        )
        self.check_invalid(
            segwit_address(1, P2MR_PROGRAM, hrp="qkotrt"),
            "Invalid prefix for a Segwit (Bech32) address of version 1 (expected kotrt, got qkotrt).",
            [],
        )
        self.check_invalid(
            segwit_address(0, P2WPKH_PROGRAM, hrp="kotrtx"),
            "Invalid or unsupported prefix for Segwit (Bech32) address (expected kotrt or qkotrt, got kotrtx).",
            [],
        )
        self.check_invalid(
            segwit_address(0, bytes([0x11]) * 21),
            "Invalid Bech32 v0 address program size (21 bytes), per BIP141",
            [],
        )
        self.check_invalid(
            segwit_address(0, P2WPKH_PROGRAM, Encoding.BECH32M),
            "Version 0 witness address must use Bech32 checksum",
            [],
        )
        self.check_invalid(
            segwit_address(2, P2MR_PROGRAM, Encoding.BECH32),
            "Version 1+ witness address must use Bech32m checksum",
            [],
        )
        self.check_invalid(
            bech32_encode(Encoding.BECH32M, "kotrt", [17] + convertbits(P2MR_PROGRAM, 8, 5)),
            "Invalid Bech32 address witness version",
            [],
        )
        self.check_invalid(
            encode_segwit_address("blk", 2, P2MR_PROGRAM),
            "Invalid or unsupported Segwit (Bech32) or Base58 encoding.",
            [],
        )

        # Error locating cases
        too_long = "kotrt1" + "q" * 100
        self.check_invalid(too_long, "Bech32 string too long", list(range(90, len(too_long))))
        bad_checksum = valid_v0[:-1] + ("q" if valid_v0[-1] != "q" else "p")
        self.check_invalid(bad_checksum, "Invalid Bech32 checksum", [len(valid_v0) - 1])
        mixed_case = valid_v0[:6] + valid_v0[6].upper() + valid_v0[7:]
        self.check_invalid(mixed_case, "Invalid character or mixed case", [6])
        no_separator = "kotrtq049ldschfnwystcqnsvyfpj23mpsg3jcedq9xv"
        self.check_invalid(no_separator, "Missing separator", [])
        invalid_char = valid_v0[:7] + "o" + valid_v0[8:]
        self.check_invalid(invalid_char, "Invalid Base 32 character", [7])
        one_error = valid_v0[:-2] + valid_v0[-1] + valid_v0[-2]
        self.check_invalid(one_error, "Invalid Bech32 checksum", [len(valid_v0) - 2, len(valid_v0) - 1])

        # Valid Bech32/Bech32m
        self.check_valid(valid_v0)
        self.check_valid(valid_v0.upper())
        self.check_valid(valid_v0_wsh)
        self.check_valid(valid_v1)
        self.check_valid(valid_v2)
        self.check_valid(valid_v2.upper())

        # Invalid Base58
        self.check_invalid(BASE58_INVALID_PREFIX, 'Invalid or unsupported Base58-encoded address.', [])
        self.check_invalid(BASE58_INVALID_CHECKSUM, 'Invalid checksum or length of Base58 address (P2PKH or P2SH)', [])
        self.check_invalid(BASE58_INVALID_LENGTH, 'Invalid checksum or length of Base58 address (P2PKH or P2SH)', [])

        # Valid Base58
        self.check_valid(BASE58_VALID)

        # Invalid address format
        self.check_invalid(INVALID_ADDRESS, 'Invalid or unsupported Segwit (Bech32) or Base58 encoding.', [])
        self.check_invalid(INVALID_ADDRESS_2, 'Invalid or unsupported Segwit (Bech32) or Base58 encoding.', [])

        node = self.nodes[0]

        # Missing arg returns the help text
        assert_raises_rpc_error(-1, "Return information about the given kotia address.", node.validateaddress)
        # Explicit None is not allowed for required parameters
        assert_raises_rpc_error(-3, "JSON value of type null is not of expected type string", node.validateaddress, None)

    def test_getaddressinfo(self):
        node = self.nodes[0]

        v14_addr = segwit_address(14, bytes([0x42]) * 32)
        v2_bad_size = segwit_address(2, bytes([0x42]) * 2)
        v2_prefix = segwit_address(2, P2MR_PROGRAM, hrp="kotrt")
        assert_raises_rpc_error(-5, "Unsupported Bech32 witness version 14 (only v0, v1 and v2 are known)", node.getaddressinfo, v14_addr)
        assert_raises_rpc_error(-5, "Invalid Bech32 v2 address program size (2 bytes), expected 32", node.getaddressinfo, v2_bad_size)
        assert_raises_rpc_error(-5, "Invalid prefix for a Segwit (Bech32) address of version 2 (expected qkotrt, got kotrt).", node.getaddressinfo, v2_prefix)
        assert_raises_rpc_error(-5, "Invalid or unsupported Segwit (Bech32) or Base58 encoding.", node.getaddressinfo, INVALID_ADDRESS)
        assert_raises_rpc_error(-5, "Invalid or unsupported Base58-encoded address.", node.getaddressinfo, BASE58_INVALID_PREFIX)
        assert_equal(False, node.getaddressinfo(encode_segwit_address("kotrt", 0, P2WPKH_PROGRAM))["isscript"])

    def run_test(self):
        self.test_validateaddress()

        if self.is_wallet_compiled():
            self.init_wallet(node=0)
            self.test_getaddressinfo()


if __name__ == '__main__':
    InvalidAddressErrorMessageTest(__file__).main()
