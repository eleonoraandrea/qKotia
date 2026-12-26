// Copyright (c) 2011-2015 The Bitcoin Core developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include "config/bitcoin-config.h"
#endif

#include "bitcoingui.h"

#include "chainparams.h"
#include "clientmodel.h"
#include "config.h"
#include "guiconstants.h"
#include "guiutil.h"
#include "intro.h"
#include "networkstyle.h"
#include "optionsmodel.h"
#include "platformstyle.h"
#include "splashscreen.h"
#include "utilitydialog.h"
#include "winshutdownmonitor.h"

#ifdef ENABLE_WALLET
#include "paymentserver.h"
#include "walletmodel.h"
#endif

#include "init.h"
#include "rpc/server.h"
#include "scheduler.h"
#include "ui_interface.h"
#include "util.h"

#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#endif

#include <stdint.h>
#ifdef Q_OS_WIN
#include <windows.h>
#else
#include <signal.h>
#include <unistd.h>
#endif

#include <boost/filesystem/operations.hpp>
#include <boost/thread.hpp>

#include <QApplication>
#include <QDebug>
#include <QLibraryInfo>
#include <QLocale>
#include <QMessageBox>
#include <QPalette>
#include <QProcess>
#include <QSettings>
#include <QThread>
#include <QTimer>
#include <QTranslator>

#if defined(QT_STATICPLUGIN)
#include <QtPlugin>
#if QT_VERSION < 0x050000
Q_IMPORT_PLUGIN(qcncodecs)
Q_IMPORT_PLUGIN(qjpcodecs)
Q_IMPORT_PLUGIN(qtwcodecs)
Q_IMPORT_PLUGIN(qkrcodecs)
Q_IMPORT_PLUGIN(qtaccessiblewidgets)
#else
#if QT_VERSION < 0x050400
Q_IMPORT_PLUGIN(AccessibleFactory)
#endif
#if defined(QT_QPA_PLATFORM_XCB)
Q_IMPORT_PLUGIN(QXcbIntegrationPlugin);
#elif defined(QT_QPA_PLATFORM_WINDOWS)
Q_IMPORT_PLUGIN(QWindowsIntegrationPlugin);
#elif defined(QT_QPA_PLATFORM_COCOA)
Q_IMPORT_PLUGIN(QCocoaIntegrationPlugin);
#endif
#endif
#endif

#if QT_VERSION < 0x050000
#include <QTextCodec>
#endif

// Declare meta types used for QMetaObject::invokeMethod
Q_DECLARE_METATYPE(bool*)
Q_DECLARE_METATYPE(CAmount)

// Config is non-copyable so we can only register pointers to it
Q_DECLARE_METATYPE(Config *)

static void InitMessage(const std::string &message) { LogPrintf("init message: %s\n", message); }

/*
   Translate string to current locale using Qt.
 */
static std::string Translate(const char* psz)
{
    return QCoreApplication::translate("bitcoin-core", psz).toStdString();
}

static QString GetLangTerritory()
{
    QSettings settings;
    // Get desired locale (e.g. "de_DE")
    // 1) System default language
    QString lang_territory = QLocale::system().name();
    // 2) Language from QSettings
    QString lang_territory_qsettings = settings.value("language", "").toString();
    if(!lang_territory_qsettings.isEmpty())
        lang_territory = lang_territory_qsettings;
    // 3) -lang command line argument
    lang_territory = QString::fromStdString(GetArg("-lang", lang_territory.toStdString()));
    return lang_territory;
}

/** Set up translations */
static void initTranslations(QTranslator &qtTranslatorBase, QTranslator &qtTranslator, QTranslator &translatorBase, QTranslator &translator)
{
    // Remove old translators
    QApplication::removeTranslator(&qtTranslatorBase);
    QApplication::removeTranslator(&qtTranslator);
    QApplication::removeTranslator(&translatorBase);
    QApplication::removeTranslator(&translator);

    // Get desired locale (e.g. "de_DE")
    // 1) System default language
    QString lang_territory = GetLangTerritory();

    // Convert to "de" only by truncating "_DE"
    QString lang = lang_territory;
    lang.truncate(lang_territory.lastIndexOf('_'));

    // Load language files for configured locale:
    // - First load the translator for the base language, without territory
    // - Then load the more specific locale translator

    // Load e.g. qt_de.qm
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QString qtTranslationsPath = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
#else
    const QString qtTranslationsPath = QLibraryInfo::location(QLibraryInfo::TranslationsPath);
#endif
    if (qtTranslatorBase.load("qt_" + lang, qtTranslationsPath))
        QApplication::installTranslator(&qtTranslatorBase);

    // Load e.g. qt_de_DE.qm
    if (qtTranslator.load("qt_" + lang_territory, qtTranslationsPath))
        QApplication::installTranslator(&qtTranslator);

    // Load e.g. bitcoin_de.qm (shortcut "de" needs to be defined in bitcoin.qrc)
    if (translatorBase.load(lang, ":/translations/"))
        QApplication::installTranslator(&translatorBase);

    // Load e.g. bitcoin_de_DE.qm (shortcut "de_DE" needs to be defined in bitcoin.qrc)
    if (translator.load(lang_territory, ":/translations/"))
        QApplication::installTranslator(&translator);
}

