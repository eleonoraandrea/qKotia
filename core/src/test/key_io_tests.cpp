// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <test/data/key_io_invalid.json.h>
#include <test/data/key_io_valid.json.h>

#include <bech32.h>
#include <chainparams.h>
#include <key.h>
#include <key_io.h>
#include <script/descriptor.h>
#include <script/script.h>
#include <script/signingprovider.h>
#include <test/util/json.h>
#include <test/util/setup_common.h>
#include <util/chaintype.h>
#include <util/strencodings.h>
#include <util/string.h>

#include <boost/test/unit_test.hpp>

#include <string>
#include <tuple>
#include <vector>

#include <univalue.h>

BOOST_FIXTURE_TEST_SUITE(key_io_tests, BasicTestingSetup)

// Goal: check that parsed keys match test payload
BOOST_AUTO_TEST_CASE(key_io_valid_parse)
{
    UniValue tests = read_json(json_tests::key_io_valid);
    CKey privkey;
    CTxDestination destination;
    SelectParams(ChainType::MAIN);

    for (unsigned int idx = 0; idx < tests.size(); idx++) {
        const UniValue& test = tests[idx];
        std::string strTest = test.write();
        if (test.size() < 3) { // Allow for extra stuff (useful for comments)
            BOOST_ERROR("Bad test: " << strTest);
            continue;
        }
        std::string exp_base58string = test[0].get_str();
        const std::vector<std::byte> exp_payload{ParseHex<std::byte>(test[1].get_str())};
        const UniValue &metadata = test[2].get_obj();
        bool isPrivkey = metadata.find_value("isPrivkey").get_bool();
        SelectParams(ChainTypeFromString(metadata.find_value("chain").get_str()).value());
        bool try_case_flip = metadata.find_value("tryCaseFlip").isNull() ? false : metadata.find_value("tryCaseFlip").get_bool();
        if (isPrivkey) {
            bool isCompressed = metadata.find_value("isCompressed").get_bool();
            // Must be valid private key
            privkey = DecodeSecret(exp_base58string);
            BOOST_CHECK_MESSAGE(privkey.IsValid(), "!IsValid:" + strTest);
            BOOST_CHECK_MESSAGE(privkey.IsCompressed() == isCompressed, "compressed mismatch:" + strTest);
            BOOST_CHECK_MESSAGE(Span{privkey} == Span{exp_payload}, "key mismatch:" + strTest);

            // Private key must be invalid public key
            destination = DecodeDestination(exp_base58string);
            BOOST_CHECK_MESSAGE(!IsValidDestination(destination), "IsValid privkey as pubkey:" + strTest);
        } else {
            // Must be valid public key
            destination = DecodeDestination(exp_base58string);
            CScript script = GetScriptForDestination(destination);
            BOOST_CHECK_MESSAGE(IsValidDestination(destination), "!IsValid:" + strTest);
            BOOST_CHECK_EQUAL(HexStr(script), HexStr(exp_payload));

            // Try flipped case version
            for (char& c : exp_base58string) {
                if (c >= 'a' && c <= 'z') {
                    c = (c - 'a') + 'A';
                } else if (c >= 'A' && c <= 'Z') {
                    c = (c - 'A') + 'a';
                }
            }
            destination = DecodeDestination(exp_base58string);
            BOOST_CHECK_MESSAGE(IsValidDestination(destination) == try_case_flip, "!IsValid case flipped:" + strTest);
            if (IsValidDestination(destination)) {
                script = GetScriptForDestination(destination);
                BOOST_CHECK_EQUAL(HexStr(script), HexStr(exp_payload));
            }

            // Public key must be invalid private key
            privkey = DecodeSecret(exp_base58string);
            BOOST_CHECK_MESSAGE(!privkey.IsValid(), "IsValid pubkey as privkey:" + strTest);
        }
    }
}

