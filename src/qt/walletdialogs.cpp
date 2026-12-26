// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "walletdialogs.h"

#include "guiutil.h"
#include "pqkey.h"
#include "wallet/walletseed.h"
#include "walletmodel.h"

#include "fs.h"
#include "util.h"

#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>

namespace {

QLabel *makeDialogTitle(const QString &text, QWidget *parent)
{
    QLabel *label = new QLabel(text, parent);
    QFont f = label->font();
    f.setPointSize(15);
    f.setBold(true);
    label->setFont(f);
    return label;
}

QLabel *makeDialogSubtitle(const QString &text, QWidget *parent)
{
    QLabel *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setProperty("walletSupporting", true);
    return label;
}

QLabel *makeNoteLabel(const QString &text, QWidget *parent, const QString &color = QStringLiteral("#9fb8cc"))
{
    QLabel *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("QLabel { color: %1; }").arg(color));
    return label;
}

QFrame *makePanel(QWidget *parent)
{
    QFrame *panel = new QFrame(parent);
    panel->setProperty("walletPanel", true);
    return panel;
}

QPushButton *makeCopyButton(QWidget *parent)
{
    QPushButton *button = new QPushButton(QObject::tr("Copy"), parent);
    button->setAutoDefault(false);
    button->setMinimumWidth(76);
    return button;
}

void setMonospace(QWidget *widget, const QFont &font)
{
    widget->setFont(font);
}

} // namespace

// ---------------------------------------------------------------------------
// CreateWalletDialog
// ---------------------------------------------------------------------------

CreateWalletDialog::CreateWalletDialog(QWidget *parent) :
    QDialog(parent),
    m_pages(0),
    m_walletNameEdit(0),
    m_walletTypeCombo(0),
    m_multisigLabel(0),
    m_multisigWidget(0),
    m_requiredSpin(0),
    m_totalSpin(0),
    m_seedModeCombo(0),
    m_phraseEdit(0),
    m_phraseInfo(0),
    m_qAddressCheck(0),
    m_createButton(0),
    m_resultRecoveryEdit(0),
    m_resultRecoveryLabel(0),
    m_resultPrimaryEdit(0),
    m_resultPrimaryLabel(0),
    m_resultQRow(0),
    m_resultQEdit(0),
    m_resultRedeemRow(0),
    m_resultRedeemEdit(0),
    m_confirmSavedCheck(0),
    m_openButton(0),
    m_multisig(false),
    m_required(0),
    m_totalKeys(0),
    m_created(false)
{
    setWindowTitle(tr("Create New Wallet"));
    setModal(true);
    setMinimumWidth(660);

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(buildFormPage());
    m_pages->addWidget(buildResultPage());

    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(22, 20, 22, 20);
    mainLayout->addWidget(m_pages);

    onTypeChanged(m_walletTypeCombo->currentIndex());
    onSeedModeChanged(m_seedModeCombo->currentIndex());
    adjustSize();
}

QString CreateWalletDialog::suggestWalletName() const
{
    const fs::path dataDir = GetDataDir();
    if (!fs::exists(dataDir / "wallet.dat"))
        return QStringLiteral("wallet.dat");
    for (int i = 2; i < 1000; ++i) {
        const std::string candidate = strprintf("wallet%d.dat", i);
        if (!fs::exists(dataDir / candidate))
            return QString::fromStdString(candidate);
    }
    return QStringLiteral("wallet-new.dat");
}

