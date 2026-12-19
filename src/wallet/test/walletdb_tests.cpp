// Copyright (c) 2017 The Bitcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/test_bitcoin.h"
#include "random.h"
#include "fs.h"
#include "hash.h"
#include "pqkey.h"

#include "wallet/wallet.h"
#include "wallet/walletdb.h"
#include "wallet/crypter.h"

#include <boost/test/unit_test.hpp>

namespace {
class PQWallet : public CWallet
{
public:
    using CCryptoKeyStore::Unlock;
};

struct WalletDBTestingSetup : public TestingSetup
{
    WalletDBTestingSetup(const std::string &chainName = CBaseChainParams::MAIN)
    {
        bitdb.MakeMock();
    }

    ~WalletDBTestingSetup()
    {
        bitdb.Flush(true);
        bitdb.Reset();
    }
};

static std::unique_ptr<CWalletDB> TmpDB(const fs::path &pathTemp, const std::string &testname)
{
    fs::path dir = pathTemp / testname;
    BOOST_CHECK_MESSAGE(fs::create_directory(dir),
                        "Unable to create a directory for test " + testname);
    fs::path path = dir / strprintf("testwallet%i", static_cast<int>(insecure_rand() % 1000000));
    return std::unique_ptr<CWalletDB>(new CWalletDB(path.string(), "cr+"));
}

static std::unique_ptr<PQWallet> LoadWallet(CWalletDB *db) {
    std::unique_ptr<PQWallet> wallet(new PQWallet);
    DBErrors res = db->LoadWallet(wallet.get());
    BOOST_CHECK(res == DB_LOAD_OK);
    return wallet;
}

static CPQKey MakePQTestKey()
{
    CPQSeed seed(MLDSA44_SEED_SIZE);
    for (unsigned int i = 0; i < seed.size(); ++i)
        seed[i] = static_cast<unsigned char>(i);

    CPQKey key;
    key.SetSeed(seed);
    return key;
}
}

BOOST_FIXTURE_TEST_SUITE(walletdb_tests, WalletDBTestingSetup);

BOOST_AUTO_TEST_CASE(write_erase_name) {
    auto walletdb = TmpDB(pathTemp, "write_erase_name");

    CTxDestination dst1 = CKeyID(uint160S("c0ffee"));
    CTxDestination dst2 = CKeyID(uint160S("f00d"));

    BOOST_CHECK(walletdb->WriteName(dst1, "name1"));
    BOOST_CHECK(walletdb->WriteName(dst2, "name2"));
    {
        auto w = LoadWallet(walletdb.get());
        BOOST_CHECK_EQUAL(1, w->mapAddressBook.count(dst1));
        BOOST_CHECK_EQUAL("name1", w->mapAddressBook[dst1].name);
        BOOST_CHECK_EQUAL("name2", w->mapAddressBook[dst2].name);
    }

    walletdb->EraseName(dst1);

    {
        auto w = LoadWallet(walletdb.get());
        BOOST_CHECK_EQUAL(0, w->mapAddressBook.count(dst1));
        BOOST_CHECK_EQUAL(1, w->mapAddressBook.count(dst2));
    }
}

BOOST_AUTO_TEST_CASE(write_erase_purpose) {
    auto walletdb = TmpDB(pathTemp, "write_erase_purpose");

    CTxDestination dst1 = CKeyID(uint160S("c0ffee"));
    CTxDestination dst2 = CKeyID(uint160S("f00d"));

    BOOST_CHECK(walletdb->WritePurpose(dst1, "purpose1"));
    BOOST_CHECK(walletdb->WritePurpose(dst2, "purpose2"));
    {
        auto w = LoadWallet(walletdb.get());
        BOOST_CHECK_EQUAL(1, w->mapAddressBook.count(dst1));
        BOOST_CHECK_EQUAL("purpose1", w->mapAddressBook[dst1].purpose);
        BOOST_CHECK_EQUAL("purpose2", w->mapAddressBook[dst2].purpose);
    }

    walletdb->ErasePurpose(dst1);

    {
        auto w = LoadWallet(walletdb.get());
        BOOST_CHECK_EQUAL(0, w->mapAddressBook.count(dst1));
        BOOST_CHECK_EQUAL(1, w->mapAddressBook.count(dst2));
    }
}

