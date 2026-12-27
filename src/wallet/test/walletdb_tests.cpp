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
#include "wallet/walletseed.h"
#include "base58.h"
#include "dstencode.h"
#include "key.h"
#include "utilstrencodings.h"
#include "policy/policy.h"
#include "script/sign.h"
#include "script/interpreter.h"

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

BOOST_AUTO_TEST_CASE(bip39_mnemonic_vectors_and_validation) {
    const std::string vectorMnemonic =
        "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about";
    std::string normalized, error;
    BOOST_REQUIRE_MESSAGE(walletseed::ValidateMnemonic(vectorMnemonic, normalized, error), error);
    BOOST_CHECK_EQUAL(normalized, vectorMnemonic);

    std::vector<unsigned char> seed;
    BOOST_REQUIRE_MESSAGE(walletseed::DeriveSeed(normalized, "TREZOR", seed, error), error);
    BOOST_CHECK_EQUAL(HexStr(seed),
        "c55257c360c07c72029aebc1b53c05ed0362ada38ead3e3e9efa3708e53495531f09a6987599d18264c1e1c92f2cf141630c7a3c4ab7c81b2f001698e7463b04");

    // Whitespace and upper-case input normalize to the canonical phrase.
    std::string noisy = "  ABANDON abandon\tabandon abandon abandon abandon abandon abandon abandon abandon abandon ABOUT \n";
    BOOST_REQUIRE_MESSAGE(walletseed::ValidateMnemonic(noisy, normalized, error), error);
    BOOST_CHECK_EQUAL(normalized, vectorMnemonic);

    // A wrong checksum must be rejected.
    std::string bad = "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon";
    BOOST_CHECK(!walletseed::ValidateMnemonic(bad, normalized, error));
    BOOST_CHECK(error.find("checksum") != std::string::npos);

    std::string generated;
    BOOST_REQUIRE_MESSAGE(walletseed::GenerateMnemonic(12, generated, error), error);
    BOOST_REQUIRE_MESSAGE(walletseed::ValidateMnemonic(generated, normalized, error), error);
    BOOST_REQUIRE_MESSAGE(walletseed::GenerateMnemonic(24, generated, error), error);
    BOOST_REQUIRE_MESSAGE(walletseed::ValidateMnemonic(generated, normalized, error), error);

    std::string walletName;
    BOOST_REQUIRE_MESSAGE(walletseed::ValidateWalletFileName("my_wallet-1", walletName, error), error);
    BOOST_CHECK_EQUAL(walletName, "my_wallet-1.dat");
    BOOST_CHECK(!walletseed::ValidateWalletFileName("../escape.dat", walletName, error));
    BOOST_CHECK(!walletseed::ValidateWalletFileName("sub/wallet.dat", walletName, error));
}