QWidget *CreateWalletDialog::buildFormPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    layout->addWidget(makeDialogTitle(tr("Create a new wallet"), page));
    layout->addWidget(makeDialogSubtitle(
        tr("Set up a new HD wallet with a recovery phrase, or a multisig wallet whose keys are "
           "protected by an m-of-n P2SH script. The wallet is stored in the current data directory."), page));

    QFrame *panel = makePanel(page);
    QVBoxLayout *panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(18, 16, 18, 16);
    panelLayout->setSpacing(12);

    QFormLayout *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);

    m_walletNameEdit = new QLineEdit(panel);
    m_walletNameEdit->setText(suggestWalletName());
    m_walletNameEdit->setPlaceholderText(tr("e.g. savings.dat"));
    m_walletNameEdit->setToolTip(tr("The wallet file name inside the Kotia data directory. '.dat' is added automatically."));
    form->addRow(tr("Wallet &file:"), m_walletNameEdit);

    m_walletTypeCombo = new QComboBox(panel);
    m_walletTypeCombo->addItem(tr("Standard HD wallet (recovery phrase)"), 0);
    m_walletTypeCombo->addItem(tr("Multisig HD wallet (m-of-n P2SH)"), 1);
    m_walletTypeCombo->setToolTip(tr("Choose a standard key wallet or a wallet whose primary receive address requires m of n keys."));
    form->addRow(tr("Wallet &type:"), m_walletTypeCombo);

    m_multisigWidget = new QWidget(panel);
    QHBoxLayout *msLayout = new QHBoxLayout(m_multisigWidget);
    msLayout->setContentsMargins(0, 0, 0, 0);
    msLayout->setSpacing(8);
    QLabel *msLabel = new QLabel(tr("Required signatures:"), m_multisigWidget);
    m_requiredSpin = new QSpinBox(m_multisigWidget);
    m_requiredSpin->setRange(1, 7);
    m_requiredSpin->setValue(2);
    m_requiredSpin->setMinimumWidth(70);
    m_requiredSpin->setToolTip(tr("Number of wallet keys required to spend funds from the multisig address."));
    QLabel *ofLabel = new QLabel(tr("of"), m_multisigWidget);
    m_totalSpin = new QSpinBox(m_multisigWidget);
    m_totalSpin->setRange(2, 7);
    m_totalSpin->setValue(3);
    m_totalSpin->setMinimumWidth(70);
    m_totalSpin->setToolTip(tr("Total number of keys in the multisig address (2 to 7)."));
    QLabel *keysLabel = new QLabel(tr("keys"), m_multisigWidget);
    msLayout->addWidget(msLabel);
    msLayout->addWidget(m_requiredSpin);
    msLayout->addWidget(ofLabel);
    msLayout->addWidget(m_totalSpin);
    msLayout->addWidget(keysLabel);
    msLayout->addStretch(1);
    m_multisigLabel = new QLabel(tr("Multisig &policy:"), panel);
    m_multisigLabel->setBuddy(m_requiredSpin);
    form->addRow(m_multisigLabel, m_multisigWidget);
    connect(m_requiredSpin, SIGNAL(valueChanged(int)), this, SLOT(onTotalKeysChanged(int)));
    connect(m_totalSpin, SIGNAL(valueChanged(int)), this, SLOT(onTotalKeysChanged(int)));

    m_seedModeCombo = new QComboBox(panel);
    m_seedModeCombo->addItem(tr("Generate a new 12-word recovery phrase"), 12);
    m_seedModeCombo->addItem(tr("Generate a new 24-word recovery phrase"), 24);
    m_seedModeCombo->addItem(tr("Restore from recovery phrase or master key"), 0);
    m_seedModeCombo->setToolTip(tr("Generate a fresh BIP39 recovery phrase or restore an existing phrase/master key."));
    form->addRow(tr("Recovery &source:"), m_seedModeCombo);

    m_phraseEdit = new QPlainTextEdit(panel);
    m_phraseEdit->setMinimumHeight(92);
    m_phraseEdit->setFont(GUIUtil::fixedPitchFont());
    m_phraseEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    m_phraseEdit->setTabChangesFocus(true);
    form->addRow(tr("Recovery &phrase / key:"), m_phraseEdit);

    panelLayout->addLayout(form);

    m_phraseInfo = new QLabel(panel);
    m_phraseInfo->setWordWrap(true);
    panelLayout->addWidget(m_phraseInfo);

    m_qAddressCheck = new QCheckBox(tr("Also create a Quantum Q (ML-DSA-44) receiving address immediately"), panel);
    m_qAddressCheck->setToolTip(tr("Generate a post-quantum Q address in the new wallet before opening it."));
    m_qAddressCheck->setChecked(MLDSA44Available());
    m_qAddressCheck->setEnabled(MLDSA44Available());
    if (!MLDSA44Available()) {
        m_qAddressCheck->setText(tr("Quantum Q address unavailable (ML-DSA-44 is not available in this build)"));
    }
    panelLayout->addWidget(m_qAddressCheck);

    panelLayout->addWidget(makeNoteLabel(
        tr("Save the recovery phrase offline. It controls all HD-derived standard and multisig keys, "
           "but NOT Q addresses: Q keys use independent ML-DSA-44 seeds, so keep a wallet.dat backup "
           "or export the full wallet to preserve them. You can encrypt the wallet from Settings after creation."),
        panel, QStringLiteral("#e3c48b")));

    layout->addWidget(panel);

    QHBoxLayout *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    QPushButton *cancelButton = new QPushButton(tr("Cancel"), page);
    cancelButton->setAutoDefault(false);
    m_createButton = new QPushButton(tr("Create wallet"), page);
    m_createButton->setDefault(true);
    buttons->addWidget(cancelButton);
    buttons->addWidget(m_createButton);
    layout->addLayout(buttons);

    connect(cancelButton, SIGNAL(clicked()), this, SLOT(reject()));
    connect(m_createButton, SIGNAL(clicked()), this, SLOT(createWallet()));
    connect(m_walletTypeCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onTypeChanged(int)));
    connect(m_seedModeCombo, SIGNAL(currentIndexChanged(int)), this, SLOT(onSeedModeChanged(int)));
    return page;
}

