// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <addresstype.h>
#include <chainparams.h>
#include <key_io.h>
#include <outputtype.h>
#include <wallet/wallet.h>

#include <qt/receivecoinsdialog.h>
#include <qt/forms/ui_receivecoinsdialog.h>

#include <qt/addresstablemodel.h>
#include <qt/clientmodel.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/receiverequestdialog.h>
#include <qt/recentrequeststablemodel.h>
#include <qt/walletmodel.h>

#include <QAction>
#include <QCursor>
#include <QLabel>
#include <QMessageBox>
#include <QScrollBar>
#include <QSettings>
#include <QTextDocument>

#include <initializer_list>
#include <string>

ReceiveCoinsDialog::ReceiveCoinsDialog(const PlatformStyle *_platformStyle, QWidget *parent) :
    QDialog(parent, GUIUtil::dialog_flags),
    ui(new Ui::ReceiveCoinsDialog),
    platformStyle(_platformStyle)
{
    ui->setupUi(this);

    if (!_platformStyle->getImagesOnButtons()) {
        ui->clearButton->setIcon(QIcon());
        ui->receiveButton->setIcon(QIcon());
        ui->showRequestButton->setIcon(QIcon());
        ui->removeRequestButton->setIcon(QIcon());
    } else {
        ui->clearButton->setIcon(_platformStyle->SingleColorIcon(":/icons/remove"));
        ui->receiveButton->setIcon(_platformStyle->ActionIcon(":/icons/receiving_addresses"));
        ui->showRequestButton->setIcon(_platformStyle->SingleColorIcon(":/icons/eye"));
        ui->removeRequestButton->setIcon(_platformStyle->SingleColorIcon(":/icons/remove"));
    }

    // context menu
    contextMenu = new QMenu(this);
    contextMenu->addAction(tr("Copy &URI"), this, &ReceiveCoinsDialog::copyURI);
    contextMenu->addAction(tr("&Copy address"), this, &ReceiveCoinsDialog::copyAddress);
    copyLabelAction = contextMenu->addAction(tr("Copy &label"), this, &ReceiveCoinsDialog::copyLabel);
    copyMessageAction = contextMenu->addAction(tr("Copy &message"), this, &ReceiveCoinsDialog::copyMessage);
    copyAmountAction = contextMenu->addAction(tr("Copy &amount"), this, &ReceiveCoinsDialog::copyAmount);
    connect(ui->recentRequestsView, &QWidget::customContextMenuRequested, this, &ReceiveCoinsDialog::showMenu);

    connect(ui->clearButton, &QPushButton::clicked, this, &ReceiveCoinsDialog::clear);

    QTableView* tableView = ui->recentRequestsView;
    tableView->verticalHeader()->hide();
    tableView->setAlternatingRowColors(true);
    tableView->setSelectionBehavior(QAbstractItemView::SelectRows);
    tableView->setSelectionMode(QAbstractItemView::ContiguousSelection);
}

void ReceiveCoinsDialog::setModel(WalletModel *_model)
{
    this->model = _model;

    if(_model && _model->getOptionsModel())
    {
        _model->getRecentRequestsTableModel()->sort(RecentRequestsTableModel::Date, Qt::DescendingOrder);
        connect(_model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &ReceiveCoinsDialog::updateDisplayUnit);
        updateDisplayUnit();

        QTableView* tableView = ui->recentRequestsView;
        tableView->setModel(_model->getRecentRequestsTableModel());

        // There are no columns before the table has its model
        QHeaderView* header{tableView->horizontalHeader()};
        QSettings settings;
        if (!header->restoreState(settings.value("RecentRequestsViewHeaderState").toByteArray())) {
            tableView->setColumnWidth(RecentRequestsTableModel::Date, DATE_COLUMN_WIDTH);
            tableView->setColumnWidth(RecentRequestsTableModel::Label, LABEL_COLUMN_WIDTH);
            tableView->setColumnWidth(RecentRequestsTableModel::Amount, AMOUNT_MINIMUM_COLUMN_WIDTH);
            header->setMinimumSectionSize(MINIMUM_COLUMN_WIDTH);
        }
        // The message takes the room that the other columns leave
        header->setStretchLastSection(false);
        header->setSectionResizeMode(RecentRequestsTableModel::Message, QHeaderView::Stretch);
        tableView->sortByColumn(RecentRequestsTableModel::Date, Qt::DescendingOrder);
        // At the end of the program the wallets are deleted before their pages
        connect(_model, &QObject::destroyed, this, &ReceiveCoinsDialog::saveColumnWidths);

        connect(tableView->selectionModel(),
            &QItemSelectionModel::selectionChanged, this,
            &ReceiveCoinsDialog::recentRequestsView_selectionChanged);

        updateAddressTypes();

        // Set the button to be enabled or disabled based on whether the wallet can give out new addresses.
        ui->receiveButton->setEnabled(model->wallet().canGetAddresses());

        // Enable/disable the receive button if the wallet is now able/unable to give out new addresses.
        connect(model, &WalletModel::canGetAddressesChanged, this, [this] {
            ui->receiveButton->setEnabled(model->wallet().canGetAddresses());
            updateAddressTypes();
        });
        // Every block can bring the start of the other types nearer
        connect(&model->clientModel(), &ClientModel::numBlocksChanged, this, [this] {
            if (!ui->addressTypesHint->text().isEmpty()) updateAddressTypesHint();
        });
    }
}