BOOST_AUTO_TEST_CASE(seed_wallet_creation_multisig_and_restore) {
    const std::string mnemonic =
        "abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon abandon about";

    std::string primary, qAddress, redeemScript, error;
    bool fromMasterKey = false;
    BOOST_REQUIRE_MESSAGE(walletseed::CreateWallet(
        "seed_standard_1.dat", mnemonic, 0, 0, true,
        primary, qAddress, redeemScript, fromMasterKey, error), error);
    BOOST_CHECK(!primary.empty());
    BOOST_CHECK(!qAddress.empty());
    BOOST_CHECK(redeemScript.empty());
    BOOST_CHECK(!fromMasterKey);

    CWallet loadedPrimary("seed_standard_1.dat");
    bool fFirstRun = true;
    BOOST_REQUIRE_EQUAL(loadedPrimary.LoadWallet(fFirstRun), DB_LOAD_OK);
    BOOST_CHECK(!fFirstRun);
    BOOST_CHECK(loadedPrimary.IsHDEnabled());
    BOOST_CHECK_EQUAL(IsMine(loadedPrimary, DecodeDestination(primary)), ISMINE_SPENDABLE);
    BOOST_CHECK_EQUAL(IsMine(loadedPrimary, DecodeDestination(qAddress)), ISMINE_SPENDABLE);

    // Same mnemonic deterministically restores the same primary key.
    std::string primary2, qAddress2, redeemScript2;
    BOOST_REQUIRE_MESSAGE(walletseed::CreateWallet(
        "seed_standard_2.dat", mnemonic, 0, 0, false,
        primary2, qAddress2, redeemScript2, fromMasterKey, error), error);
    BOOST_CHECK_EQUAL(primary, primary2);
    BOOST_CHECK(qAddress2.empty());

    // Export the wallet HD master key as WIF/hex and restore from it.
    CKey masterKey;
    BOOST_REQUIRE(loadedPrimary.GetKey(loadedPrimary.GetHDChain().masterKeyID, masterKey));
    CBitcoinSecret encodedMaster(masterKey);
    const std::string wif = encodedMaster.ToString();
    const std::string masterHex = HexStr(masterKey.begin(), masterKey.end());
    BOOST_REQUIRE(!wif.empty());
    BOOST_REQUIRE_EQUAL(masterHex.size(), 64U);

    std::string primary3, qAddress3, redeemScript3;
    BOOST_REQUIRE_MESSAGE(walletseed::CreateWallet(
        "seed_standard_wif.dat", wif, 0, 0, false,
        primary3, qAddress3, redeemScript3, fromMasterKey, error), error);
    BOOST_CHECK(fromMasterKey);
    BOOST_CHECK_EQUAL(primary, primary3);

    std::string primary4, qAddress4, redeemScript4;
    BOOST_REQUIRE_MESSAGE(walletseed::CreateWallet(
        "seed_standard_hex.dat", masterHex, 0, 0, false,
        primary4, qAddress4, redeemScript4, fromMasterKey, error), error);
    BOOST_CHECK(fromMasterKey);
    BOOST_CHECK_EQUAL(primary, primary4);

    // Multisig wallets derive all keys from the same recovery phrase and
    // expose a spendable P2SH address plus the redeem script.
    std::string msPrimary, msQ, msRedeem;
    BOOST_REQUIRE_MESSAGE(walletseed::CreateWallet(
        "seed_multisig_1.dat", mnemonic, 2, 3, true,
        msPrimary, msQ, msRedeem, fromMasterKey, error), error);
    BOOST_CHECK(!msPrimary.empty());
    BOOST_CHECK(!msQ.empty());
    BOOST_CHECK(!msRedeem.empty());
    BOOST_CHECK(DecodeDestination(msPrimary).which() == CTxDestination(CScriptID()).which());

    CWallet loadedMs("seed_multisig_1.dat");
    fFirstRun = true;
    BOOST_REQUIRE_EQUAL(loadedMs.LoadWallet(fFirstRun), DB_LOAD_OK);
    BOOST_CHECK(!fFirstRun);
    BOOST_CHECK_EQUAL(IsMine(loadedMs, DecodeDestination(msPrimary)), ISMINE_SPENDABLE);
    BOOST_CHECK_EQUAL(IsMine(loadedMs, DecodeDestination(msQ)), ISMINE_SPENDABLE);
    CTxDestination msDest = DecodeDestination(msPrimary);
    CScriptID scriptId = boost::get<CScriptID>(msDest);
    CScript loadedScript;
    BOOST_REQUIRE(loadedMs.GetCScript(scriptId, loadedScript));
    BOOST_CHECK_EQUAL(HexStr(loadedScript), msRedeem);

    // The stored multisig keys can sign a P2SH spend valid under standard flags.
    {
        const CScript msScriptPubKey = GetScriptForDestination(msDest);
        CMutableTransaction spend;
        spend.vin.resize(1);
        spend.vin[0].prevout = COutPoint(uint256S("01"), 0);
        spend.vout.push_back(CTxOut(COIN - 10000, CScript() << OP_TRUE));
        BOOST_REQUIRE(SignSignature(loadedMs, msScriptPubKey, spend, 0, COIN, SIGHASH_ALL));
        const CTransaction spendConst(spend);
        BOOST_CHECK(VerifyScript(spend.vin[0].scriptSig, msScriptPubKey,
                                 STANDARD_SCRIPT_VERIFY_FLAGS,
                                 TransactionSignatureChecker(&spendConst, 0, COIN)));
    }

    std::string msPrimary2, msQ2, msRedeem2;
    BOOST_REQUIRE_MESSAGE(walletseed::CreateWallet(
        "seed_multisig_2.dat", mnemonic, 2, 3, false,
        msPrimary2, msQ2, msRedeem2, fromMasterKey, error), error);
    BOOST_CHECK_EQUAL(msPrimary, msPrimary2);
    BOOST_CHECK_EQUAL(msRedeem, msRedeem2);
    BOOST_CHECK_EQUAL(IsMine(loadedMs, DecodeDestination(msPrimary2)), ISMINE_SPENDABLE);

    // Invalid multisig parameters must fail cleanly before creating a wallet.
    std::string failPrimary, failQ, failRedeem;
    BOOST_CHECK(!walletseed::CreateWallet(
        "seed_invalid_ms.dat", mnemonic, 4, 3, false,
        failPrimary, failQ, failRedeem, fromMasterKey, error));
    BOOST_CHECK(!walletseed::CreateWallet(
        "seed_invalid_phrase.dat", "not a valid recovery phrase", 0, 0, false,
        failPrimary, failQ, failRedeem, fromMasterKey, error));
}