QWidget *CreateWalletDialog::buildResultPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    layout->addWidget(makeDialogTitle(tr("Wallet created"), page));
    layout->addWidget(makeDialogSubtitle(
        tr("Your wallet file is ready. Save the recovery data below now; it will not be shown again."), page));

    QFrame *panel = makePanel(page);
    QGridLayout *grid = new QGridLayout(panel);
    grid->setContentsMargins(18, 16, 18, 16);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(10);

    int row = 0;
    m_resultRecoveryLabel = new QLabel(tr("Recovery phrase:"), panel);
    grid->addWidget(m_resultRecoveryLabel, row, 0, Qt::AlignTop | Qt::AlignRight);
    m_resultRecoveryEdit = new QPlainTextEdit(panel);
    m_resultRecoveryEdit->setReadOnly(true);
    m_resultRecoveryEdit->setMinimumHeight(68);
    m_resultRecoveryEdit->setMaximumHeight(78);
    m_resultRecoveryEdit->setFont(GUIUtil::fixedPitchFont());
    m_resultRecoveryEdit->setLineWrapMode(QPlainTextEdit::WidgetWidth);
    grid->addWidget(m_resultRecoveryEdit, row, 1);
    QPushButton *copyRecovery = makeCopyButton(panel);
    grid->addWidget(copyRecovery, row, 2, Qt::AlignTop);
    connect(copyRecovery, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_resultRecoveryEdit->toPlainText());
    });
    ++row;

    m_resultPrimaryLabel = new QLabel(tr("Primary address:"), panel);
    grid->addWidget(m_resultPrimaryLabel, row, 0, Qt::AlignRight | Qt::AlignVCenter);
    m_resultPrimaryEdit = new QLineEdit(panel);
    m_resultPrimaryEdit->setReadOnly(true);
    m_resultPrimaryEdit->setFont(GUIUtil::fixedPitchFont());
    grid->addWidget(m_resultPrimaryEdit, row, 1);
    QPushButton *copyPrimary = makeCopyButton(panel);
    grid->addWidget(copyPrimary, row, 2);
    connect(copyPrimary, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_resultPrimaryEdit->text());
    });
    ++row;

    m_resultQRow = new QWidget(panel);
    QHBoxLayout *qLayout = new QHBoxLayout(m_resultQRow);
    qLayout->setContentsMargins(0, 0, 0, 0);
    qLayout->setSpacing(8);
    QLabel *qLabel = new QLabel(tr("Quantum Q address:"), m_resultQRow);
    m_resultQEdit = new QLineEdit(m_resultQRow);
    m_resultQEdit->setReadOnly(true);
    m_resultQEdit->setFont(GUIUtil::fixedPitchFont());
    QPushButton *copyQ = makeCopyButton(m_resultQRow);
    qLayout->addWidget(qLabel);
    qLayout->addWidget(m_resultQEdit, 1);
    qLayout->addWidget(copyQ);
    grid->addWidget(m_resultQRow, row, 0, 1, 3);
    connect(copyQ, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_resultQEdit->text());
    });
    ++row;

    m_resultRedeemRow = new QWidget(panel);
    QGridLayout *redeemLayout = new QGridLayout(m_resultRedeemRow);
    redeemLayout->setContentsMargins(0, 0, 0, 0);
    redeemLayout->setHorizontalSpacing(10);
    QLabel *redeemLabel = new QLabel(tr("Redeem script:"), m_resultRedeemRow);
    m_resultRedeemEdit = new QPlainTextEdit(m_resultRedeemRow);
    m_resultRedeemEdit->setReadOnly(true);
    m_resultRedeemEdit->setMaximumHeight(62);
    m_resultRedeemEdit->setFont(GUIUtil::fixedPitchFont());
    QPushButton *copyRedeem = makeCopyButton(m_resultRedeemRow);
    redeemLayout->addWidget(redeemLabel, 0, 0, Qt::AlignTop | Qt::AlignRight);
    redeemLayout->addWidget(m_resultRedeemEdit, 0, 1);
    redeemLayout->addWidget(copyRedeem, 0, 2, Qt::AlignTop);
    grid->addWidget(m_resultRedeemRow, row, 0, 1, 3);
    connect(copyRedeem, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_resultRedeemEdit->toPlainText());
    });
    ++row;

    layout->addWidget(panel);
    layout->addWidget(makeNoteLabel(
        tr("Q addresses are not derived from the recovery phrase or HD master key. Keep a full wallet.dat "
           "backup to restore Q keys."), page, QStringLiteral("#e3c48b")));

    m_confirmSavedCheck = new QCheckBox(
        tr("I have safely saved my recovery phrase and/or master key and understand the Q-key backup warning"), page);
    layout->addWidget(m_confirmSavedCheck);

    QHBoxLayout *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    m_openButton = new QPushButton(tr("Open wallet"), page);
    m_openButton->setDefault(true);
    m_openButton->setEnabled(false);
    buttons->addWidget(m_openButton);
    layout->addLayout(buttons);

    connect(m_confirmSavedCheck, SIGNAL(toggled(bool)), this, SLOT(updateOpenButtonState(bool)));
    connect(m_openButton, SIGNAL(clicked()), this, SLOT(accept()));
    return page;
}

