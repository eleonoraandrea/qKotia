// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <qt/overviewpage.h>
#include <qt/forms/ui_overviewpage.h>

#include <consensus/amount.h>
#include <interfaces/node.h>
#include <netbase.h>
#include <outputtype.h>
#include <qt/askpassphrasedialog.h>
#include <qt/bitcoinunits.h>
#include <qt/clientmodel.h>
#include <qt/guiconstants.h>
#include <qt/guiutil.h>
#include <qt/optionsmodel.h>
#include <qt/platformstyle.h>
#include <qt/transactionfilterproxy.h>
#include <qt/transactionoverviewwidget.h>
#include <qt/transactiontablemodel.h>
#include <qt/walletmodel.h>

#include <QAbstractItemDelegate>
#include <QApplication>
#include <QDateTime>
#include <QPainter>
#include <QStatusTipEvent>
#include <QStyle>
#include <QTimer>

#include <algorithm>
#include <chrono>
#include <map>

using namespace std::chrono_literals;

#define DECORATION_SIZE 26
#define NUM_ITEMS 5
#define TRANSACTION_ROW_HEIGHT 56
//! Room left and right of the text in a row, and what always stays of the address
#define TEXT_LEFT 44
#define TEXT_RIGHT 10
#define ADDRESS_MINIMUM_WIDTH 80

//! Staking changes on its own, so its card looks after it
static constexpr auto STAKING_UPDATE_DELAY{5s};

Q_DECLARE_METATYPE(interfaces::WalletBalances)

class TxViewDelegate : public QAbstractItemDelegate
{
    Q_OBJECT
public:
    explicit TxViewDelegate(const PlatformStyle* _platformStyle, QObject* parent = nullptr)
        : QAbstractItemDelegate(parent), platformStyle(_platformStyle)
    {
        connect(this, &TxViewDelegate::width_changed, this, &TxViewDelegate::sizeHintChanged);
    }

    inline void paint(QPainter *painter, const QStyleOptionViewItem &option,
                      const QModelIndex &index ) const override
    {
        painter->save();

        const QRect row{option.rect};
        const bool selected = option.state & QStyle::State_Selected;
        painter->setClipRect(row);
        if (selected || (option.state & QStyle::State_MouseOver)) {
            painter->fillRect(row.adjusted(0, 1, -1, -1), selected ? QColor("#154b53") : QColor("#10293d"));
        }
        painter->setPen(QColor("#1c384d"));
        painter->drawLine(row.bottomLeft(), row.bottomRight());
        if (option.state & QStyle::State_HasFocus) {
            painter->setPen(QColor("#6deedb"));
            painter->drawRect(row.adjusted(1, 1, -2, -2));
        }

        const QRect icon_rect{row.left() + 6, row.center().y() - DECORATION_SIZE / 2, DECORATION_SIZE, DECORATION_SIZE};
        const QIcon icon{qvariant_cast<QIcon>(index.data(TransactionTableModel::RawDecorationRole))};
        platformStyle->SingleColorIcon(icon).paint(painter, QStyle::visualRect(option.direction, row, icon_rect));

        const qint64 amount = index.data(TransactionTableModel::AmountRole).toLongLong();
        const bool confirmed = index.data(TransactionTableModel::ConfirmedRole).toBool();
        QString amount_text = BitcoinUnits::formatWithUnit(unit, amount, true, BitcoinUnits::SeparatorStyle::ALWAYS);
        if (!confirmed) amount_text = QStringLiteral("[%1]").arg(amount_text);

        // Above: address and amount. Below: date, and a sign for watch-only coins.
        const QRect content{row.adjusted(TEXT_LEFT, 4, -TEXT_RIGHT, -4)};
        const int line_height{content.height() / 2};
        const int amount_width{GUIUtil::TextWidth(option.fontMetrics, amount_text) + 6};
        const QRect amount_rect{content.right() - amount_width + 1, content.top(), amount_width, line_height};
        const QRect address_rect{content.left(), content.top(), std::max(0, content.width() - amount_width - TEXT_RIGHT), line_height};
        const bool watch_only = index.data(TransactionTableModel::WatchonlyRole).toBool();
        const QRect date_rect{content.left(), content.top() + line_height, content.width() - (watch_only ? 22 : 0), line_height};
        const auto draw_text = [&](const QRect& rect, Qt::Alignment alignment, const QString& text) {
            painter->drawText(QStyle::visualRect(option.direction, row, rect),
                              QStyle::visualAlignment(option.direction, alignment | Qt::AlignVCenter),
                              option.fontMetrics.elidedText(text, Qt::ElideRight, rect.width()));
        };
        painter->setPen(option.palette.color(QPalette::Text));
        draw_text(address_rect, Qt::AlignLeading, index.data(Qt::DisplayRole).toString());
        painter->setPen(amount < 0 ? COLOR_NEGATIVE : confirmed ? QColor("#6bf0d4") : QColor("#e3c48b"));
        draw_text(amount_rect, Qt::AlignTrailing, amount_text);
        painter->setPen(QColor("#8ca9c1"));
        draw_text(date_rect, Qt::AlignLeading, GUIUtil::dateTimeStr(index.data(TransactionTableModel::DateRole).toDateTime()));
        if (watch_only) {
            const QIcon watch_icon{platformStyle->TextColorIcon(qvariant_cast<QIcon>(index.data(TransactionTableModel::WatchonlyDecorationRole)))};
            const QRect watch_rect{content.right() - 15, date_rect.top(), 16, line_height};
            watch_icon.paint(painter, QStyle::visualRect(option.direction, row, watch_rect));
        }

        // The address can be shortened, the amount never
        const int minimum_width{ADDRESS_MINIMUM_WIDTH + TEXT_RIGHT + amount_width};
        const auto search = m_minimum_width.find(index.row());
        if (search == m_minimum_width.end() || search->second != minimum_width) {
            m_minimum_width[index.row()] = minimum_width;
            Q_EMIT width_changed(index);
        }

        painter->restore();
    }