BOOST_AUTO_TEST_CASE(legacy_stealth_key_migrates_on_load) {
    const fs::path dir = pathTemp / "legacy_stealth_key_migrates_on_load";
    BOOST_REQUIRE(fs::create_directory(dir));
    const std::string walletFile = (dir / "wallet.dat").string();

    CKey scanKey, spendKey;
    BOOST_REQUIRE(GenerateStealthKeyPair(scanKey, spendKey));
    const CStealthAddress address = CreateStealthAddress(scanKey.GetPubKey(), spendKey.GetPubKey());
    const CKeyID scanID = scanKey.GetPubKey().GetID();
    const CKeyID spendID = spendKey.GetPubKey().GetID();
    {
        CWalletDB walletdb(walletFile, "cr+");
        BOOST_REQUIRE(walletdb.WriteStealthKey(scanID, spendID,
                                               scanKey.GetPrivKey(), spendKey.GetPrivKey()));
    }

    {
        CWallet wallet(walletFile);
        bool firstRun = true;
        BOOST_REQUIRE_EQUAL(wallet.LoadWallet(firstRun), DB_LOAD_OK);
        const std::vector<CStealthAddress> addresses = wallet.GetStealthAddresses();
        BOOST_REQUIRE_EQUAL(addresses.size(), 1U);
        BOOST_CHECK_EQUAL(addresses[0].Encode(), address.Encode());
        CKey loadedSpend;
        BOOST_REQUIRE(wallet.GetKey(spendID, loadedSpend));
        BOOST_CHECK_EQUAL(HexStr(loadedSpend.begin(), loadedSpend.end()),
                          HexStr(spendKey.begin(), spendKey.end()));
    }

    CWalletDB walletdb(walletFile, "r+");
    CKey oldScan, oldSpend;
    BOOST_CHECK(!walletdb.ReadStealthKey(scanID, oldScan, oldSpend));

    CWallet reloaded(walletFile);
    bool firstRun = true;
    BOOST_REQUIRE_EQUAL(reloaded.LoadWallet(firstRun), DB_LOAD_OK);
    BOOST_REQUIRE_EQUAL(reloaded.GetStealthAddresses().size(), 1U);
    CKey reloadedSpend;
    BOOST_REQUIRE(reloaded.GetKey(spendID, reloadedSpend));
    BOOST_CHECK_EQUAL(HexStr(reloadedSpend.begin(), reloadedSpend.end()),
                      HexStr(spendKey.begin(), spendKey.end()));
}