void CreateWalletDialog::generateSeed(int wordCount)
{
    std::string mnemonic, error;
    if (!walletseed::GenerateMnemonic(wordCount, mnemonic, error)) {
        QMessageBox::warning(this, tr("Unable to generate recovery phrase"), QString::fromStdString(error));
        return;
    }
    m_phraseEdit->setPlainText(QString::fromStdString(mnemonic));
}

void CreateWalletDialog::onSeedModeChanged(int index)
{
    Q_UNUSED(index);
    const int words = m_seedModeCombo->currentData().toInt();
    if (words == 0) {
        m_phraseEdit->setReadOnly(false);
        m_phraseEdit->clear();
        m_phraseEdit->setPlaceholderText(tr("Paste a 12/24-word BIP39 recovery phrase or the wallet master key (WIF or 64 hex characters)"));
        m_phraseInfo->setText(tr("Restore mode: enter an existing recovery phrase or the wallet HD master key. "
                                 "All standard and multisig keys will be derived deterministically."));
        m_phraseInfo->setStyleSheet(QStringLiteral("QLabel { color: #9fb8cc; }"));
    } else {
        m_phraseEdit->setReadOnly(true);
        generateSeed(words);
        m_phraseInfo->setText(tr("Write these words down in order and store them offline. Anyone with this phrase "
                                 "can restore the wallet's HD keys. It cannot recover Q keys."));
        m_phraseInfo->setStyleSheet(QStringLiteral("QLabel { color: #8ef9e7; }"));
    }
}

