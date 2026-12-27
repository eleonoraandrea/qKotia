// Copyright (c) 2011-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "receivecoinsdialog.h"
#include "ui_receivecoinsdialog.h"

#include "addressbookpage.h"
#include "addresstablemodel.h"
#include "bitcoinunits.h"
#include "config.h"
#include "dstencode.h"
#include "guiutil.h"
#include "optionsmodel.h"
#include "platformstyle.h"
#include "pqkey.h"
#include "receiverequestdialog.h"
#include "recentrequeststablemodel.h"
#include "stealthaddressdialog.h"
#include "walletmodel.h"
#include "walletdialogs.h"

#include <QAction>
#include <QCursor>
#include <QItemSelection>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QScrollBar>
#include <QStyle>
#include <QTextDocument>

namespace {
QIcon quantumActionIcon()
{
    QPixmap base(QStringLiteral(":/icons/quantum"));
    const auto colorized = [](const QPixmap& source, const QColor& color) {
        QPixmap pixmap = source;
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(), color);
        painter.end();
        return pixmap;
    };
    QIcon icon;
    icon.addPixmap(colorized(base, QColor("#03201e")));
    icon.addPixmap(colorized(base, QColor("#5d7a92")), QIcon::Disabled);
    return icon;
}
}

ReceiveCoinsDialog::ReceiveCoinsDialog(const PlatformStyle *platformStyle, const Config *cfg, QWidget *parent) :
    QDialog(parent),
    ui(new Ui::ReceiveCoinsDialog),
    columnResizingFixer(0),
    model(0),
    platformStyle(platformStyle),
    cfg(cfg)
{
    ui->setupUi(this);
    ui->gridLayout->setColumnStretch(1, 1);
    updatePQReceiving(false);

    if (!platformStyle->getImagesOnButtons()) {
        ui->clearButton->setIcon(QIcon());
        ui->generatePQButton->setIcon(QIcon());
        ui->createMultisigButton->setIcon(QIcon());
        ui->receiveButton->setIcon(QIcon());
        ui->showRequestButton->setIcon(QIcon());
        ui->removeRequestButton->setIcon(QIcon());
    } else {
        ui->clearButton->setIcon(platformStyle->SingleColorIcon(":/icons/remove"));
        ui->generatePQButton->setIcon(quantumActionIcon());
        ui->createMultisigButton->setIcon(platformStyle->SingleColorIcon(":/icons/add"));
        ui->receiveButton->setIcon(platformStyle->SingleColorIcon(":/icons/receiving_addresses"));
        ui->showRequestButton->setIcon(platformStyle->SingleColorIcon(":/icons/edit"));
        ui->removeRequestButton->setIcon(platformStyle->SingleColorIcon(":/icons/remove"));
    }

    // context menu actions
    QAction *copyURIAction = new QAction(tr("Copy URI"), this);
    QAction *copyLabelAction = new QAction(tr("Copy label"), this);
    QAction *copyMessageAction = new QAction(tr("Copy message"), this);
    QAction *copyAmountAction = new QAction(tr("Copy amount"), this);

    // context menu
    contextMenu = new QMenu(this);
    contextMenu->addAction(copyURIAction);
    contextMenu->addAction(copyLabelAction);
    contextMenu->addAction(copyMessageAction);
    contextMenu->addAction(copyAmountAction);

    // context menu signals
    connect(ui->recentRequestsView, SIGNAL(customContextMenuRequested(QPoint)), this, SLOT(showMenu(QPoint)));
    connect(copyURIAction, SIGNAL(triggered()), this, SLOT(copyURI()));
    connect(copyLabelAction, SIGNAL(triggered()), this, SLOT(copyLabel()));
    connect(copyMessageAction, SIGNAL(triggered()), this, SLOT(copyMessage()));
    connect(copyAmountAction, SIGNAL(triggered()), this, SLOT(copyAmount()));

    connect(ui->clearButton, SIGNAL(clicked()), this, SLOT(clear()));
}