/* qDebug() message handler --> debug.log */
#if QT_VERSION < 0x050000
void DebugMessageHandler(QtMsgType type, const char *msg)
{
    const char *category = (type == QtDebugMsg) ? "qt" : NULL;
    LogPrint(category, "GUI: %s\n", msg);
}
#else
void DebugMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString &msg)
{
    Q_UNUSED(context);
    const char *category = (type == QtDebugMsg) ? "qt" : NULL;
    LogPrint(category, "GUI: %s\n", msg.toStdString());
}
#endif

/** Class encapsulating Bitcoin Core startup and shutdown.
 * Allows running startup and shutdown in a different thread from the UI thread.
 */
class BitcoinCore: public QObject
{
    Q_OBJECT
public:
    explicit BitcoinCore();

public Q_SLOTS:
    void initialize(Config *config);
    void shutdown();

Q_SIGNALS:
    void initializeResult(int retval);
    void shutdownResult(int retval);
    void runawayException(const QString &message);

private:
    boost::thread_group threadGroup;
    CScheduler scheduler;

    /// Pass fatal exception message to UI thread
    void handleRunawayException(const std::exception *e);
};

/** Main Bitcoin application object */
class BitcoinApplication: public QApplication
{
    Q_OBJECT
public:
    explicit BitcoinApplication(int &argc, char **argv);
    ~BitcoinApplication();

#ifdef ENABLE_WALLET
    /// Create payment server
    void createPaymentServer();
#endif
    /// parameter interaction/setup based on rules
    void parameterSetup();
    /// Create options model
    void createOptionsModel(bool resetSettings);
    /// Create main window
    void createWindow(const Config *, const NetworkStyle *networkStyle);
    /// Create splash screen
    void createSplashScreen(const NetworkStyle *networkStyle);

    /// Request core initialization
    void requestInitialize(Config &config);
    /// Request core shutdown
    void requestShutdown();

    /// Get process return value
    int getReturnValue() { return returnValue; }
    /// Wallet created during this session that should be opened after restart
    QString pendingWalletFile() const { return pendingWalletFile_; }

    /// Get window identifier of QMainWindow (BitcoinGUI)
    WId getMainWinId() const;

public Q_SLOTS:
    void initializeResult(int retval);
    void shutdownResult(int retval);
    /// Handle runaway exceptions. Shows a message box with the problem and quits the program.
    void handleRunawayException(const QString &message);
    void restartWithWallet(const QString &walletFile);

Q_SIGNALS:
    void requestedInitialize(Config *config);
    void requestedShutdown();
    void stopThread();
    void splashFinished(QWidget *window);

private:
    QThread *coreThread;
    OptionsModel *optionsModel;
    ClientModel *clientModel;
    BitcoinGUI *window;
    QTimer *pollShutdownTimer;
#ifdef ENABLE_WALLET
    PaymentServer* paymentServer;
    WalletModel *walletModel;
#endif
    int returnValue;
    const PlatformStyle *platformStyle;
    std::unique_ptr<QWidget> shutdownWindow;
    QString pendingWalletFile_;

    void startThread();
};

#include <qt/bitcoin.moc>

BitcoinCore::BitcoinCore():
    QObject()
{
}

void BitcoinCore::handleRunawayException(const std::exception *e)
{
    PrintExceptionContinue(e, "Runaway exception");
    Q_EMIT runawayException(QString::fromStdString(strMiscWarning));
}

void BitcoinCore::initialize(Config *cfg)
{
    Config &config(*cfg);
    try
    {
        qDebug() << __func__ << ": Running AppInit2 in thread";
        int rv = AppInit2(config, threadGroup, scheduler);
        Q_EMIT initializeResult(rv);
    } catch (const std::exception& e) {
        handleRunawayException(&e);
    } catch (...) {
        handleRunawayException(NULL);
    }
}

void BitcoinCore::shutdown()
{
    try
    {
        qDebug() << __func__ << ": Running Shutdown in thread";
        Interrupt(threadGroup);
        threadGroup.join_all();
        Shutdown();
        qDebug() << __func__ << ": Shutdown finished";
        Q_EMIT shutdownResult(1);
    } catch (const std::exception& e) {
        handleRunawayException(&e);
    } catch (...) {
        handleRunawayException(NULL);
    }
}

BitcoinApplication::BitcoinApplication(int &argc, char **argv):
    QApplication(argc, argv),
    coreThread(0),
    optionsModel(0),
    clientModel(0),
    window(0),
    pollShutdownTimer(0),
#ifdef ENABLE_WALLET
    paymentServer(0),
    walletModel(0),
