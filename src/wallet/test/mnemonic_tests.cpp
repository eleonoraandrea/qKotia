// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/sha256.h>
#include <key_io.h>
#include <test/util/random.h>
#include <test/util/setup_common.h>
#include <util/bip32.h>
#include <util/strencodings.h>
#include <util/translation.h>
#include <wallet/context.h>
#include <wallet/mnemonic.h>
#include <wallet/pqscriptpubkeyman.h>
#include <wallet/test/util.h>
#include <wallet/wallet.h>

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <set>

namespace wallet {
namespace {
const std::string WORDS{"abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about"};
constexpr uint32_t HARDENED{0x80000000};

mnemonic::SecureBytes ToEntropy(const std::string& words)
{
    mnemonic::SecureBytes entropy;
    bilingual_str error;
    BOOST_REQUIRE_MESSAGE(mnemonic::WordsToEntropy(SecureString(words.begin(), words.end()), entropy, error), error.original);
    return entropy;
}

std::string WordsError(const std::string& words)
{
    mnemonic::SecureBytes entropy;
    bilingual_str error;
    BOOST_CHECK(!mnemonic::WordsToEntropy(SecureString(words.begin(), words.end()), entropy, error));
    BOOST_CHECK(entropy.empty());
    return error.original;
}

CExtKey MasterKey()
{
    CExtKey key;
    BOOST_REQUIRE(mnemonic::GetMasterKey(ToEntropy(WORDS), key));
    return key;
}

//! What the words lead to, without any wallet
CTxDestination Destination(OutputType type, unsigned int coin_type, bool internal, unsigned int index)
{
    CExtKey parent, key;
    KeyOriginInfo origin;
    if (IsPQOutputType(type)) {
        CPQKey pq_key;
        std::vector<unsigned char> pubkey;
        BOOST_REQUIRE(mnemonic::DerivePQChainKey(MasterKey(), type, coin_type, internal, parent, origin));
        BOOST_REQUIRE(mnemonic::DerivePQKey(parent, index, pq_key) && pq_key.GetPubKey(pubkey));
        if (type == OutputType::PQ_SEGWIT) return GetP2MRForKey(pubkey);
        return PQKeyHash(GetPQKeyID(pubkey));
    }
    BOOST_REQUIRE(mnemonic::DeriveAccountKey(MasterKey(), type, coin_type, parent, origin));
    BOOST_REQUIRE(parent.Derive(key, internal) && key.Derive(key, index));
    if (type == OutputType::BECH32M) {
        // As in BIP86, without scripts
        return WitnessV1Taproot{XOnlyPubKey{key.key.GetPubKey()}.CreateTapTweak(nullptr)->first};
    }
    return GetDestinationForKey(key.key.GetPubKey(), type);
}

std::string Address(OutputType type, unsigned int coin_type, bool internal, unsigned int index)
{
    return EncodeDestination(Destination(type, coin_type, internal, index));
}

/** Whether these bytes are anywhere in the wallet file */
bool FileContains(CWallet& wallet, Span<const unsigned char> bytes)
{
    const auto needle{MakeByteSpan(bytes)};
    for (const auto& [key, value] : GetMockableDatabase(wallet).m_records) {
        for (const SerializeData& data : {key, value}) {
            if (std::search(data.begin(), data.end(), needle.begin(), needle.end()) != data.end()) return true;
        }
    }
    return false;
}

std::shared_ptr<CWallet> NewWallet(interfaces::Chain* chain, bool restored, const std::string& words = WORDS)
{
    auto wallet{std::make_shared<CWallet>(chain, "", CreateMockableWalletDatabase())};
    wallet->SetMinVersion(FEATURE_LATEST);
    wallet->InitWalletFlags(WALLET_FLAG_DESCRIPTORS | WALLET_FLAG_BLANK_WALLET);
    BOOST_REQUIRE(wallet->SetupMnemonic(ToEntropy(words), restored));
    return wallet;
}

/** Opens a copy of the file of this wallet */
std::shared_ptr<CWallet> Reload(CWallet& wallet, DBErrors expected = DBErrors::LOAD_OK)
{
    auto copy{std::make_shared<CWallet>(/*chain=*/nullptr, "", DuplicateMockDatabase(wallet.GetDatabase()))};
    BOOST_CHECK_EQUAL(copy->LoadWallet(), expected);
    return copy;
}

std::string NewAddress(CWallet& wallet, OutputType type)
{
    return EncodeDestination(*Assert(wallet.GetNewDestination(type, "")));
}

std::string ChangeAddress(CWallet& wallet, OutputType type)
{
    return EncodeDestination(*Assert(wallet.GetNewChangeDestination(type)));
}
} // namespace

BOOST_AUTO_TEST_SUITE(mnemonic_tests)

BOOST_FIXTURE_TEST_CASE(words, BasicTestingSetup)
{
    // From the test vectors of BIP39
    for (const auto& [entropy_hex, words] : std::vector<std::pair<std::string, std::string>>{
             {"00000000000000000000000000000000", WORDS},
             {"7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f", "legal winner thank year wave sausage worth useful legal winner thank yellow"},
             {"80808080808080808080808080808080", "letter advice cage absurd amount doctor acoustic avoid letter advice cage above"},
             {"ffffffffffffffffffffffffffffffff", "zoo zoo zoo zoo zoo zoo zoo zoo zoo zoo zoo wrong"},
             {"9e885d952ad362caeb4efe34a8e91bd2", "ozone drill grab fiber curtain grace pudding thank cruise elder eight picnic"},
             {"c0ba5a8e914111210f2bd131f3d5e08d", "scheme spot photo card baby mountain device kick cradle pact join borrow"},
             {"23db8160a31d3e0dca3688ed941adbf3", "cat swing flag economy stadium alone churn speed unique patch report train"},
             {"f30f8c1da665478f49b001d94c5fc452", "vessel ladder alter error federal sibling chat ability sun glass valve picture"},
         }) {
        const auto entropy{ToEntropy(words)};
        BOOST_CHECK_EQUAL(HexStr(entropy), entropy_hex);
        SecureString again;
        BOOST_CHECK(mnemonic::EntropyToWords(entropy, again));
        BOOST_CHECK_EQUAL(std::string(again.begin(), again.end()), words);
    }

    mnemonic::SecureBytes seed;
    mnemonic::WordsToSeed(SecureString(WORDS.begin(), WORDS.end()), seed);
    BOOST_CHECK_EQUAL(HexStr(seed), "5eb00bbddcf069084889a8ab9155568165f5c453ccb85e70811aaed6f6da5fc19a5ac40b389cd370d086206dec8aa6c43daea6690f20ad3d8d48b2d2ce9e38e4");

    // Every word is found at its place
    for (unsigned int i = 0; i < mnemonic::WORD_COUNT; ++i) BOOST_CHECK_EQUAL(mnemonic::FindWord(mnemonic::GetWord(i)), int(i));
    BOOST_CHECK_EQUAL(mnemonic::FindWord("bitcoin"), -1);
    BOOST_CHECK(!mnemonic::GetWord(mnemonic::WORD_COUNT));

    // People type them like this
    BOOST_CHECK_EQUAL(HexStr(ToEntropy("  Legal\twinner thank\n\nYEAR wave sausage worth useful legal winner thank yellow \r\n")), "7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f7f");

    BOOST_CHECK_EQUAL(WordsError("legal winner thank year wave sausage worth useful legal winner thank yelow"), "Word 12 is not in the word list. Check its spelling.");
    BOOST_CHECK_EQUAL(WordsError("legal winner thank year wave sausage worth useful legal winner yellow thank"), "These words do not belong together. Check every word and the order.");
    BOOST_CHECK_EQUAL(WordsError(""), "0 words entered. A wallet has 12 words.");
    BOOST_CHECK_EQUAL(WordsError("legal winner thank year wave sausage worth useful legal winner thank"), "11 words entered. A wallet has 12 words.");
    BOOST_CHECK_EQUAL(WordsError("letter advice cage absurd amount doctor acoustic avoid letter advice cage absurd amount doctor acoustic avoid letter advice cage absurd amount doctor acoustic bless"), "24 words entered. A wallet has 12 words.");
    SecureString none;
    BOOST_CHECK(!mnemonic::EntropyToWords(mnemonic::SecureBytes(32), none));
}

// Other programs have to find the same addresses. These come from an independent implementation.
BOOST_FIXTURE_TEST_CASE(paths, BasicTestingSetup)
{
    BOOST_CHECK_EQUAL(Address(OutputType::LEGACY, 10, false, 0), "KfL5ovW2RTWdrEbquFdzVPCEDyrHgZ8ivB");
    BOOST_CHECK_EQUAL(Address(OutputType::P2SH_SEGWIT, 10, false, 0), "KMmHRo6xCsJMSP57ZfBkqzkJ4JAoREM35a");
    BOOST_CHECK_EQUAL(Address(OutputType::BECH32, 10, false, 0), "kot1ql27pg0ttv2pvdcqe06dw220epn5yxj64a92t9w");
    BOOST_CHECK_EQUAL(Address(OutputType::BECH32M, 10, false, 0), "kot1ppl7kwghetjyxgt5kerr8x0y5m50m4yazkfd5zmq0k9wtugaa23dqc55ugs");
    BOOST_CHECK_EQUAL(Address(OutputType::PQ_LEGACY, 10, false, 0), "QRJVdHw5wrm4u4c3Ydo9pNVs7TKjhaNcCT");
    BOOST_CHECK_EQUAL(Address(OutputType::PQ_SEGWIT, 10, false, 0), "qkot1zatszj097mjr6dh7wzga526qdpk5xy3hxhh7awtwhsr037mag2yzs7kj37p");

    for (const auto& [type, coin_type, internal, index, pubkey_hash] : std::vector<std::tuple<OutputType, unsigned int, bool, unsigned int, std::string>>{
             {OutputType::PQ_LEGACY, 10, false, 0, "f9ba2a10acd1e53d62a84d3b379b8334b1e300a92871d8cfac720c8f42e7c559"},
             {OutputType::PQ_LEGACY, 10, false, 1, "d3db8e5ef8e1db1396dcecfd2f2998b1a49d2be85adb920a8673eeac9dff4f4d"},
             {OutputType::PQ_LEGACY, 10, true, 0, "9ec4e017b7ba374ae552a5fa2abf903ed01c60c5cf3852ae9a9165984dd5e4e8"},
             {OutputType::PQ_LEGACY, 1, false, 0, "8fc177dd8cbcdb1c23ef0e53db55fc3cffb289a709b56639bd59fac14324848d"},
             {OutputType::PQ_SEGWIT, 10, false, 0, "97842a64bafb1403e59a5dbab80230505e8d43c0ef3f157fd6743eef21da6a4c"},
             {OutputType::PQ_SEGWIT, 10, false, 1, "72e9a302278636db094d538d733628080c19a26ecbcc5bcab517ba5c866c23f6"},
             {OutputType::PQ_SEGWIT, 1, false, 0, "3e2d4cf8940c7527a78c15fea8f2fe5e750288bb2fa46fa8311a70fbe9c4348e"},
         }) {
        CExtKey chain_key;
        KeyOriginInfo origin;
        BOOST_REQUIRE(mnemonic::DerivePQChainKey(MasterKey(), type, coin_type, internal, chain_key, origin));
        const uint32_t purpose{type == OutputType::PQ_LEGACY ? 204U : 360U};
        const std::vector<uint32_t> path{purpose | HARDENED, coin_type | HARDENED, 0 | HARDENED, uint32_t{internal} | HARDENED};
        BOOST_CHECK(origin.path == path);
        BOOST_CHECK_EQUAL(HexStr(origin.fingerprint), "73c5da0a");
        CPQKey key;
        std::vector<unsigned char> pubkey, hash(CSHA256::OUTPUT_SIZE);
        BOOST_REQUIRE(mnemonic::DerivePQKey(chain_key, index, key) && key.GetPubKey(pubkey));
        CSHA256().Write(pubkey.data(), pubkey.size()).Finalize(hash.data());
        BOOST_CHECK_EQUAL(HexStr(hash), pubkey_hash);
    }

    // No step without hardening, and no other kinds
    CExtKey key;
    KeyOriginInfo origin;
    CPQKey pq_key;
    BOOST_CHECK(!mnemonic::DerivePQKey(MasterKey(), HARDENED, pq_key));
    BOOST_CHECK(!mnemonic::DerivePQChainKey(MasterKey(), OutputType::LEGACY, 10, false, key, origin));
    BOOST_CHECK(!mnemonic::DeriveAccountKey(MasterKey(), OutputType::PQ_LEGACY, 10, key, origin));
    BOOST_CHECK(!mnemonic::DeriveAccountKey(MasterKey(), OutputType::UNKNOWN, 10, key, origin));
}

BOOST_FIXTURE_TEST_CASE(wallet_addresses, TestingSetup)
{
    // Main chain: until the start, the wallet gives out only addresses that every node protects
    const auto wallet{NewWallet(m_node.chain.get(), /*restored=*/false)};
    BOOST_CHECK(wallet->HaveMnemonic());
    BOOST_CHECK(!wallet->IsWalletFlagSet(WALLET_FLAG_BLANK_WALLET));
    BOOST_CHECK(!wallet->GetMnemonicState().restored && !wallet->GetMnemonicState().scan_needed);
    BOOST_CHECK_EQUAL(wallet->GetAllScriptPubKeyMans().size(), 12U);
    for (unsigned int i = 0; i < 3; ++i) {
        BOOST_CHECK_EQUAL(NewAddress(*wallet, OutputType::LEGACY), Address(OutputType::LEGACY, 10, false, i));
        BOOST_CHECK_EQUAL(ChangeAddress(*wallet, OutputType::LEGACY), Address(OutputType::LEGACY, 10, true, i));
        // The change of coins on Q addresses needs new ones at any time
        BOOST_CHECK_EQUAL(ChangeAddress(*wallet, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 10, true, i));
    }
    for (const OutputType type : {OutputType::P2SH_SEGWIT, OutputType::BECH32, OutputType::BECH32M, OutputType::PQ_LEGACY, OutputType::PQ_SEGWIT}) {
        BOOST_CHECK_EQUAL(util::ErrorString(wallet->GetNewDestination(type, "")).original, "Quantum Q, SegWit and Taproot addresses can not be used before most of the network protects the coins on them. At least 750 of the last 1000 staked blocks have to come from nodes that do.");
        BOOST_CHECK_EQUAL(wallet->GetNewChangeDestination(type).has_value(), type == OutputType::PQ_LEGACY);
        // It is prepared for them all the same
        LOCK(wallet->cs_wallet);
        for (const bool internal : {false, true}) {
            BOOST_CHECK_EQUAL(wallet->IsMine(Destination(type, 10, internal, 19)), ISMINE_SPENDABLE);
        }
    }

    // A wallet without a chain does not know whether it has started, so it gives out all of them
    const auto offline{NewWallet(/*chain=*/nullptr, /*restored=*/false)};
    for (unsigned int i = 0; i < 3; ++i) {
        for (const OutputType type : {OutputType::LEGACY, OutputType::P2SH_SEGWIT, OutputType::BECH32, OutputType::BECH32M, OutputType::PQ_LEGACY, OutputType::PQ_SEGWIT}) {
            BOOST_CHECK_EQUAL(NewAddress(*offline, type), Address(type, 10, false, i));
            BOOST_CHECK_EQUAL(ChangeAddress(*offline, type), Address(type, 10, true, i));
        }
    }

    // The paths are known
    LOCK(wallet->cs_wallet);
    const CTxDestination dest{Destination(OutputType::PQ_LEGACY, 10, true, 2)};
    const CScript script{GetScriptForDestination(dest)};
    const auto managers{wallet->GetScriptPubKeyMans(script)};
    BOOST_REQUIRE_EQUAL(managers.size(), 1U);
    BOOST_CHECK(*wallet->IsInternalScriptPubKeyMan(*managers.begin()));
    const auto metadata{(*managers.begin())->GetMetadata(dest)};
    BOOST_REQUIRE(metadata && metadata->has_key_origin);
    BOOST_CHECK_EQUAL(WriteHDKeypath(metadata->key_origin.path), "m/204h/10h/0h/1h/2h");
    BOOST_CHECK_EQUAL(HexStr(metadata->key_origin.fingerprint), "73c5da0a");

    // Words belong only into a new wallet
    BOOST_CHECK(!wallet->SetupMnemonic(ToEntropy(WORDS), false));
    CWallet legacy(m_node.chain.get(), "", CreateMockableWalletDatabase());
    BOOST_CHECK(!legacy.SetupMnemonic(ToEntropy(WORDS), false));
}

BOOST_FIXTURE_TEST_CASE(wallet_reload, RegTestingSetup)
{
    const auto wallet{NewWallet(m_node.chain.get(), /*restored=*/false)};
    for (int i = 0; i < 5; ++i) NewAddress(*wallet, OutputType::PQ_LEGACY);
    ChangeAddress(*wallet, OutputType::PQ_LEGACY);

    auto copy{Reload(*wallet)};
    BOOST_CHECK(copy->HaveMnemonic());
    BOOST_CHECK_EQUAL(copy->GetAllScriptPubKeyMans().size(), 12U);
    BOOST_CHECK_EQUAL(NewAddress(*copy, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, false, 5));
    BOOST_CHECK_EQUAL(ChangeAddress(*copy, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, true, 1));
    BOOST_CHECK_EQUAL(NewAddress(*copy, OutputType::LEGACY), Address(OutputType::LEGACY, 1, false, 0));
    mnemonic::SecureBytes entropy;
    BOOST_CHECK(copy->GetMnemonic(entropy));
    BOOST_CHECK(entropy == ToEntropy(WORDS));

    // Lost or damaged public keys are made again
    auto& records{GetMockableDatabase(*wallet).m_records};
    const size_t records_before{records.size()};
    size_t position{0};
    for (auto it = records.begin(); it != records.end();) {
        std::string type;
        DataStream(it->first) >> type;
        if (type != DBKeys::PQ_CHAIN_PUBKEY) {
            ++it;
        } else if (++position == 10) {
            it = records.erase(it);
        } else {
            if (position == 150) it->second.at(100) ^= std::byte{1};
            ++it;
        }
    }
    BOOST_CHECK_EQUAL(records.size(), records_before - 1);
    copy = Reload(*wallet, DBErrors::NONCRITICAL_ERROR);
    BOOST_CHECK(copy->TopUpKeyPool());
    for (unsigned int i = 5; i < 120; ++i) BOOST_REQUIRE_EQUAL(NewAddress(*copy, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, false, i));
    BOOST_CHECK_EQUAL(Reload(*copy)->GetAllScriptPubKeyMans().size(), 12U);

    // Without its words, a wallet still has its keys
    BOOST_CHECK_EQUAL(std::erase_if(records, [](const auto& record) {
        std::string type;
        DataStream(record.first) >> type;
        return type == DBKeys::MNEMONIC;
    }), 1U);
    copy = Reload(*wallet, DBErrors::NONCRITICAL_ERROR);
    BOOST_CHECK(!copy->GetMnemonic(entropy));
    BOOST_CHECK_EQUAL(NewAddress(*copy, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, false, 5));
}

BOOST_FIXTURE_TEST_CASE(wallet_secrets, RegTestingSetup)
{
    const auto wallet{NewWallet(m_node.chain.get(), /*restored=*/false)};
    const mnemonic::SecureBytes entropy{ToEntropy(WORDS)};
    const CExtKey master_key{MasterKey()};

    // The public keys of the root and of the parents of the Q keys would tell a quantum computer all Q keys
    std::vector<CExtKey> parents{master_key};
    CExtKey account_key, chain_key;
    KeyOriginInfo origin;
    for (const OutputType type : PQ_OUTPUT_TYPES) {
        for (const bool internal : {false, true}) {
            BOOST_REQUIRE(mnemonic::DerivePQChainKey(master_key, type, 1, internal, chain_key, origin));
            parents.push_back(chain_key);
        }
    }
    BOOST_REQUIRE(mnemonic::DeriveAccountKey(master_key, OutputType::LEGACY, 1, account_key, origin));
    const auto check_public_keys{[&] {
        for (const CExtKey& parent : parents) {
            const CPubKey pubkey{parent.key.GetPubKey()};
            BOOST_CHECK(!FileContains(*wallet, pubkey));
            BOOST_CHECK(!FileContains(*wallet, UCharSpanCast(MakeByteSpan(EncodeExtPubKey(parent.Neuter())))));
            BOOST_CHECK(!FileContains(*wallet, Span{pubkey}.subspan(1)));
        }
        BOOST_CHECK(FileContains(*wallet, UCharSpanCast(MakeByteSpan(EncodeExtPubKey(account_key.Neuter())))));
    }};
    const auto has_secrets{[&] {
        int found{FileContains(*wallet, entropy)};
        for (const CExtKey& parent : parents) found += FileContains(*wallet, UCharSpanCast(Span{parent.key}));
        return found + FileContains(*wallet, UCharSpanCast(Span{account_key.key}));
    }};
    check_public_keys();
    BOOST_CHECK_EQUAL(has_secrets(), 6); // all but the key of the root

    const std::string first{NewAddress(*wallet, OutputType::PQ_LEGACY)};
    BOOST_REQUIRE(wallet->EncryptWallet("passphrase"));
    check_public_keys();
    BOOST_CHECK_EQUAL(has_secrets(), 0);

    // No other keys: the words stay valid
    BOOST_CHECK_EQUAL(wallet->GetAllScriptPubKeyMans().size(), 12U);
    BOOST_CHECK_EQUAL(NewAddress(*wallet, OutputType::LEGACY), Address(OutputType::LEGACY, 1, false, 0));

    // While the wallet is locked, there are only the prepared Q addresses. The first one was used, and one more made for it.
    mnemonic::SecureBytes read;
    for (auto locked : {wallet, Reload(*wallet)}) {
        BOOST_CHECK(locked->IsLocked());
        BOOST_CHECK(!locked->GetMnemonic(read));
        BOOST_CHECK(!locked->Unlock("wrong"));
        for (unsigned int i = 1; i <= DEFAULT_PQ_KEYPOOL_SIZE; ++i) BOOST_REQUIRE_EQUAL(NewAddress(*locked, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, false, i));
        BOOST_CHECK_EQUAL(util::ErrorString(locked->GetNewDestination(OutputType::PQ_LEGACY, "")).original, "Error: All prepared Q addresses are used. Unlock the wallet to make new ones.");
        BOOST_CHECK(locked->Unlock("passphrase"));
        BOOST_CHECK(locked->GetMnemonic(read));
        BOOST_CHECK(read == entropy);
        BOOST_CHECK(locked->Lock());
        BOOST_CHECK_EQUAL(NewAddress(*locked, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, false, DEFAULT_PQ_KEYPOOL_SIZE + 1));
    }

    // A wallet that was encrypted before it got its words
    CWallet encrypted(m_node.chain.get(), "", CreateMockableWalletDatabase());
    encrypted.InitWalletFlags(WALLET_FLAG_DESCRIPTORS | WALLET_FLAG_BLANK_WALLET);
    BOOST_REQUIRE(encrypted.EncryptWallet("passphrase"));
    BOOST_CHECK(!encrypted.SetupMnemonic(entropy, false)); // locked
    BOOST_REQUIRE(encrypted.Unlock("passphrase"));
    BOOST_REQUIRE(encrypted.SetupMnemonic(entropy, false));
    BOOST_CHECK(!FileContains(encrypted, entropy));
    for (const CExtKey& parent : parents) BOOST_CHECK(!FileContains(encrypted, UCharSpanCast(Span{parent.key})));
    encrypted.Lock();
    BOOST_CHECK_EQUAL(NewAddress(encrypted, OutputType::PQ_LEGACY), first);
}

BOOST_FIXTURE_TEST_CASE(wallet_lookahead, RegTestingSetup)
{
    // Only a restored wallet looks far ahead for Q addresses
    const auto known{[](CWallet& wallet, OutputType type, bool internal, unsigned int index) {
        LOCK(wallet.cs_wallet);
        return wallet.IsMine(Destination(type, 1, internal, index)) == ISMINE_SPENDABLE;
    }};
    const auto created{NewWallet(m_node.chain.get(), /*restored=*/false)}, restored{NewWallet(m_node.chain.get(), /*restored=*/true)};
    BOOST_CHECK(restored->GetMnemonicState().restored && restored->GetMnemonicState().scan_needed);
    BOOST_CHECK_EQUAL(restored->GetBirthTime(), 1);
    for (const bool internal : {false, true}) {
        for (const OutputType type : {OutputType::PQ_LEGACY, OutputType::PQ_SEGWIT}) {
            BOOST_CHECK(known(*created, type, internal, DEFAULT_PQ_KEYPOOL_SIZE - 1));
            BOOST_CHECK(!known(*created, type, internal, DEFAULT_PQ_KEYPOOL_SIZE));
            BOOST_CHECK(known(*restored, type, internal, MNEMONIC_RESTORE_LOOKAHEAD - 1));
            BOOST_CHECK(!known(*restored, type, internal, MNEMONIC_RESTORE_LOOKAHEAD));
        }
        BOOST_CHECK(known(*restored, OutputType::LEGACY, internal, MNEMONIC_RESTORE_LOOKAHEAD - 1));
    }

    // A payment to a later address: all up to this one were used elsewhere
    const auto pay{[&](CWallet& wallet, unsigned int index) {
        CMutableTransaction tx;
        tx.vin.emplace_back(Txid::FromUint256(InsecureRand256()), 0);
        tx.vout.emplace_back(COIN, GetScriptForDestination(Destination(OutputType::PQ_LEGACY, 1, false, index)));
        LOCK(wallet.cs_wallet);
        wallet.transactionAddedToMempool(MakeTransactionRef(tx));
    }};
    pay(*created, 30);
    BOOST_CHECK(known(*created, OutputType::PQ_LEGACY, false, 30 + DEFAULT_PQ_KEYPOOL_SIZE));
    BOOST_CHECK(!known(*created, OutputType::PQ_LEGACY, false, 31 + DEFAULT_PQ_KEYPOOL_SIZE));
    BOOST_CHECK_EQUAL(NewAddress(*created, OutputType::PQ_LEGACY), Address(OutputType::PQ_LEGACY, 1, false, 31));
    {
        // They are shown as addresses of the wallet
        LOCK(created->cs_wallet);
        BOOST_CHECK(created->FindAddressBookEntry(Destination(OutputType::PQ_LEGACY, 1, false, 0)));
        BOOST_CHECK(created->FindAddressBookEntry(Destination(OutputType::PQ_LEGACY, 1, false, 30)));
    }

    // A locked wallet can not make more. It remembers when they might not be enough.
    BOOST_REQUIRE(created->EncryptWallet("passphrase"));
    pay(*created, 111); // the last one is 131
    BOOST_CHECK(!created->GetMnemonicState().scan_needed);
    pay(*created, 112);
    BOOST_CHECK(created->GetMnemonicState().scan_needed);
    BOOST_CHECK(Reload(*created)->GetMnemonicState().scan_needed);
    BOOST_CHECK(!known(*created, OutputType::PQ_LEGACY, false, 132));
    BOOST_REQUIRE(created->Unlock("passphrase"));
    BOOST_CHECK(known(*created, OutputType::PQ_LEGACY, false, 212));
}

BOOST_AUTO_TEST_SUITE_END()
} // namespace wallet