void ReceiveCoinsDialog::updateAddressTypes()
{
    // Keep the choice of the user
    const int selected{ui->addressType->count() ? ui->addressType->currentData().toInt() : static_cast<int>(model->wallet().getDefaultAddressType())};
    ui->addressType->clear();
    auto add_address_type = [&](OutputType type, const QString& name, const std::string& beginning, const QString& tooltip) {
        const auto index = ui->addressType->count();
        ui->addressType->addItem(QString("%1 (%2...)").arg(name, QString::fromStdString(beginning)), static_cast<int>(type));
        ui->addressType->setItemData(index, tooltip, Qt::ToolTipRole);
        if (static_cast<int>(type) == selected) ui->addressType->setCurrentIndex(index);
    };
    const CChainParams& params{Params()};
    // All addresses of such a type begin with the same letter
    const auto letter = [](const CTxDestination& dest) { return EncodeDestination(dest).substr(0, 1); };
    const QString no_protection{" " + tr("It is not protected against quantum computers.")};

    add_address_type(OutputType::LEGACY, tr("Classic"), letter(PKHash()), tr("The address every Kotia wallet knows.") + no_protection);
    const QString quantum{tr("A post-quantum address protected by ML-DSA-44.") + " " + (model->wallet().hasMnemonic() ? tr("Your words restore it.") : tr("Back up the wallet file after creating it."))};
    if (model->wallet().canGetAddressType(OutputType::PQ_LEGACY)) {
        add_address_type(OutputType::PQ_LEGACY, tr("Quantum Q"), letter(PQKeyHash()), quantum + " " + tr("Spending its coins takes more space than spending classic ones."));
    }
    if (model->wallet().canGetAddressType(OutputType::PQ_SEGWIT)) {
        add_address_type(OutputType::PQ_SEGWIT, tr("Quantum Q"), params.P2MRHRP() + "1z", quantum + " " + tr("Spending its coins takes about a quarter of the space of the other Q addresses, but older wallets do not know it."));
    }
    if (model->wallet().canGetAddressType(OutputType::BECH32)) {
        add_address_type(OutputType::BECH32, tr("SegWit"), params.Bech32HRP() + "1q", tr("Spending its coins takes less space than spending classic ones, but older wallets do not know it.") + no_protection);
    }
    if (model->wallet().canGetAddressType(OutputType::P2SH_SEGWIT)) {
        add_address_type(OutputType::P2SH_SEGWIT, tr("SegWit"), letter(ScriptHash()), tr("A SegWit address in an older form, for payments from wallets that do not know the newer one.") + no_protection);
    }
    if (model->wallet().canGetAddressType(OutputType::BECH32M)) {
        add_address_type(OutputType::BECH32M, tr("Taproot"), params.Bech32HRP() + "1p", tr("The public key is part of the address. Older wallets do not know it.") + no_protection);
    }
    if (model->wallet().isLegacy() && !model->wallet().privateKeysDisabled()) {
        ui->addressType->addItem(tr("Stealth (reusable)"), -1);
        if (selected == -1) ui->addressType->setCurrentIndex(ui->addressType->count() - 1);
    }
    updateAddressTypesHint();
}