#endif
    returnValue(0)
{
    setQuitOnLastWindowClosed(false);

    setStyle("Fusion");
    QFont walletFont(QStringLiteral("Noto Sans"), 10);
    walletFont.setStyleStrategy(QFont::PreferAntialias);
    setFont(walletFont);

    QPalette walletPalette = palette();
    walletPalette.setColor(QPalette::Window, QColor("#07111f"));
    walletPalette.setColor(QPalette::WindowText, QColor("#eaf4ff"));
    walletPalette.setColor(QPalette::Base, QColor("#0a1827"));
    walletPalette.setColor(QPalette::AlternateBase, QColor("#0f2234"));
    walletPalette.setColor(QPalette::ToolTipBase, QColor("#0d2032"));
    walletPalette.setColor(QPalette::ToolTipText, QColor("#eff7ff"));
    walletPalette.setColor(QPalette::Text, QColor("#eaf4ff"));
    walletPalette.setColor(QPalette::Button, QColor("#102538"));
    walletPalette.setColor(QPalette::ButtonText, QColor("#eaf4ff"));
    walletPalette.setColor(QPalette::BrightText, QColor("#ffffff"));
    walletPalette.setColor(QPalette::Light, QColor("#1b354a"));
    walletPalette.setColor(QPalette::Midlight, QColor("#153047"));
    walletPalette.setColor(QPalette::Mid, QColor("#10263a"));
    walletPalette.setColor(QPalette::Dark, QColor("#050e18"));
    walletPalette.setColor(QPalette::Shadow, QColor("#000000"));
    walletPalette.setColor(QPalette::Link, QColor("#7ce8ff"));
    walletPalette.setColor(QPalette::LinkVisited, QColor("#c4b6ff"));
    walletPalette.setColor(QPalette::Highlight, QColor("#42d9c1"));
    walletPalette.setColor(QPalette::HighlightedText, QColor("#031c1a"));
    walletPalette.setColor(QPalette::Disabled, QPalette::Text, QColor("#647f97"));
    walletPalette.setColor(QPalette::Disabled, QPalette::WindowText, QColor("#647f97"));
    walletPalette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor("#647f97"));
    walletPalette.setColor(QPalette::Disabled, QPalette::Base, QColor("#091623"));
    walletPalette.setColor(QPalette::Disabled, QPalette::Button, QColor("#0d1e2e"));
#if QT_VERSION >= QT_VERSION_CHECK(5, 12, 0)
    walletPalette.setColor(QPalette::PlaceholderText, QColor("#7894ae"));
