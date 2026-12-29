// Copyright (c) 2026 The Kotia developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <config/bitcoin-config.h> // IWYU pragma: keep

#include <qt/walletsetupdialog.h>

#include <qt/guiconstants.h>
#include <qt/guiutil.h>

#include <random.h>
#include <util/translation.h>

#include <QButtonGroup>
#include <QCloseEvent>
#include <QEvent>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QStackedWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace mnemonic = wallet::mnemonic;

static constexpr int NUM_WORDS{mnemonic::NUM_WORDS};
static constexpr int NUM_CHECKED_WORDS{3};

static QLabel* NewErrorLabel()
{
    auto* label = new QLabel();
    label->setWordWrap(true);
    label->setStyleSheet(STYLE_ERROR_TEXT);
    return label;
}

static QFrame* NewPanel()
{
    auto* panel = new QFrame();
    panel->setProperty("walletPanel", true);
    return panel;
}

WalletSetupDialog::WalletSetupDialog(const QStringList& used_names, QWidget* parent)
    : QDialog(parent, GUIUtil::dialog_flags),
      m_used_names(used_names)
{
    setWindowTitle(tr("Create Wallet"));

    m_pages = new QStackedWidget();
    m_choices = new QButtonGroup(this);

    // The order of the pages is the one of enum Page.
    QVBoxLayout* layout = addPage(tr("Set up your wallet"), tr("Choose how you can get your coins back if this computer is lost or broken. This cannot be changed later for this wallet."));
    auto* name_layout = new QHBoxLayout();
    name_layout->addWidget(new QLabel(tr("Wallet name")));
    name_layout->addWidget(m_name = new QLineEdit());
    layout->addLayout(name_layout);
    layout->addWidget(m_name_error = NewErrorLabel());
    connect(m_name, &QLineEdit::textChanged, this, &WalletSetupDialog::updateButtons);
    // The wallets with words need another database than the others. The program may have been built with only one of them.
#ifdef USE_SQLITE
    addChoice(layout, CreateWithWords, tr("Create with 12 words"),
              tr("Write down 12 words. They restore this wallet on any computer, even if this one is lost. "
                 "Anyone who has the words can take your coins. Labels are not restored."));
#endif
#ifdef USE_BDB
    addChoice(layout, CreateWithFile, tr("Create with wallet file (classic)"),
              tr("Your keys exist only in the wallet file. Without a backup of this file, your coins are lost. "
                 "Make a new backup after encrypting the wallet and after creating a Q address."));
#endif
#ifdef USE_SQLITE
    addChoice(layout, RestoreFromWords, tr("Restore from 12 words"),
              tr("Enter your words. The program scans the block chain for your coins. This can take a while."));
#endif
    layout->addStretch();

    layout = addPage(tr("Your 12 words"), tr("Write these words down on paper, in this order. Do not take a photo of them and do not store them on a computer."));
    auto* panel = NewPanel();
    auto* grid = new QGridLayout(panel);
    grid->setContentsMargins(24, 20, 24, 20);
    grid->setVerticalSpacing(14);
    const int rows{NUM_WORDS / 3};
    for (int i = 0; i < NUM_WORDS; ++i) {
        auto* number = new QLabel(QString("%1.").arg(i + 1));
        number->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        number->setProperty("walletSupporting", true);
        auto* word = new QLabel();
        QFont font{word->font()};
        font.setPointSize(font.pointSize() + 3);
        font.setBold(true);
        word->setFont(font);
        grid->addWidget(number, i % rows, i / rows * 2);
        grid->addWidget(word, i % rows, i / rows * 2 + 1);
        grid->setColumnStretch(i / rows * 2 + 1, 1);
        m_words.append(word);
    }
    layout->addWidget(panel);
    auto* warning = new QLabel(tr("Anyone who has these words can take your coins. Nobody can replace them if you lose them."));
    warning->setWordWrap(true);
    layout->addWidget(warning);
    layout->addStretch();

    layout = addPage(tr("Check your words"), tr("Enter these words from your paper."));
    panel = NewPanel();
    grid = new QGridLayout(panel);
    grid->setContentsMargins(24, 20, 24, 20);
    grid->setVerticalSpacing(14);
    for (int i = 0; i < NUM_CHECKED_WORDS; ++i) {
        auto* label = new QLabel();
        auto* edit = new QLineEdit();
        edit->setInputMethodHints(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText | Qt::ImhSensitiveData);
        connect(edit, &QLineEdit::textChanged, this, &WalletSetupDialog::updateButtons);
        grid->addWidget(label, i, 0);
        grid->addWidget(edit, i, 1);
        m_check_labels.append(label);
        m_check_edits.append(edit);
    }
    layout->addWidget(panel);
    layout->addWidget(m_check_error = NewErrorLabel());
    layout->addStretch();

    layout = addPage(tr("Restore from 12 words"), tr("Enter your 12 words in the right order, separated by spaces."));
    m_restore_edit = new QPlainTextEdit();
    m_restore_edit->setTabChangesFocus(true);
    m_restore_edit->setInputMethodHints(Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText | Qt::ImhSensitiveData);
    m_restore_edit->setMaximumHeight(130);
    connect(m_restore_edit, &QPlainTextEdit::textChanged, this, &WalletSetupDialog::updateButtons);
    layout->addWidget(m_restore_edit);
    layout->addWidget(m_restore_error = NewErrorLabel());
    auto* note = new QLabel(tr("The program looks for the coins of all kinds of addresses, also of Q addresses. Labels, imported keys and multisig addresses are not part of the words.") + "<br><br>" +
                            tr("The words of qKotia 2.0.27 belong to other addresses, so they do not bring back its coins. Open its wallet file (wallet.dat) instead."));
    note->setProperty("walletSupporting", true);
    note->setWordWrap(true);
    layout->addWidget(note);
    layout->addStretch();

    auto* cancel_button = new QPushButton(tr("Cancel"));
    m_back_button = new QPushButton(tr("Back"));
    m_next_button = new QPushButton();
    cancel_button->setAutoDefault(false);
    m_back_button->setAutoDefault(false);
    m_next_button->setDefault(true);
    connect(cancel_button, &QPushButton::clicked, this, &QDialog::close);
    connect(m_back_button, &QPushButton::clicked, this, &WalletSetupDialog::reject);
    connect(m_next_button, &QPushButton::clicked, this, &WalletSetupDialog::accept);
    auto* buttons = new QHBoxLayout();
    buttons->addWidget(cancel_button);
    buttons->addStretch();
    buttons->addWidget(m_back_button);
    buttons->addWidget(m_next_button);

    auto* main_layout = new QVBoxLayout(this);
    main_layout->setContentsMargins(28, 24, 28, 22);
    main_layout->setSpacing(18);
    main_layout->addWidget(m_pages);
    main_layout->addLayout(buttons);

    // The first free name
    QString name{tr("My wallet")};
    for (int i = 2; m_used_names.contains(name); ++i) name = tr("My wallet %1").arg(i);
    m_name->setText(name);

    showPage(PageChoice);
    resize(720, 640);
}