void ReceiveCoinsDialog::setModel(WalletModel *model)
{
    if (this->model) {
        disconnect(this->model, SIGNAL(pqReceivingEnabledChanged(bool)), this, SLOT(updatePQReceiving(bool)));
        if (this->model->getOptionsModel())
            disconnect(this->model->getOptionsModel(), SIGNAL(displayUnitChanged(int)), this, SLOT(updateDisplayUnit()));
    }
    delete columnResizingFixer;
    columnResizingFixer = nullptr;
    ui->recentRequestsView->setModel(nullptr);
    ui->showRequestButton->setEnabled(false);
    ui->removeRequestButton->setEnabled(false);
    this->model = model;
    ui->stealthAddressesButton->setEnabled(model != nullptr);
    updatePQReceiving(model && model->isPQReceivingEnabled());
    if (model)
        connect(model, SIGNAL(pqReceivingEnabledChanged(bool)), this, SLOT(updatePQReceiving(bool)));

    if(model && model->getOptionsModel())
    {
        model->getRecentRequestsTableModel()->sort(RecentRequestsTableModel::Date, Qt::DescendingOrder);
        connect(model->getOptionsModel(), SIGNAL(displayUnitChanged(int)), this, SLOT(updateDisplayUnit()));
        updateDisplayUnit();

        QTableView* tableView = ui->recentRequestsView;

        tableView->verticalHeader()->hide();
        tableView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tableView->setModel(model->getRecentRequestsTableModel());
        tableView->setAlternatingRowColors(true);
        tableView->setSelectionBehavior(QAbstractItemView::SelectRows);
        tableView->setSelectionMode(QAbstractItemView::ContiguousSelection);
        tableView->setColumnWidth(RecentRequestsTableModel::Date, DATE_COLUMN_WIDTH);
        tableView->setColumnWidth(RecentRequestsTableModel::Label, LABEL_COLUMN_WIDTH);
        tableView->setColumnWidth(RecentRequestsTableModel::Amount, AMOUNT_MINIMUM_COLUMN_WIDTH);

        connect(tableView->selectionModel(),
            SIGNAL(selectionChanged(QItemSelection, QItemSelection)), this,
            SLOT(recentRequestsView_selectionChanged(QItemSelection, QItemSelection)));
        // Last 2 columns are set by the columnResizingFixer, when the table geometry is ready.
        columnResizingFixer = new GUIUtil::TableViewLastColumnResizingFixer(tableView, AMOUNT_MINIMUM_COLUMN_WIDTH, DATE_COLUMN_WIDTH, this);
    }
}

ReceiveCoinsDialog::~ReceiveCoinsDialog()
{
    delete ui;
}

void ReceiveCoinsDialog::on_stealthAddressesButton_clicked()
{
    if (model) {
        StealthAddressDialog dialog(model, this);
        dialog.exec();
    }
}