#endif
    setPalette(walletPalette);

    setStyleSheet(QString::fromLatin1(R"(
        QMainWindow { background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #06121f, stop:0.5 #081a2b, stop:1 #0a2234); }
        QDialog, QMessageBox { background-color: #081625; }
        QMenuBar { background: #050e19; color: #b4cbe0; border-bottom: 1px solid #172e43; padding: 2px 8px; }
        QMenuBar::item { background: transparent; padding: 5px 10px; border-radius: 6px; }
        QMenuBar::item:selected { background: #103540; color: #9bf8e8; }
        QMenu { background: #0c1e30; color: #e9f4ff; border: 1px solid #284963; padding: 6px; }
        QMenu::item { padding: 6px 20px; border-radius: 6px; }
        QMenu::item:selected { background: #15434d; color: #d9fff7; }
        QMenu::separator { height: 1px; background: #213b52; margin: 5px 8px; }
        QToolBar#walletNavigation {
            background: qlineargradient(x1:0,y1:0,x2:0,y2:1, stop:0 #0a1b2d, stop:1 #071624);
            border: 0; border-bottom: 1px solid #1d3b52; padding: 9px 18px; spacing: 7px;
        }
        QWidget#walletBrand { background: transparent; }
        QLabel#walletBrandMark {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #8ff9e7, stop:1 #2fc4ae);
            color: #031b19; border-radius: 11px; font-family: 'Lato'; font-size: 18pt; font-weight: 900;
        }
        QLabel#walletBrandName { color: #f5fbff; font-family: 'Lato'; font-size: 13pt; font-weight: 900; }
        QLabel#walletBrandSub { color: #7696af; font-size: 7pt; font-weight: 700; }
        QFrame#walletBrandDivider { background-color: #244157; border: none; }
        QToolBar#walletNavigation QToolButton {
            background: transparent; border: 1px solid transparent; border-radius: 10px;
            color: #aac4da; padding: 8px 12px; font-weight: 600;
        }
        QToolBar#walletNavigation QToolButton:hover { background: #102a3d; color: #eef9ff; }
        QToolBar#walletNavigation QToolButton:checked {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #7cf3df, stop:1 #2fc4ae);
            color: #031c1a; border: 1px solid #9bffef; font-weight: 800;
        }
        QToolBar#walletNavigation QToolButton:disabled { color: #567188; }
        QToolBar#walletNavigation QToolButton:focus { border-color: #7ce8ff; }
        QPushButton, QToolButton {
            background-color: #10273a; color: #e9f5ff; border: 1px solid #2a4c65;
            border-radius: 9px; padding: 8px 14px; min-height: 18px; font-weight: 600;
        }
        QPushButton:hover, QToolButton:hover { background-color: #173b54; border-color: #4c7f9c; }
        QPushButton:pressed, QToolButton:pressed { background-color: #0b1d2d; }
        QPushButton:checked { background-color: #164a52; border-color: #4ce3c8; color: #d6fff8; }
        QPushButton:default, QPushButton#sendButton, QPushButton#receiveButton {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #7af3de, stop:1 #27bea9);
            color: #031c1a; border: 1px solid #9bffef; font-weight: 800;
        }
        QPushButton:default:hover, QPushButton#sendButton:hover, QPushButton#receiveButton:hover {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #93ffed, stop:1 #42d8c1);
            border-color: #c2fff5;
        }
        QPushButton:default:pressed, QPushButton#sendButton:pressed, QPushButton#receiveButton:pressed {
            background: #1fa896; border-color: #74edda;
        }
        QPushButton:focus, QToolButton:focus, QPushButton#sendButton:focus, QPushButton#receiveButton:focus { border-color: #7ce8ff; }
        QPushButton:disabled, QPushButton#sendButton:disabled, QPushButton#receiveButton:disabled {
            background-color: #0d1e2e; border-color: #1c354a; color: #5d7a92;
        }
        QLineEdit, QTextEdit, QPlainTextEdit, QComboBox, QSpinBox, QDoubleSpinBox {
            background-color: #0a1827; color: #eef7ff; border: 1px solid #27465e;
            border-radius: 8px; padding: 7px 9px; selection-background-color: #2f9f92; selection-color: white;
        }
        QAbstractSpinBox QLineEdit { border: 0; border-radius: 0; padding: 0 4px; background: transparent; }
        QLineEdit:focus, QTextEdit:focus, QPlainTextEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
            border-color: #4ce3c8; background-color: #0c1e30;
        }
        QLineEdit:disabled, QTextEdit:disabled, QPlainTextEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled {
            background-color: #091623; color: #607d94; border-color: #1c3348;
        }
        QComboBox QAbstractItemView {
            background-color: #0d2032; color: #eef7ff; border: 1px solid #2a4c65;
            selection-background-color: #164a52; selection-color: #e6fffb; outline: 0;
        }
        QComboBox::drop-down { border: none; width: 26px; padding-right: 5px; background: transparent; }
        QComboBox::down-arrow { image: url(:/icons/chevron_down); width: 12px; height: 12px; }
        QTableView, QTableWidget, QTreeView, QListView {
            background-color: #0b1b2b; alternate-background-color: #0f2235; color: #e8f3fd;
            border: 1px solid #203c52; border-radius: 10px; gridline-color: #193247;
            selection-background-color: #15545a; selection-color: #f0fffc; outline: 0;
        }
        QTableView::item, QTreeView::item, QListView::item { padding: 4px; }
        QHeaderView::section {
            background-color: #10263a; color: #a8c4db; border: 0;
            border-bottom: 1px solid #244257; padding: 8px; font-weight: 700;
        }
        QTableCornerButton::section { background-color: #10263a; border: 0; }
        QScrollArea#walletPage {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #06121f, stop:0.5 #081a2b, stop:1 #0a2234);
            border: none;
        }
        QScrollArea#walletPage > QWidget > QWidget { background: transparent; }
        QDialog#SendCoinsDialog QScrollArea#scrollArea {
            background: transparent; border: 1px solid #213e55; border-radius: 14px;
        }
        QDialog#SendCoinsDialog QScrollArea#scrollArea > QWidget > QWidget { background: transparent; }
        QProgressBar {
            background-color: #0a1725; color: #e7f4ff; border: 1px solid #24455d;
            border-radius: 8px; text-align: center; min-height: 15px;
        }
        QProgressBar::chunk { background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #52e3c6, stop:1 #4b8cff); border-radius: 7px; }
        QScrollBar:vertical { background: transparent; width: 12px; margin: 0; }
        QScrollBar::handle:vertical { background: #2e516a; border-radius: 5px; min-height: 30px; margin: 2px; }
        QScrollBar::handle:vertical:hover { background: #4c8299; }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
        QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background: transparent; }
        QScrollBar:horizontal { background: transparent; height: 12px; margin: 0; }
        QScrollBar::handle:horizontal { background: #2e516a; border-radius: 5px; min-width: 30px; margin: 2px; }
        QScrollBar::handle:horizontal:hover { background: #4c8299; }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal { width: 0; }
        QScrollBar::add-page:horizontal, QScrollBar::sub-page:horizontal { background: transparent; }
        QStatusBar { background: #050e19; color: #91acc4; border-top: 1px solid #172e42; }
        QStatusBar QLabel { color: #91acc4; }
        QToolTip { background-color: #0d2032; color: #eff7ff; border: 1px solid #345873; padding: 5px; }
        QCheckBox, QRadioButton { color: #dfeefb; spacing: 8px; }
        QCheckBox::indicator {
            width: 16px; height: 16px; border: 1px solid #4b7c96; border-radius: 4px;
            background-color: #0b1c2d;
        }
        QCheckBox::indicator:hover { border-color: #5ca9bd; background-color: #0c2033; }
        QCheckBox::indicator:focus { border-color: #7ce8ff; }
        QCheckBox::indicator:checked {
            border-color: #9bffef;
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #8ef9e7, stop:1 #2ec6b1);
            image: url(:/icons/check);
        }
        QCheckBox::indicator:disabled { border-color: #1c3348; background-color: #091623; }
        QSlider::groove:horizontal { height: 5px; background: #1b364c; border-radius: 3px; }
        QSlider::sub-page:horizontal { background: #45d9c0; border-radius: 3px; }
        QSlider::handle:horizontal { background: #d9fff7; border: 1px solid #45d9c0; width: 14px; margin: -6px 0; border-radius: 7px; }
        QTabWidget::pane { border: 1px solid #203c52; border-radius: 10px; top: -1px; }
        QTabBar::tab { background: #0c1d2e; color: #9fbcd4; border: 1px solid #203c52; padding: 7px 14px; border-top-left-radius: 8px; border-top-right-radius: 8px; }
        QTabBar::tab:selected { background: #15434d; color: #d9fff7; border-color: #2f7776; }
        QLabel { color: #eaf4ff; }
        QLabel[walletHeading="true"] { color: #f6fbff; font-family: 'Lato'; font-size: 22pt; font-weight: 900; }
        QLabel[walletSupporting="true"] { color: #91adc5; }
        QFrame[walletPanel="true"] {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #102538, stop:0.55 #0c1e30, stop:1 #0a1a2b);
            border: 1px solid #213e55; border-radius: 16px;
        }
        QGroupBox {
            background: qlineargradient(x1:0,y1:0,x2:1,y2:1, stop:0 #102538, stop:1 #0a1a2b);
            border: 1px solid #213e55; border-radius: 14px; margin-top: 15px; padding: 16px 14px 14px 14px;
        }
        QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left: 14px; padding: 0 6px; color: #8de5d8; font-weight: 700; }
    )"));

    // UI per-platform customization
    // This must be done inside the BitcoinApplication constructor, or after it, because
    // PlatformStyle::instantiate requires a QApplication
    std::string platformName;
    platformName = GetArg("-uiplatform", BitcoinGUI::DEFAULT_UIPLATFORM);
    platformStyle = PlatformStyle::instantiate(QString::fromStdString(platformName));
    if (!platformStyle) // Fall back to "other" if specified name not found
        platformStyle = PlatformStyle::instantiate("other");
    assert(platformStyle);
}

BitcoinApplication::~BitcoinApplication()
{
    if(coreThread)
    {
        qDebug() << __func__ << ": Stopping thread";
        Q_EMIT stopThread();
        coreThread->wait();
        qDebug() << __func__ << ": Stopped thread";
    }

    delete window;
    window = 0;
#ifdef ENABLE_WALLET
    delete paymentServer;
    paymentServer = 0;
#endif
    delete optionsModel;
    optionsModel = 0;
    delete platformStyle;
    platformStyle = 0;
}

#ifdef ENABLE_WALLET
void BitcoinApplication::createPaymentServer()
{
    paymentServer = new PaymentServer(this);
}
#endif

void BitcoinApplication::createOptionsModel(bool resetSettings)
{
    optionsModel = new OptionsModel(NULL, resetSettings);
}

void BitcoinApplication::createWindow(const Config *config, const NetworkStyle *networkStyle)
{
    window = new BitcoinGUI(config, platformStyle, networkStyle, 0);

    pollShutdownTimer = new QTimer(window);
    connect(pollShutdownTimer, SIGNAL(timeout()), window, SLOT(detectShutdown()));
    pollShutdownTimer->start(200);
}

void BitcoinApplication::createSplashScreen(const NetworkStyle *networkStyle)
{
    SplashScreen *splash = new SplashScreen(Qt::WindowFlags(), networkStyle);
    // We don't hold a direct pointer to the splash screen after creation, but the splash
    // screen will take care of deleting itself when slotFinish happens.
    splash->show();
    connect(this, SIGNAL(splashFinished(QWidget*)), splash, SLOT(slotFinish(QWidget*)));
    connect(this, SIGNAL(requestedShutdown()), splash, SLOT(close()));
}

void BitcoinApplication::startThread()
{
    if(coreThread)
        return;
    coreThread = new QThread(this);
    BitcoinCore *executor = new BitcoinCore();
    executor->moveToThread(coreThread);

    /*  communication to and from thread */
    connect(executor, SIGNAL(initializeResult(int)), this, SLOT(initializeResult(int)));
    connect(executor, SIGNAL(shutdownResult(int)), this, SLOT(shutdownResult(int)));
    connect(executor, SIGNAL(runawayException(QString)), this, SLOT(handleRunawayException(QString)));
    connect(this, SIGNAL(requestedInitialize(Config *)), executor, SLOT(initialize(Config *)));
    connect(this, SIGNAL(requestedShutdown()), executor, SLOT(shutdown()));
    /*  make sure executor object is deleted in its own thread */
    connect(this, SIGNAL(stopThread()), executor, SLOT(deleteLater()));
    connect(this, SIGNAL(stopThread()), coreThread, SLOT(quit()));

    coreThread->start();
}

void BitcoinApplication::parameterSetup()
{
    InitLogging();
    InitParameterInteraction();
}

void BitcoinApplication::requestInitialize(Config &config)
{
    qDebug() << __func__ << ": Requesting initialize";
    startThread();
    Q_EMIT requestedInitialize(&config);
}

void BitcoinApplication::requestShutdown()
{
    // Show a simple window indicating shutdown status
    // Do this first as some of the steps may take some time below,
    // for example the RPC console may still be executing a command.
    shutdownWindow.reset(ShutdownWindow::showShutdownWindow(window));

    qDebug() << __func__ << ": Requesting shutdown";
    startThread();
    window->hide();
    window->setClientModel(0);
    pollShutdownTimer->stop();

#ifdef ENABLE_WALLET
    window->removeAllWallets();
    delete walletModel;
    walletModel = 0;
#endif
    delete clientModel;
    clientModel = 0;

    // Request shutdown from core thread
    Q_EMIT requestedShutdown();
}

void BitcoinApplication::initializeResult(int retval)
{
    qDebug() << __func__ << ": Initialization result: " << retval;
    // Set exit result: 0 if successful, 1 if failure
    returnValue = retval ? 0 : 1;
    if(retval)
    {
        // Log this only after AppInit2 finishes, as then logging setup is guaranteed complete
        qWarning() << "Platform customization:" << platformStyle->getName();
#ifdef ENABLE_WALLET
        PaymentServer::LoadRootCAs();
        paymentServer->setOptionsModel(optionsModel);
#endif

        clientModel = new ClientModel(optionsModel);
        window->setClientModel(clientModel);
        connect(window, SIGNAL(createWalletRequested(QString)),
                this, SLOT(restartWithWallet(QString)));

#ifdef ENABLE_WALLET
        if(pwalletMain)
        {
            walletModel = new WalletModel(platformStyle, pwalletMain, optionsModel);

            window->addWallet(BitcoinGUI::DEFAULT_WALLET, walletModel);
            window->setCurrentWallet(BitcoinGUI::DEFAULT_WALLET);

            connect(walletModel, SIGNAL(coinsSent(CWallet*,SendCoinsRecipient,QByteArray)),
                             paymentServer, SLOT(fetchPaymentACK(CWallet*,const SendCoinsRecipient&,QByteArray)));
        }
#endif

        // If -min option passed, start window minimized.
        if(GetBoolArg("-min", false))
        {
            window->showMinimized();
        }
        else
        {
            window->show();
        }
        Q_EMIT splashFinished(window);

#ifdef ENABLE_WALLET
        // Now that initialization/startup is done, process any command-line
        // kotia: URIs or payment requests:
        connect(paymentServer, SIGNAL(receivedPaymentRequest(SendCoinsRecipient)),
                         window, SLOT(handlePaymentRequest(SendCoinsRecipient)));
        connect(window, SIGNAL(receivedURI(QString)),
                         paymentServer, SLOT(handleURIOrFile(QString)));
        connect(paymentServer, SIGNAL(message(QString,QString,unsigned int)),
                         window, SLOT(message(QString,QString,unsigned int)));
        QTimer::singleShot(100, paymentServer, SLOT(uiReady()));
#endif
    } else {
        quit(); // Exit main loop
    }
}

void BitcoinApplication::shutdownResult(int retval)
{
    qDebug() << __func__ << ": Shutdown result: " << retval;
    // Explicitly exit the pending event loop; quit() can be ignored if the
    // core finishes shutdown before the loop is marked active again.
    QCoreApplication::exit(0);
}

void BitcoinApplication::restartWithWallet(const QString &walletFile)
{
    pendingWalletFile_ = walletFile;
    quit();
}

void BitcoinApplication::handleRunawayException(const QString &message)
{
    QMessageBox::critical(0, "Runaway exception", BitcoinGUI::tr("A fatal error occurred. Bitcoin can no longer continue safely and will quit.") + QString("\n\n") + message);
    ::exit(EXIT_FAILURE);
}

WId BitcoinApplication::getMainWinId() const
{
    if (!window)
        return 0;

    return window->winId();
}

#ifndef BITCOIN_QT_TEST
static void WaitForProcessExit(qint64 pid)
{
    if (pid <= 0)
        return;
#ifdef Q_OS_WIN
    HANDLE hProcess = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (hProcess) {
        WaitForSingleObject(hProcess, 60000);
        CloseHandle(hProcess);
    }
#else
    for (int i = 0; i < 600; ++i) {
        if (kill(static_cast<pid_t>(pid), 0) != 0)
            break;
        QThread::msleep(100);
    }
#endif
}

int main(int argc, char *argv[])
{
    // When switching wallets, wait for the previous process to release its
    // node locks and listening sockets before starting the new wallet.
    qint64 waitPid = 0;
    for (int i = 1; i < argc; ) {
        const std::string arg(argv[i]);
        const std::string prefix1 = "-walletwaitpid=";
        const std::string prefix2 = "--walletwaitpid=";
        if (arg.compare(0, prefix1.size(), prefix1) == 0 ||
            arg.compare(0, prefix2.size(), prefix2) == 0) {
            const size_t eq = arg.find('=');
            waitPid = atoll(arg.c_str() + eq + 1);
            for (int j = i; j < argc - 1; ++j)
                argv[j] = argv[j + 1];
            --argc;
            argv[argc] = NULL;
        } else {
            ++i;
        }
    }
    if (waitPid > 0)
        WaitForProcessExit(waitPid);

    SetupEnvironment();

    /// 1. Parse command-line options. These take precedence over anything else.
    // Command-line options take precedence:
    ParseParameters(argc, argv);

    // Do not refer to data directory yet, this can be overridden by Intro::pickDataDirectory

    /// 2. Basic Qt initialization (not dependent on parameters or configuration)
#if QT_VERSION < 0x050000
    // Internal string conversion is all UTF-8
    QTextCodec::setCodecForTr(QTextCodec::codecForName("UTF-8"));
    QTextCodec::setCodecForCStrings(QTextCodec::codecForTr());
#endif

    Q_INIT_RESOURCE(bitcoin);
    Q_INIT_RESOURCE(bitcoin_locale);

#if QT_VERSION > 0x050100 && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    // Generate high-dpi pixmaps
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
#if QT_VERSION >= 0x050600 && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QGuiApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
#ifdef Q_OS_MAC
    QApplication::setAttribute(Qt::AA_DontShowIconsInMenus);
#endif
    BitcoinApplication app(argc, argv);

    // Register meta types used for QMetaObject::invokeMethod
    qRegisterMetaType< bool* >();
    //   Need to pass name here as CAmount is a typedef (see http://qt-project.org/doc/qt-5/qmetatype.html#qRegisterMetaType)
    //   IMPORTANT if it is no longer a typedef use the normal variant above
    qRegisterMetaType<CAmount>("CAmount");
    // Config is non-copyable so we can't register as a non pointer type
    qRegisterMetaType<Config *>();

    /// 3. Application identification
    // must be set before OptionsModel is initialized or translations are loaded,
    // as it is used to locate QSettings
    QApplication::setOrganizationName(QAPP_ORG_NAME);
    QApplication::setOrganizationDomain(QAPP_ORG_DOMAIN);
    QApplication::setApplicationName(QAPP_APP_NAME_DEFAULT);
    GUIUtil::SubstituteFonts(GetLangTerritory());

    /// 4. Initialization of translations, so that intro dialog is in user's language
    // Now that QSettings are accessible, initialize translations
    QTranslator qtTranslatorBase, qtTranslator, translatorBase, translator;
    initTranslations(qtTranslatorBase, qtTranslator, translatorBase, translator);
    translationInterface.Translate.connect(Translate);

    // Show help message immediately after parsing command-line options (for "-lang") and setting locale,
    // but before showing splash screen.
    if (mapArgs.count("-?") || mapArgs.count("-h") || mapArgs.count("-help") || mapArgs.count("-version"))
    {
        HelpMessageDialog help(NULL, mapArgs.count("-version"));
        help.showOrPrint();
        return EXIT_SUCCESS;
    }

    /// 5. Now that settings and translations are available, ask user for data directory
    // User language is set up: pick a data directory
    if (!Intro::pickDataDirectory())
        return EXIT_SUCCESS;

    /// 6. Determine availability of data directory and parse bitcoin.conf
    /// - Do not call GetDataDir(true) before this step finishes
    if (!boost::filesystem::is_directory(GetDataDir(false)))
    {
        QMessageBox::critical(0, QObject::tr(PACKAGE_NAME),
                              QObject::tr("Error: Specified data directory \"%1\" does not exist.").arg(QString::fromStdString(mapArgs["-datadir"])));
        return EXIT_FAILURE;
    }
    try {
        ReadConfigFile(mapArgs, mapMultiArgs);
    } catch (const std::exception& e) {
        QMessageBox::critical(0, QObject::tr(PACKAGE_NAME),
                              QObject::tr("Error: Cannot parse configuration file: %1. Only use key=value syntax.").arg(e.what()));
        return EXIT_FAILURE;
    }

    /// 7. Determine network (and switch to network specific options)
    // - Do not call Params() before this step
    // - Do this after parsing the configuration file, as the network can be switched there
    // - QSettings() will use the new application name after this, resulting in network-specific settings
    // - Needs to be done before createOptionsModel

    // Check for -testnet or -regtest parameter (Params() calls are only valid after this clause)
    try {
        SelectParams(ChainNameFromCommandLine());
    } catch(std::exception &e) {
        QMessageBox::critical(0, QObject::tr(PACKAGE_NAME), QObject::tr("Error: %1").arg(e.what()));
        return EXIT_FAILURE;
    }
#ifdef ENABLE_WALLET
    // Parse URIs on command line -- this can affect Params()
    PaymentServer::ipcParseCommandLine(argc, argv);
#endif

    QScopedPointer<const NetworkStyle> networkStyle(NetworkStyle::instantiate(QString::fromStdString(Params().NetworkIDString())));
    assert(!networkStyle.isNull());
    // Allow for separate UI settings for testnets
    QApplication::setApplicationName(networkStyle->getAppName());
    // Re-initialize translations after changing application name (language in network-specific settings can be different)
    initTranslations(qtTranslatorBase, qtTranslator, translatorBase, translator);

#ifdef ENABLE_WALLET
    /// 8. URI IPC sending
    // - Do this early as we don't want to bother initializing if we are just calling IPC
    // - Do this *after* setting up the data directory, as the data directory hash is used in the name
    // of the server.
    // - Do this after creating app and setting up translations, so errors are
    // translated properly.
    if (PaymentServer::ipcSendCommandLine())
        exit(EXIT_SUCCESS);

    // Start up the payment server early, too, so impatient users that click on
    // kotia: links repeatedly have their payment requests routed to this
    // process:
    app.createPaymentServer();
#endif

    /// 9. Main GUI initialization
    // Install global event filter that makes sure that long tooltips can be word-wrapped
    app.installEventFilter(new GUIUtil::ToolTipToRichTextFilter(TOOLTIP_WRAP_THRESHOLD, &app));
#if QT_VERSION < 0x050000
    // Install qDebug() message handler to route to debug.log
    qInstallMsgHandler(DebugMessageHandler);
#else
#if defined(Q_OS_WIN)
    // Install global event filter for processing Windows session related Windows messages (WM_QUERYENDSESSION and WM_ENDSESSION)
    qApp->installNativeEventFilter(new WinShutdownMonitor());
#endif
    // Install qDebug() message handler to route to debug.log
    qInstallMessageHandler(DebugMessageHandler);
#endif
    // Allow parameter interaction before we create the options model
    app.parameterSetup();
    // Load GUI settings from QSettings
    app.createOptionsModel(mapArgs.count("-resetguisettings") != 0);

    // Subscribe to global signals from core
    uiInterface.InitMessage.connect(InitMessage);

    if (GetBoolArg("-splash", DEFAULT_SPLASHSCREEN) && !GetBoolArg("-min", false))
        app.createSplashScreen(networkStyle.data());

    // Get global config
    Config &config = const_cast<Config &>(GetConfig());

    try
    {
        app.createWindow(&config, networkStyle.data());
        app.requestInitialize(config);
#if defined(Q_OS_WIN) && QT_VERSION >= 0x050000
        WinShutdownMonitor::registerShutdownBlockReason(QObject::tr("%1 didn't yet exit safely...").arg(QObject::tr(PACKAGE_NAME)), (HWND)app.getMainWinId());
#endif
        app.exec();
        app.requestShutdown();
        app.exec();
    } catch (const std::exception& e) {
        PrintExceptionContinue(&e, "Runaway exception");
        app.handleRunawayException(QString::fromStdString(strMiscWarning));
    } catch (...) {
        PrintExceptionContinue(NULL, "Runaway exception");
        app.handleRunawayException(QString::fromStdString(strMiscWarning));
    }
    const QString nextWallet = app.pendingWalletFile();
    if (!nextWallet.isEmpty()) {
        QStringList args = QCoreApplication::arguments();
        QString program;
        if (!args.isEmpty())
            program = args.takeFirst();
        for (int i = 0; i < args.size(); ) {
            if (args[i] == "-wallet" || args[i] == "--wallet") {
                args.removeAt(i);
                if (i < args.size())
                    args.removeAt(i);
                continue;
            }
            if (args[i].startsWith("-wallet=") || args[i].startsWith("--wallet=")) {
                args.removeAt(i);
                continue;
            }
            ++i;
        }
        args << (QStringLiteral("-wallet=") + nextWallet);
        args << (QStringLiteral("-walletwaitpid=") + QString::number(QCoreApplication::applicationPid()));
        if (!program.isEmpty() && !QProcess::startDetached(program, args))
            qWarning() << "Unable to restart Kotia with wallet" << nextWallet;
    }
    return app.getReturnValue();
}
#endif // BITCOIN_QT_TEST
