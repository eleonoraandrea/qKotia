// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/test/walletsetuptests.h>

#include <qt/walletsetupdialog.h>
#include <support/allocators/secure.h>
#include <wallet/mnemonic.h>

#include <QAbstractButton>
#include <QButtonGroup>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QStackedWidget>
#include <QStringList>
#include <QTest>
#include <QVector>

#include <utility>
#include <vector>

namespace {
//! In the order of WalletSetupDialog::Page
enum { PAGE_CHOICE, PAGE_WORDS, PAGE_CHECK, PAGE_RESTORE };

/** The window and what a user finds in it. It is never shown here. */
struct Setup
{
    WalletSetupDialog dialog;
    QStackedWidget* pages;
    QPushButton* back{nullptr};
    QPushButton* next{nullptr};

    explicit Setup(const QStringList& used_names = {}) : dialog(used_names, nullptr), pages(dialog.findChild<QStackedWidget*>())
    {
        for (QPushButton* button : dialog.findChildren<QPushButton*>()) {
            if (button->isDefault()) {
                next = button;
            } else if (button->text() == "Back") {
                back = button;
            }
        }
    }

    int page() const { return pages->currentIndex(); }
    bool finished() const { return dialog.result() == QDialog::Accepted; }

    //! @return false if the program was built without the database for such wallets
    bool choose(WalletSetupDialog::Choice choice)
    {
        QAbstractButton* button{dialog.findChild<QButtonGroup*>()->button(choice)};
        if (button) button->click();
        return button;
    }

    template <typename Widget>
    QList<Widget*> onPage(int page) const { return pages->widget(page)->findChildren<Widget*>(); }

    bool shows(int page, const QString& text) const
    {
        for (const QLabel* label : onPage<QLabel>(page)) {
            if (label->text().contains(text)) return true;
        }
        return false;
    }

    //! The numbered words
    QStringList words() const
    {
        QStringList words;
        const auto labels{onPage<QLabel>(PAGE_WORDS)};
        for (int i = 0; i + 1 < labels.size(); ++i) {
            if (labels[i]->text() == QString("%1.").arg(words.size() + 1)) words.append(labels[i + 1]->text());
        }
        return words;
    }

    //! The words that have to be entered again
    QVector<int> askedPositions() const
    {
        QVector<int> positions;
        for (const QLabel* label : onPage<QLabel>(PAGE_CHECK)) {
            const auto match{QRegularExpression("^Word (\\d+)$").match(label->text())};
            if (match.hasMatch()) positions.append(match.captured(1).toInt() - 1);
        }
        return positions;
    }
};

QString ToWords(const wallet::mnemonic::SecureBytes& entropy)
{
    SecureString words;
    wallet::mnemonic::EntropyToWords(entropy, words);
    return QString::fromLatin1(words.data(), words.size());
}
} // namespace

void WalletSetupTests::choiceTests()
{
    // The suggested name is a free one, and nothing is chosen in advance
    Setup setup{{"My wallet", "My wallet 2", "other"}};
    QCOMPARE(setup.dialog.walletName(), QString("My wallet 3"));
    QCOMPARE(setup.page(), int{PAGE_CHOICE});
    QVERIFY(setup.back->isHidden());
    QVERIFY(!setup.next->isEnabled());
    setup.dialog.accept();
    QVERIFY(!setup.finished());

    if (!setup.choose(WalletSetupDialog::CreateWithFile)) QSKIP("Built without Berkeley DB");
    QVERIFY(setup.next->isEnabled());

    // A name is needed that no other wallet has
    auto* name{setup.onPage<QLineEdit>(PAGE_CHOICE).at(0)};
    for (const QString& text : QStringList{"other", " other ", "", "  "}) {
        name->setText(text);
        QVERIFY(!setup.next->isEnabled());
        QCOMPARE(setup.shows(PAGE_CHOICE, "There is already a wallet with this name."), text.trimmed() == "other");
    }
    name->setText(" new ");
    QCOMPARE(setup.dialog.walletName(), QString("new"));
    QVERIFY(setup.next->isEnabled());

    // A wallet that is only a file needs nothing more
    setup.next->click();
    QVERIFY(setup.finished());
    QCOMPARE(setup.dialog.choice(), WalletSetupDialog::CreateWithFile);
    QVERIFY(setup.dialog.entropy().empty());
}