// Goal: check that generated keys match test vectors
BOOST_AUTO_TEST_CASE(key_io_valid_gen)
{
    UniValue tests = read_json(json_tests::key_io_valid);

    for (unsigned int idx = 0; idx < tests.size(); idx++) {
        const UniValue& test = tests[idx];
        std::string strTest = test.write();
        if (test.size() < 3) // Allow for extra stuff (useful for comments)
        {
            BOOST_ERROR("Bad test: " << strTest);
            continue;
        }
        std::string exp_base58string = test[0].get_str();
        std::vector<unsigned char> exp_payload = ParseHex(test[1].get_str());
        const UniValue &metadata = test[2].get_obj();
        bool isPrivkey = metadata.find_value("isPrivkey").get_bool();
        SelectParams(ChainTypeFromString(metadata.find_value("chain").get_str()).value());
        if (isPrivkey) {
            bool isCompressed = metadata.find_value("isCompressed").get_bool();
            CKey key;
            key.Set(exp_payload.begin(), exp_payload.end(), isCompressed);
            assert(key.IsValid());
            BOOST_CHECK_MESSAGE(EncodeSecret(key) == exp_base58string, "result mismatch: " + strTest);
        } else {
            CTxDestination dest;
            CScript exp_script(exp_payload.begin(), exp_payload.end());
            BOOST_CHECK(ExtractDestination(exp_script, dest));
            std::string address = EncodeDestination(dest);

            BOOST_CHECK_EQUAL(address, exp_base58string);
        }
    }

    SelectParams(ChainType::MAIN);
}


// Goal: check that base58 parsing code is robust against a variety of corrupted data
BOOST_AUTO_TEST_CASE(key_io_invalid)
{
    UniValue tests = read_json(json_tests::key_io_invalid); // Negative testcases
    CKey privkey;
    CTxDestination destination;

    for (unsigned int idx = 0; idx < tests.size(); idx++) {
        const UniValue& test = tests[idx];
        std::string strTest = test.write();
        if (test.size() < 1) // Allow for extra stuff (useful for comments)
        {
            BOOST_ERROR("Bad test: " << strTest);
            continue;
        }
        std::string exp_base58string = test[0].get_str();

        // must be invalid as public and as private key
        for (const auto& chain : {ChainType::MAIN, ChainType::TESTNET, ChainType::REGTEST}) {
            SelectParams(chain);
            destination = DecodeDestination(exp_base58string);
            BOOST_CHECK_MESSAGE(!IsValidDestination(destination), "IsValid pubkey in mainnet:" + strTest);
            privkey = DecodeSecret(exp_base58string);
            BOOST_CHECK_MESSAGE(!privkey.IsValid(), "IsValid privkey in mainnet:" + strTest);
        }
    }
}