WalletSetupDialog::~WalletSetupDialog()
{
    // Attempt to overwrite text so that it does not linger around in memory
    m_restore_edit->setPlainText(QString(m_restore_edit->toPlainText().size(), ' '));
    for (QLineEdit* edit : m_check_edits) edit->setText(QString(edit->text().size(), ' '));
    for (QLabel* label : m_words) label->setText(QString(label->text().size(), ' '));
}

QVBoxLayout* WalletSetupDialog::addPage(const QString& heading, const QString& text)
{
    auto* page = new QWidget();
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);
    auto* heading_label = new QLabel(heading);
    heading_label->setProperty("walletHeading", true);
    layout->addWidget(heading_label);
    auto* text_label = new QLabel(text);
    text_label->setProperty("walletSupporting", true);
    text_label->setWordWrap(true);
    layout->addWidget(text_label);
    m_pages->addWidget(page);
    return layout;
}

void WalletSetupDialog::addChoice(QVBoxLayout* layout, Choice choice, const QString& title, const QString& text)
{
    auto* panel = NewPanel();
    panel->setCursor(Qt::PointingHandCursor);
    auto* panel_layout = new QVBoxLayout(panel);
    panel_layout->setContentsMargins(18, 14, 18, 14);
    auto* button = new QRadioButton(title);
    QFont font{button->font()};
    font.setBold(true);
    button->setFont(font);
    auto* label = new QLabel(text);
    label->setProperty("walletSupporting", true);
    label->setWordWrap(true);
    label->setIndent(26);
    panel_layout->addWidget(button);
    panel_layout->addWidget(label);
    layout->addWidget(panel);

    m_choices->addButton(button, choice);
    connect(button, &QRadioButton::toggled, this, &WalletSetupDialog::updateButtons);
    // A click anywhere on the panel selects it.
    panel->installEventFilter(this);
}

bool WalletSetupDialog::eventFilter(QObject* object, QEvent* event)
{
    if (event->type() == QEvent::MouseButtonRelease) {
        if (auto* button = object->findChild<QRadioButton*>()) button->click();
    }
    return QDialog::eventFilter(object, event);
}

