// Copyright (c) 2024 Bitcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "qt/coinjoinpage.h"
#include "qt/coinjoinworker.h"
#include "ui_coinjoinpage.h"
#include "qt/walletmodel.h"
#include "qt/clientmodel.h"
#include "qt/guiutil.h"
#include "qt/bitcoinunits.h"
#include "qt/optionsmodel.h"
#include "coinjoin.h"
#include "wallet/wallet.h"
#include "chainparams.h"
#include "util.h"

#include <QMessageBox>
#include <QSettings>
#include <QThread>

#include <algorithm>

namespace {
// Estimate the largest mix amount per round that leaves room for the fees of
// every planned transaction and respects the engine's transaction cap.
CAmount MaxMixAmountFor(CAmount usable, CAmount denomination, int rounds)
{
    if (usable <= 0 || denomination <= 0 || rounds < 1)
        return 0;
    const int64_t maxChunks = std::max<int64_t>(1, COINJOIN_MAX_TRANSACTIONS_PER_MIX / rounds);
    const CAmount feePerTx = COINJOIN_DEFAULT_FEE * 2;
    CAmount mixable = usable;
    for (int iteration = 0; iteration < 8; ++iteration) {
        int64_t chunks = (mixable + denomination - 1) / denomination;
        chunks = std::min<int64_t>(std::max<int64_t>(1, chunks), maxChunks);
        const CAmount reserve = feePerTx * chunks * rounds + COINJOIN_MIN_MIX_OUTPUT;
        if (usable <= reserve) {
            mixable = 0;
            break;
        }
        CAmount next = usable - reserve;
        next = std::min(next, denomination * chunks);
        if (next == mixable)
            break;
        mixable = next;
    }
    return std::max<CAmount>(0, mixable);
}
} // namespace

CoinJoinPage::CoinJoinPage(const PlatformStyle *platformStyle, QWidget *parent) :
    QWidget(parent),
    ui(new Ui::CoinJoinPage),
    clientModel(0),
    walletModel(0),
    platformStyle(platformStyle),
    timer(new QTimer(this)),
    m_workerThread(nullptr),
    m_worker(nullptr)
{
    ui->setupUi(this);

    // The engine supports a fixed set of privacy denominations.
    ui->denominationComboBox->setEditable(false);
    ui->denominationComboBox->addItem("0.001 KOT", (qlonglong)COINJOIN_DENOM_1);
    ui->denominationComboBox->addItem("0.01 KOT", (qlonglong)COINJOIN_DENOM_2);
    ui->denominationComboBox->addItem("0.1 KOT", (qlonglong)COINJOIN_DENOM_3);
    ui->denominationComboBox->addItem("1 KOT", (qlonglong)COINJOIN_DENOM_4);
    ui->denominationComboBox->addItem("10 KOT", (qlonglong)COINJOIN_DENOM_5);
    ui->denominationComboBox->setInsertPolicy(QComboBox::NoInsert);

    // Setup rounds spin box (validated by the engine to 1..100)
    ui->roundsSpinBox->setMinimum(1);
    ui->roundsSpinBox->setMaximum(100);
    ui->roundsSpinBox->setValue(COINJOIN_DEFAULT_ROUNDS);

    // Connect mix max button
    connect(ui->mixMaxButton, SIGNAL(clicked()), this, SLOT(on_mixMaxButton_clicked()));

    ui->startMixButton->setEnabled(false);
    ui->stopMixButton->setEnabled(false);

    // Connect timer for status updates
    connect(timer, SIGNAL(timeout()), this, SLOT(updateStatus()));
    timer->start(5000); // Update every 5 seconds

    // Load settings
    QSettings settings;
    ui->enableCoinJoinCheckbox->setChecked(settings.value("fCoinJoinEnabled", false).toBool());
    ui->roundsSpinBox->setValue(settings.value("nCoinJoinRounds", COINJOIN_DEFAULT_ROUNDS).toInt());
}

