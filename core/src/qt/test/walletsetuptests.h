// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_TEST_WALLETSETUPTESTS_H
#define BITCOIN_QT_TEST_WALLETSETUPTESTS_H

#include <QObject>
#include <QTest>

class WalletSetupTests : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void choiceTests();
    void createTests();
    void restoreTests();
};

#endif // BITCOIN_QT_TEST_WALLETSETUPTESTS_H