BOOST_AUTO_TEST_CASE(write_erase_destdata) {
    auto walletdb = TmpDB(pathTemp, "write_erase_destdata");

    CTxDestination dst1 = CKeyID(uint160S("c0ffee"));
    CTxDestination dst2 = CKeyID(uint160S("f00d"));

    BOOST_CHECK(walletdb->WriteDestData(dst1, "key1", "value1"));
    BOOST_CHECK(walletdb->WriteDestData(dst1, "key2", "value2"));
    BOOST_CHECK(walletdb->WriteDestData(dst2, "key1", "value3"));
    BOOST_CHECK(walletdb->WriteDestData(dst2, "key2", "value4"));
    {
        auto w = LoadWallet(walletdb.get());
        std::string val;
        BOOST_CHECK(w->GetDestData(dst1, "key1", &val));
        BOOST_CHECK_EQUAL("value1", val);
        BOOST_CHECK(w->GetDestData(dst1, "key2", &val));
        BOOST_CHECK_EQUAL("value2", val);
        BOOST_CHECK(w->GetDestData(dst2, "key1", &val));
        BOOST_CHECK_EQUAL("value3", val);
        BOOST_CHECK(w->GetDestData(dst2, "key2", &val));
        BOOST_CHECK_EQUAL("value4", val);
    }

    walletdb->EraseDestData(dst1, "key2");

    {
        auto w = LoadWallet(walletdb.get());
        std::string dummy;
        BOOST_CHECK(w->GetDestData(dst1, "key1", &dummy));
        BOOST_CHECK(!w->GetDestData(dst1, "key2", &dummy));
        BOOST_CHECK(w->GetDestData(dst2, "key1", &dummy));
        BOOST_CHECK(w->GetDestData(dst2, "key2", &dummy));
    }
}

BOOST_AUTO_TEST_CASE(no_dest_fails) {
    auto walletdb = TmpDB(pathTemp, "no_dest_fails");

    CTxDestination dst = CNoDestination{};
    BOOST_CHECK(!walletdb->WriteName(dst, "name"));
    BOOST_CHECK(!walletdb->WritePurpose(dst, "purpose"));
    BOOST_CHECK(!walletdb->WriteDestData(dst, "key", "value"));
}

BOOST_AUTO_TEST_CASE(pq_key_walletdb_round_trip) {
    const fs::path dir = pathTemp / "pq_key_walletdb_round_trip";
    BOOST_REQUIRE(fs::create_directory(dir));
    const std::string walletFile = (dir / "wallet.dat").string();
    {
        CWalletDB createWallet(walletFile, "cr+");
    }

    CPQKey key = MakePQTestKey();
    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    const CPQKeyID keyID = GetPQKeyID(pubkey);

    // Exercise the wallet's normal write path, then load the persisted record
    // into a fresh wallet instance.
    CWallet sourceWallet(walletFile);
    {
        LOCK(sourceWallet.cs_wallet);
        BOOST_REQUIRE(sourceWallet.AddPQKey(key, pubkey));
    }

    CWalletDB walletdb(walletFile, "r+");
    std::unique_ptr<PQWallet> loaded = LoadWallet(&walletdb);
    BOOST_REQUIRE(loaded->HavePQKey(keyID));

    CPQKey restored;
    BOOST_REQUIRE(loaded->GetPQKey(keyID, restored));
    std::vector<unsigned char> restoredPubkey;
    BOOST_REQUIRE(restored.GetPubKey(restoredPubkey));
    BOOST_CHECK_EQUAL_COLLECTIONS(pubkey.begin(), pubkey.end(),
                                  restoredPubkey.begin(), restoredPubkey.end());
}

BOOST_AUTO_TEST_CASE(crypted_pq_key_walletdb_round_trip) {
    auto walletdb = TmpDB(pathTemp, "crypted_pq_key_walletdb_round_trip");

    CPQKey key = MakePQTestKey();
    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    const CPQKeyID keyID = GetPQKeyID(pubkey);

    CKeyingMaterial master(32, 0x42);
    CKeyingMaterial secret(key.GetSeed().begin(), key.GetSeed().end());
    const uint256 ivHash = Hash(pubkey.begin(), pubkey.end());
    std::vector<unsigned char> iv(WALLET_CRYPTO_IV_SIZE);
    memcpy(&iv[0], &ivHash, iv.size());

    CCrypter crypter;
    BOOST_REQUIRE(crypter.SetKey(master, iv));
    std::vector<unsigned char> cryptedSecret;
    BOOST_REQUIRE(crypter.Encrypt(secret, cryptedSecret));
    BOOST_REQUIRE(walletdb->WriteCryptedPQKey(pubkey, cryptedSecret));

    std::unique_ptr<PQWallet> loaded = LoadWallet(walletdb.get());
    BOOST_CHECK(loaded->IsCrypted());
    BOOST_CHECK(loaded->IsLocked());
    BOOST_REQUIRE(loaded->HavePQKey(keyID));

    CPQKey restored;
    BOOST_CHECK(!loaded->GetPQKey(keyID, restored));

    CKeyingMaterial wrongMaster(32, 0x24);
    BOOST_CHECK(!loaded->Unlock(wrongMaster));
    BOOST_REQUIRE(loaded->Unlock(master));
    BOOST_REQUIRE(loaded->GetPQKey(keyID, restored));

    std::vector<unsigned char> restoredPubkey;
    BOOST_REQUIRE(restored.GetPubKey(restoredPubkey));
    BOOST_CHECK_EQUAL_COLLECTIONS(pubkey.begin(), pubkey.end(),
                                  restoredPubkey.begin(), restoredPubkey.end());
}

BOOST_AUTO_TEST_SUITE_END()