void CoinJoinPage::stopWorker()
{
    if (m_worker) {
        m_worker->requestStop();
    }
    if (m_workerThread) {
        m_workerThread->quit();
        // AutoMix polls for stop at most every 500 ms; wait for the worker to
        // finish before destroying the thread to avoid destroying a running
        // QThread (which would abort the application).
        if (!m_workerThread->wait(15000))
            m_workerThread->wait();
        delete m_workerThread;
        m_workerThread = nullptr;
    }
    m_worker = nullptr;
}

void CoinJoinPage::releaseUnlock()
{
    m_unlockContext.reset();
}

void CoinJoinPage::setWalletModel(WalletModel *walletModel)
{
    if (this->walletModel) {
        QObject::disconnect(this->walletModel, 0, this, 0);
    }
    if (m_workerThread || m_worker) {
        stopWorker();
        releaseUnlock();
    }
    this->walletModel = walletModel;

    if (walletModel) {
        connect(walletModel, SIGNAL(balanceChanged(CAmount,CAmount,CAmount,CAmount,CAmount,CAmount,CAmount,CAmount)),
                this, SLOT(setBalance(CAmount,CAmount,CAmount,CAmount,CAmount,CAmount,CAmount,CAmount)));

        // Initialize staking checkbox
        ui->enableStakingCheckbox->setEnabled(walletModel->isStakingAllowed());
        ui->enableStakingCheckbox->setChecked(walletModel->isStakingAllowed() && walletModel->isStakingEnabled());
        connect(walletModel, SIGNAL(stakingStatusChanged(bool)), this, SLOT(onStakingStatusChanged(bool)));

        // Keep the UI in sync with settings persisted in the wallet DB.
        {
            const bool oldCheck = ui->enableCoinJoinCheckbox->blockSignals(true);
            ui->enableCoinJoinCheckbox->setChecked(walletModel->wallet->IsCoinJoinEnabled());
            ui->enableCoinJoinCheckbox->blockSignals(oldCheck);
            const bool oldRounds = ui->roundsSpinBox->blockSignals(true);
            ui->roundsSpinBox->setValue(walletModel->wallet->GetCoinJoinRounds());
            ui->roundsSpinBox->blockSignals(oldRounds);
        }

        // Auto-select best denomination based on available coins
        CAmount suggested = walletModel->wallet->SuggestCoinJoinDenomination(false);
        if (suggested == 0) {
            suggested = walletModel->wallet->SuggestCoinJoinDenomination(true);
        }
        if (suggested > 0) {
            int idx = ui->denominationComboBox->findData((qlonglong)suggested);
            if (idx >= 0) {
                ui->denominationComboBox->setCurrentIndex(idx);
            }
        }

        // Create background worker thread for CoinJoin mixing
        m_workerThread = new QThread(this);
        m_worker = new CoinJoinWorker(walletModel->wallet);
        m_worker->moveToThread(m_workerThread);

        connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);

        // Connect worker signals to UI slots
        connect(m_worker, &CoinJoinWorker::statusChanged, this, &CoinJoinPage::onMixingStatusChanged);
        connect(m_worker, &CoinJoinWorker::mixingFinished, this, &CoinJoinPage::onMixingFinished);
        connect(m_worker, &CoinJoinWorker::mixingPartial, this, &CoinJoinPage::onMixingPartial);
        connect(m_worker, &CoinJoinWorker::mixingFailed, this, &CoinJoinPage::onMixingFailed);

        // Start the worker thread
        m_workerThread->start();

        // Initial UI and staking info update
        setMixingUiState(false);
        updateStatus();
        updateStakingInfo();
    } else {
        if (timer)
            timer->stop();
        stopWorker();
        releaseUnlock();
        ui->startMixButton->setEnabled(false);
        ui->stopMixButton->setEnabled(false);
    }
}

CoinJoinPage::~CoinJoinPage()
{
    // Stop and clean up worker thread before releasing the temporary unlock.
    stopWorker();
    releaseUnlock();
    delete ui;
}

