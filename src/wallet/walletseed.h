// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_WALLETSEED_H
#define BITCOIN_WALLET_WALLETSEED_H

#include <string>
#include <vector>

class CKey;

namespace walletseed {

/** Generate a BIP39 mnemonic (12 or 24 English words). */
bool GenerateMnemonic(int wordCount, std::string& mnemonicOut, std::string& error);

/** Validate and normalize a BIP39 English mnemonic. */
bool ValidateMnemonic(const std::string& mnemonic, std::string& normalizedOut, std::string& error);

/** Derive the 64-byte BIP39 seed for a mnemonic and optional passphrase. */
bool DeriveSeed(const std::string& mnemonic, const std::string& passphrase,
                std::vector<unsigned char>& seedOut, std::string& error);

/** Derive the wallet master private key from a BIP39 phrase or an xprv master key. */
bool DeriveMasterKey(const std::string& recoveryInput, CKey& keyOut,
                     bool& restoredFromMasterKey, std::string& error);

/** Validate and normalize a wallet file name inside the data directory. */
bool ValidateWalletFileName(const std::string& input, std::string& normalizedOut, std::string& error);

/**
 * Create and initialize a new HD wallet file.
 *
 * recoveryInput accepts a 12/24-word BIP39 English recovery phrase or the
 * wallet HD master key encoded as WIF or 64-character hex. If nKeys is zero a standard wallet with a
 * primary P2PKH receive address is created. Otherwise a multisig P2SH receive
 * address requiring nRequired of nKeys keys is created. When createQAddress is
 * true an independent ML-DSA-44 Q address is also added to the wallet.
 */
bool CreateWallet(const std::string& walletFile,
                  const std::string& recoveryInput,
                  int nRequired,
                  int nKeys,
                  bool createQAddress,
                  std::string& primaryAddress,
                  std::string& qAddress,
                  std::string& redeemScriptHex,
                  bool& restoredFromExtKey,
                  std::string& error);

} // namespace walletseed

#endif // BITCOIN_WALLET_WALLETSEED_H