void ReceiveCoinsDialog::updateAddressTypesHint()
{
    // All types that wait start together
    const QString reason{QString::fromStdString(model->wallet().getWaitingReason(OutputType::BECH32).translated)};
    ui->addressTypesHint->setText(reason);
    ui->addressTypesHint->setVisible(!reason.isEmpty());

    const bool active{model->wallet().canGetAddressType(OutputType::PQ_LEGACY)};
    ui->pqStatusTitle->setText(active ? tr("Quantum Q active") : tr("Quantum Q inactive"));
    ui->pqStatus->setText(!active ? tr("This wallet cannot create Q addresses.") : tr("Choose Quantum Q in the list to get an address protected by post-quantum signatures.") + " " + (model->wallet().hasMnemonic() ? tr("Your words restore it.") : tr("Back up the wallet file after creating it.")));
    for (QWidget* widget : std::initializer_list<QWidget*>{ui->quantumCard, ui->quantumGlyph, ui->pqStatusTitle, ui->pqBadge, ui->pqStatus, ui->addressTypesHint}) {
        GUIUtil::SetStyleProperty(widget, "quantumActive", active);
    }
}

ReceiveCoinsDialog::~ReceiveCoinsDialog()
{
    saveColumnWidths();
    delete ui;
}

void ReceiveCoinsDialog::saveColumnWidths()
{
    // The columns are gone once the model of the table is deleted
    const QHeaderView* header{ui->recentRequestsView->horizontalHeader()};
    if (header->count() == 0) return;
    QSettings settings;
    settings.setValue("RecentRequestsViewHeaderState", header->saveState());
}

void ReceiveCoinsDialog::clear()
{
    ui->reqAmount->clear();
    ui->reqLabel->setText("");
    ui->reqMessage->setText("");
    updateDisplayUnit();
}

void ReceiveCoinsDialog::reject()
{
    clear();
}

void ReceiveCoinsDialog::accept()
{
    clear();
}

void ReceiveCoinsDialog::updateDisplayUnit()
{
    if(model && model->getOptionsModel())
    {
        ui->reqAmount->setDisplayUnit(model->getOptionsModel()->getDisplayUnit());
    }
}

void ReceiveCoinsDialog::on_receiveButton_clicked()
{
    if(!model || !model->getOptionsModel() || !model->getAddressTableModel() || !model->getRecentRequestsTableModel())
        return;

    QString address;
    QString label = ui->reqLabel->text();
    if (ui->addressType->currentData().toInt() == -1) {
        auto unlock = model->requestUnlock();
        if (!unlock.isValid()) return;
        auto result = model->wallet().getNewStealthAddress(label.toStdString());
        if (!result) {
            QMessageBox::critical(this, tr("Stealth address"), QString::fromStdString(util::ErrorString(result).translated));
            return;
        }
        SendCoinsRecipient info(QString::fromStdString(*result), label,
            ui->reqAmount->value(), ui->reqMessage->text());
        auto* dialog = new ReceiveRequestDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setModel(model);
        dialog->setInfo(info);
        dialog->show();
        model->getRecentRequestsTableModel()->addNewRequest(info);
        clear();
        return;
    }
    /* Generate new receiving address */
    const OutputType address_type = (OutputType)ui->addressType->currentData().toInt();
    address = model->getAddressTableModel()->addRow(AddressTableModel::Receive, label, "", address_type);

    switch(model->getAddressTableModel()->getEditStatus())
    {
    case AddressTableModel::EditStatus::OK: {
        // Success
        SendCoinsRecipient info(address, label,
            ui->reqAmount->value(), ui->reqMessage->text());
        ReceiveRequestDialog *dialog = new ReceiveRequestDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setModel(model);
        dialog->setInfo(info);
        dialog->show();

        /* Store request for later reference */
        model->getRecentRequestsTableModel()->addNewRequest(info);
        break;
    }
    case AddressTableModel::EditStatus::WALLET_UNLOCK_FAILURE:
        QMessageBox::critical(this, windowTitle(),
            tr("Could not unlock wallet."),
            QMessageBox::Ok, QMessageBox::Ok);
        break;
    case AddressTableModel::EditStatus::KEY_GENERATION_FAILURE:
        QMessageBox::critical(this, windowTitle(),
            tr("Could not generate new %1 address").arg(QString::fromStdString(FormatOutputType(address_type))),
            QMessageBox::Ok, QMessageBox::Ok);
        break;
    // These aren't valid return values for our action
    case AddressTableModel::EditStatus::INVALID_ADDRESS:
    case AddressTableModel::EditStatus::DUPLICATE_ADDRESS:
    case AddressTableModel::EditStatus::NO_CHANGES:
        assert(false);
    }
    clear();
}