void CoinJoinPage::setClientModel(ClientModel *clientModel)
{
    this->clientModel = clientModel;
}

void CoinJoinPage::setBalance(const CAmount& balance, const CAmount& unconfirmedBalance,
                               const CAmount& immatureBalance, const CAmount& stake,
                               const CAmount&, const CAmount&, const CAmount&, const CAmount&)
{
    if (!walletModel)
        return;

    int unit = walletModel->getOptionsModel()->getDisplayUnit();

    // Available = confirmed balance (excluding stake)
    ui->availableBalanceLabel->setText(
        tr("Available: %1").arg(BitcoinUnits::formatWithUnit(unit, balance)));

    // Unconfirmed
    ui->unconfirmedBalanceLabel->setText(
        tr("Unconfirmed: %1").arg(BitcoinUnits::formatWithUnit(unit, unconfirmedBalance)));

    // Stake balance
    ui->stakeBalanceLabel->setText(
        tr("Stake: %1").arg(BitcoinUnits::formatWithUnit(unit, stake)));

    // Total = all balances combined
    CAmount total = balance + unconfirmedBalance + immatureBalance + stake;
    ui->totalBalanceLabel->setText(
        tr("Total: %1").arg(BitcoinUnits::formatWithUnit(unit, total)));

    // Mixable balance only counts confirmed outputs that the CoinJoin
    // engine can actually spend (P2PK/P2PKH), with room left for fees.
    const CAmount usable = walletModel->wallet->GetCoinJoinAvailableBalance(false).first;
    const CAmount denomination = (CAmount)ui->denominationComboBox->currentData().toLongLong();
    const CAmount mixable = MaxMixAmountFor(usable, denomination, ui->roundsSpinBox->value());
    ui->mixableBalanceLabel->setText(
        tr("Mixable: %1").arg(BitcoinUnits::formatWithUnit(unit, mixable)));

    // Update mix amount spinbox max
    ui->mixAmountSpinBox->setMaximum((double)mixable / COIN);

    updateProgressBars();
    updateStakingInfo();
}

