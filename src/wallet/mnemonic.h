// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_MNEMONIC_H
#define BITCOIN_WALLET_MNEMONIC_H

#include <key.h>
#include <support/allocators/secure.h>

#include <string>
#include <vector>

struct bilingual_str;

/**
 * Wallets that can be restored from a list of words.
 *
 * Words     BIP39, English word list, no extra passphrase. New wallets use
 *           12 words; 12, 15, 18, 21 and 24 words can be restored.
 * Classic   BIP44: m/44'/<coin type>'/0'/<0 = receive, 1 = change>/<index>.
 * keys      Same path as Electrum-Kotia uses for BIP39 words.
 * Q keys    BIP85, application HEX with 32 bytes:
 *           m/83696968'/128169'/32'/<index>'. The 32 bytes are the ML-DSA-44
 *           seed. The branch is separate from m/44' on purpose: whoever knows
 *           the extended public key of the account and can break elliptic
 *           curve keys obtains the account's private key and with it every key
 *           below it. A hardened branch below the root is not affected.
 */
namespace wallet::mnemonic {

using SecureBytes = std::vector<unsigned char, secure_allocator<unsigned char>>;

static constexpr unsigned int WORD_COUNT = 2048;
static constexpr unsigned int NEW_ENTROPY_SIZE = 16; //!< 12 words
static constexpr unsigned int SEED_SIZE = 64;

/** Word of the English list, 0 <= index < WORD_COUNT. */
const char* GetWord(unsigned int index);

/** Position of a word in the list, or -1. The word has to be lower case. */
int FindWord(const std::string& word);

/** Entropy of 16, 20, 24, 28 or 32 bytes to words separated by one space. */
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

/** m/44'/<coin type>'/0' */
bool DeriveAccountKey(const CExtKey& masterKey, unsigned int nCoinType, CExtKey& accountKey);

/** BIP85 application HEX: m/83696968'/128169'/<nBytes>'/<index>', 16 to 64 bytes. */
bool DeriveBIP85Hex(const CExtKey& masterKey, unsigned int nBytes, unsigned int index, SecureBytes& result);

} // namespace wallet::mnemonic

#endif // BITCOIN_WALLET_MNEMONIC_H