void CreateWalletDialog::onTypeChanged(int index)
{
    Q_UNUSED(index);
    const bool multisig = m_walletTypeCombo->currentData().toInt() == 1;
    m_multisigLabel->setVisible(multisig);
    m_multisigWidget->setVisible(multisig);
    adjustSize();
}

void CreateWalletDialog::onTotalKeysChanged(int value)
{
    Q_UNUSED(value);
    const int total = m_totalSpin->value();
    m_requiredSpin->setMaximum(total);
    if (m_requiredSpin->value() > total)
        m_requiredSpin->setValue(total);
}

void CreateWalletDialog::createWallet()
{
    std::string normalizedWallet, error;
    if (!walletseed::ValidateWalletFileName(m_walletNameEdit->text().trimmed().toStdString(),
                                            normalizedWallet, error)) {
        QMessageBox::warning(this, tr("Invalid wallet name"), QString::fromStdString(error));
        m_walletNameEdit->setFocus();
        return;
    }
    if (fs::exists(GetDataDir() / normalizedWallet)) {
        QMessageBox::warning(this, tr("Wallet already exists"),
            tr("A wallet file named \"%1\" already exists. Choose another name.").arg(QString::fromStdString(normalizedWallet)));
        m_walletNameEdit->setFocus();
        return;
    }

    const QString recovery = m_phraseEdit->toPlainText().trimmed();
    if (recovery.isEmpty()) {
        QMessageBox::warning(this, tr("Missing recovery data"),
            tr("Enter a recovery phrase/master key or generate a new recovery phrase."));
        m_phraseEdit->setFocus();
        return;
    }

    const bool multisig = m_walletTypeCombo->currentData().toInt() == 1;
    const int required = multisig ? m_requiredSpin->value() : 0;
    const int total = multisig ? m_totalSpin->value() : 0;
    const bool createQ = m_qAddressCheck->isChecked() && m_qAddressCheck->isEnabled();

    std::string primary, qAddress, redeemScript, err;
    bool restoredFromMasterKey = false;
    m_createButton->setEnabled(false);
    const bool ok = walletseed::CreateWallet(normalizedWallet, recovery.toStdString(),
                                             required, total, createQ,
                                             primary, qAddress, redeemScript,
                                             restoredFromMasterKey, err);
    m_createButton->setEnabled(true);
    if (!ok) {
        QMessageBox::critical(this, tr("Wallet creation failed"), QString::fromStdString(err));
        return;
    }

    m_walletFile = QString::fromStdString(normalizedWallet);
    m_primaryAddress = QString::fromStdString(primary);
    m_qAddress = QString::fromStdString(qAddress);
    m_redeemScript = QString::fromStdString(redeemScript);
    m_multisig = multisig;
    m_required = required;
    m_totalKeys = total;

    std::string normalizedPhrase, phraseError;
    if (!restoredFromMasterKey && walletseed::ValidateMnemonic(recovery.toStdString(), normalizedPhrase, phraseError))
        m_recoveryDisplay = QString::fromStdString(normalizedPhrase);
    else
        m_recoveryDisplay = recovery;

    m_resultRecoveryLabel->setText(restoredFromMasterKey ? tr("Wallet master key:") : tr("Recovery phrase:"));
    m_resultRecoveryEdit->setPlainText(m_recoveryDisplay);
    m_resultPrimaryLabel->setText(multisig
        ? tr("%1-of-%2 multisig address:").arg(required).arg(total)
        : tr("Primary address:"));
    m_resultPrimaryEdit->setText(m_primaryAddress);
    m_resultQRow->setVisible(!m_qAddress.isEmpty());
    m_resultQEdit->setText(m_qAddress);
    m_resultRedeemRow->setVisible(!m_redeemScript.isEmpty());
    m_resultRedeemEdit->setPlainText(m_redeemScript);
    m_confirmSavedCheck->setChecked(false);
    m_openButton->setEnabled(false);
    m_created = true;
    m_pages->setCurrentIndex(1);
    adjustSize();
}

