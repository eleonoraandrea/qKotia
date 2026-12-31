// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <crypto/sha256.h>
#include <pubkey.h>
#include <script/interpreter.h>
#include <script/script.h>
#include <script/script_error.h>
#include <test/fuzz/FuzzedDataProvider.h>
#include <test/fuzz/fuzz.h>
#include <test/fuzz/util.h>
#include <test/util/script.h>
#include <uint256.h>

#include <algorithm>
#include <cassert>
#include <utility>
#include <vector>

bool CastToBool(const std::vector<unsigned char>& vch); // in script/interpreter.cpp

namespace {
using Element = std::vector<unsigned char>;

/** Half of all keys have valid signatures. It is always the same half, so that a script can be run several times. */
class HalfSignatureChecker : public BaseSignatureChecker
{
    static bool Accept(Span<const unsigned char> key, ScriptError* serror)
    {
        const bool valid{(key[key.size() - 1] & 1) != 0};
        if (!valid && serror) *serror = SCRIPT_ERR_SCHNORR_SIG;
        return valid;
    }

public:
    bool CheckSchnorrSignature(Span<const unsigned char> sig, Span<const unsigned char> pubkey, SigVersion sigversion, ScriptExecutionData& execdata, ScriptError* serror = nullptr) const override { return Accept(pubkey, serror); }
    bool CheckMLDSA44Signature(Span<const unsigned char> sig, Span<const unsigned char> key, ScriptExecutionData& execdata, ScriptError* serror = nullptr) const override { return Accept(key, serror); }
    bool CheckLockTime(const CScriptNum& nLockTime) const override { return nLockTime < 1000; }
    bool CheckSequence(const CScriptNum& nSequence) const override { return nSequence < 1000; }
};

bool IsMLDSA44Key(const Element& e) { return e.size() == P2MR_MLDSA44_KEY_SIZE && e[0] == P2MR_MLDSA44_KEY_PREFIX; }

Element ConsumeElement(FuzzedDataProvider& provider, bool big)
{
    const size_t size{big ? provider.PickValueInArray<size_t>({521, 2420, 3732, 3733}) : provider.PickValueInArray<size_t>({0, 1, 1, 2, 4, 5, 20, 32, 33, 64, 65, 519, 520})};
    Element e(size, provider.ConsumeIntegralInRange<uint8_t>(0, 3));
    if (size == P2MR_MLDSA44_KEY_SIZE && provider.ConsumeBool()) e[0] = P2MR_MLDSA44_KEY_PREFIX;
    if (size > 1) e.back() = provider.ConsumeIntegral<uint8_t>();
    return e;
}

struct Operation {
    opcodetype opcode;
    int needs; //!< elements it needs on the stack
    int adds;  //!< how many more there are afterwards
};
constexpr Operation OPERATIONS[]{
    {OP_DUP, 1, 1}, {OP_DROP, 1, -1}, {OP_SWAP, 2, 0}, {OP_ROT, 3, 0}, {OP_OVER, 2, 1}, {OP_TUCK, 2, 1}, {OP_NIP, 2, -1},
    {OP_2DUP, 2, 2}, {OP_3DUP, 3, 3}, {OP_2OVER, 4, 2}, {OP_2ROT, 6, 0}, {OP_2SWAP, 4, 0}, {OP_2DROP, 2, -2}, {OP_IFDUP, 1, 0},
    {OP_SWAP, 2, 0}, {OP_ROT, 3, 0}, {OP_2ROT, 6, 0}, {OP_2SWAP, 4, 0},
    {OP_DEPTH, 0, 1}, {OP_SIZE, 1, 1}, {OP_EQUAL, 2, -1}, {OP_EQUALVERIFY, 2, -2}, {OP_VERIFY, 1, -1},
    {OP_SHA256, 1, 0}, {OP_SHA1, 1, 0}, {OP_RIPEMD160, 1, 0}, {OP_HASH160, 1, 0}, {OP_HASH256, 1, 0},
    {OP_NOT, 1, 0}, {OP_0NOTEQUAL, 1, 0}, {OP_1ADD, 1, 0}, {OP_ADD, 2, -1}, {OP_BOOLOR, 2, -1}, {OP_WITHIN, 3, -2},
    {OP_CHECKSIG, 2, -1}, {OP_CHECKSIGVERIFY, 2, -2}, {OP_CHECKSIGADD, 3, -2}, {OP_CHECKSIG, 2, -1}, {OP_CHECKSIGADD, 3, -2},
    {OP_CODESEPARATOR, 0, 0}, {OP_NOP, 0, 0}, {OP_CHECKLOCKTIMEVERIFY, 1, 0}, {OP_CHECKSEQUENCEVERIFY, 1, 0},
    {OP_IF, 1, -1}, {OP_NOTIF, 1, -1}, {OP_ELSE, 0, 0}, {OP_ENDIF, 0, 0}, {OP_CHECKMULTISIG, 0, 0}, {OP_NOP10, 0, 0}, {OP_RESERVED, 0, 0},
};

/** A script that mostly finds enough elements on the stack and leaves one. Says whether it asks for sizes or names an ML-DSA-44 key. */
CScript ConsumeLeafScript(FuzzedDataProvider& provider, int depth, bool& asks_size, bool& names_mldsa44)
{
    CScript script;
    int alt{0};
    LIMITED_WHILE(provider.ConsumeBool() || provider.ConsumeBool(), 60)
    {
        CallOneOf(
            provider,
            [&] {
                const Element e{ConsumeElement(provider, /*big=*/false)};
                names_mldsa44 |= IsMLDSA44Key(e);
                script << e;
                ++depth;
            },
            [&] {
                script << provider.ConsumeIntegralInRange<int64_t>(-1, 17);
                ++depth;
            },
            [&] {
                if (depth < 1) return;
                const int n{provider.ConsumeIntegralInRange(0, depth - 1)};
                const bool roll{provider.ConsumeBool()};
                script << n << (roll ? OP_ROLL : OP_PICK);
                if (!roll) ++depth;
            },
            [&] {
                if (alt > 0 && provider.ConsumeBool()) {
                    script << OP_FROMALTSTACK;
                    --alt;
                    ++depth;
                } else if (depth > 0) {
                    script << OP_TOALTSTACK;
                    ++alt;
                    --depth;
                }
            },
            [&] { script << OP_CHECKSIGADD; depth = std::max(0, depth - 2); },
            [&] {
                for (int i{0}; i < 4; ++i) {
                    const Operation& op{provider.PickValueInArray(OPERATIONS)};
                    if (depth < op.needs) continue;
                    asks_size |= op.opcode == OP_SIZE;
                    script << op.opcode;
                    depth += op.adds;
                }
            });
    }
    if (provider.ConsumeBool()) {
        for (; depth > 1; --depth) script << (provider.ConsumeBool() ? OP_DROP : OP_NIP);
        if (provider.ConsumeBool()) script << OP_DROP << OP_1;
    }
    return script;
}
} // namespace