// Regression test (compare CoinBlack/blackcoin-more#55): a Base58 address that starts like a Bech32 HRP in some
// case ("Kot" on the main chain, "TKot" and "TQkot" on the testnet) is a Base58 address.
BOOST_AUTO_TEST_CASE(key_io_base58_bech32_hrp_collision)
{
    for (const auto& [chain, address, script] : std::vector<std::tuple<ChainType, std::string, std::string>>{
             {ChainType::MAIN, "Kot1my56EG41UZv3nBQYT8Yp24gMXXfahc", "76a914be1ef72e185f1705b3b33013800e0481b083f8fa88ac"},
             {ChainType::MAIN, "KoTJkAA1eJZn6hV7K4pQ4fgS8QgoEqqNaV", "76a914b972bb39fd878b1c95f1b04317a90af7b22bc7d688ac"},
             {ChainType::TESTNET, "TKotW393213pjYM8BpSLUENo8NMan8ePcZ", "a9146bee12236649b7081f7a8a8cb5e8a8c01c767ac887"},
             {ChainType::TESTNET, "TKoTGFtaqk7nSX62P9q3uJ9VXXzNxBpG7f", "a9146bd900ea3fbf7e130ee98c17eb130462c2e8fa3387"},
             {ChainType::TESTNET, "TQkotKotiaKotiaKotiaKotiaKotgoeuVe", "a914a231994f3ba9b20e0dc1daf113d838691419482687"},
             {ChainType::TESTNET, "TQKoTKotiaKotiaKotiaKotiaKotj9Wjqk", "a9149d76d70af6de96b42555fb4e2d2982d016d11ea787"},
             {ChainType::TESTNET, "TqkotKotiaKotiaKotiaKotiaKotiuz4jw", "76a914b46cbe535fd2b662086306d3432baa20a38856bf88ac"},
             {ChainType::TESTNET, "TqKoTKotiaKotiaKotiaKotiaKotkm3JZr", "76a914afb1fc0f1b079b081ff727305c7cf487a6402d4088ac"},
         }) {
        SelectParams(chain);
        BOOST_CHECK(ToLower(address).starts_with(Params().Bech32HRP()) || ToLower(address).starts_with(Params().P2MRHRP()));
        const CTxDestination dest{DecodeDestination(address)};
        BOOST_CHECK(IsValidDestination(dest));
        BOOST_CHECK_EQUAL(EncodeDestination(dest), address);
        BOOST_CHECK_EQUAL(HexStr(GetScriptForDestination(dest)), script);
    }

    // The Bech32 addresses still work, in one case only
    SelectParams(ChainType::REGTEST);
    const WitnessV0KeyHash wv0{uint160{ParseHex("ae163346fb3dc882322cb33174e2a73acf6caee3")}};
    const std::string bech32_v0{EncodeDestination(wv0)};
    BOOST_CHECK(bech32_v0.starts_with("kotrt1q"));
    BOOST_CHECK(DecodeDestination(bech32_v0) == CTxDestination{wv0});
    BOOST_CHECK(DecodeDestination(ToUpper(bech32_v0)) == CTxDestination{wv0});

    const WitnessV1Taproot wv1{XOnlyPubKey{uint256::ONE}};
    const std::string bech32m_v1{EncodeDestination(wv1)};
    BOOST_CHECK(bech32m_v1.starts_with("kotrt1p"));
    BOOST_CHECK(DecodeDestination(bech32m_v1) == CTxDestination{wv1});
    BOOST_CHECK(DecodeDestination(ToUpper(bech32m_v1)) == CTxDestination{wv1});

    std::string mixed_v0{bech32_v0};
    mixed_v0[0] = 'K';
    BOOST_CHECK(!IsValidDestination(DecodeDestination(mixed_v0)));
}

// Every chain knows all versions. On the main chain wallets do not pay to them before the start, but that is not decided here.
BOOST_AUTO_TEST_CASE(key_io_segwit)
{
    const std::vector<CTxDestination> destinations{
        WitnessV0KeyHash{uint160{ParseHex("ae163346fb3dc882322cb33174e2a73acf6caee3")}},
        WitnessV0ScriptHash{uint256::ONE},
        WitnessV1Taproot{XOnlyPubKey{uint256::ONE}},
        WitnessV2P2MR{uint256::ONE},
    };
    for (const ChainType chain : {ChainType::MAIN, ChainType::TESTNET, ChainType::REGTEST}) {
        SelectParams(chain);
        for (const CTxDestination& dest : destinations) BOOST_CHECK(DecodeDestination(EncodeDestination(dest)) == dest);
    }
}

