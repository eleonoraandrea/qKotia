// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_QT_WALLETSETUPDIALOG_H
#define BITCOIN_QT_WALLETSETUPDIALOG_H

#include <wallet/mnemonic.h>

#include <QDialog>
#include <QStringList>
#include <QVector>

class QButtonGroup;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;
class QStackedWidget;
class QVBoxLayout;

/** Asks how a new wallet is to be backed up: with words, only with the wallet
 *  file, or restored from words. It does not create the wallet.
 */
class WalletSetupDialog : public QDialog
{
    Q_OBJECT

public:
    enum Choice {
        CreateWithWords,
        CreateWithFile,
        RestoreFromWords,
    };

    /** @param[in] used_names  names of the wallets that exist already */
    explicit WalletSetupDialog(const QStringList& used_names, QWidget* parent);
    ~WalletSetupDialog();

    QString walletName() const;
    Choice choice() const;
    const wallet::mnemonic::SecureBytes& entropy() const { return m_entropy; }

public Q_SLOTS:
    void accept() override;
    void reject() override;

protected:
    bool eventFilter(QObject* object, QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    enum Page {
        PageChoice,
        PageWords,
        PageCheck,
        PageRestore,
    };

    const QStringList m_used_names;
    QStackedWidget* m_pages;
    QLineEdit* m_name;
    QLabel* m_name_error;
    QButtonGroup* m_choices;
    QVector<QLabel*> m_words;
    QVector<int> m_check_positions;
    QVector<QLabel*> m_check_labels;
    QVector<QLineEdit*> m_check_edits;
    QLabel* m_check_error;
    QPlainTextEdit* m_restore_edit;
    QLabel* m_restore_error;
    QPushButton* m_back_button;
    QPushButton* m_next_button;
    wallet::mnemonic::SecureBytes m_entropy;

    QVBoxLayout* addPage(const QString& heading, const QString& text);
    void addChoice(QVBoxLayout* layout, Choice choice, const QString& title, const QString& text);
    void showPage(Page page);
    void updateButtons();
    void newWords();
    bool checkWords();
    bool restoreWords();
};

#endif // BITCOIN_QT_WALLETSETUPDIALOG_H