void CreateWalletDialog::updateOpenButtonState(bool checked)
{
    m_openButton->setEnabled(checked);
}

void CreateWalletDialog::reject()
{
    if (m_created)
        return;
    QDialog::reject();
}

// ---------------------------------------------------------------------------
// CreateMultisigAddressDialog
// ---------------------------------------------------------------------------

CreateMultisigAddressDialog::CreateMultisigAddressDialog(WalletModel *model, QWidget *parent) :
    QDialog(parent),
    m_model(model),
    m_pages(0),
    m_labelEdit(0),
    m_requiredSpin(0),
    m_totalSpin(0),
    m_createButton(0),
    m_resultTitle(0),
    m_resultAddressEdit(0),
    m_resultRedeemEdit(0),
    m_created(false)
{
    setWindowTitle(tr("Create Multisig Address"));
    setModal(true);
    setMinimumWidth(620);

    m_pages = new QStackedWidget(this);
    m_pages->addWidget(buildFormPage());
    m_pages->addWidget(buildResultPage());
    QVBoxLayout *mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(22, 20, 22, 20);
    mainLayout->addWidget(m_pages);
    adjustSize();
}

QWidget *CreateMultisigAddressDialog::buildFormPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    layout->addWidget(makeDialogTitle(tr("Create multisig address"), page));
    layout->addWidget(makeDialogSubtitle(
        tr("Generate an m-of-n P2SH multisig address using keys created and stored in this wallet."), page));

    QFrame *panel = makePanel(page);
    QVBoxLayout *panelLayout = new QVBoxLayout(panel);
    panelLayout->setContentsMargins(18, 16, 18, 16);
    panelLayout->setSpacing(12);

    QFormLayout *form = new QFormLayout();
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(10);

    m_labelEdit = new QLineEdit(panel);
    m_labelEdit->setPlaceholderText(tr("Optional label, e.g. Team escrow"));
    form->addRow(tr("&Label:"), m_labelEdit);

    QWidget *msWidget = new QWidget(panel);
    QHBoxLayout *msLayout = new QHBoxLayout(msWidget);
    msLayout->setContentsMargins(0, 0, 0, 0);
    msLayout->setSpacing(8);
    m_requiredSpin = new QSpinBox(msWidget);
    m_requiredSpin->setRange(1, 7);
    m_requiredSpin->setValue(2);
    m_requiredSpin->setMinimumWidth(70);
    QLabel *ofLabel = new QLabel(tr("of"), msWidget);
    m_totalSpin = new QSpinBox(msWidget);
    m_totalSpin->setRange(2, 7);
    m_totalSpin->setValue(3);
    m_totalSpin->setMinimumWidth(70);
    QLabel *keysLabel = new QLabel(tr("keys"), msWidget);
    msLayout->addWidget(m_requiredSpin);
    msLayout->addWidget(ofLabel);
    msLayout->addWidget(m_totalSpin);
    msLayout->addWidget(keysLabel);
    msLayout->addStretch(1);
    form->addRow(tr("&Policy:"), msWidget);
    panelLayout->addLayout(form);

    panelLayout->addWidget(makeNoteLabel(
        tr("All keys are stored in this wallet, so it can sign spending transactions. Back up wallet.dat "
           "to preserve the redeem script and private keys."), panel));

    layout->addWidget(panel);
    QHBoxLayout *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    QPushButton *cancelButton = new QPushButton(tr("Cancel"), page);
    cancelButton->setAutoDefault(false);
    m_createButton = new QPushButton(tr("Create address"), page);
    m_createButton->setDefault(true);
    buttons->addWidget(cancelButton);
    buttons->addWidget(m_createButton);
    layout->addLayout(buttons);

    connect(cancelButton, SIGNAL(clicked()), this, SLOT(reject()));
    connect(m_createButton, SIGNAL(clicked()), this, SLOT(createAddress()));
    connect(m_totalSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged), this, [this](int total) {
        m_requiredSpin->setMaximum(total);
        if (m_requiredSpin->value() > total)
            m_requiredSpin->setValue(total);
    });
    return page;
}

