// Copyright (c) 2011-2022 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include <config/bitcoin-config.h> // IWYU pragma: keep

#include <qt/splashscreen.h>

#include <clientversion.h>
#include <common/system.h>
#include <interfaces/handler.h>
#include <interfaces/node.h>
#include <interfaces/wallet.h>
#include <qt/guiutil.h>
#include <qt/networkstyle.h>
#include <qt/walletmodel.h>
#include <util/translation.h>

#include <functional>

#include <QApplication>
#include <QCloseEvent>
#include <QFont>
#include <QFontMetrics>
#include <QLinearGradient>
#include <QPainter>
#include <QRadialGradient>
#include <QScreen>
#include <QStringList>

//! Room for the copyright at the bottom, the messages stand above it
static constexpr int COPYRIGHT_HEIGHT{38};
//! Left and right of the messages
static constexpr int MESSAGE_MARGIN{20};

SplashScreen::SplashScreen(const NetworkStyle* networkStyle)
    : QWidget()
{
    const qreal devicePixelRatio{static_cast<QGuiApplication*>(QCoreApplication::instance())->devicePixelRatio()};

    // define text to place
    const QString titleText{"Kotia"};
    const QString versionText{tr("Version %1").arg(QString::fromStdString(FormatFullVersion()))};
    const QString taglineText{tr("Secure. Private. Proof-of-Stake.")};
    const QString quantumText{tr("Q addresses with ML-DSA-44 signatures")};
    const QString& titleAddText = networkStyle->getTitleAddText();
    const auto copyright = [](int from, int to, const QString& holders) { return QString("%1 %2-%3 The %4 developers").arg(QChar(0xA9)).arg(from).arg(to).arg(holders); };
    const QStringList copyrightTexts{
        copyright(2009, COPYRIGHT_YEAR, "Bitcoin Core") + "  |  " + copyright(2014, 2018, "Blackcoin"),
        copyright(2018, COPYRIGHT_YEAR, "Blackcoin More") + "  |  " + copyright(2021, COPYRIGHT_YEAR, "Kotia")};

    const auto font_of_size = [](int size) {
        QFont font{QApplication::font()};
        font.setPointSize(size);
        return font;
    };

    // create a bitmap according to device pixelratio
    const QSize splashSize{640, 360};
    pixmap = QPixmap(splashSize * devicePixelRatio);
    // change to HiDPI if it makes sense
    pixmap.setDevicePixelRatio(devicePixelRatio);

    QPainter pixPaint(&pixmap);
    pixPaint.setRenderHint(QPainter::Antialiasing);
    pixPaint.setRenderHint(QPainter::SmoothPixmapTransform);

    // Background
    const QRect area{QPoint(0, 0), splashSize};
    QLinearGradient gradient(area.topLeft(), area.bottomRight());
    gradient.setColorAt(0.0, QColor(14, 24, 44));
    gradient.setColorAt(0.55, QColor(18, 32, 58));
    gradient.setColorAt(1.0, QColor(8, 14, 28));
    pixPaint.fillRect(area, gradient);

    // Subtle glow behind the logo
    QRadialGradient glow(170, 170, 170);
    glow.setColorAt(0.0, QColor(0, 180, 220, 55));
    glow.setColorAt(1.0, QColor(0, 180, 220, 0));
    pixPaint.fillRect(area, glow);

    // Accent line at the bottom
    QLinearGradient line(area.topLeft(), area.topRight());
    line.setColorAt(0.0, QColor(0, 212, 255, 0));
    line.setColorAt(0.2, QColor(0, 212, 255, 180));
    line.setColorAt(0.8, QColor(0, 212, 255, 180));
    line.setColorAt(1.0, QColor(0, 212, 255, 0));
    pixPaint.fillRect(0, area.height() - 3, area.width(), 3, line);

    // draw the icon, expected size of PNG: 1024x1024
    const QRect rectIcon{40, 65, 210, 210};
    const QPixmap icon{networkStyle->getAppIcon().pixmap(QSize(1024, 1024))};
    pixPaint.drawPixmap(rectIcon, icon.scaled(rectIcon.size() * devicePixelRatio, Qt::KeepAspectRatio, Qt::SmoothTransformation));

    // Texts beside it
    const int textX{286};
    const int textWidth{area.width() - 32 - textX};
    const auto draw_text = [&](int y, int height, const QFont& font, const QColor& color, const QString& text) {
        pixPaint.setFont(font);
        pixPaint.setPen(color);
        pixPaint.drawText(QRect(textX, y, textWidth, height), static_cast<int>(Qt::AlignLeft) | static_cast<int>(Qt::AlignVCenter), text);
    };
    QFont titleFont{font_of_size(34)};
    titleFont.setFamily(QStringLiteral("Lato"));
    titleFont.setWeight(QFont::Black);
    draw_text(82, 54, titleFont, QColor(236, 244, 255), titleText);
    // The version of a build in between is long
    const bool longVersion{GUIUtil::TextWidth(QFontMetrics(font_of_size(13)), versionText) > textWidth};
    draw_text(136, 24, font_of_size(longVersion ? 9 : 13), QColor(0, 212, 255), versionText);
    draw_text(168, 22, font_of_size(11), QColor(170, 190, 210), taglineText);
    draw_text(194, 22, font_of_size(10), QColor(170, 190, 210), quantumText);

    // draw additional text if special network
    if (!titleAddText.isEmpty()) {
        QFont badgeFont{font_of_size(10)};
        badgeFont.setBold(true);
        const int badgeWidth{GUIUtil::TextWidth(QFontMetrics(badgeFont), titleAddText) + 22};
        const QRect badge{area.width() - 32 - badgeWidth, 24, badgeWidth, 24};
        pixPaint.setFont(badgeFont);
        pixPaint.setPen(Qt::NoPen);
        pixPaint.setBrush(QColor(0, 212, 255, 35));
        pixPaint.drawRoundedRect(badge, 12, 12);
        pixPaint.setPen(QColor(0, 212, 255));
        pixPaint.drawText(badge, Qt::AlignCenter, titleAddText);
    }

    // draw copyright stuff
    pixPaint.setFont(font_of_size(7));
    pixPaint.setPen(QColor(120, 140, 160));
    for (int i = 0; i < copyrightTexts.size(); ++i) {
        pixPaint.drawText(QRect(MESSAGE_MARGIN, area.height() - COPYRIGHT_HEIGHT + 14 * i, area.width() - 2 * MESSAGE_MARGIN, 14), static_cast<int>(Qt::AlignLeft) | static_cast<int>(Qt::AlignVCenter), copyrightTexts[i]);
    }

    pixPaint.end();

    // Set window title
    setWindowTitle(titleText + " " + titleAddText);

    // Resize window and move to center of desktop, disallow resizing
    QRect r(QPoint(), QSize(pixmap.size().width()/devicePixelRatio,pixmap.size().height()/devicePixelRatio));
    resize(r.size());
    setFixedSize(r.size());
    move(QGuiApplication::primaryScreen()->geometry().center() - r.center());

    installEventFilter(this);

    GUIUtil::handleCloseWindowShortcut(this);
}

