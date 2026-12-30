// Copyright (c) 2011-2021 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/receiverequestdialog.h>
#include <qt/forms/ui_receiverequestdialog.h>

#include <addresstype.h>
#include <key_io.h>
#include <outputtype.h>

#include <qt/bitcoinunits.h>
#include <qt/guiutil.h>
#include <stealth.h>
#include <qt/optionsmodel.h>
#include <qt/qrimagewidget.h>
#include <qt/walletmodel.h>

#include <QDialog>
#include <QDialogButtonBox>
#include <QIcon>
#include <QPushButton>
#include <QString>

#include <variant>

#include <config/bitcoin-config.h> // IWYU pragma: keep

ReceiveRequestDialog::ReceiveRequestDialog(QWidget* parent)
    : QDialog(parent, GUIUtil::dialog_flags),
      ui(new Ui::ReceiveRequestDialog)
{
    ui->setupUi(this);

    QPushButton* close_button{ui->buttonBox->button(QDialogButtonBox::Close)};
    close_button->setIcon(QIcon());
    close_button->setAutoDefault(false);

    GUIUtil::handleCloseWindowShortcut(this);
}

ReceiveRequestDialog::~ReceiveRequestDialog()
{
    delete ui;
}

void ReceiveRequestDialog::setModel(WalletModel *_model)
{
    this->model = _model;

    if (_model)
        connect(_model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &ReceiveRequestDialog::updateInfo);

    // update the display unit if necessary
    update();
}

void ReceiveRequestDialog::setInfo(const SendCoinsRecipient &_info)
{
    this->info = _info;

    const CTxDestination destination{DecodeDestination(info.address.toStdString())};
    const auto type{OutputTypeFromDestination(destination)};
    const bool quantum{type && IsPQOutputType(*type)};
    const bool stealth{CStealthAddress{}.Decode(info.address.toStdString())};
    QString kind{tr("CLASSIC")};
    if (stealth) {
        kind = tr("STEALTH");
    } else if (quantum) {
        kind = tr("QUANTUM Q");
    } else if (type == OutputType::BECH32 || std::holds_alternative<ScriptHash>(destination)) {
        kind = tr("SEGWIT");
    } else if (type == OutputType::BECH32M) {
        kind = tr("TAPROOT");
    }
    setWindowTitle(quantum ? tr("Quantum Q address") : stealth ? tr("Reusable stealth address") : tr("Request payment to %1").arg(info.label.isEmpty() ? info.address : info.label));
    ui->dialogTitle->setText(quantum ? tr("Quantum address ready") : tr("Payment request ready"));
    ui->dialogSubtitle->setText(quantum ? tr("Share this Q address or QR code. Payments are protected by ML-DSA-44.") : tr("Share this payment request or QR code with the payer."));
    ui->requestBadge->setText(kind);
    GUIUtil::SetStyleProperty(ui->requestBadge, "quantumRequest", quantum);

#ifdef USE_QRCODE
    if (ui->qr_code->setQR(GUIUtil::formatBitcoinURI(info), info.address)) {
        connect(ui->btnSaveAs, &QPushButton::clicked, ui->qr_code, &QRImageWidget::saveImage);
    } else {
        ui->btnSaveAs->setEnabled(false);
    }
#else
    ui->btnSaveAs->hide();
    ui->qrCard->hide();
#endif

    updateInfo();

    ui->btnVerify->setVisible(model->wallet().hasExternalSigner());

    connect(ui->btnVerify, &QPushButton::clicked, [this] {
        model->displayAddress(info.address.toStdString());
    });
}

void ReceiveRequestDialog::updateInfo()
{
    if (!model) return;

    const QString uri{GUIUtil::HtmlEscape(GUIUtil::formatBitcoinURI(info))};
    const QString fixed_pitch{QString("font-family:'%1'; font-size:9pt;").arg(GUIUtil::fixedPitchFont().family())};
    QString rows;
    const auto add_row = [&rows](const QString& name, const QString& value) {
        rows += QString("<tr><td style=\"color:#8faec4; padding-right:12px;\"><b>%1</b></td><td style=\"color:#eef7ff;\">%2</td></tr>").arg(name, value);
    };
    add_row(tr("Address"), QString("<span style=\"%1\">%2</span>").arg(fixed_pitch, GUIUtil::HtmlEscape(info.address)));
    add_row(tr("URI"), QString("<a href=\"%2\" style=\"%1 color:#8ef9e7;\">%2</a>").arg(fixed_pitch, uri));
    if (info.amount) add_row(tr("Amount"), BitcoinUnits::formatWithUnit(model->getOptionsModel()->getDisplayUnit(), info.amount));
    if (!info.label.isEmpty()) add_row(tr("Label"), GUIUtil::HtmlEscape(info.label));
    if (!info.message.isEmpty()) add_row(tr("Message"), GUIUtil::HtmlEscape(info.message));
    if (!model->getWalletName().isEmpty()) add_row(tr("Wallet"), GUIUtil::HtmlEscape(model->getWalletName()));
    ui->outUri->setHtml("<table cellspacing=\"0\" cellpadding=\"4\">" + rows + "</table>");
}

void ReceiveRequestDialog::on_btnCopyURI_clicked()
{
    GUIUtil::setClipboard(GUIUtil::formatBitcoinURI(info));
}

void ReceiveRequestDialog::on_btnCopyAddress_clicked()
{
    GUIUtil::setClipboard(info.address);
}
