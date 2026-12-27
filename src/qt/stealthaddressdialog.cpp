// Copyright (c) 2024 Bitcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/stealthaddressdialog.h"
#include "qt/guiutil.h"
#include "qt/walletmodel.h"
#include "ui_stealthaddressdialog.h"

#include <QApplication>
#include <QClipboard>
#include <QHeaderView>
#include <QInputDialog>
#include <QMessageBox>

StealthAddressDialog::StealthAddressDialog(WalletModel* walletModel, QWidget* parent)
    : QDialog(parent), ui(new Ui::StealthAddressDialog), walletModel(walletModel)
{
    ui->setupUi(this);
    ui->addressList->setColumnCount(2);
    ui->addressList->setHorizontalHeaderLabels({tr("Label"), tr("Address")});
    ui->addressList->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    ui->addressList->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    ui->addressList->setColumnWidth(0, 130);
    ui->addressList->verticalHeader()->hide();
    ui->selectedAddress->setFont(GUIUtil::fixedPitchFont());
    updateAddressList();
    ui->newAddressButton->setFocus();
}

StealthAddressDialog::~StealthAddressDialog()
{
    delete ui;
}

void StealthAddressDialog::updateAddressList(const QString& selected)
{
    const auto addresses = walletModel->getStealthAddresses();
    ui->addressList->setRowCount(addresses.size());
    int selection = 0;
    for (int row = 0; row < addresses.size(); ++row) {
        const QString& address = addresses[row].first;
        const QString& label = addresses[row].second;
        QTableWidgetItem* labelItem = new QTableWidgetItem(label.isEmpty() ? tr("(no label)") : label);
        labelItem->setToolTip(label);
        QTableWidgetItem* addressItem = new QTableWidgetItem(address);
        addressItem->setToolTip(address);
        ui->addressList->setItem(row, 0, labelItem);
        ui->addressList->setItem(row, 1, addressItem);
        if (address == selected)
            selection = row;
    }
    if (!addresses.isEmpty())
        ui->addressList->selectRow(selection);
    ui->statusLabel->setText(addresses.isEmpty() ? tr("No stealth addresses yet. Choose New stealth address to create one.") :
                            tr("Stealth addresses in wallet: %1").arg(addresses.size()));
    on_addressList_itemSelectionChanged();
}

void StealthAddressDialog::on_newAddressButton_clicked()
{
    bool accepted;
    const QString label = QInputDialog::getText(this, tr("New stealth address"), tr("Label (optional):"),
                                                QLineEdit::Normal, QString(), &accepted);
    if (!accepted)
        return;
    QString address, error;
    if (!walletModel->createStealthAddress(label, address, error)) {
        QMessageBox::warning(this, tr("New stealth address"), error);
        return;
    }
    updateAddressList(address);
    ui->statusLabel->setText(tr("Address created. Back up the full wallet before sharing it."));
}

void StealthAddressDialog::on_addressList_itemSelectionChanged()
{
    const int row = ui->addressList->currentRow();
    const QTableWidgetItem* item = row >= 0 ? ui->addressList->item(row, 1) : nullptr;
    const QString address = item ? item->text() : QString();
    ui->selectedAddress->setText(address);
    ui->selectedAddress->setToolTip(address);
    ui->selectedAddress->setCursorPosition(0);
    ui->copyAddressButton->setEnabled(item != nullptr);
}

void StealthAddressDialog::on_copyAddressButton_clicked()
{
    if (ui->selectedAddress->text().isEmpty())
        return;
    QApplication::clipboard()->setText(ui->selectedAddress->text());
    ui->statusLabel->setText(tr("Stealth address copied."));
}