// Witness version 2 has a beginning of its own, and no other version has it
BOOST_AUTO_TEST_CASE(key_io_p2mr_prefix)
{
    // These bytes give addresses with the characters 0 and l. Base58 does not have them, otherwise the address of
    // another chain could pass for a Base58 address with a wrong checksum.
    const std::vector<unsigned char> program(32, 31);
    for (const auto& [chain, hrp, version, error] : std::vector<std::tuple<ChainType, std::string, int, std::string>>{
             {ChainType::REGTEST, "kotrt", 0, ""},
             {ChainType::REGTEST, "kotrt", 1, ""},
             {ChainType::REGTEST, "qkotrt", 2, ""},
             {ChainType::REGTEST, "kotrt", 2, "Invalid prefix for a Segwit (Bech32) address of version 2 (expected qkotrt, got kotrt)."},
             {ChainType::REGTEST, "qkotrt", 0, "Invalid prefix for a Segwit (Bech32) address of version 0 (expected kotrt, got qkotrt)."},
             {ChainType::REGTEST, "qkotrt", 1, "Invalid prefix for a Segwit (Bech32) address of version 1 (expected kotrt, got qkotrt)."},
             {ChainType::REGTEST, "qkotrt", 3, "Invalid prefix for a Segwit (Bech32) address of version 3 (expected kotrt, got qkotrt)."},
             {ChainType::REGTEST, "qkot", 2, "Invalid or unsupported Segwit (Bech32) or Base58 encoding."},
             {ChainType::TESTNET, "tkot", 1, ""},
             {ChainType::TESTNET, "tqkot", 2, ""},
             {ChainType::TESTNET, "tkot", 2, "Invalid prefix for a Segwit (Bech32) address of version 2 (expected tqkot, got tkot)."},
             {ChainType::MAIN, "kot", 1, ""},
             {ChainType::MAIN, "qkot", 2, ""},
             {ChainType::MAIN, "kot", 2, "Invalid prefix for a Segwit (Bech32) address of version 2 (expected qkot, got kot)."},
             {ChainType::MAIN, "qkotrt", 2, "Invalid or unsupported prefix for Segwit (Bech32) address (expected kot or qkot, got qkotrt)."},
         }) {
        SelectParams(chain);
        std::vector<unsigned char> data{static_cast<unsigned char>(version)};
        ConvertBits<8, 5, true>([&](unsigned char c) { data.push_back(c); }, program.begin(), program.end());
        const std::string address{bech32::Encode(version ? bech32::Encoding::BECH32M : bech32::Encoding::BECH32, hrp, data)};
        for (const std::string& text : {address, ToUpper(address)}) {
            std::string result;
            const CTxDestination dest{DecodeDestination(text, result)};
            BOOST_CHECK_EQUAL(IsValidDestination(dest), error.empty());
            BOOST_CHECK_EQUAL(result, error);
            if (error.empty()) BOOST_CHECK_EQUAL(EncodeDestination(dest), address);
        }
    }
}

