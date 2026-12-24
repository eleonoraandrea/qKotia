// Copyright (c) 2016 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "modaloverlay.h"
#include "ui_modaloverlay.h"

#include "guiutil.h"

ModalOverlay::ModalOverlay(QWidget *parent) :
 QDialog(parent),
ui(new Ui::ModalOverlay),
bestHeaderHeight(0),
 bestHeaderDate(QDateTime())
{
    ui->setupUi(this);
     connect(ui->closeButton, &QPushButton::clicked, this, &QDialog::reject);
     resize(470, sizeHint().height());
}

ModalOverlay::~ModalOverlay()
{
    delete ui;
}

void ModalOverlay::setKnownBestHeight(int count, const QDateTime& blockDate)
{
    if (count > bestHeaderHeight) {
        bestHeaderHeight = count;
        bestHeaderDate = blockDate;
    }
}

void ModalOverlay::tipUpdate(int count, const QDateTime& blockDate, double nVerificationProgress)
{
    QDateTime currentDate = QDateTime::currentDateTime();
    ui->newestBlockDate->setText(GUIUtil::dateTimeStr(blockDate));
    if (!bestHeaderDate.isValid() && blockDate.secsTo(currentDate) >= 90 * 60) {
        ui->progressBar->setVisible(false);
        return;
    }
    ui->progressBar->setVisible(true);
    int blocksLeft = 0;
    if (bestHeaderHeight > count)
        blocksLeft = bestHeaderHeight - count;

    double displayProgress = nVerificationProgress;
    if (displayProgress != displayProgress || displayProgress < 0.0)
        displayProgress = 0.0;
    if (displayProgress > 1.0)
        displayProgress = 1.0;

    // Kotia's checkpoint tx/day metadata is incomplete, so work-based progress
    // can report 100% while headers prove that sync is still far behind.
    if (blocksLeft > 0 && bestHeaderHeight > 0) {
        double heightProgress = (double)count / (double)bestHeaderHeight;
        if (heightProgress < 0.0)
            heightProgress = 0.0;
        if (heightProgress > 0.9999)
            heightProgress = 0.9999;
        if (displayProgress >= 0.9999 || displayProgress < heightProgress)
            displayProgress = heightProgress;
    }

    // keep a vector of samples of verification progress at height
    blockProcessTime.push_front(qMakePair(currentDate.toMSecsSinceEpoch(), displayProgress));
    blockHeightTime.push_front(qMakePair(currentDate.toMSecsSinceEpoch(), count));

    // show progress speed if we have more then one sample
    if (blockProcessTime.size() >= 2)
    {
        double progressDelta = 0;
        qint64 timeDelta = 0;
        qint64 remainingMSecs = 0;
        double remainingProgress = 1.0 - displayProgress;

        // Use the oldest sample that's at least 30 seconds old, or the oldest available
        static const qint64 MIN_SAMPLE_AGE_MS = 30 * 1000;
        static const qint64 MAX_REMAINING_MS = 30LL * 24 * 3600 * 1000;
        for (int i = 1; i < blockProcessTime.size(); i++)
        {
            QPair<qint64, double> sample = blockProcessTime[i];
            qint64 age = currentDate.toMSecsSinceEpoch() - sample.first;

            if (age >= MIN_SAMPLE_AGE_MS || i == blockProcessTime.size() - 1) {
                progressDelta = blockProcessTime[0].second - sample.second;
                timeDelta = blockProcessTime[0].first - sample.first;
                if (timeDelta <= 0) {
                    timeDelta = 1000;
                }
                break;
            }
        }

        // Calculate progress per hour and remaining time with sanity checks
        double progressPerHour = 0;
        if (progressDelta > 0 && timeDelta > 0) {
            progressPerHour = progressDelta / (double)timeDelta * 1000 * 3600;
            remainingMSecs = qMin<double>(MAX_REMAINING_MS, remainingProgress / progressDelta * timeDelta);
        } else {
            // No work progress yet: estimate from observed block height speed.
            if (blocksLeft > 0) {
                for (int i = 1; i < blockHeightTime.size(); i++) {
                    QPair<qint64, int> sample = blockHeightTime[i];
                    int blocksDone = blockHeightTime[0].second - sample.second;
                    qint64 blockTimeDelta = blockHeightTime[0].first - sample.first;
                    if (blocksDone > 0 && blockTimeDelta > 0) {
                        remainingMSecs = qMin<double>(MAX_REMAINING_MS, (double)blocksLeft / blocksDone * blockTimeDelta);
                        break;
                    }
                }

            }
        }

        // show progress increase per hour
        ui->progressIncreasePerH->setText(QString::number(progressPerHour * 100, 'f', 2) + "%");

        // show expected remaining time
        ui->expectedTimeLeft->setText(remainingMSecs > 0
            ? GUIUtil::formateNiceTimeOffset(remainingMSecs / 1000.0)
            : tr("Unknown..."));

        static const int MAX_SAMPLES = 5000;
        if (blockProcessTime.count() > MAX_SAMPLES)
            blockProcessTime.remove(MAX_SAMPLES, blockProcessTime.count() - MAX_SAMPLES);
        if (blockHeightTime.count() > MAX_SAMPLES)
            blockHeightTime.remove(MAX_SAMPLES, blockHeightTime.count() - MAX_SAMPLES);
    }

    // show the percentage done according to nVerificationProgress
    ui->percentageProgress->setText(QString::number(displayProgress * 100, 'f', 2) + "%");
    ui->progressBar->setMaximum(100000000);
    ui->progressBar->setValue(displayProgress * 100000000.0 + 0.5);

    if (!bestHeaderDate.isValid())
        // not syncing
        return;

    // estimate the number of headers left based on nPowTargetSpacing
    // and check if the gui is not aware of the the best header (happens rarely)
    int estimateNumHeadersLeft = bestHeaderDate.secsTo(currentDate) / 600;
    bool hasBestHeader = bestHeaderHeight >= count;

    // show remaining number of blocks
    if (estimateNumHeadersLeft < 24 && hasBestHeader) {
        ui->numberOfBlocksLeft->setText(QString::number(blocksLeft));
    } else {
        ui->numberOfBlocksLeft->setText(tr("Unknown. Syncing Headers (%1)...").arg(bestHeaderHeight));
        ui->expectedTimeLeft->setText(tr("Unknown..."));
    }
}