/**
 * Spends a P2MR output with a random script and a random stack.
 * - Where a P2MR script knows nothing that Tapscript does not know, the same script in a Taproot output has the same result.
 * - Big elements only change their place: with small ones instead of them the script has the same result.
 * - Whoever does not know the rule accepts every spend that is valid.
 */
FUZZ_TARGET(p2mr)
{
    FuzzedDataProvider provider(buffer.data(), buffer.size());
    const HalfSignatureChecker checker;
    const unsigned int flags{provider.ConsumeIntegral<unsigned int>() | SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_P2MR};
    assert(IsValidFlagCombination(flags));

    std::vector<Element> stack;
    bool big{false}, names_mldsa44{false}, asks_size{false};
    LIMITED_WHILE(provider.ConsumeBool() || provider.ConsumeBool(), 12)
    {
        stack.push_back(ConsumeElement(provider, /*big=*/provider.ConsumeIntegralInRange(0, 3) == 0));
        big |= stack.back().size() > MAX_SCRIPT_ELEMENT_SIZE;
        names_mldsa44 |= IsMLDSA44Key(stack.back());
    }
    const CScript script{ConsumeLeafScript(provider, stack.size(), asks_size, names_mldsa44)};
    uint8_t leaf_version = provider.ConsumeIntegralInRange(0, 15) == 0 ? provider.ConsumeIntegral<uint8_t>() & TAPROOT_LEAF_MASK : TAPROOT_LEAF_TAPSCRIPT;
    if (leaf_version == ANNEX_TAG) leaf_version = TAPROOT_LEAF_TAPSCRIPT; // BIP 341 forbids it, it looks like an annex
    std::vector<uint256> path;
    for (int n{provider.ConsumeIntegralInRange(0, 3)}; n > 0; --n) path.push_back(ConsumeUInt256(provider));
    Element annex;
    if (provider.ConsumeIntegralInRange(0, 7) == 0) annex = {ANNEX_TAG, 1, 2, 3};

    const auto root = [&](const std::vector<uint256>& nodes) {
        uint256 node{ComputeTapleafHash(leaf_version, script)};
        for (const uint256& other : nodes) node = ComputeTapbranchHash(node, other);
        return node;
    };
    const auto run = [&](const CScript& output, const std::vector<Element>& elements, Element control, const std::vector<uint256>& nodes, unsigned int with_flags) {
        for (const uint256& other : nodes) control.insert(control.end(), other.begin(), other.end());
        CScriptWitness witness;
        witness.stack = elements;
        witness.stack.emplace_back(script.begin(), script.end());
        witness.stack.push_back(control);
        if (!annex.empty()) witness.stack.push_back(annex);
        ScriptError error;
        const bool valid{VerifyScript(CScript{}, output, &witness, with_flags, checker, &error)};
        assert(valid == (error == SCRIPT_ERR_OK));
        return error;
    };

    const Element control{static_cast<uint8_t>(leaf_version | 1)};
    // One node more, so that the control block, and with it the budget for signatures, is as big as the one of Taproot
    std::vector<uint256> longer_path{path};
    longer_path.push_back(uint256::ONE);
    const CScript output{CScript() << OP_2 << ToByteVector(root(longer_path))};
    const ScriptError result{run(output, stack, control, longer_path, flags)};
    if (result == SCRIPT_ERR_OK) assert(run(output, stack, control, longer_path, flags & ~SCRIPT_VERIFY_P2MR) == SCRIPT_ERR_OK);

    if (!big && !names_mldsa44) {
        const uint256 merkle_root{root(path)};
        const auto tweaked{XOnlyPubKey::NUMS_H.CreateTapTweak(&merkle_root)};
        assert(tweaked);
        Element taproot_control(TAPROOT_CONTROL_BASE_SIZE);
        taproot_control[0] = leaf_version | (tweaked->second ? 1 : 0);
        std::copy(XOnlyPubKey::NUMS_H.begin(), XOnlyPubKey::NUMS_H.end(), taproot_control.begin() + 1);
        assert(run(CScript() << OP_1 << ToByteVector(tweaked->first), stack, taproot_control, path, flags) == result);
    }

    if (big && !asks_size && result != SCRIPT_ERR_P2MR_ELEMENT_SIZE) {
        std::vector<Element> small{stack};
        for (Element& e : small) {
            if (e.size() <= MAX_SCRIPT_ELEMENT_SIZE) continue;
            if (!CastToBool(e)) {
                // Only zeros and possibly 0x80 at the end: what is left at the end of the script has to stay false
                const uint8_t last{e.back()};
                e.assign(101 + e.size() % 100, 0);
                e.back() = last;
                continue;
            }
            Element hash(CSHA256::OUTPUT_SIZE);
            CSHA256().Write(e.data(), e.size()).Finalize(hash.data());
            e.assign(100, 0x55);
            std::copy(hash.begin(), hash.end(), e.begin());
        }
        const ScriptError small_result{run(output, small, control, longer_path, flags)};
        // The budget for signatures depends on the size of the witness
        if (small_result != SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT) assert(small_result == result);
    }
}