// blackcoin: verify DecodeDestination() rejects unknown witness versions (v3..v16) and
// non-32-byte v1 and v2 programs with clear errors, while EncodeDestination()/ExtractDestination()
// still display historical/on-chain unknown-witness scripts and InferDescriptor() falls back
// to a parseable raw(...) descriptor.
BOOST_AUTO_TEST_CASE(key_io_reject_unknown_witness_versions)
{
    SelectParams(ChainType::REGTEST);

    // 1. Witness versions v3..v16 (e.g. v14 kotrt1w..., v15 kotrt10..., v16 kotrt1s...)
    for (unsigned int ver : {3U, 4U, 14U, 15U, 16U}) {
        const std::vector<unsigned char> prog(32, static_cast<unsigned char>(ver));
        const WitnessUnknown wu{ver, prog};
        const CScript spk = GetScriptForDestination(wu);

        // ExtractDestination() + EncodeDestination() must still work for display
        CTxDestination extracted;
        BOOST_REQUIRE(ExtractDestination(spk, extracted));
        BOOST_CHECK(extracted == CTxDestination{wu});
        const std::string encoded = EncodeDestination(extracted);
        BOOST_REQUIRE(!encoded.empty());
        if (ver == 14U) BOOST_CHECK(encoded.rfind("kotrt1w", 0) == 0);
        if (ver == 15U) BOOST_CHECK(encoded.rfind("kotrt10", 0) == 0);
        if (ver == 16U) BOOST_CHECK(encoded.rfind("kotrt1s", 0) == 0);

        // DecodeDestination() must reject with clear version error and empty error_locations
        std::string err;
        std::vector<int> err_locs;
        const CTxDestination decoded = DecodeDestination(encoded, err, &err_locs);
        BOOST_CHECK(!IsValidDestination(decoded));
        BOOST_CHECK_EQUAL(err, strprintf("Unsupported Bech32 witness version %d (only v0, v1 and v2 are known)", ver));
        BOOST_CHECK(err_locs.empty());

        // InferDescriptor() must emit a parseable raw(...) descriptor rather than unparseable addr(...)
        FlatSigningProvider dummy_provider;
        auto inferred = InferDescriptor(spk, dummy_provider);
        BOOST_REQUIRE(inferred);
        const std::string desc_str = inferred->ToString();
        BOOST_CHECK(desc_str.rfind("raw(", 0) == 0);
        std::string parse_err;
        FlatSigningProvider parsed_provider;
        BOOST_CHECK(Parse(desc_str, parsed_provider, parse_err, /*require_checksum=*/true) != nullptr);
    }

    // 2. Non-32-byte v1 and v2 programs (2-byte P2A 51024e73, 40-byte v1)
    for (const auto& [ver, prog] : std::vector<std::pair<unsigned int, std::vector<unsigned char>>>{
             {1, {0x4e, 0x73}},
             {1, std::vector<unsigned char>(40, 0xaa)},
             {2, {0x4e, 0x73}},
             {2, std::vector<unsigned char>(31, 0xaa)},
             {2, std::vector<unsigned char>(33, 0xaa)},
         }) {
        const WitnessUnknown wu{ver, prog};
        const CScript spk = GetScriptForDestination(wu);

        CTxDestination extracted;
        BOOST_REQUIRE(ExtractDestination(spk, extracted));
        const std::string encoded = EncodeDestination(extracted);
        BOOST_REQUIRE(!encoded.empty());

        std::string err;
        std::vector<int> err_locs;
        BOOST_CHECK(!IsValidDestination(DecodeDestination(encoded, err, &err_locs)));
        BOOST_CHECK_EQUAL(err, strprintf("Invalid Bech32 v%d address program size (%d bytes), expected 32", ver, prog.size()));
        BOOST_CHECK(err_locs.empty());

        FlatSigningProvider dummy_provider;
        auto inferred = InferDescriptor(spk, dummy_provider);
        BOOST_REQUIRE(inferred);
        const std::string desc_str = inferred->ToString();
        BOOST_CHECK(desc_str.rfind("raw(", 0) == 0);
        std::string parse_err;
        FlatSigningProvider parsed_provider;
        BOOST_CHECK(Parse(desc_str, parsed_provider, parse_err, /*require_checksum=*/true) != nullptr);
    }

    // 3. Witness version > 16 must retain existing invalid-version error
    {
        std::vector<unsigned char> data5 = {17}; // invalid witness version 17
        const std::vector<unsigned char> prog(20, 0x11);
        ConvertBits<8, 5, true>([&](unsigned char c) { data5.push_back(c); }, prog.begin(), prog.end());
        const std::string v17_addr = bech32::Encode(bech32::Encoding::BECH32M, "kotrt", data5);
        std::string err;
        std::vector<int> err_locs;
        BOOST_CHECK(!IsValidDestination(DecodeDestination(v17_addr, err, &err_locs)));
        BOOST_CHECK_EQUAL(err, "Invalid Bech32 address witness version");
        BOOST_CHECK(err_locs.empty());
    }

    // 4. Valid v0 P2WPKH / P2WSH, v1 32-byte Taproot and v2 32-byte P2MR still decode cleanly
    const WitnessV0KeyHash wv0_pkh{uint160{ParseHex("ae163346fb3dc882322cb33174e2a73acf6caee3")}};
    const WitnessV0ScriptHash wv0_sh{uint256::ONE};
    const WitnessV1Taproot wv1_tr{XOnlyPubKey{uint256::ONE}};
    BOOST_CHECK(DecodeDestination(EncodeDestination(wv0_pkh)) == CTxDestination{wv0_pkh});
    BOOST_CHECK(DecodeDestination(EncodeDestination(wv0_sh)) == CTxDestination{wv0_sh});
    BOOST_CHECK(DecodeDestination(EncodeDestination(wv1_tr)) == CTxDestination{wv1_tr});
    const WitnessV2P2MR wv2{uint256::ONE};
    BOOST_CHECK(EncodeDestination(wv2).starts_with("qkotrt1z"));
    BOOST_CHECK(DecodeDestination(EncodeDestination(wv2)) == CTxDestination{wv2});
    BOOST_CHECK(DecodeDestination(ToUpper(EncodeDestination(wv2))) == CTxDestination{wv2});
}