void CoinJoinPage::on_startMixButton_clicked()
{
    if (!walletModel)
        return;

    // Check if already mixing
    if ((m_worker && m_worker->isMixing()) || walletModel->wallet->IsCoinJoinMixing()) {
        QMessageBox::information(this, tr("CoinJoin"), tr("Mixing is already in progress."));
        return;
    }

    if (!walletModel->wallet->IsCoinJoinEnabled()) {
        QMessageBox::warning(this, tr("CoinJoin Error"),
            tr("Enable CoinJoin before starting mixing."));
        return;
    }

    if (!m_worker) {
        QMessageBox::warning(this, tr("CoinJoin Error"), tr("CoinJoin worker is not available."));
        return;
    }

    // Get denomination from the preset list (the engine validates the fixed
    // privacy denomination set).
    CAmount denomination = (CAmount)ui->denominationComboBox->currentData().toLongLong();
    if (!walletModel->wallet->coinJoin.IsValidDenomination(denomination)) {
        QMessageBox::warning(this, tr("CoinJoin Error"),
            tr("Please select a valid Max Transaction Amount."));
        return;
    }

    int rounds = ui->roundsSpinBox->value();
    CAmount mixAmount = 0;
    const QString amountText = QString::number(ui->mixAmountSpinBox->value(), 'f', 8);
    if (!BitcoinUnits::parse(BitcoinUnits::BTC, amountText, &mixAmount) || mixAmount <= 0) {
        QMessageBox::warning(this, tr("CoinJoin Error"),
            tr("Please enter a mix amount greater than 0."));
        return;
    }

    const CAmount usable = walletModel->wallet->GetCoinJoinAvailableBalance(false).first;
    if (mixAmount > usable) {
        int unit = walletModel->getOptionsModel()->getDisplayUnit();
        QMessageBox::warning(this, tr("CoinJoin Error"),
            tr("The mix amount exceeds the confirmed CoinJoin balance (%1).")
                .arg(BitcoinUnits::formatWithUnit(unit, usable)));
        return;
    }

    // Check the transaction safety limit before starting.
    const int64_t plannedChunks = (mixAmount + denomination - 1) / denomination;
    const int64_t plannedTransactions = plannedChunks * rounds;
    if (plannedTransactions > COINJOIN_MAX_TRANSACTIONS_PER_MIX) {
        QMessageBox::warning(this, tr("CoinJoin Error"),
            tr("This request would create %1 transactions, above the limit of %2.\n"
               "Reduce the mix amount or the number of rounds.")
                .arg(plannedTransactions)
                .arg(COINJOIN_MAX_TRANSACTIONS_PER_MIX));
        return;
    }

    // Check if max transaction amount is enough to create at least two varied outputs plus fee.
    CAmount fee = COINJOIN_DEFAULT_FEE;
    CAmount minDenom = 2 * COINJOIN_MIN_MIX_OUTPUT + fee; // two outputs above dust + fee
    if (denomination < minDenom) {
        int unit = walletModel->getOptionsModel()->getDisplayUnit();
        QMessageBox::warning(this, tr("CoinJoin Error"),
            tr("Max transaction amount is too small.\n"
               "Minimum: %1 including fee %2")
                .arg(BitcoinUnits::formatWithUnit(unit, minDenom))
                .arg(BitcoinUnits::formatWithUnit(unit, fee)));
        return;
    }

    // Confirm with user
    int unit = walletModel->getOptionsModel()->getDisplayUnit();
    QMessageBox::StandardButton reply = QMessageBox::question(
        this, tr("Start CoinJoin Mixing"),
        tr("Create %1 randomized CoinJoin transactions (max %2 each) for %3 rounds?\n\n"
           "Mix amount per round: %4\n"
           "Estimated fee per transaction: %5\n"
           "Estimated total fees: %6")
            .arg(plannedTransactions)
            .arg(BitcoinUnits::formatWithUnit(unit, denomination))
            .arg(rounds)
            .arg(BitcoinUnits::formatWithUnit(unit, mixAmount))
            .arg(BitcoinUnits::formatWithUnit(unit, fee))
            .arg(BitcoinUnits::formatWithUnit(unit, fee * plannedTransactions)),
        QMessageBox::Yes | QMessageBox::No);

    if (reply == QMessageBox::Yes) {
        // Request unlock and keep the context alive for the whole background
        // mix; destructor relocks the wallet when the worker finishes.
        releaseUnlock();
        m_unlockContext.reset(new WalletModel::UnlockContext(walletModel->requestUnlock()));
        if (!m_unlockContext->isValid()) {
            releaseUnlock();
            return;
        }

        ui->coinjoinStatusLabel->setText(tr("Starting mixing in background..."));
        setMixingUiState(true);
        m_worker->startMixing(denomination, rounds, mixAmount);
    }
}

void CoinJoinPage::on_stopMixButton_clicked()
{
    if (!walletModel)
        return;

    if (m_worker && m_worker->isMixing()) {
        m_worker->requestStop();
        ui->stopMixButton->setEnabled(false);
        ui->coinjoinStatusLabel->setText(tr("Stopping mixing after current step..."));
        LogPrintf("CoinJoin UI: Stop mixing requested\n");
    }
}

void CoinJoinPage::on_mixMaxButton_clicked()
{
    if (!walletModel)
        return;

    // Get spendable CoinJoin balance (confirmed P2PK/P2PKH outputs with fees reserved)
    const CAmount usable = walletModel->wallet->GetCoinJoinAvailableBalance(false).first;
    const CAmount denomination = (CAmount)ui->denominationComboBox->currentData().toLongLong();
    const CAmount mixable = MaxMixAmountFor(usable, denomination, ui->roundsSpinBox->value());

    ui->mixAmountSpinBox->setMaximum((double)mixable / COIN);
    ui->mixAmountSpinBox->setValue((double)mixable / COIN);
}

