// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <wallet/mnemonic.h>

#include <crypto/hmac_sha512.h>
#include <crypto/sha256.h>
#include <span.h>
#include <support/cleanse.h>
#include <tinyformat.h>
#include <util/translation.h>
#include <wallet/mnemonic_english.h>

#include <algorithm>
#include <cassert>
#include <cstring>

namespace wallet::mnemonic {

static constexpr unsigned int HARDENED = 0x80000000;

const char* GetWord(unsigned int index)
{
    return index < WORD_COUNT ? ENGLISH_WORDS[index] : nullptr;
}

int FindWord(const std::string& word)
{
    // The list is sorted.
    const char* const* begin = ENGLISH_WORDS;
    const char* const* end = ENGLISH_WORDS + WORD_COUNT;
    const char* const* it = std::lower_bound(begin, end, word.c_str(),
        [](const char* a, const char* b) { return strcmp(a, b) < 0; });
    if (it == end || word != *it)
        return -1;
    return it - begin;
}

bool EntropyToWords(const SecureBytes& entropy, SecureString& words)
{
    words.clear();
    if (entropy.size() != ENTROPY_SIZE)
        return false;

    unsigned char hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(entropy.data(), entropy.size()).Finalize(hash);

    // Entropy followed by one checksum bit for every 32 bits of entropy.
    SecureBytes bits(entropy);
    bits.push_back(hash[0]);
    memory_cleanse(hash, sizeof(hash));

    words.reserve(NUM_WORDS * 9);
    for (unsigned int i = 0; i < NUM_WORDS; i++) {
        unsigned int index = 0;
        for (unsigned int bit = i * 11; bit < (i + 1) * 11; bit++)
            index = (index << 1) | ((bits[bit / 8] >> (7 - bit % 8)) & 1);
        if (i)
            words += ' ';
        words += ENGLISH_WORDS[index];
    }
    return true;
}

bool WordsToEntropy(const SecureString& words, SecureBytes& entropy, bilingual_str& error)
{
    entropy.clear();
    error = {};

    std::vector<int> indexes;
    SecureString word;
    for (size_t i = 0; i <= words.size(); i++) {
        const char c = i < words.size() ? words[i] : ' ';
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (word.empty())
                continue;
            const int index = FindWord(std::string(word.begin(), word.end()));
            if (index < 0) {
                error = strprintf(_("Word %u is not in the word list. Check its spelling."), indexes.size() + 1);
                return false;
            }
            indexes.push_back(index);
            word.clear();
        } else {
            word += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
        }
    }

    if (indexes.size() != NUM_WORDS) {
        error = strprintf(_("%u words entered. A wallet has %u words."), indexes.size(), NUM_WORDS);
        return false;
    }

    // Four bits of the last byte are the checksum.
    SecureBytes bits(ENTROPY_SIZE + 1, 0);
    for (unsigned int bit = 0; bit < NUM_WORDS * 11; bit++) {
        if ((indexes[bit / 11] >> (10 - bit % 11)) & 1)
            bits[bit / 8] |= 1 << (7 - bit % 8);
    }
    std::fill(indexes.begin(), indexes.end(), 0);

    unsigned char hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(bits.data(), ENTROPY_SIZE).Finalize(hash);
    const bool fChecksum = bits[ENTROPY_SIZE] >> 4 == hash[0] >> 4;
    memory_cleanse(hash, sizeof(hash));
    if (!fChecksum) {
        error = _("These words do not belong together. Check every word and the order.");
        return false;
    }

    entropy.assign(bits.begin(), bits.begin() + ENTROPY_SIZE);
    return true;
}

void WordsToSeed(const SecureString& words, SecureBytes& seed)
{
    // PBKDF2 with a single output block of 64 bytes.
    static const unsigned char SALT[] = {'m', 'n', 'e', 'm', 'o', 'n', 'i', 'c', 0, 0, 0, 1};
    const unsigned char* key = (const unsigned char*)words.data();

    SecureBytes round(CHMAC_SHA512::OUTPUT_SIZE);
    CHMAC_SHA512(key, words.size()).Write(SALT, sizeof(SALT)).Finalize(round.data());
    seed.assign(round.begin(), round.end());
    for (int i = 1; i < 2048; i++) {
        CHMAC_SHA512(key, words.size()).Write(round.data(), round.size()).Finalize(round.data());
        for (unsigned int j = 0; j < SEED_SIZE; j++)
            seed[j] ^= round[j];
    }
}

bool GetMasterKey(const SecureBytes& entropy, CExtKey& masterKey)
{
    SecureString words;
    if (!EntropyToWords(entropy, words))
        return false;
    SecureBytes seed;
    WordsToSeed(words, seed);
    masterKey.SetSeed(MakeByteSpan(seed));
    return masterKey.key.IsValid();
}

unsigned int GetPurpose(OutputType type)
{
    switch (type) {
    case OutputType::LEGACY: return 44;
    case OutputType::P2SH_SEGWIT: return 49;
    case OutputType::BECH32: return 84;
    case OutputType::BECH32M: return 86;
    case OutputType::PQ_LEGACY: return 204;
    case OutputType::PQ_SEGWIT: return 360;
    case OutputType::UNKNOWN: return 0;
    } // no default case, so the compiler can warn about missing cases
    assert(false);
}

static bool DeriveHardened(const CExtKey& masterKey, const std::vector<unsigned int>& path, CExtKey& result, KeyOriginInfo& origin)
{
    origin.clear();
    const CKeyID id = masterKey.key.GetPubKey().GetID();
    std::copy(id.begin(), id.begin() + sizeof(origin.fingerprint), origin.fingerprint);
    result = masterKey;
    for (const unsigned int step : path) {
        CExtKey child;
        if (!result.Derive(child, step | HARDENED)) return false;
        result = child;
        origin.path.push_back(step | HARDENED);
    }
    return true;
}

bool DeriveAccountKey(const CExtKey& masterKey, OutputType type, unsigned int nCoinType, CExtKey& accountKey, KeyOriginInfo& origin)
{
    return GetPurpose(type) != 0 && !IsPQOutputType(type) && DeriveHardened(masterKey, {GetPurpose(type), nCoinType, 0}, accountKey, origin);
}

bool DerivePQChainKey(const CExtKey& masterKey, OutputType type, unsigned int nCoinType, bool internal, CExtKey& chainKey, KeyOriginInfo& origin)
{
    return IsPQOutputType(type) && DeriveHardened(masterKey, {GetPurpose(type), nCoinType, 0, internal}, chainKey, origin);
}

bool DerivePQKey(const CExtKey& chainKey, unsigned int index, CPQKey& key)
{
    CExtKey child;
    return index < HARDENED && chainKey.Derive(child, index | HARDENED) &&
           key.SetSeed(UCharCast(child.key.begin()), child.key.size());
}

} // namespace wallet::mnemonic
