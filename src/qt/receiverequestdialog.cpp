// Copyright (c) 2011-2015 The Bitcoin Core developers
// Copyright (c) 2015-2017 The Bitcoin Unlimited developers
// Copyright (c) 2017 The Bitcoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "receiverequestdialog.h"
#include "ui_receiverequestdialog.h"

#include "bitcoinunits.h"
#include "config.h"
#include "dstencode.h"
#include "guiconstants.h"
#include "guiutil.h"
#include "optionsmodel.h"
#include "walletmodel.h"

#include <QClipboard>
#include <QDrag>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QStyle>

#include <boost/variant/get.hpp>
#if QT_VERSION < 0x050000
#include <QUrl>
#endif

#if defined(HAVE_CONFIG_H)
#include "config/bitcoin-config.h" /* for USE_QRCODE */
#endif

#ifdef USE_QRCODE
#include <qrencode.h>
#endif

QRImageWidget::QRImageWidget(QWidget *parent):
    QLabel(parent), contextMenu(0)
{
    contextMenu = new QMenu(this);
    QAction *saveImageAction = new QAction(tr("&Save Image..."), this);
    connect(saveImageAction, SIGNAL(triggered()), this, SLOT(saveImage()));
    contextMenu->addAction(saveImageAction);
    QAction *copyImageAction = new QAction(tr("&Copy Image"), this);
    connect(copyImageAction, SIGNAL(triggered()), this, SLOT(copyImage()));
    contextMenu->addAction(copyImageAction);
}

QImage QRImageWidget::exportImage()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return pixmap().toImage();
#else
    if(!pixmap())
        return QImage();
    return pixmap()->toImage();
#endif
}

void QRImageWidget::mousePressEvent(QMouseEvent *event)
{
    const QImage image = exportImage();
    if (event->button() == Qt::LeftButton && !image.isNull())
    {
        event->accept();
        QMimeData *mimeData = new QMimeData;
        mimeData->setImageData(image);

        QDrag *drag = new QDrag(this);
        drag->setMimeData(mimeData);
        drag->exec();
    } else {
        QLabel::mousePressEvent(event);
    }
}

void QRImageWidget::saveImage()
{
    const QImage image = exportImage();
    if (image.isNull())
        return;
    QString fn = GUIUtil::getSaveFileName(this, tr("Save QR Code"), QString(), tr("PNG Image (*.png)"), NULL);
    if (!fn.isEmpty())
    {
        image.save(fn);
    }
}

void QRImageWidget::copyImage()
{
    const QImage image = exportImage();
    if (image.isNull())
        return;
    QApplication::clipboard()->setImage(image);
}

void QRImageWidget::contextMenuEvent(QContextMenuEvent *event)
{
    if (exportImage().isNull())
        return;
    contextMenu->exec(event->globalPos());
}

ReceiveRequestDialog::ReceiveRequestDialog(const Config *cfg, QWidget *parent) :
    QDialog(parent),
    ui(new Ui::ReceiveRequestDialog),
    model(0),
    cfg(cfg)
{
    ui->setupUi(this);

#ifndef USE_QRCODE
    ui->qrCard->setVisible(false);
    ui->btnSaveAs->setVisible(false);
    ui->lblQRCode->setVisible(false);
#endif

    connect(ui->btnSaveAs, SIGNAL(clicked()), ui->lblQRCode, SLOT(saveImage()));

    if (QPushButton *closeButton = ui->buttonBox->button(QDialogButtonBox::Close)) {
        closeButton->setIcon(QIcon());
        closeButton->setDefault(false);
        closeButton->setAutoDefault(false);
    }
}

ReceiveRequestDialog::~ReceiveRequestDialog()
{
    delete ui;
}

void ReceiveRequestDialog::setModel(OptionsModel *model)
{
    this->model = model;

    if (model)
        connect(model, SIGNAL(displayUnitChanged(int)), this, SLOT(update()));

    // update the display unit if necessary
    update();
}

// Addresses are stored in the database with the encoding that the client was
// configured with at the time of creation.
//
// This converts to clients current configuration.
QString ToCurrentEncoding(const QString &addr, const Config &cfg)
{
    if (!IsValidDestinationString(addr.toStdString(), cfg.GetChainParams()))
    {
        // We have something sketchy as input. Do not try to convert.
        return addr;
    }
    CTxDestination dst = DecodeDestination(addr.toStdString(), cfg.GetChainParams());
    return QString::fromStdString(EncodeDestination(dst, cfg.GetChainParams(), cfg));
}

void ReceiveRequestDialog::setInfo(const SendCoinsRecipient &_info)
{
    this->info = _info;
    // Display addresses with currently configured encoding.
    this->info.address = ToCurrentEncoding(this->info.address, *cfg);
    update();
}