void CoinJoinPage::on_enableCoinJoinCheckbox_toggled(bool checked)
{
    if (!walletModel)
        return;

    walletModel->wallet->SetCoinJoinEnabled(checked);

    QSettings settings;
    settings.setValue("fCoinJoinEnabled", checked);

    ui->coinjoinStatusLabel->setText(checked ? tr("CoinJoin enabled") : tr("CoinJoin disabled"));
    if (!walletModel->wallet->IsCoinJoinMixing())
        ui->startMixButton->setEnabled(checked);
}

void CoinJoinPage::on_enableStakingCheckbox_toggled(bool checked)
{
    if (!walletModel)
        return;

    walletModel->setStakingEnabled(checked);
    updateStakingInfo();

    QSettings settings;
    settings.setValue("fStakingEnabled", checked);
}

void CoinJoinPage::onStakingStatusChanged(bool enabled)
{
    bool oldState = ui->enableStakingCheckbox->blockSignals(true);
    ui->enableStakingCheckbox->setChecked(enabled);
    ui->enableStakingCheckbox->blockSignals(oldState);
    updateStakingInfo();
}

void CoinJoinPage::on_roundsSpinBox_valueChanged(int value)
{
    if (!walletModel)
        return;

    walletModel->wallet->SetCoinJoinRounds(value);

    QSettings settings;
    settings.setValue("nCoinJoinRounds", value);
}

void CoinJoinPage::on_denominationComboBox_currentIndexChanged(int index)
{
    updateProgressBars();
}

void CoinJoinPage::updateStatus()
{
    if (!walletModel)
        return;

    CAmount denomination = (CAmount)ui->denominationComboBox->currentData().toLongLong();
    double progress = walletModel->wallet->GetCoinJoinProgress(denomination);

    ui->progressBar->setValue((int)progress);
    ui->progressLabel->setText(QString("%1%").arg(progress, 0, 'f', 1));

    QString lastStatus = QString::fromStdString(walletModel->wallet->GetCoinJoinLastStatus());
    int requested = walletModel->wallet->GetCoinJoinLastRoundsRequested();
    int completed = walletModel->wallet->GetCoinJoinLastRoundsCompleted();
    int txRequested = walletModel->wallet->GetCoinJoinLastTransactionsRequested();
    int txCompleted = walletModel->wallet->GetCoinJoinLastTransactionsCompleted();

    if (walletModel->wallet->IsCoinJoinMixing()) {
        if (!lastStatus.isEmpty()) {
            ui->coinjoinStatusLabel->setText(lastStatus);
        } else {
            ui->coinjoinStatusLabel->setText(tr("Mixing in progress..."));
        }
    } else if (txRequested > 0 && !lastStatus.isEmpty()) {
        ui->coinjoinStatusLabel->setText(QString("%1 (%2/%3 rounds, %4/%5 tx)")
            .arg(lastStatus)
            .arg(completed)
            .arg(requested)
            .arg(txCompleted)
            .arg(txRequested));
    } else if (walletModel->wallet->IsCoinJoinEnabled()) {
        ui->coinjoinStatusLabel->setText(tr("CoinJoin enabled - ready"));
    } else {
        ui->coinjoinStatusLabel->setText(tr("CoinJoin disabled"));
    }

    updateProgressBars();
    updateStakingInfo();
}