QWidget *CreateMultisigAddressDialog::buildResultPage()
{
    QWidget *page = new QWidget(this);
    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);

    m_resultTitle = makeDialogTitle(tr("Multisig address created"), page);
    layout->addWidget(m_resultTitle);
    layout->addWidget(makeDialogSubtitle(
        tr("The multisig address was added to your receiving address book and is ready to use."), page));

    QFrame *panel = makePanel(page);
    QGridLayout *grid = new QGridLayout(panel);
    grid->setContentsMargins(18, 16, 18, 16);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(10);

    QLabel *addrLabel = new QLabel(tr("Multisig address:"), panel);
    m_resultAddressEdit = new QLineEdit(panel);
    m_resultAddressEdit->setReadOnly(true);
    m_resultAddressEdit->setFont(GUIUtil::fixedPitchFont());
    QPushButton *copyAddress = makeCopyButton(panel);
    grid->addWidget(addrLabel, 0, 0, Qt::AlignRight | Qt::AlignVCenter);
    grid->addWidget(m_resultAddressEdit, 0, 1);
    grid->addWidget(copyAddress, 0, 2);
    connect(copyAddress, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_resultAddressEdit->text());
    });

    QLabel *redeemLabel = new QLabel(tr("Redeem script:"), panel);
    m_resultRedeemEdit = new QPlainTextEdit(panel);
    m_resultRedeemEdit->setReadOnly(true);
    m_resultRedeemEdit->setMaximumHeight(76);
    m_resultRedeemEdit->setFont(GUIUtil::fixedPitchFont());
    QPushButton *copyRedeem = makeCopyButton(panel);
    grid->addWidget(redeemLabel, 1, 0, Qt::AlignTop | Qt::AlignRight);
    grid->addWidget(m_resultRedeemEdit, 1, 1);
    grid->addWidget(copyRedeem, 1, 2, Qt::AlignTop);
    connect(copyRedeem, &QPushButton::clicked, this, [this]() {
        QGuiApplication::clipboard()->setText(m_resultRedeemEdit->toPlainText());
    });

    layout->addWidget(panel);
    layout->addWidget(makeNoteLabel(
        tr("Keep a wallet.dat backup: the redeem script and all multisig keys are stored there."), page,
        QStringLiteral("#e3c48b")));

    QHBoxLayout *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    QPushButton *closeButton = new QPushButton(tr("Done"), page);
    closeButton->setDefault(true);
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    connect(closeButton, SIGNAL(clicked()), this, SLOT(accept()));
    return page;
}