void ReceiveCoinsDialog::on_recentRequestsView_doubleClicked(const QModelIndex &index)
{
    const RecentRequestsTableModel *submodel = model->getRecentRequestsTableModel();
    ReceiveRequestDialog *dialog = new ReceiveRequestDialog(this);
    dialog->setModel(model);
    dialog->setInfo(submodel->entry(index.row()).recipient);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}

void ReceiveCoinsDialog::recentRequestsView_selectionChanged(const QItemSelection &selected, const QItemSelection &deselected)
{
    // Enable Show/Remove buttons only if anything is selected.
    bool enable = !ui->recentRequestsView->selectionModel()->selectedRows().isEmpty();
    ui->showRequestButton->setEnabled(enable);
    ui->removeRequestButton->setEnabled(enable);
}

void ReceiveCoinsDialog::on_showRequestButton_clicked()
{
    if(!model || !model->getRecentRequestsTableModel() || !ui->recentRequestsView->selectionModel())
        return;
    QModelIndexList selection = ui->recentRequestsView->selectionModel()->selectedRows();

    for (const QModelIndex& index : selection) {
        on_recentRequestsView_doubleClicked(index);
    }
}

void ReceiveCoinsDialog::on_removeRequestButton_clicked()
{
    if(!model || !model->getRecentRequestsTableModel() || !ui->recentRequestsView->selectionModel())
        return;
    QModelIndexList selection = ui->recentRequestsView->selectionModel()->selectedRows();
    if(selection.empty())
        return;
    // correct for selection mode ContiguousSelection
    QModelIndex firstIndex = selection.at(0);
    model->getRecentRequestsTableModel()->removeRows(firstIndex.row(), selection.length(), firstIndex.parent());
}

QModelIndex ReceiveCoinsDialog::selectedRow()
{
    if(!model || !model->getRecentRequestsTableModel() || !ui->recentRequestsView->selectionModel())
        return QModelIndex();
    QModelIndexList selection = ui->recentRequestsView->selectionModel()->selectedRows();
    if(selection.empty())
        return QModelIndex();
    // correct for selection mode ContiguousSelection
    QModelIndex firstIndex = selection.at(0);
    return firstIndex;
}

// copy column of selected row to clipboard
void ReceiveCoinsDialog::copyColumnToClipboard(int column)
{
    QModelIndex firstIndex = selectedRow();
    if (!firstIndex.isValid()) {
        return;
    }
    GUIUtil::setClipboard(model->getRecentRequestsTableModel()->index(firstIndex.row(), column).data(Qt::EditRole).toString());
}

// context menu
void ReceiveCoinsDialog::showMenu(const QPoint &point)
{
    const QModelIndex sel = selectedRow();
    if (!sel.isValid()) {
        return;
    }

    // disable context menu actions when appropriate
    const RecentRequestsTableModel* const submodel = model->getRecentRequestsTableModel();
    const RecentRequestEntry& req = submodel->entry(sel.row());
    copyLabelAction->setDisabled(req.recipient.label.isEmpty());
    copyMessageAction->setDisabled(req.recipient.message.isEmpty());
    copyAmountAction->setDisabled(req.recipient.amount == 0);

    contextMenu->exec(QCursor::pos());
}

// context menu action: copy URI
void ReceiveCoinsDialog::copyURI()
{
    QModelIndex sel = selectedRow();
    if (!sel.isValid()) {
        return;
    }

    const RecentRequestsTableModel * const submodel = model->getRecentRequestsTableModel();
    const QString uri = GUIUtil::formatBitcoinURI(submodel->entry(sel.row()).recipient);
    GUIUtil::setClipboard(uri);
}

// context menu action: copy address
void ReceiveCoinsDialog::copyAddress()
{
    const QModelIndex sel = selectedRow();
    if (!sel.isValid()) {
        return;
    }

    const RecentRequestsTableModel* const submodel = model->getRecentRequestsTableModel();
    const QString address = submodel->entry(sel.row()).recipient.address;
    GUIUtil::setClipboard(address);
}

// context menu action: copy label
void ReceiveCoinsDialog::copyLabel()
{
    copyColumnToClipboard(RecentRequestsTableModel::Label);
}

// context menu action: copy message
void ReceiveCoinsDialog::copyMessage()
{
    copyColumnToClipboard(RecentRequestsTableModel::Message);
}

// context menu action: copy amount
void ReceiveCoinsDialog::copyAmount()
{
    copyColumnToClipboard(RecentRequestsTableModel::Amount);
}