void CoinJoinPage::updateStakingInfo()
{
    if (!walletModel)
        return;

    uint64_t weight, netWeight;
    bool locked;
    if (!walletModel->getStakingMetrics(weight, netWeight, locked))
        return;
    const bool enabled = walletModel->isStakingEnabled();
    const int64_t interval = walletModel->getStakingSearchInterval();
    const bool active = interval > 0 && weight > 0;

    // Staking status
    if (!enabled) {
        ui->stakingStatusLabel->setText(tr("Staking: Disabled"));
    } else if (!active) {
        if (locked) {
            ui->stakingStatusLabel->setText(tr("Staking: Wallet locked"));
        } else if (weight == 0) {
            ui->stakingStatusLabel->setText(tr("Staking: Waiting for mature coins..."));
        } else if (interval == 0 && clientModel && clientModel->getNumConnections() == 0) {
            ui->stakingStatusLabel->setText(tr("Staking: Waiting for peers..."));
        } else if (interval == 0) {
            ui->stakingStatusLabel->setText(tr("Staking: Waiting for next search round..."));
        } else {
            ui->stakingStatusLabel->setText(tr("Staking: Searching..."));
        }
    } else {
        ui->stakingStatusLabel->setText(tr("Staking: Active"));
    }

    // Weight info
    QString weightText;
    if (weight > 0) {
        double weightCoin = (double)weight / COIN;
        double netWeightCoin = (double)netWeight / COIN;
        weightText = tr("Your Weight: %1 | Network Weight: %2")
            .arg(weightCoin, 0, 'f', 2)
            .arg(netWeightCoin, 0, 'f', 2);
    } else {
        weightText = tr("Your Weight: 0 | Network Weight: %1")
            .arg((double)netWeight / COIN, 0, 'f', 2);
    }
    ui->stakingWeightLabel->setText(weightText);

    // Expected time
    QString expectedText;
    if (enabled && active && weight > 0 && netWeight > 0) {
        // Expected time = targetSpacing * networkWeight / weight
        int64_t targetSpacing = Params().GetConsensus().nTargetSpacing;
        uint64_t expectedSeconds = (uint64_t)targetSpacing * netWeight / weight;

        if (expectedSeconds < 60) {
            expectedText = tr("Expected Time: ~%1 sec").arg(expectedSeconds);
        } else if (expectedSeconds < 3600) {
            expectedText = tr("Expected Time: ~%1 min").arg(expectedSeconds / 60);
        } else if (expectedSeconds < 86400) {
            expectedText = tr("Expected Time: ~%1 hours").arg(expectedSeconds / 3600);
        } else {
            expectedText = tr("Expected Time: ~%1 days").arg(expectedSeconds / 86400);
        }
    } else {
        expectedText = tr("Expected Time: --");
    }
    ui->stakingExpectedLabel->setText(expectedText);
}

void CoinJoinPage::updateProgressBars()
{
    if (!walletModel)
        return;

    std::vector<CAmount> denoms = GetStandardDenominations();
    QStringList labels;
    QStringList values;

    for (size_t i = 0; i < denoms.size() && i < 5; i++) {
        double progress = walletModel->wallet->GetCoinJoinProgress(denoms[i]);
        labels.append(QString("%1 KOT").arg((double)denoms[i] / COIN, 0, 'f', 3));
        values.append(QString("%1%").arg(progress, 0, 'f', 1));
    }

    ui->denom1Label->setText(labels.value(0));
    ui->denom1Progress->setText(values.value(0));
    ui->denom2Label->setText(labels.value(1));
    ui->denom2Progress->setText(values.value(1));
    ui->denom3Label->setText(labels.value(2));
    ui->denom3Progress->setText(values.value(2));
    ui->denom4Label->setText(labels.value(3));
    ui->denom4Progress->setText(values.value(3));
    ui->denom5Label->setText(labels.value(4));
    ui->denom5Progress->setText(values.value(4));
}

void CoinJoinPage::updateDisplayUnit()
{
    if (walletModel && walletModel->getOptionsModel()) {
        setBalance(walletModel->getBalance(),
                   walletModel->getUnconfirmedBalance(),
                   walletModel->getImmatureBalance(),
                   walletModel->getStake(),
                   0, 0, 0, 0);
    }
}

void CoinJoinPage::setMixingUiState(bool mixing)
{
    const bool enabled = walletModel && walletModel->wallet->IsCoinJoinEnabled();
    ui->startMixButton->setEnabled(!mixing && enabled);
    ui->stopMixButton->setEnabled(mixing);
    ui->denominationComboBox->setEnabled(!mixing);
    ui->roundsSpinBox->setEnabled(!mixing);
    ui->mixAmountSpinBox->setEnabled(!mixing);
    ui->mixMaxButton->setEnabled(!mixing);
    ui->enableCoinJoinCheckbox->setEnabled(!mixing);
    timer->start(mixing ? 1000 : 5000);
}