void ReceiveRequestDialog::update()
{
    if(!model)
        return;

    const CTxDestination destination = DecodeDestination(info.address.toStdString());
    const bool isQuantum = boost::get<CPQKeyID>(&destination) != nullptr;

    QString target = info.label;
    if(target.isEmpty())
        target = info.address;
    if (isQuantum)
        setWindowTitle(tr("Quantum Q address"));
    else
        setWindowTitle(tr("Request payment to %1").arg(target));

    ui->dialogTitle->setText(isQuantum ? tr("Quantum address ready") : tr("Payment request ready"));
    ui->dialogSubtitle->setText(isQuantum
        ? tr("Share this Q address or QR code. Payments are protected by ML-DSA-44.")
        : tr("Share this payment request or QR code with the payer."));
    ui->requestBadge->setText(isQuantum ? tr("QUANTUM Q") : tr("CLASSIC"));
    ui->requestBadge->setProperty("quantumRequest", isQuantum);
    ui->requestBadge->style()->unpolish(ui->requestBadge);
    ui->requestBadge->style()->polish(ui->requestBadge);

    QString uri = GUIUtil::formatBitcoinURI(*cfg, info);
    ui->btnSaveAs->setEnabled(false);

    const QString accent = isQuantum ? QStringLiteral("#8ef9e7") : QStringLiteral("#9fd4f5");
    const QString mono = QStringLiteral("font-family:'DejaVu Sans Mono',monospace; font-size:9pt;");
    QString html;
    html += "<html><body style=\"color:#dcebf7; font-family:'Noto Sans',sans-serif; font-size:10pt;\">";
    html += "<table cellspacing=\"0\" cellpadding=\"4\">";
    const auto addRow = [&html](const QString& label, const QString& value) {
        html += QString("<tr><td style=\"color:#8faec4; padding-right:12px; vertical-align:top;\"><b>%1</b></td>"
                        "<td style=\"color:#eef7ff;\">%2</td></tr>")
            .arg(GUIUtil::HtmlEscape(label), value);
    };
    addRow(tr("Address"), QString("<span style=\"%1 color:#eef7ff;\">%2</span>")
        .arg(mono, GUIUtil::HtmlEscape(info.address)));
    addRow(tr("URI"), QString("<span style=\"%1\"><a href=\"%2\" style=\"color:%3;\">%4</a></span>")
        .arg(mono, GUIUtil::HtmlEscape(uri), accent, GUIUtil::HtmlEscape(uri)));
    if(info.amount)
        addRow(tr("Amount"), BitcoinUnits::formatHtmlWithUnit(model->getDisplayUnit(), info.amount));
    if(!info.label.isEmpty())
        addRow(tr("Label"), GUIUtil::HtmlEscape(info.label));
    if(!info.message.isEmpty())
        addRow(tr("Message"), GUIUtil::HtmlEscape(info.message));
    html += "</table></body></html>";
    ui->outUri->setHtml(html);

#ifdef USE_QRCODE
    ui->lblQRCode->setText("");
    if(!uri.isEmpty())
    {
        // limit URI length
        if (uri.length() > MAX_URI_LENGTH)
        {
            ui->lblQRCode->setText(tr("Resulting URI too long, try to reduce the text for label / message."));
        } else {
            QRcode *code = QRcode_encodeString(uri.toUtf8().constData(), 0, QR_ECLEVEL_L, QR_MODE_8, 1);
            if (!code)
            {
                ui->lblQRCode->setText(tr("Error encoding URI into QR Code."));
                return;
            }

            // Render crisp, integer-scaled QR modules with a quiet zone.
            const int quietZone = 4;
            const int modules = code->width + 2 * quietZone;
            const int scale = qMax(1, QR_IMAGE_SIZE / modules);
            const int dimension = modules * scale;
            QImage qrImage(dimension, dimension, QImage::Format_RGB32);
            qrImage.fill(0xffffff);
            for (int y = 0; y < code->width; y++)
            {
                for (int x = 0; x < code->width; x++)
                {
                    if (code->data[y * code->width + x] & 1)
                    {
                        for (int dy = 0; dy < scale; dy++)
                        {
                            QRgb *line = reinterpret_cast<QRgb *>(qrImage.scanLine((y + quietZone) * scale + dy));
                            for (int dx = 0; dx < scale; dx++)
                                line[(x + quietZone) * scale + dx] = qRgb(0, 0, 0);
                        }
                    }
                }
            }
            QRcode_free(code);

            QImage qrAddrImage(QR_IMAGE_SIZE, QR_IMAGE_SIZE, QImage::Format_RGB32);
            qrAddrImage.fill(0xffffff);
            QPainter painter(&qrAddrImage);
            const int offset = (QR_IMAGE_SIZE - dimension) / 2;
            painter.drawImage(offset, offset, qrImage);
            painter.end();

            ui->lblQRCode->setPixmap(QPixmap::fromImage(qrAddrImage));
            ui->btnSaveAs->setEnabled(true);
        }
    }
#endif
}

void ReceiveRequestDialog::on_btnCopyURI_clicked()
{
    GUIUtil::setClipboard(GUIUtil::formatBitcoinURI(*cfg, info));
}

void ReceiveRequestDialog::on_btnCopyAddress_clicked()
{
    GUIUtil::setClipboard(info.address);
}
