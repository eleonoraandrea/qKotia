// Copyright (c) 2024 Bitcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_STEALTHADDRESSDIALOG_H
#define BITCOIN_QT_STEALTHADDRESSDIALOG_H

#include <QDialog>

class WalletModel;

namespace Ui {
    class StealthAddressDialog;
}

/**
 * Dialog for managing stealth addresses
 */
class StealthAddressDialog : public QDialog
{
    Q_OBJECT

public:
    explicit StealthAddressDialog(WalletModel *walletModel, QWidget *parent = nullptr);
    ~StealthAddressDialog();

private Q_SLOTS:
    void on_newAddressButton_clicked();
    void on_copyAddressButton_clicked();
    void on_addressList_itemSelectionChanged();

private:
    Ui::StealthAddressDialog *ui;
    WalletModel *walletModel;
    void updateAddressList(const QString& selected = QString());
};

#endif // BITCOIN_QT_STEALTHADDRESSDIALOG_H