void WalletSetupTests::createTests()
{
    Setup setup;
    if (!setup.choose(WalletSetupDialog::CreateWithWords)) QSKIP("Built without SQLite");
    setup.next->click();
    QCOMPARE(setup.page(), int{PAGE_WORDS});
    QVERIFY(!setup.back->isHidden());

    // The words on the screen are the ones that the wallet gets
    const QStringList words{setup.words()};
    QCOMPARE(words.size(), int{wallet::mnemonic::NUM_WORDS});
    QCOMPARE(words.join(' '), ToWords(setup.dialog.entropy()));

    // They have to be on paper: some of them are asked for
    setup.next->click();
    QCOMPARE(setup.page(), int{PAGE_CHECK});
    QVERIFY(!setup.next->isEnabled());
    const QVector<int> positions{setup.askedPositions()};
    const auto edits{setup.onPage<QLineEdit>(PAGE_CHECK)};
    QCOMPARE(positions.size(), 3);
    QCOMPARE(edits.size(), 3);
    for (int i = 0; i < 3; ++i) {
        QVERIFY(!setup.next->isEnabled());
        edits[i]->setText(words[positions[i]]);
    }
    QVERIFY(setup.next->isEnabled());
    for (int i = 0; i < 3; ++i) {
        edits[i]->setText(words[positions[i]] + "x");
        setup.next->click();
        QVERIFY(!setup.finished());
        QVERIFY(setup.shows(PAGE_CHECK, QString("Word %1 is not right.").arg(positions[i] + 1)));
        // Upper case and spaces do not matter
        edits[i]->setText(" " + words[positions[i]].toUpper() + " ");
    }

    // The escape key leads back to the same words
    QTest::keyClick(&setup.dialog, Qt::Key_Escape);
    QCOMPARE(setup.page(), int{PAGE_WORDS});
    QCOMPARE(setup.words(), words);
    setup.next->click();
    setup.next->click();
    QVERIFY(setup.finished());
    QCOMPARE(setup.dialog.choice(), WalletSetupDialog::CreateWithWords);
    QCOMPARE(ToWords(setup.dialog.entropy()), words.join(' '));

    // Every wallet has words of its own, and closing the window makes none
    Setup other;
    QVERIFY(other.choose(WalletSetupDialog::CreateWithWords));
    other.next->click();
    QVERIFY(other.words() != words);
    other.dialog.close();
    QVERIFY(!other.finished());
}

void WalletSetupTests::restoreTests()
{
    Setup setup;
    if (!setup.choose(WalletSetupDialog::RestoreFromWords)) QSKIP("Built without SQLite");
    setup.next->click();
    QCOMPARE(setup.page(), int{PAGE_RESTORE});
    QVERIFY(!setup.next->isEnabled());
    auto* edit{setup.onPage<QPlainTextEdit>(PAGE_RESTORE).at(0)};

    QStringList words;
    for (int i = 0; i < 11; ++i) words.append("abandon");
    const QString start{words.join(' ')};
    const std::vector<std::pair<QString, const char*>> mistakes{
        {"", "11 words entered."},
        {" about about", "13 words entered."},
        {" abandon", "These words do not belong together."},
        {" abaut", "Word 12 is not in the word list."},
    };
    for (const auto& [end, error] : mistakes) {
        edit->setPlainText(start + end);
        QVERIFY(setup.next->isEnabled());
        setup.next->click();
        QVERIFY(!setup.finished());
        QVERIFY2(setup.shows(PAGE_RESTORE, error), error);
    }
    // The error goes away with the next change. Upper case and white space do not matter.
    edit->setPlainText("  Abandon\n" + words.mid(1).join("\n") + "\tABOUT \n");
    QVERIFY(!setup.shows(PAGE_RESTORE, "not in the word list"));
    setup.next->click();
    QVERIFY(setup.finished());
    QCOMPARE(setup.dialog.choice(), WalletSetupDialog::RestoreFromWords);
    QVERIFY(setup.dialog.entropy() == wallet::mnemonic::SecureBytes(wallet::mnemonic::ENTROPY_SIZE, 0));
}