    inline QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
    {
        const auto search = m_minimum_width.find(index.row());
        const int minimum_text_width = search == m_minimum_width.end() ? 0 : search->second;
        return {TEXT_LEFT + minimum_text_width + TEXT_RIGHT, RowHeight(option.fontMetrics)};
    }

    static int RowHeight(const QFontMetrics& metrics) { return std::max(TRANSACTION_ROW_HEIGHT, metrics.height() * 2 + 12); }

    BitcoinUnit unit{BitcoinUnit::BTC};

Q_SIGNALS:
    //! An intermediate signal for emitting from the `paint() const` member function.
    void width_changed(const QModelIndex& index) const;

private:
    const PlatformStyle* platformStyle;
    mutable std::map<int, int> m_minimum_width;
};

#include <qt/overviewpage.moc>

OverviewPage::OverviewPage(const PlatformStyle *platformStyle, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::OverviewPage),
    m_platform_style{platformStyle},
    txdelegate(new TxViewDelegate(platformStyle, this))
{
    ui->setupUi(this);

    // use a SingleColorIcon for the "out of sync warning" icon
    ui->syncWarning->setIcon(m_platform_style->SingleColorIcon(QStringLiteral(":/icons/warning")));

    // Recent transactions
    ui->listTransactions->setItemDelegate(txdelegate);
    ui->listTransactions->setIconSize(QSize(DECORATION_SIZE, DECORATION_SIZE));
    ui->listTransactions->setMouseTracking(true);
    ui->listTransactions->setAttribute(Qt::WA_MacShowFocusRect, false);
    ui->labelAlerts->setTextFormat(Qt::PlainText);
    LimitTransactionRows();

    connect(ui->listTransactions, &TransactionOverviewWidget::clicked, this, &OverviewPage::handleTransactionClicked);
    connect(ui->sendButton, &QPushButton::clicked, this, &OverviewPage::sendCoinsClicked);
    connect(ui->receiveButton, &QPushButton::clicked, this, &OverviewPage::receiveCoinsClicked);
    connect(ui->historyButton, &QPushButton::clicked, this, &OverviewPage::historyClicked);
    connect(ui->stakingButton, &QPushButton::clicked, this, &OverviewPage::toggleStaking);

    // start with displaying the "out of sync" warnings
    showOutOfSyncWarning(true);
    connect(ui->syncWarning, &QPushButton::clicked, this, &OverviewPage::outOfSyncWarningClicked);
}