QString WalletSetupDialog::walletName() const
{
    return m_name->text().trimmed();
}

WalletSetupDialog::Choice WalletSetupDialog::choice() const
{
    return static_cast<Choice>(m_choices->checkedId());
}

void WalletSetupDialog::showPage(Page page)
{
    m_pages->setCurrentIndex(page);
    m_back_button->setVisible(page != PageChoice);
    if (page == PageCheck) {
        m_check_error->clear();
        m_check_edits[0]->setFocus();
    } else if (page == PageRestore) {
        m_restore_edit->setFocus();
    }
    updateButtons();
}

void WalletSetupDialog::updateButtons()
{
    bool complete{true};
    QString text{tr("Next")};
    switch (m_pages->currentIndex()) {
    case PageChoice: {
        const bool used{m_used_names.contains(walletName())};
        m_name_error->setText(used ? tr("There is already a wallet with this name.") : QString());
        m_name_error->setVisible(used);
        complete = m_choices->checkedId() >= 0 && !walletName().isEmpty() && !used;
        break;
    }
    case PageCheck:
        for (QLineEdit* edit : m_check_edits) complete = complete && !edit->text().trimmed().isEmpty();
        text = tr("Create wallet");
        break;
    case PageRestore:
        complete = !m_restore_edit->toPlainText().trimmed().isEmpty();
        m_restore_error->clear();
        text = tr("Restore wallet");
        break;
    }
    m_next_button->setText(text);
    m_next_button->setEnabled(complete);
}

void WalletSetupDialog::newWords()
{
    m_entropy.resize(mnemonic::ENTROPY_SIZE);
    GetStrongRandBytes(m_entropy);

    SecureString words;
    mnemonic::EntropyToWords(m_entropy, words);
    size_t start{0};
    for (int i = 0; i < NUM_WORDS; ++i) {
        const size_t end{std::min(words.find(' ', start), words.size())};
        m_words[i]->setText(QString::fromLatin1(words.data() + start, end - start));
        start = end + 1;
    }

    m_check_positions.clear();
    FastRandomContext rng;
    while (m_check_positions.size() < NUM_CHECKED_WORDS) {
        const int position = rng.randrange(NUM_WORDS);
        if (!m_check_positions.contains(position)) m_check_positions.append(position);
    }
    std::sort(m_check_positions.begin(), m_check_positions.end());
    for (int i = 0; i < NUM_CHECKED_WORDS; ++i) {
        m_check_labels[i]->setText(tr("Word %1").arg(m_check_positions[i] + 1));
        m_check_edits[i]->clear();
    }
}

bool WalletSetupDialog::checkWords()
{
    for (int i = 0; i < NUM_CHECKED_WORDS; ++i) {
        if (m_check_edits[i]->text().trimmed().toLower() != m_words[m_check_positions[i]]->text()) {
            m_check_error->setText(tr("Word %1 is not right. Compare it with your paper, or go back and look at the words again.").arg(m_check_positions[i] + 1));
            m_check_edits[i]->setFocus();
            m_check_edits[i]->selectAll();
            return false;
        }
    }
    return true;
}

bool WalletSetupDialog::restoreWords()
{
    const QByteArray text{m_restore_edit->toPlainText().toUtf8()};
    const SecureString words(text.constData(), text.size());
    bilingual_str error;
    if (!mnemonic::WordsToEntropy(words, m_entropy, error)) {
        m_restore_error->setText(QString::fromStdString(error.translated));
        m_restore_edit->setFocus();
        return false;
    }
    return true;
}

/** Next page, or finished */
void WalletSetupDialog::accept()
{
    switch (m_pages->currentIndex()) {
    case PageChoice:
        if (!m_next_button->isEnabled()) return;
        m_entropy.clear();
        if (choice() == CreateWithWords) {
            newWords();
            showPage(PageWords);
        } else if (choice() == RestoreFromWords) {
            showPage(PageRestore);
        } else {
            QDialog::accept();
        }
        return;
    case PageWords:
        showPage(PageCheck);
        return;
    case PageCheck:
        if (checkWords()) QDialog::accept();
        return;
    case PageRestore:
        if (restoreWords()) QDialog::accept();
        return;
    }
}

/** Previous page, also with the escape key */
void WalletSetupDialog::reject()
{
    switch (m_pages->currentIndex()) {
    case PageCheck:
        showPage(PageWords);
        return;
    case PageWords:
    case PageRestore:
        showPage(PageChoice);
        return;
    }
    QDialog::reject();
}

/** Closing the window cancels on every page. */
void WalletSetupDialog::closeEvent(QCloseEvent* event)
{
    QDialog::reject();
    event->accept();
}