SplashScreen::~SplashScreen()
{
    if (m_node) unsubscribeFromCoreSignals();
}

void SplashScreen::setNode(interfaces::Node& node)
{
    assert(!m_node);
    m_node = &node;
    subscribeToCoreSignals();
    if (m_shutdown) m_node->startShutdown();
}

void SplashScreen::shutdown()
{
    m_shutdown = true;
    if (m_node) m_node->startShutdown();
}

bool SplashScreen::eventFilter(QObject * obj, QEvent * ev) {
    if (ev->type() == QEvent::KeyPress) {
        QKeyEvent *keyEvent = static_cast<QKeyEvent *>(ev);
        if (keyEvent->key() == Qt::Key_Q) {
            shutdown();
        }
    }
    return QObject::eventFilter(obj, ev);
}

static void InitMessage(SplashScreen *splash, const std::string &message)
{
    bool invoked = QMetaObject::invokeMethod(splash, "showMessage",
        Qt::QueuedConnection,
        Q_ARG(QString, QString::fromStdString(message)),
        Q_ARG(int, Qt::AlignBottom|Qt::AlignLeft),
        Q_ARG(QColor, QColor(0,212,255)));
    assert(invoked);
}

static void ShowProgress(SplashScreen *splash, const std::string &title, int nProgress, bool resume_possible)
{
    InitMessage(splash, title + std::string("\n") +
            (resume_possible ? SplashScreen::tr("(press q to shutdown and continue later)").toStdString()
                                : SplashScreen::tr("press q to shutdown").toStdString()) +
            strprintf("\n%d", nProgress) + "%");
}

void SplashScreen::subscribeToCoreSignals()
{
    // Connect signals to client
    m_handler_init_message = m_node->handleInitMessage(std::bind(InitMessage, this, std::placeholders::_1));
    m_handler_show_progress = m_node->handleShowProgress(std::bind(ShowProgress, this, std::placeholders::_1, std::placeholders::_2, std::placeholders::_3));
    m_handler_init_wallet = m_node->handleInitWallet([this]() { handleLoadWallet(); });
}

void SplashScreen::handleLoadWallet()
{
#ifdef ENABLE_WALLET
    if (!WalletModel::isWalletEnabled()) return;
    m_handler_load_wallet = m_node->walletLoader().handleLoadWallet([this](std::unique_ptr<interfaces::Wallet> wallet) {
        m_connected_wallet_handlers.emplace_back(wallet->handleShowProgress(std::bind(ShowProgress, this, std::placeholders::_1, std::placeholders::_2, false)));
        m_connected_wallets.emplace_back(std::move(wallet));
    });
#endif
}

void SplashScreen::unsubscribeFromCoreSignals()
{
    // Disconnect signals from client
    m_handler_init_message->disconnect();
    m_handler_show_progress->disconnect();
    for (const auto& handler : m_connected_wallet_handlers) {
        handler->disconnect();
    }
    m_connected_wallet_handlers.clear();
    m_connected_wallets.clear();
}

void SplashScreen::showMessage(const QString &message, int alignment, const QColor &color)
{
    curMessage = message;
    curAlignment = alignment;
    curColor = color;
    update();
}

void SplashScreen::paintEvent(QPaintEvent *event)
{
    QPainter painter(this);
    painter.drawPixmap(0, 0, pixmap);
    if (curMessage.isEmpty()) return;

    QFont font{QApplication::font()};
    font.setPointSize(9);
    painter.setFont(font);
    // A message has up to three lines
    const QRect room{rect().adjusted(MESSAGE_MARGIN, 0, -MESSAGE_MARGIN, -COPYRIGHT_HEIGHT - 4)};
    const QRect text{painter.boundingRect(room, curAlignment, curMessage)};
    painter.fillRect(0, text.top() - 3, width(), text.height() + 6, QColor(8, 14, 28, 120));
    painter.setPen(curColor);
    painter.drawText(room, curAlignment, curMessage);
}

void SplashScreen::closeEvent(QCloseEvent *event)
{
    shutdown(); // allows an "emergency" shutdown during startup
    event->ignore();
}