void CreateMultisigAddressDialog::createAddress()
{
    if (!m_model)
        return;
    QString address, redeemScript, error;
    m_createButton->setEnabled(false);
    const bool ok = m_model->createMultisigAddress(m_requiredSpin->value(), m_totalSpin->value(),
                                                   m_labelEdit->text(), address, redeemScript, error);
    m_createButton->setEnabled(true);
    if (!ok) {
        QMessageBox::critical(this, tr("Unable to create multisig address"),
                              error.isEmpty() ? tr("The wallet could not create the multisig address.") : error);
        return;
    }
    m_address = address;
    m_redeemScript = redeemScript;
    m_label = m_labelEdit->text().trimmed();
    if (m_label.isEmpty())
        m_label = tr("%1-of-%2 multisig").arg(m_requiredSpin->value()).arg(m_totalSpin->value());
    m_resultTitle->setText(tr("%1-of-%2 multisig address created").arg(m_requiredSpin->value()).arg(m_totalSpin->value()));
    m_resultAddressEdit->setText(m_address);
    m_resultRedeemEdit->setPlainText(m_redeemScript);
    m_created = true;
    m_pages->setCurrentIndex(1);
    adjustSize();
}

void CreateMultisigAddressDialog::reject()
{
    if (m_created)
        return;
    QDialog::reject();
}

// ---------------------------------------------------------------------------
// WalletSeedDialog
// ---------------------------------------------------------------------------

WalletSeedDialog::WalletSeedDialog(WalletModel *model, QWidget *parent) :
    QDialog(parent),
    m_model(model)
{
    setWindowTitle(tr("Wallet Master Seed"));
    setModal(true);
    setMinimumWidth(640);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(22, 20, 22, 20);
    layout->setSpacing(12);

    layout->addWidget(makeDialogTitle(tr("Wallet master seed"), this));
    layout->addWidget(makeDialogSubtitle(
        tr("This HD master key deterministically restores all standard and multisig keys and addresses "
           "when creating a new wallet in restore mode."), this));

    QString wif, hex, error;
    if (!m_model || !m_model->getHDSeed(wif, hex, error) || wif.isEmpty()) {
        layout->addWidget(makeNoteLabel(
            error.isEmpty() ? tr("Unable to read the wallet master key.") : error, this, QStringLiteral("#ff9ba3")));
    } else {
        QFrame *panel = makePanel(this);
        QGridLayout *grid = new QGridLayout(panel);
        grid->setContentsMargins(18, 16, 18, 16);
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(10);

        QLabel *wifLabel = new QLabel(tr("WIF master key:"), panel);
        QLineEdit *wifEdit = new QLineEdit(wif, panel);
        wifEdit->setReadOnly(true);
        wifEdit->setFont(GUIUtil::fixedPitchFont());
        QPushButton *copyWif = makeCopyButton(panel);
        grid->addWidget(wifLabel, 0, 0, Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(wifEdit, 0, 1);
        grid->addWidget(copyWif, 0, 2);
        connect(copyWif, &QPushButton::clicked, this, [wif]() {
            QGuiApplication::clipboard()->setText(wif);
        });

        QLabel *hexLabel = new QLabel(tr("Hex master key:"), panel);
        QLineEdit *hexEdit = new QLineEdit(hex, panel);
        hexEdit->setReadOnly(true);
        hexEdit->setFont(GUIUtil::fixedPitchFont());
        QPushButton *copyHex = makeCopyButton(panel);
        grid->addWidget(hexLabel, 1, 0, Qt::AlignRight | Qt::AlignVCenter);
        grid->addWidget(hexEdit, 1, 1);
        grid->addWidget(copyHex, 1, 2);
        connect(copyHex, &QPushButton::clicked, this, [hex]() {
            QGuiApplication::clipboard()->setText(hex);
        });

        layout->addWidget(panel);
        layout->addWidget(makeNoteLabel(
            tr("Keep this key secret. It does not recover Q addresses: Q keys use independent ML-DSA-44 seeds, "
               "so also keep a full wallet.dat backup if the wallet contains Q keys."), this, QStringLiteral("#e3c48b")));
    }

    QHBoxLayout *buttons = new QHBoxLayout();
    buttons->addStretch(1);
    QPushButton *closeButton = new QPushButton(tr("Close"), this);
    closeButton->setDefault(true);
    buttons->addWidget(closeButton);
    layout->addLayout(buttons);
    connect(closeButton, SIGNAL(clicked()), this, SLOT(accept()));
    adjustSize();
}
