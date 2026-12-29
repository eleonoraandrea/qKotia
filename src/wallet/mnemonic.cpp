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
#include <cstring>

namespace wallet::mnemonic {

static constexpr unsigned int HARDENED = 0x80000000;

static bool IsEntropySize(size_t size)
{
    return size == 16 || size == 20 || size == 24 || size == 28 || size == 32;
}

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
    if (!IsEntropySize(entropy.size()))
        return false;

    unsigned char hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(entropy.data(), entropy.size()).Finalize(hash);

    // Entropy followed by one checksum bit for every 32 bits of entropy.
    SecureBytes bits(entropy);
    bits.push_back(hash[0]);
    memory_cleanse(hash, sizeof(hash));

    const unsigned int nWords = entropy.size() * 3 / 4;
    words.reserve(nWords * 9);
    for (unsigned int i = 0; i < nWords; i++) {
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

    const size_t nWords = indexes.size();
    if (nWords != 12 && nWords != 15 && nWords != 18 && nWords != 21 && nWords != 24) {
        error = strprintf(_("%u words entered. A wallet has 12, 15, 18, 21 or 24 words."), nWords);
        return false;
    }

    const unsigned int nChecksumBits = nWords / 3;
    const unsigned int nEntropySize = nWords * 4 / 3;
    SecureBytes bits(nEntropySize + 1, 0);
    for (unsigned int bit = 0; bit < nWords * 11; bit++) {
        if ((indexes[bit / 11] >> (10 - bit % 11)) & 1)
            bits[bit / 8] |= 1 << (7 - bit % 8);
    }
    std::fill(indexes.begin(), indexes.end(), 0);

    unsigned char hash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(bits.data(), nEntropySize).Finalize(hash);
    const bool fChecksum = bits[nEntropySize] >> (8 - nChecksumBits) == hash[0] >> (8 - nChecksumBits);
    memory_cleanse(hash, sizeof(hash));
    if (!fChecksum) {
        error = _("These words do not belong together. Check every word and the order.");
        return false;
    }

    entropy.assign(bits.begin(), bits.begin() + nEntropySize);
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

static bool DeriveHardened(const CExtKey& parent, const std::vector<unsigned int>& path, CExtKey& result)
{
    CExtKey key = parent;
    for (unsigned int i = 0; i < path.size(); i++) {
        CExtKey child;
        if (path[i] >= HARDENED || !key.Derive(child, path[i] | HARDENED))
            return false;
        key = child;
    }
    result = key;
    return true;
}

bool DeriveAccountKey(const CExtKey& masterKey, unsigned int nCoinType, CExtKey& accountKey)
{
    return DeriveHardened(masterKey, {44, nCoinType, 0}, accountKey);
}

bool DeriveBIP85Hex(const CExtKey& masterKey, unsigned int nBytes, unsigned int index, SecureBytes& result)
{
    result.clear();
    if (nBytes < 16 || nBytes > 64)
        return false;
    CExtKey child;
    if (!DeriveHardened(masterKey, {83696968, 128169, nBytes, index}, child))
        return false;

    static const char* const DOMAIN = "bip-entropy-from-k";
    result.resize(CHMAC_SHA512::OUTPUT_SIZE);
    CHMAC_SHA512((const unsigned char*)DOMAIN, strlen(DOMAIN)).Write(UCharCast(child.key.begin()), child.key.size()).Finalize(result.data());
    result.resize(nBytes);
    return true;
}

} // namespace wallet::mnemonic