void ReceiveCoinsDialog::clear()
{
    ui->reqAmount->clear();
    ui->reqLabel->setText("");
    ui->reqMessage->setText("");
    ui->reuseAddress->setChecked(false);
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

void ReceiveCoinsDialog::updatePQReceiving(bool enabled)
{
    ui->generatePQButton->setEnabled(enabled);
    if (enabled) {
        ui->pqStatusTitle->setText(tr("Quantum Q active"));
        ui->pqStatus->setText(tr("Generate a post-quantum address protected by ML-DSA-44. Back up the full wallet after creating it."));
        ui->generatePQButton->setToolTip(tr("Create a new Q receiving address protected by ML-DSA-44 and show its QR code."));
    } else if (MLDSA44Available()) {
        ui->pqStatusTitle->setText(tr("Quantum Q inactive"));
        ui->pqStatus->setText(tr("Q addresses are inactive on this chain. You can still create a classic payment request."));
        ui->generatePQButton->setToolTip(tr("Q addresses are unavailable on this chain."));
    } else {
        ui->pqStatusTitle->setText(tr("Quantum Q unavailable"));
        ui->pqStatus->setText(tr("ML-DSA-44 is unavailable. Q addresses require OpenSSL 3.5 or later with ML-DSA-44 support."));
        ui->generatePQButton->setToolTip(tr("ML-DSA-44 is unavailable in this build."));
    }

    const auto refreshState = [enabled](QWidget *widget) {
        widget->setProperty("quantumActive", enabled);
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
    };
    refreshState(ui->quantumCard);
    refreshState(ui->quantumGlyph);
    refreshState(ui->pqStatusTitle);
    refreshState(ui->pqBadge);
    refreshState(ui->pqStatus);
}

void ReceiveCoinsDialog::on_receiveButton_clicked()
{
    createPaymentRequest(false);
}

void ReceiveCoinsDialog::on_generatePQButton_clicked()
{
    if (!model)
        return;
    if (!model->isPQReceivingEnabled()) {
        QMessageBox::warning(this, tr("Q addresses unavailable"),
            tr("Q addresses are not active on this chain. Create a classic payment request instead."));
        return;
    }
    createPaymentRequest(true);
}

void ReceiveCoinsDialog::on_createMultisigButton_clicked()
{
    if (!model)
        return;
    CreateMultisigAddressDialog dlg(model, this);
    if (dlg.exec() != QDialog::Accepted || dlg.address().isEmpty())
        return;
    SendCoinsRecipient info(dlg.address(), dlg.label(), 0, QString());
    ReceiveRequestDialog *dialog = new ReceiveRequestDialog(cfg, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModel(model->getOptionsModel());
    dialog->setInfo(info);
    dialog->show();
    if (model->getRecentRequestsTableModel())
        model->getRecentRequestsTableModel()->addNewRequest(info);
}

void ReceiveCoinsDialog::createPaymentRequest(bool postQuantum)
{
    if(!model || !model->getOptionsModel() || !model->getAddressTableModel() || !model->getRecentRequestsTableModel())
        return;

    if (postQuantum && !model->isPQReceivingEnabled()) {
        QMessageBox::warning(this, tr("Q addresses unavailable"),
            tr("Q addresses are not active on this chain. Create a classic payment request instead."));
        return;
    }

    if (!ui->reqAmount->isEmpty() && !ui->reqAmount->validate()) {
        QMessageBox::warning(this, tr("Invalid request amount"),
            tr("Enter a valid amount or leave the amount empty."));
        ui->reqAmount->setFocus();
        return;
    }

    QString address;
    QString label = ui->reqLabel->text();
    if (!postQuantum && ui->reuseAddress->isChecked())
    {
        /* Choose existing receiving address */
        AddressBookPage dlg(platformStyle, AddressBookPage::ForSelection, AddressBookPage::ReceivingTab, this);
        dlg.setModel(model->getAddressTableModel());
        if(dlg.exec())
        {
            address = dlg.getReturnValue();
            if (!canShareAddress(address))
                return;
            if(label.isEmpty()) /* If no label provided, use the previously used label */
            {
                label = model->getAddressTableModel()->labelForAddress(address);
            }
        } else {
            return;
        }
    } else {
        /* Generate new receiving address */
        const QString type = postQuantum ? AddressTableModel::ReceivePQ : AddressTableModel::Receive;
        address = model->getAddressTableModel()->addRow(type, label, "");
        if (address.isEmpty()) {
            if (postQuantum) {
                if (model->getAddressTableModel()->getEditStatus() == AddressTableModel::WALLET_UNLOCK_FAILURE) {
                    QMessageBox::warning(this, tr("Wallet locked"),
                        tr("Unlock the wallet to generate a Q address, then try again."));
                } else {
                    QMessageBox::warning(this, tr("Unable to create Q address"),
                        tr("The wallet could not generate a Q key. Make sure ML-DSA-44 is available and try again."));
                }
            }
            return;
        }
    }
    SendCoinsRecipient info(address, label,
        ui->reqAmount->value(), ui->reqMessage->text());
    ReceiveRequestDialog *dialog = new ReceiveRequestDialog(cfg, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setModel(model->getOptionsModel());
    dialog->setInfo(info);
    dialog->show();
    clear();

    /* Store request for later reference */
    model->getRecentRequestsTableModel()->addNewRequest(info);
}

void ReceiveCoinsDialog::on_recentRequestsView_doubleClicked(const QModelIndex &index)
{
    if (!model || !index.isValid())
        return;
    const RecentRequestsTableModel *submodel = model->getRecentRequestsTableModel();
    const SendCoinsRecipient& recipient = submodel->entry(index.row()).recipient;
    if (!canShareAddress(recipient.address))
        return;
    ReceiveRequestDialog *dialog = new ReceiveRequestDialog(cfg, this);
    dialog->setModel(model->getOptionsModel());
    dialog->setInfo(recipient);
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

    Q_FOREACH (const QModelIndex& index, selection) {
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

// We override the virtual resizeEvent of the QWidget to adjust tables column
// sizes as the tables width is proportional to the dialogs width.
void ReceiveCoinsDialog::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    if (columnResizingFixer)
        columnResizingFixer->stretchColumnWidth(RecentRequestsTableModel::Message);
}

void ReceiveCoinsDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)
    {
        // press return -> submit form
        if (ui->reqLabel->hasFocus() || ui->reqAmount->hasFocus() || ui->reqMessage->hasFocus())
        {
            event->accept();
            on_receiveButton_clicked();
            return;
        }
    }

    this->QDialog::keyPressEvent(event);
}

QModelIndex ReceiveCoinsDialog::selectedRow()
{
    if (!model || !model->getRecentRequestsTableModel() || !ui->recentRequestsView->selectionModel())
        return QModelIndex();
    QModelIndexList selection = ui->recentRequestsView->selectionModel()->selectedRows();
    if (selection.empty())
        return QModelIndex();
    // correct for selection mode ContiguousSelection
    QModelIndex firstIndex = selection.at(0);
    return firstIndex;
}

// copy column of selected row to clipboard
void ReceiveCoinsDialog::copyColumnToClipboard(int column)
{
    QModelIndex firstIndex = selectedRow();
    if (!firstIndex.isValid())
    {
        return;
    }
    GUIUtil::setClipboard(model->getRecentRequestsTableModel()
                              ->data(firstIndex.sibling(firstIndex.row(), column), Qt::EditRole)
                              .toString());
}

// context menu
void ReceiveCoinsDialog::showMenu(const QPoint &point)
{
    if (!selectedRow().isValid())
    {
        return;
    }
    contextMenu->exec(QCursor::pos());
}

// context menu action: copy URI
void ReceiveCoinsDialog::copyURI()
{
    QModelIndex sel = selectedRow();
    if (!sel.isValid())
    {
        return;
    }

    const RecentRequestsTableModel *const submodel = model->getRecentRequestsTableModel();
    const SendCoinsRecipient& recipient = submodel->entry(sel.row()).recipient;
    if (canShareAddress(recipient.address))
        GUIUtil::setClipboard(GUIUtil::formatBitcoinURI(*cfg, recipient));
}

bool ReceiveCoinsDialog::canShareAddress(const QString& address)
{
    const CTxDestination destination = DecodeDestination(address.toStdString());
    if (!boost::get<CPQKeyID>(&destination) || model->isPQReceivingEnabled())
        return true;

    QMessageBox::warning(this, tr("Q address unavailable"),
        tr("Q addresses are inactive on this chain. Share a classic payment request instead."));
    return false;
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