// A second spelling of addresses that all versions of the Kotia wallet read. The examples are from version 2.0.27.
BOOST_AUTO_TEST_CASE(key_io_cashaddr)
{
    struct Example {
        ChainType chain;
        bool is_script;
        std::string hash;
        std::string base58;
        std::string cashaddr;
    };
    const std::vector<Example> examples{
        {ChainType::MAIN, false, "0000000000000000000000000000000000000000", "KWYkHziFfJKJcwQz8JKfJmXBxCrPkUrNjU", "kotia:qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqzdvdh3zy"},
        {ChainType::MAIN, true, "0000000000000000000000000000000000000000", "K7D9JtQxx7rRoWGu6szLpeFQKhbSzyUbC8", "kotia:pqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqq4g3zsjee"},
        {ChainType::MAIN, false, "ffffffffffffffffffffffffffffffffffffffff", "KutMH71YNUnBSNZ59ieyntnyai7LPjYmCa", "kotia:qrlllllllllllllllllllllllllllllllul696c3vh"},
        {ChainType::MAIN, true, "ffffffffffffffffffffffffffffffffffffffff", "KWYkHziFfJKJcwQz8JKfJmXBxCrPhWv5xk", "kotia:prllllllllllllllllllllllllllllllluglc4ljh2"},
        {ChainType::MAIN, false, "142ba7d1d5c49f01a983f8aecb213f9cc7077147", "KYPQ75Bb8Y6AXDe67wUZxuDHFGYWP2Vqmx", "kotia:qq2zhf736hzf7qdfs0u2ajep87wvwpm3gu5uspt2nh"},
        {ChainType::MAIN, true, "142ba7d1d5c49f01a983f8aecb213f9cc7077147", "K93o7xtJRMdHhnW16X9FUmwVcmHZdsJCzJ", "kotia:pq2zhf736hzf7qdfs0u2ajep87wvwpm3guredwvfg2"},
        {ChainType::TESTNET, false, "c6ae4bdc72e7a809f7c667abcea1688080cceb89", "TsRLaUJPT38qz65eGbU7V1x4sNGZUqBdw8", "kottest:qrr2uj7uwtn6sz0hcen6hn4pdzqgpn8t3yms4w2shw"},
        {ChainType::TESTNET, true, "c6ae4bdc72e7a809f7c667abcea1688080cceb89", "TU5jbN16jrfyAewZFB8nztgHEs1ckFzLUx", "kottest:prr2uj7uwtn6sz0hcen6hn4pdzqgpn8t3yv4gpdnvn"},
        {ChainType::REGTEST, false, "e83a128f8d62ece3224f3bbfd0db6fc06e8ee43a", "TvUiKcwZpFJ86E6FwNVBAbdCS43uatuQax", "kotreg:qr5r5y50343wecezfuaml5xmdlqxarhy8geqxmxyeg"},
        {ChainType::REGTEST, true, "e83a128f8d62ece3224f3bbfd0db6fc06e8ee43a", "TX97LWeH74qFGnxAux9rgUMQoYnxvPU9Sv", "kotreg:pr5r5y50343wecezfuaml5xmdlqxarhy8gw9m5p8z4"},
    };
    for (const Example& example : examples) {
        SelectParams(example.chain);
        const uint160 hash{ParseHex(example.hash)};
        const CTxDestination expected{example.is_script ? CTxDestination{ScriptHash{hash}} : CTxDestination{PKHash{hash}}};
        BOOST_CHECK(DecodeDestination(example.base58) == expected);
        BOOST_CHECK(DecodeDestination(example.cashaddr) == expected);
        BOOST_CHECK(DecodeDestination(ToUpper(example.cashaddr)) == expected);
        const size_t colon{example.cashaddr.find(':')};
        BOOST_CHECK(DecodeDestination(example.cashaddr.substr(colon + 1)) == expected);
        // The wallet itself writes addresses in Base58
        BOOST_CHECK_EQUAL(EncodeDestination(expected), example.base58);

        // Any other character makes the checksum wrong
        for (size_t i = 0; i < example.cashaddr.size(); ++i) {
            for (const char c : std::string{"qpl7:1Q"}) {
                std::string changed{example.cashaddr};
                if (changed[i] == c) continue;
                changed[i] = c;
                BOOST_CHECK_MESSAGE(!IsValidDestinationString(changed), changed);
            }
        }
        // Lower and upper case are mixed, or something is missing or too much
        for (const std::string& changed : {ToUpper(example.cashaddr.substr(0, colon)) + example.cashaddr.substr(colon),
                                           example.cashaddr + "q", example.cashaddr.substr(0, example.cashaddr.size() - 1),
                                           example.cashaddr.substr(colon), "q" + example.cashaddr, " " + example.cashaddr,
                                           example.cashaddr.substr(0, colon + 1)}) {
            BOOST_CHECK_MESSAGE(!IsValidDestinationString(changed), changed);
        }
        std::string error;
        BOOST_CHECK(!IsValidDestination(DecodeDestination(example.cashaddr + "q", error)));
        BOOST_CHECK_EQUAL(error, "Invalid length, character or checksum of the address after \"" + example.cashaddr.substr(0, colon + 1) + "\"");
        // Addresses of another chain
        for (const Example& other : examples) {
            BOOST_CHECK_EQUAL(IsValidDestinationString(other.cashaddr), other.chain == example.chain);
        }
    }
    SelectParams(ChainType::REGTEST);
    // The checksum is right, but the hash has another length, the type is unknown or the unused bits are not zero
    for (const std::string invalid : {"kotreg:zr5r5y50343wecezfuaml5xmdlqxarhy8g7249gzxm",
                                      "kotreg:sr5r5y50343wecezfuaml5xmdlqxarhy8ggznadaha",
                                      "kotreg:q85r5y50343wecezfuaml5xmdlqxarhy8gker7pjyg",
                                      "kotreg:qr5r5y50343wecezfuaml5xmdlqxarhy8f2rlsl82f",
                                      "kotreg:qr5r5y50343wecezfuaml5xmdlqxarhy82kxadazk2",
                                      "kotreg:q05r5y50343wecezfuaml5xmdlqxarhy8t5r5y50343wecezfuam7p2jyzspj",
                                      "kotreg:qr5r5y50343wecezfuaml5xmdlqxarhyc4hkwhq2",
                                      "kotreg:lgfh7w3v",
                                      "kotreg:qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqglvm2eyq",
                                      "kotreg:qqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqqwjvjs2jt"}) {
        BOOST_CHECK_MESSAGE(!IsValidDestinationString(invalid), invalid);
    }
    SelectParams(ChainType::MAIN);
}

BOOST_AUTO_TEST_SUITE_END()