void OverviewPage::handleTransactionClicked(const QModelIndex &index)
{
    if(filter)
        Q_EMIT transactionClicked(filter->mapToSource(index));
}

void OverviewPage::setPrivacy(bool privacy)
{
    m_privacy = privacy;
    clientModel->getOptionsModel()->setOption(OptionsModel::OptionID::MaskValues, privacy);
    const auto& balances = walletModel->getCachedBalance();
    if (balances.balance != -1) {
        setBalance(balances);
    }

    LimitTransactionRows();
    updateStakingStatus();

    const QString status_tip = m_privacy ? tr("Privacy mode activated for the Overview tab. To unmask the values, uncheck Settings->Mask values.") : "";
    setStatusTip(status_tip);
    QStatusTipEvent event(status_tip);
    QApplication::sendEvent(this, &event);
}

OverviewPage::~OverviewPage()
{
    delete ui;
}

void OverviewPage::setBalance(const interfaces::WalletBalances& balances)
{
    BitcoinUnit unit = walletModel->getOptionsModel()->getDisplayUnit();
    if (walletModel->wallet().isLegacy()) {
        if (walletModel->wallet().privateKeysDisabled()) {
            ui->labelBalance->setText(BitcoinUnits::formatWithPrivacy(unit, balances.watch_only_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelUnconfirmed->setText(BitcoinUnits::formatWithPrivacy(unit, balances.unconfirmed_watch_only_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelImmature->setText(BitcoinUnits::formatWithPrivacy(unit, balances.immature_watch_only_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelStake->setText(BitcoinUnits::formatWithPrivacy(unit, balances.watch_only_stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelTotal->setText(BitcoinUnits::formatWithPrivacy(unit, balances.watch_only_balance + balances.unconfirmed_watch_only_balance + balances.immature_watch_only_balance + balances.watch_only_stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
        } else {
            ui->labelBalance->setText(BitcoinUnits::formatWithPrivacy(unit, balances.balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelUnconfirmed->setText(BitcoinUnits::formatWithPrivacy(unit, balances.unconfirmed_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelImmature->setText(BitcoinUnits::formatWithPrivacy(unit, balances.immature_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelStake->setText(BitcoinUnits::formatWithPrivacy(unit, balances.stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelTotal->setText(BitcoinUnits::formatWithPrivacy(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance + balances.stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchAvailable->setText(BitcoinUnits::formatWithPrivacy(unit, balances.watch_only_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchPending->setText(BitcoinUnits::formatWithPrivacy(unit, balances.unconfirmed_watch_only_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchImmature->setText(BitcoinUnits::formatWithPrivacy(unit, balances.immature_watch_only_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchStake->setText(BitcoinUnits::formatWithPrivacy(unit, balances.watch_only_stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
            ui->labelWatchTotal->setText(BitcoinUnits::formatWithPrivacy(unit, balances.watch_only_balance + balances.unconfirmed_watch_only_balance + balances.immature_watch_only_balance + balances.watch_only_stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
        }
    } else {
        ui->labelBalance->setText(BitcoinUnits::formatWithPrivacy(unit, balances.balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelUnconfirmed->setText(BitcoinUnits::formatWithPrivacy(unit, balances.unconfirmed_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelImmature->setText(BitcoinUnits::formatWithPrivacy(unit, balances.immature_balance, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelStake->setText(BitcoinUnits::formatWithPrivacy(unit, balances.stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
        ui->labelTotal->setText(BitcoinUnits::formatWithPrivacy(unit, balances.balance + balances.unconfirmed_balance + balances.immature_balance + balances.stake, BitcoinUnits::SeparatorStyle::ALWAYS, m_privacy));
    }
    // only show immature (newly mined) balance if it's non-zero, so as not to complicate things
    // for the non-mining users
    bool showImmature = balances.immature_balance != 0;
    bool showStake = balances.stake != 0;
    bool showWatchOnlyImmature = balances.immature_watch_only_balance != 0;
    bool showWatchOnlyStake = balances.watch_only_stake != 0;

    // for symmetry reasons also show immature label when the watch-only one is shown
    ui->labelImmature->setVisible(showImmature || showWatchOnlyImmature);
    ui->labelImmatureText->setVisible(showImmature || showWatchOnlyImmature);
    ui->labelWatchImmature->setVisible(!walletModel->wallet().privateKeysDisabled() && showWatchOnlyImmature); // show watch-only immature balance
    ui->labelStake->setVisible(showStake || showWatchOnlyStake);
    ui->labelStakeText->setVisible(showStake || showWatchOnlyStake);
    ui->labelWatchStake->setVisible(!walletModel->wallet().privateKeysDisabled() && showWatchOnlyStake); // show watch-only stake balance
}

// show/hide watch-only labels
void OverviewPage::updateWatchOnlyLabels(bool showWatchOnly)
{
    ui->labelSpendable->setVisible(showWatchOnly);      // show spendable label (only when watch-only is active)
    ui->labelWatchonly->setVisible(showWatchOnly);      // show watch-only label
    ui->lineWatchBalance->setVisible(showWatchOnly);    // show watch-only balance separator line
    ui->labelWatchAvailable->setVisible(showWatchOnly); // show watch-only available balance
    ui->labelWatchPending->setVisible(showWatchOnly);   // show watch-only pending balance
    ui->labelWatchTotal->setVisible(showWatchOnly);     // show watch-only total balance

    if (!showWatchOnly)
    {
        ui->labelWatchImmature->hide();
        ui->labelWatchStake->hide();
    }
}

void OverviewPage::setClientModel(ClientModel *model)
{
    this->clientModel = model;
    if (model) {
        // Show warning, for example if this is a prerelease version
        connect(model, &ClientModel::alertsChanged, this, &OverviewPage::updateAlerts);
        updateAlerts(model->getStatusBarWarnings());

        connect(model->getOptionsModel(), &OptionsModel::fontForMoneyChanged, this, &OverviewPage::setMonospacedFont);
        setMonospacedFont(clientModel->getOptionsModel()->getFontForMoney());

        // Every block can bring the start of the Q addresses nearer
        connect(model, &ClientModel::numBlocksChanged, this, &OverviewPage::updateQuantumStatus);
    }
}

void OverviewPage::setWalletModel(WalletModel *model)
{
    this->walletModel = model;
    if(model && model->getOptionsModel())
    {
        // Set up transaction list
        filter.reset(new TransactionFilterProxy());
        filter->setSourceModel(model->getTransactionTableModel());
        filter->setDynamicSortFilter(true);
        filter->setSortRole(Qt::EditRole);
        filter->setShowInactive(false);
        filter->sort(TransactionTableModel::Date, Qt::DescendingOrder);

        ui->listTransactions->setModel(filter.get());
        ui->listTransactions->setModelColumn(TransactionTableModel::ToAddress);

        connect(filter.get(), &TransactionFilterProxy::rowsInserted, this, &OverviewPage::LimitTransactionRows);
        connect(filter.get(), &TransactionFilterProxy::rowsRemoved, this, &OverviewPage::LimitTransactionRows);
        connect(filter.get(), &TransactionFilterProxy::rowsMoved, this, &OverviewPage::LimitTransactionRows);
        LimitTransactionRows();
        // Keep up to date with wallet
        setBalance(model->getCachedBalance());
        connect(model, &WalletModel::balanceChanged, this, &OverviewPage::setBalance);

        connect(model->getOptionsModel(), &OptionsModel::displayUnitChanged, this, &OverviewPage::updateDisplayUnit);

        interfaces::Wallet& wallet = model->wallet();
        updateWatchOnlyLabels(wallet.haveWatchOnly() && !wallet.privateKeysDisabled());
        connect(model, &WalletModel::notifyWatchonlyChanged, [this](bool showWatchOnly) {
            updateWatchOnlyLabels(showWatchOnly && !walletModel->wallet().privateKeysDisabled());
        });

        updateQuantumStatus();
        connect(model, &WalletModel::canGetAddressesChanged, this, &OverviewPage::updateQuantumStatus);

        updateStakingStatus();
        connect(model, &WalletModel::encryptionStatusChanged, this, &OverviewPage::updateStakingStatus);
        connect(model, &WalletModel::stakingChanged, this, [this] {
            // A wallet without keys does not start
            if (m_staking_wanted) m_staking_refused = *m_staking_wanted && !walletModel->wallet().getEnabledStaking();
            m_staking_wanted.reset();
            updateStakingStatus();
        });
        QTimer* staking_timer{new QTimer(this)};
        connect(staking_timer, &QTimer::timeout, this, &OverviewPage::updateStakingStatus);
        staking_timer->start(STAKING_UPDATE_DELAY);
    }

    // update the display unit, to not use the default ("BTC")
    updateDisplayUnit();
}

void OverviewPage::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::PaletteChange) {
        ui->syncWarning->setIcon(m_platform_style->SingleColorIcon(QStringLiteral(":/icons/warning")));
    }

    QWidget::changeEvent(e);
}

// Only show most recent NUM_ITEMS rows
void OverviewPage::LimitTransactionRows()
{
    int rows{0};
    if (filter && ui->listTransactions && ui->listTransactions->model() && filter.get() == ui->listTransactions->model()) {
        rows = std::min(filter->rowCount(), NUM_ITEMS);
        for (int i = 0; i < filter->rowCount(); ++i) {
            ui->listTransactions->setRowHidden(i, i >= NUM_ITEMS);
        }
    }
    const bool show_list{rows > 0 && !m_privacy};
    // Room for exactly these rows, the card ends below them
    ui->listTransactions->setFixedHeight(rows * TxViewDelegate::RowHeight(ui->listTransactions->fontMetrics()));
    ui->listTransactions->setVisible(show_list);
    ui->emptyActivity->setText(m_privacy ? tr("Transactions are hidden while the values are masked.") : tr("No transactions yet. Payments you send or receive will appear here."));
    ui->emptyActivity->setVisible(!show_list);
    ui->historyButton->setEnabled(!m_privacy);
}

void OverviewPage::updateDisplayUnit()
{
    if (walletModel && walletModel->getOptionsModel()) {
        const auto& balances = walletModel->getCachedBalance();
        if (balances.balance != -1) {
            setBalance(balances);
        }

        // Update txdelegate->unit with the current unit
        txdelegate->unit = walletModel->getOptionsModel()->getDisplayUnit();

        ui->listTransactions->update();
    }
}

void OverviewPage::updateAlerts(const QString &warnings)
{
    this->ui->labelAlerts->setVisible(!warnings.isEmpty());
    this->ui->labelAlerts->setText(warnings);
}

void OverviewPage::showOutOfSyncWarning(bool fShow)
{
    ui->syncWarning->setVisible(fShow);
}

void OverviewPage::updateQuantumStatus()
{
    if (!walletModel) return;
    const bool active{walletModel->wallet().canGetAddressType(OutputType::PQ_LEGACY)};
    QString tooltip;
    if (active) {
        tooltip = tr("Use Receive to create a Q address.");
        if (!walletModel->wallet().hasMnemonic()) tooltip += " " + tr("Back up the wallet file after creating it.");
    } else {
        tooltip = QString::fromStdString(walletModel->wallet().getWaitingReason(OutputType::PQ_LEGACY).translated);
        if (tooltip.isEmpty()) tooltip = tr("This wallet cannot create Q addresses.");
    }
    ui->quantumStatus->setText(active ? tr("Quantum Q active") : tr("Quantum Q inactive"));
    ui->quantumStatus->setToolTip(tooltip);
    GUIUtil::SetStyleProperty(ui->quantumStatus, "quantumActive", active);
}

void OverviewPage::toggleStaking(bool enable)
{
    if (!walletModel) return;

    // The last wish is still being carried out. The button stays enabled
    // meanwhile, or it would lose the keyboard focus to the next widget.
    if (m_staking_wanted) {
        updateStakingStatus();
        return;
    }

    // Staking needs the private keys, so ask for the passphrase and unlock
    // for staking only when the wallet is encrypted and locked.
    if (enable && walletModel->getEncryptionStatus() == WalletModel::Locked) {
        AskPassphraseDialog dlg(AskPassphraseDialog::UnlockStaking, this);
        dlg.setModel(walletModel);
        dlg.exec();
        if (walletModel->getEncryptionStatus() == WalletModel::Locked) {
            updateStakingStatus();
            return;
        }
    }

    m_staking_wanted = enable;
    walletModel->setStakingEnabled(enable);
    updateStakingStatus();
}

void OverviewPage::updateStakingStatus()
{
    if (!walletModel) return;

    interfaces::Wallet& wallet{walletModel->wallet()};
    const bool possible{walletModel->canStake()};
    const bool enabled{possible && m_staking_wanted.value_or(wallet.getEnabledStaking())};
    if (enabled) m_staking_refused = false;
    const uint64_t weight{walletModel->getStakeWeight()};
    const auto estimate{walletModel->getStakingEstimate()};

    ui->stakingButton->setEnabled(possible);
    ui->stakingButton->setChecked(enabled);
    ui->stakingButton->setText(!possible ? tr("Staking unavailable") : enabled ? tr("Stop staking") : tr("Enable staking"));
    ui->stakingButton->setToolTip(enabled ? tr("Staking is enabled. Click to stop generating proof-of-stake blocks.") : tr("Turn proof-of-stake block generation on or off."));

    QString status;
    if (wallet.privateKeysDisabled()) {
        status = tr("This wallet has no private keys, so it cannot stake.");
    } else if (!possible) {
        status = tr("Staking is disabled for this node, for example by the -staking=0 startup option.");
    } else if (m_staking_refused) {
        status = tr("Staking did not start. The wallet needs a key first.");
    } else if (!enabled) {
        status = tr("Staking is disabled. Enable it to start earning rewards.");
    } else if (estimate) {
        status = tr("Staking is active. Your wallet is looking for a proof-of-stake block.");
    } else if (wallet.isLocked()) {
        status = tr("Staking is enabled but the wallet is locked. Unlock it to start staking.");
    } else if (walletModel->node().getNodeCount(ConnectionDirection::Both) == 0) {
        status = tr("Staking is enabled and waiting for peers.");
    } else if (walletModel->node().isInitialBlockDownload()) {
        status = tr("Staking is enabled and waiting for the synchronization to finish.");
    } else if (!weight) {
        status = tr("Staking is enabled, but there are no mature coins available.");
    } else {
        status = tr("Staking is enabled and waiting for the next search round.");
    }
    ui->stakingStatusLabel->setText(status);

    // The weight tells about the balance
    QString detail;
    if (possible && !m_privacy) {
        const auto coins = [](uint64_t amount) { return QString::number(static_cast<double>(amount) / COIN, 'f', 2); };
        detail = tr("Your weight: %1").arg(coins(weight));
        if (estimate) {
            detail += " | " + tr("Network weight: %1").arg(coins(estimate->network_weight));
            detail += " | " + tr("Expected reward: ~%1").arg(GUIUtil::formatNiceTimeOffset(estimate->seconds));
        }
    }
    ui->stakingDetailLabel->setText(detail);
    ui->stakingDetailLabel->setVisible(!detail.isEmpty());
}

void OverviewPage::setMonospacedFont(const QFont& f)
{
    // The available balance keeps the font of the headings
    ui->labelUnconfirmed->setFont(f);
    ui->labelImmature->setFont(f);
    ui->labelStake->setFont(f);
    ui->labelTotal->setFont(f);
    ui->labelWatchAvailable->setFont(f);
    ui->labelWatchPending->setFont(f);
    ui->labelWatchImmature->setFont(f);
    ui->labelWatchStake->setFont(f);
    ui->labelWatchTotal->setFont(f);
}
