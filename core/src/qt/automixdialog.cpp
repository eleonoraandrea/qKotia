// Distributed under the MIT software license, see COPYING.
#include <qt/automixdialog.h>
#include <qt/bitcoinamountfield.h>
#include <qt/walletmodel.h>
#include <interfaces/wallet.h>
#include <wallet/automix.h>
#include <util/moneystr.h>

#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QSpinBox>
#include <QThread>

void ShowAutoMix(QWidget* parent, WalletModel* model)
{
    const auto tr = [](const char* text) { return QCoreApplication::translate("AutoMix", text); };
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("CJ — CoinJoin / AutoMix — %1").arg(model->getWalletName()));
    QFormLayout form(&dialog);
    QLabel notice(tr("AutoMix sends funds to fresh addresses in this wallet. Each round pays a fee. "
                     "There are no other participants and no guarantee of anonymity."));
    notice.setWordWrap(true);
    notice.setMinimumWidth(360);
    form.addRow(&notice);
    BitcoinAmountField amount;
    form.addRow(tr("Amount including fees"), &amount);
    QLabel size_hint(tr("Select the amount size used for each transaction (0.001, 0.01, 0.1, 1 or 10 KOT)."));
    size_hint.setWordWrap(true);
    size_hint.setMinimumWidth(360);
    form.addRow(&size_hint);
    QComboBox cap;
    for (auto value : wallet::AutoMix::CAPS) cap.addItem(QString::fromStdString(FormatMoney(value)) + " KOT");
    cap.setCurrentIndex(2);
    cap.setMinimumWidth(180);
    cap.setToolTip(tr("Maximum amount size per transaction"));
    form.addRow(tr("Amount size (max per transaction)"), &cap);
    QSpinBox rounds;
    rounds.setRange(1, 100);
    rounds.setValue(4);
    form.addRow(tr("Rounds"), &rounds);
    QDialogButtonBox buttons(QDialogButtonBox::Cancel);
    auto* start = buttons.addButton(tr("Enable and start"), QDialogButtonBox::AcceptRole);
    auto* stop = buttons.addButton(tr("Disable"), QDialogButtonBox::DestructiveRole);
    QObject::connect(start, &QPushButton::clicked, &dialog, &QDialog::accept);
    QObject::connect(stop, &QPushButton::clicked, &dialog, [&] {
        if (model->wallet().enableAutoMix(false)) dialog.reject();
    });
    QObject::connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    form.addRow(&buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    const CAmount value = amount.value();
    const auto limit = wallet::AutoMix::CAPS.at(cap.currentIndex());
    if (value <= 0 || value > limit * (1000 / rounds.value())) {
        QMessageBox::warning(parent, tr("AutoMix"), tr("Enter a positive amount requiring at most 1000 transactions."));
        return;
    }
    const auto txs = (1 + (value - 1) / limit) * rounds.value();
    if (QMessageBox::question(parent, tr("AutoMix"),
        tr("Create up to %1 transactions? Fees are deducted from the amount. Stopping cannot reverse sent transactions.").arg(txs),
        QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    auto unlock = model->requestUnlock();
    if (!unlock.isValid()) return;
    if (!model->wallet().enableAutoMix(true)) {
        QMessageBox::critical(parent, tr("AutoMix"), tr("Cannot save wallet setting."));
        return;
    }
    auto run = model->wallet().prepareAutoMix(limit, rounds.value(), value);
    QProgressDialog progress(tr("Creating wallet transactions…"), tr("Stop and disable"), 0, 0, parent);
    progress.setMinimumDuration(0);
    QString summary;
    std::unique_ptr<QThread> worker{QThread::create([&] {
        try {
            const auto result = run();
            summary = tr("%1 of %2 transactions relayed. Fees: %3 KOT. %4")
                .arg(result.created).arg(result.transactions).arg(QString::fromStdString(FormatMoney(result.fees)),
                    QString::fromStdString(result.status));
        } catch (const std::exception& e) {
            summary = QString::fromUtf8(e.what());
        }
    })};
    QObject::connect(worker.get(), &QThread::finished, &progress, &QDialog::accept, Qt::QueuedConnection);
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, [&] { model->wallet().enableAutoMix(false); });
    worker->start();
    if (progress.exec() != QDialog::Accepted) model->wallet().enableAutoMix(false);
    worker->wait();
    QMessageBox::information(parent, tr("AutoMix"), summary);
}