/** Worker slot: called from background thread when status changes */
void CoinJoinPage::onMixingStatusChanged(const QString& status)
{
    ui->coinjoinStatusLabel->setText(status);
    updateProgressBars();
}

/** Worker slot: called when mixing completes successfully */
void CoinJoinPage::onMixingFinished(int created, int requested)
{
    setMixingUiState(false);
    releaseUnlock();

    QString lastStatus = QString::fromStdString(walletModel->wallet->GetCoinJoinLastStatus());
    if (lastStatus.isEmpty()) {
        lastStatus = tr("Mixing completed: %1/%2 transactions").arg(created).arg(requested);
    }
    ui->coinjoinStatusLabel->setText(lastStatus);
    LogPrintf("CoinJoin UI: Mixing completed with %d/%d transactions\n", created, requested);

    updateProgressBars();
}

/** Worker slot: called when mixing partially completes */
void CoinJoinPage::onMixingPartial(int created, int requested, const QString& status)
{
    setMixingUiState(false);
    releaseUnlock();

    ui->coinjoinStatusLabel->setText(status);
    QMessageBox::information(this, tr("CoinJoin Partial"),
        tr("Created %1 of %2 requested CoinJoin transactions.\n%3")
            .arg(created)
            .arg(requested)
            .arg(status));
    LogPrintf("CoinJoin UI: Mixing partial with %d/%d transactions\n", created, requested);

    updateProgressBars();
}

/** Worker slot: called when mixing fails */
void CoinJoinPage::onMixingFailed(const QString& error)
{
    setMixingUiState(false);
    releaseUnlock();

    ui->coinjoinStatusLabel->setText(error.isEmpty() ? tr("Mixing failed") : error);

    // Don't show an error popup when the user intentionally stopped.
    if (error.contains("stopped", Qt::CaseInsensitive) || error.contains("Stopped", Qt::CaseInsensitive)) {
        LogPrintf("CoinJoin UI: Mixing stopped - %s\n", error.toStdString().c_str());
        updateProgressBars();
        return;
    }

    CAmount denomination = (CAmount)ui->denominationComboBox->currentData().toLongLong();
    std::pair<CAmount, int> bal = walletModel->wallet->GetCoinJoinAvailableBalance(false);
    CAmount suggested = walletModel->wallet->SuggestCoinJoinDenomination(false);
    if (bal.first == 0) {
        bal = walletModel->wallet->GetCoinJoinAvailableBalance(true);
        suggested = walletModel->wallet->SuggestCoinJoinDenomination(true);
    }

    int unit = walletModel->getOptionsModel()->getDisplayUnit();
    QString errorMsg;
    if (bal.first == 0) {
        errorMsg = tr("No coins available in wallet. Please receive some KOT first.");
    } else if (suggested == 0) {
        errorMsg = tr("Balance too low for mixing. Need at least 2x the denomination.");
    } else if (suggested < denomination) {
        errorMsg = tr("No single coin >= %1 KOT.\n"
                      "Available: %2 (%3 coins)\n"
                      "Try denomination: %4 KOT")
            .arg((double)denomination / COIN, 0, 'f', 3)
            .arg(BitcoinUnits::formatWithUnit(unit, bal.first))
            .arg(bal.second)
            .arg((double)suggested / COIN, 0, 'f', 3);
    } else {
        errorMsg = tr("No suitable coins found. Check debug log for details.\n\nStatus: %1").arg(error);
    }

    QMessageBox::warning(this, tr("CoinJoin Error"), errorMsg);
    LogPrintf("CoinJoin UI: Mixing failed - %s\n", error.toStdString().c_str());

    updateProgressBars();
}
