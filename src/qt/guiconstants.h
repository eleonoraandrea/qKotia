// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_GUICONSTANTS_H
#define BITCOIN_QT_GUICONSTANTS_H

#include <chrono>
#include <cstdint>

using namespace std::chrono_literals;

/* A delay between model updates */
static constexpr auto MODEL_UPDATE_DELAY{250ms};

/* A delay between shutdown pollings */
static constexpr auto SHUTDOWN_POLLING_DELAY{200ms};

/* AskPassphraseDialog -- Maximum passphrase length */
static const int MAX_PASSPHRASE_SIZE = 1024;

/* BitcoinGUI -- Size of icons in status bar */
static const int STATUSBAR_ICONSIZE = 16;

static const bool DEFAULT_SPLASHSCREEN = true;

/* Invalid field background style */
#define STYLE_INVALID "border-color: #ff8f98; background-color: #3a1c28;"

/* Texts that tell whether something went well, on the dark ground of the windows */
#define STYLE_ERROR_TEXT "QLabel { color: #ff9ba3; }"
#define STYLE_WARNING_TEXT "QLabel { color: #ffd08a; }"
#define STYLE_SUCCESS_TEXT "QLabel { color: #6bf0d4; }"

/* Transaction list -- unconfirmed transaction */
#define COLOR_UNCONFIRMED QColor(127, 151, 171)
/* Transaction list -- negative amount */
#define COLOR_NEGATIVE QColor(255, 155, 163)
/* Transaction list -- bare address (without label) */
#define COLOR_BAREADDRESS QColor(145, 173, 197)
/* Transaction list -- TX status decoration - danger, tx needs attention */
#define COLOR_TX_STATUS_DANGER QColor(224, 122, 130)
/* Transaction list -- TX status decoration - default color */
#define COLOR_BLACK QColor(0, 0, 0)

/* Tooltips longer than this (in characters) are converted into rich text,
   so that they can be word-wrapped.
 */
static const int TOOLTIP_WRAP_THRESHOLD = 80;

/* Number of frames in spinner animation */
#define SPINNER_FRAMES 36

#define QAPP_ORG_NAME "Kotia"
#define QAPP_ORG_DOMAIN "kotia.org"
#define QAPP_APP_NAME_DEFAULT "kotia-Qt"
#define QAPP_APP_NAME_TESTNET "kotia-Qt-testnet"
#define QAPP_APP_NAME_TESTNET4 "kotia-Qt-testnet4"
#define QAPP_APP_NAME_SIGNET "kotia-Qt-signet"
#define QAPP_APP_NAME_REGTEST "kotia-Qt-regtest"

/* One gigabyte (GB) in bytes */
static constexpr uint64_t GB_BYTES{1000000000};

#endif // BITCOIN_QT_GUICONSTANTS_H
