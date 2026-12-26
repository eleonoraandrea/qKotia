// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_WALLETDIALOGS_H
#define BITCOIN_QT_WALLETDIALOGS_H

#include <QDialog>
#include <QString>

class WalletModel;

QT_BEGIN_NAMESPACE
class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QWidget;
QT_END_NAMESPACE

/** Create a new standard HD or multisig wallet from a recovery phrase/master key. */
class CreateWalletDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CreateWalletDialog(QWidget *parent = 0);

    QString walletFile() const { return m_walletFile; }
    QString primaryAddress() const { return m_primaryAddress; }
    QString qAddress() const { return m_qAddress; }
    QString redeemScript() const { return m_redeemScript; }
    bool isMultisig() const { return m_multisig; }
    int requiredSignatures() const { return m_required; }
    int totalKeys() const { return m_totalKeys; }

public Q_SLOTS:
    void reject() override;

private Q_SLOTS:
    void onTypeChanged(int index);
    void onSeedModeChanged(int index);
    void onTotalKeysChanged(int total);
    void createWallet();
    void updateOpenButtonState(bool checked);

private:
    QWidget *buildFormPage();
    QWidget *buildResultPage();
    void generateSeed(int wordCount);
    QString suggestWalletName() const;

    QStackedWidget *m_pages;
    QLineEdit *m_walletNameEdit;
    QComboBox *m_walletTypeCombo;
    QLabel *m_multisigLabel;
    QWidget *m_multisigWidget;
    QSpinBox *m_requiredSpin;
    QSpinBox *m_totalSpin;
    QComboBox *m_seedModeCombo;
    QPlainTextEdit *m_phraseEdit;
    QLabel *m_phraseInfo;
    QCheckBox *m_qAddressCheck;
    QPushButton *m_createButton;

    QPlainTextEdit *m_resultRecoveryEdit;
    QLabel *m_resultRecoveryLabel;
    QLineEdit *m_resultPrimaryEdit;
    QLabel *m_resultPrimaryLabel;
    QWidget *m_resultQRow;
    QLineEdit *m_resultQEdit;
    QWidget *m_resultRedeemRow;
    QPlainTextEdit *m_resultRedeemEdit;
    QCheckBox *m_confirmSavedCheck;
    QPushButton *m_openButton;

    QString m_walletFile;
    QString m_primaryAddress;
    QString m_qAddress;
    QString m_redeemScript;
    QString m_recoveryDisplay;
    bool m_multisig;
    int m_required;
    int m_totalKeys;
    bool m_created;
};

/** Create an m-of-n P2SH multisig receiving address in the current wallet. */
class CreateMultisigAddressDialog : public QDialog
{
    Q_OBJECT

public:
    explicit CreateMultisigAddressDialog(WalletModel *model, QWidget *parent = 0);

    QString address() const { return m_address; }
    QString redeemScript() const { return m_redeemScript; }
    QString label() const { return m_label; }

public Q_SLOTS:
    void reject() override;

private Q_SLOTS:
    void createAddress();

private:
    QWidget *buildFormPage();
    QWidget *buildResultPage();

    WalletModel *m_model;
    QStackedWidget *m_pages;
    QLineEdit *m_labelEdit;
    QSpinBox *m_requiredSpin;
    QSpinBox *m_totalSpin;
    QPushButton *m_createButton;
    QLabel *m_resultTitle;
    QLineEdit *m_resultAddressEdit;
    QPlainTextEdit *m_resultRedeemEdit;

    QString m_address;
    QString m_redeemScript;
    QString m_label;
    bool m_created;
};

/** Display the HD master seed key for backup/restore. */
class WalletSeedDialog : public QDialog
{
    Q_OBJECT

public:
    explicit WalletSeedDialog(WalletModel *model, QWidget *parent = 0);

private:
    WalletModel *m_model;
};

#endif // BITCOIN_QT_WALLETDIALOGS_H