BOOST_AUTO_TEST_CASE(encrypted_legacy_stealth_key_migrates_on_unlock) {
    const fs::path dir = pathTemp / "encrypted_legacy_stealth_key_migrates_on_unlock";
    BOOST_REQUIRE(fs::create_directory(dir));
    const std::string walletFile = (dir / "wallet.dat").string();
    {
        CWalletDB createWallet(walletFile, "cr+");
    }

    CWallet wallet(walletFile);
    bool firstRun = true;
    BOOST_REQUIRE_EQUAL(wallet.LoadWallet(firstRun), DB_LOAD_OK);
    CKey normalKey;
    normalKey.MakeNewKey(true);
    {
        LOCK(wallet.cs_wallet);
        BOOST_REQUIRE(wallet.AddKeyPubKey(normalKey, normalKey.GetPubKey()));
    }

    SecureString passphrase;
    passphrase = "legacy stealth migration passphrase";
    BOOST_REQUIRE(wallet.EncryptWallet(passphrase));
    BOOST_CHECK(wallet.IsLocked());

    CKey scanKey, spendKey;
    BOOST_REQUIRE(GenerateStealthKeyPair(scanKey, spendKey));
    const CKeyID scanID = scanKey.GetPubKey().GetID();
    const CKeyID spendID = spendKey.GetPubKey().GetID();
    {
        CWalletDB walletdb(walletFile, "r+");
        BOOST_REQUIRE(walletdb.WriteStealthKey(scanID, spendID,
                                               scanKey.GetPrivKey(), spendKey.GetPrivKey()));
    }

    CWallet reloaded(walletFile);
    firstRun = true;
    BOOST_REQUIRE_EQUAL(reloaded.LoadWallet(firstRun), DB_LOAD_OK);
    BOOST_CHECK(reloaded.IsLocked());
    BOOST_REQUIRE_EQUAL(reloaded.GetStealthAddresses().size(), 1U);
    BOOST_CHECK(!reloaded.HaveKey(spendID));

    BOOST_REQUIRE(reloaded.Unlock(passphrase));
    BOOST_CHECK(reloaded.HaveKey(spendID));
    CKey loadedSpend;
    BOOST_REQUIRE(reloaded.GetKey(spendID, loadedSpend));
    BOOST_CHECK_EQUAL(HexStr(loadedSpend.begin(), loadedSpend.end()),
                      HexStr(spendKey.begin(), spendKey.end()));

    CWalletDB walletdb(walletFile, "r+");
    CKey oldScan, oldSpend;
    BOOST_CHECK(!walletdb.ReadStealthKey(scanID, oldScan, oldSpend));

    CWallet reloadedAgain(walletFile);
    firstRun = true;
    BOOST_REQUIRE_EQUAL(reloadedAgain.LoadWallet(firstRun), DB_LOAD_OK);
    BOOST_REQUIRE_EQUAL(reloadedAgain.GetStealthAddresses().size(), 1U);
    BOOST_CHECK(reloadedAgain.HaveKey(spendID));
}

BOOST_AUTO_TEST_CASE(malformed_legacy_stealth_key_is_reported) {
    auto walletdb = TmpDB(pathTemp, "malformed_legacy_stealth_key_is_reported");
    CKey scanKey, spendKey;
    BOOST_REQUIRE(GenerateStealthKeyPair(scanKey, spendKey));
    const CKeyID scanID = scanKey.GetPubKey().GetID();
    const CPrivKey corrupt{0x01, 0x02, 0x03};
    BOOST_REQUIRE(walletdb->WriteStealthKey(scanID, spendKey.GetPubKey().GetID(),
                                           corrupt, spendKey.GetPrivKey()));

    std::unique_ptr<PQWallet> wallet(new PQWallet);
    BOOST_CHECK_EQUAL(walletdb->LoadWallet(wallet.get()), DB_CORRUPT);
}

BOOST_AUTO_TEST_CASE(add_to_wallet_without_db_handle_persists) {
    const fs::path dir = pathTemp / "add_to_wallet_without_db_handle_persists";
    BOOST_REQUIRE(fs::create_directory(dir));
    const std::string walletFile = (dir / "wallet.dat").string();
    {
        CWalletDB createWallet(walletFile, "cr+");
    }

    CWallet sourceWallet(walletFile);
    CMutableTransaction mtx;
    mtx.nTime = 123456;
    mtx.vin.resize(1);
    mtx.vin[0].prevout = COutPoint(uint256S("01"), 0);
    mtx.vout.push_back(CTxOut(COIN, CScript() << OP_TRUE));
    CWalletTx wtx(&sourceWallet, mtx);

    // CoinJoin calls AddToWallet with a NULL CWalletDB pointer. The wallet is
    // file-backed, so the transaction must still be written and survive reload.
    BOOST_REQUIRE(sourceWallet.AddToWallet(wtx, false, NULL));
    const uint256 hash = wtx.GetHash();

    CWalletDB walletdb(walletFile, "r+");
    std::unique_ptr<PQWallet> loaded = LoadWallet(&walletdb);
    BOOST_CHECK_EQUAL(loaded->mapWallet.count(hash), 1U);
}

BOOST_AUTO_TEST_CASE(invalid_pq_key_rejected) {
    auto walletdb = TmpDB(pathTemp, "invalid_pq_key_rejected");
    CPQKey key = MakePQTestKey();
    std::vector<unsigned char> pubkey;
    BOOST_REQUIRE(key.GetPubKey(pubkey));
    CPQSeed mismatched = key.GetSeed();
    mismatched[0] ^= 1;
    BOOST_CHECK(!walletdb->WritePQKey(pubkey, mismatched));
    BOOST_CHECK(walletdb->WritePQKey(pubkey, key.GetSeed()));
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
