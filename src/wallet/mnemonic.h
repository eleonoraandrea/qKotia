// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_MNEMONIC_H
#define BITCOIN_WALLET_MNEMONIC_H

#include <key.h>
#include <outputtype.h>
#include <pqkey.h>
#include <script/keyorigin.h>
#include <support/allocators/secure.h>

#include <string>
#include <vector>

struct bilingual_str;

/**
 * Wallets that can be restored from a list of words.
 *
 * Words     BIP39, English word list, 12 words, no extra passphrase.
 * Keys      m/<purpose>'/<coin type>'/0'/<0 = receive, 1 = change>/<index>
 *           The purpose is 44 for K..., 49 for SegWit inside of a script hash,
 *           84 for SegWit and 86 for Taproot (BIP44, BIP49, BIP84, BIP86).
 * Q keys    m/<purpose>'/<coin type>'/0'/<0 or 1>'/<index>'
 *           The purpose is 204 for Q... (ML-DSA is FIPS 204) and 360 for the
 *           SegWit form (P2MR is BIP 360). The 32 bytes of the private key at the
 *           end of the path are the seed of the ML-DSA-44 key.
 *
 * All steps to a Q key are hardened: with the public key and the chain code of a
 * node, a quantum computer finds its private key and with it everything below.
 * For the same reason the public keys of these nodes, and the one of the root,
 * are never shown and never stored in clear text.
 */
namespace wallet::mnemonic {

using SecureBytes = std::vector<unsigned char, secure_allocator<unsigned char>>;

static constexpr unsigned int WORD_COUNT = 2048;
static constexpr unsigned int NUM_WORDS = 12;
static constexpr unsigned int ENTROPY_SIZE = NUM_WORDS * 4 / 3;
static constexpr unsigned int SEED_SIZE = 64;

/** Word of the English list, 0 <= index < WORD_COUNT. */
const char* GetWord(unsigned int index);

/** Position of a word in the list, or -1. The word has to be lower case. */
int FindWord(const std::string& word);

/** ENTROPY_SIZE bytes to words separated by one space. */
bool EntropyToWords(const SecureBytes& entropy, SecureString& words);

/**
 * Words to entropy. Upper case and additional white space are accepted.
 * On failure error tells the user what is wrong with the words.
 */
bool WordsToEntropy(const SecureString& words, SecureBytes& entropy, bilingual_str& error);

/** BIP39 seed of the words (PBKDF2-HMAC-SHA512, 2048 rounds, empty passphrase). */
void WordsToSeed(const SecureString& words, SecureBytes& seed);

/** BIP32 root key of the words that belong to this entropy. */
bool GetMasterKey(const SecureBytes& entropy, CExtKey& masterKey);

/** The first number in the path of the addresses of this type, or 0 if words give no such addresses. */
unsigned int GetPurpose(OutputType type);

/** m/<purpose of the type>'/<coin type>'/0' */
bool DeriveAccountKey(const CExtKey& masterKey, OutputType type, unsigned int nCoinType, CExtKey& accountKey, KeyOriginInfo& origin);

/** m/<purpose of the type>'/<coin type>'/0'/<internal>', the parent of the keys of Q addresses. */
bool DerivePQChainKey(const CExtKey& masterKey, OutputType type, unsigned int nCoinType, bool internal, CExtKey& chainKey, KeyOriginInfo& origin);

/** The ML-DSA-44 key <index>' below the parent. */
bool DerivePQKey(const CExtKey& chainKey, unsigned int index, CPQKey& key);

} // namespace wallet::mnemonic

#endif // BITCOIN_WALLET_MNEMONIC_H
