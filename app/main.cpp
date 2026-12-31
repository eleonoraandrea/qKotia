#include "noderpc.h"
#include "qrcodegen.hpp"

#include <QApplication>
#include <QBoxLayout>
#include <QClipboard>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimer>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>
#endif

#include <memory>

namespace {
QString kot(const QJsonValue &value)
{
    return QString::number(value.toDouble(), 'f', 8) + " KOT";
}

QLabel *text(const QString &value, const char *role = nullptr)
{
    auto *label = new QLabel(value);
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    if (role) label->setObjectName(role);
    return label;
}

QPushButton *action(const QString &label, bool primary = false)
{
    auto *button = new QPushButton(label);
    button->setMinimumHeight(48);
    if (primary) button->setObjectName("primary");
    return button;
}

QLineEdit *field(const QString &hint, Qt::InputMethodHints input = Qt::ImhNone)
{
    auto *entry = new QLineEdit;
    entry->setPlaceholderText(hint);
    entry->setAccessibleName(hint);
    entry->setInputMethodHints(input);
    entry->setMinimumHeight(48);
    return entry;
}

QWidget *page(QStackedWidget *stack, QVBoxLayout *&layout)
{
    auto *scroll = new QScrollArea;
    auto *body = new QWidget;
    layout = new QVBoxLayout(body);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(12);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    stack->addWidget(scroll);
    return scroll;
}

const QString walletName = "mobile";

/** Modal card drawn inside the main window, so Android never creates a second surface. */
class Sheet final : public QWidget
{
public:
    Sheet(QWidget *owner, const QString &title, const QString &message = {}) : QWidget(owner)
    {
        setObjectName("sheetOverlay");
        setAttribute(Qt::WA_StyledBackground, true);
        setFocusPolicy(Qt::StrongFocus);
        owner->installEventFilter(this);

        auto *outer = new QVBoxLayout(this);
        outer->setContentsMargins(16, 16, 16, 16);
        outer->addStretch(1);
        auto *row = new QHBoxLayout;
        row->addStretch(1);
        auto *card = new QFrame;
        card->setObjectName("sheetCard");
        card->setMinimumWidth(qMin(560, qMax(260, owner->width() - 32)));
        auto *layout = new QVBoxLayout(card);
        layout->setContentsMargins(20, 20, 20, 20);
        layout->setSpacing(12);
        layout->addWidget(text(title, "sheetTitle"));
        if (!message.isEmpty()) layout->addWidget(text(message, "sheetText"));
        fieldsLayout = new QVBoxLayout;
        fieldsLayout->setSpacing(10);
        layout->addLayout(fieldsLayout);
        error = text({}, "sheetError");
        error->hide();
        layout->addWidget(error);
        auto *buttons = new QHBoxLayout;
        buttons->addStretch(1);
        cancelButton = action("Annulla");
        okButton = action("OK", true);
        buttons->addWidget(cancelButton);
        buttons->addWidget(okButton);
        layout->addLayout(buttons);
        row->addWidget(card);
        row->addStretch(1);
        outer->addLayout(row);
        outer->addStretch(1);
        connect(cancelButton, &QPushButton::clicked, this, [this] { cancelSheet(); });
        setGeometry(owner->rect());
        hide();
    }

    QLineEdit *addField(const QString &placeholder, QLineEdit::EchoMode mode)
    {
        auto hints = Qt::ImhNoAutoUppercase | Qt::ImhNoPredictiveText | Qt::ImhSensitiveData;
        if (mode == QLineEdit::Password) hints |= Qt::ImhHiddenText;
        auto *edit = field(placeholder, hints);
        edit->setEchoMode(mode);
        fieldsLayout->addWidget(edit);
        fields.append(edit);
        connect(edit, &QLineEdit::returnPressed, okButton, &QPushButton::click);
        return edit;
    }

    void showError(const QString &message)
    {
        error->setText(message);
        error->show();
    }

    bool exec(const QString &okLabel, const QString &cancelLabel, const std::function<bool()> &validate = {})
    {
        okButton->setText(okLabel);
        cancelButton->setText(cancelLabel);
        cancelButton->setVisible(!cancelLabel.isEmpty());
        QEventLoop loop;
        loopPointer = &loop;
        running = true;
        connect(okButton, &QPushButton::clicked, this, [this, &validate] {
            if (validate && !validate()) return;
            accepted = true;
            if (loopPointer) loopPointer->quit();
        });
        show();
        raise();
        if (fields.isEmpty()) okButton->setFocus();
        else fields.first()->setFocus();
        loop.exec();
        running = false;
        loopPointer = nullptr;
        hide();
        return accepted;
    }

    void cancelSheet()
    {
        if (!running) return;
        accepted = false;
        if (loopPointer) loopPointer->quit();
    }

protected:
    bool eventFilter(QObject *object, QEvent *event) override
    {
        if (object == parentWidget() && (event->type() == QEvent::Resize || event->type() == QEvent::Show)) {
            setGeometry(parentWidget()->rect());
        }
        return QWidget::eventFilter(object, event);
    }

private:
    QVBoxLayout *fieldsLayout;
    QLabel *error;
    QPushButton *okButton;
    QPushButton *cancelButton;
    QList<QLineEdit *> fields;
    QEventLoop *loopPointer = nullptr;
    bool running = false;
    bool accepted = false;
};
}

class WalletWindow final : public QWidget
{
public:
    WalletWindow()
    {
        setWindowTitle("qKotia");
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(10, 10, 10, 10);
        auto *header = new QHBoxLayout;
        header->addWidget(text("qKotia", "brand"), 1);
#ifdef QKOTIA_REGTEST
        header->addWidget(text("REGTEST · solo prova", "tag"));
#else
        header->addWidget(text("2.0.29 · MAINNET", "tag"));
#endif
        root->addLayout(header);
        status = text("Avvio del nodo locale…", "status");
        root->addWidget(status);
        progress = new QProgressBar;
        progress->setRange(0, 1000);
        progress->setTextVisible(false);
        progress->setAccessibleName("Progresso sincronizzazione blockchain");
        progress->hide();
        root->addWidget(progress);
        notice = text({}, "notice");
        notice->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        notice->hide();
        root->addWidget(notice);
        stack = new QStackedWidget;
        root->addWidget(stack, 1);
        addWelcome();
        addOverview();
        addSend();
        addReceive();
        addSettings();

        nav = new QWidget;
        auto *tabs = new QHBoxLayout(nav);
        tabs->setContentsMargins(0, 4, 0, 0);
        tabs->setSpacing(4);
        for (const auto &label : {"Wallet", "Invia", "Ricevi", "Impost."}) {
            auto *tab = action(QString::fromUtf8(label));
            const int index = tabs->count() + 1;
            tab->setCheckable(true);
            tabs->addWidget(tab, 1);
            connect(tab, &QPushButton::clicked, this, [this, index] { selectPage(index); });
            navButtons.append(tab);
        }
        root->addWidget(nav);
        nav->hide();

        connect(&node, &NodeRpc::failure, this, [this](const QString &message) {
            status->setText("Nodo fermo");
            progress->hide();
            ready = false;
            updateControls();
            showError(message);
        });
        connect(&node, &NodeRpc::stopped, this, [this] {
            if (!closing) return;
#ifdef Q_OS_ANDROID
            const QJniObject activity = QNativeInterface::QAndroidApplication::context();
            if (activity.isValid()) activity.callMethod<void>("finishAndRemoveTask", "()V");
            const jint pid = QJniObject::callStaticMethod<jint>("android/os/Process", "myPid", "()I");
            QJniObject::callStaticMethod<void>("android/os/Process", "killProcess", "(I)V", pid);
#else
            qApp->quit();
#endif
        });
        connect(&poller, &QTimer::timeout, this, [this] { refresh(); });
        stakeTimer.setSingleShot(true);
        connect(&stakeTimer, &QTimer::timeout, this, [this] { stopStaking(); });
        connect(qApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive) {
                poller.stop();
                return;
            }
            if (closing) return;
            if (staking && QDateTime::currentDateTimeUtc() >= stakeUntil) stopStaking();
            poller.start(2500);
            refresh();
        });
        selectPage(0);
        QTimer::singleShot(0, this, [this] {
            node.start();
            if (qApp->applicationState() == Qt::ApplicationActive) poller.start(2500);
        });
    }

protected:
    void closeEvent(QCloseEvent *event) override
    {
        event->ignore();
        if (sheet) {
            sheet->cancelSheet();
            return;
        }
        if (closing) return;
        if (stack->currentIndex() > 1) {
            selectPage(1);
            return;
        }
#ifdef Q_OS_ANDROID
        const QJniObject activity = QNativeInterface::QAndroidApplication::context();
        activity.callMethod<jboolean>("moveTaskToBack", jboolean{true});
#else
        stopNode();
#endif
    }

private:
    NodeRpc node;
    QTimer poller;
    QTimer stakeTimer;
    QDateTime stakeUntil;
    QStackedWidget *stack;
    QWidget *nav;
    QList<QPushButton *> navButtons;
    QWidget *walletSetup;
    QLabel *status;
    QLabel *notice;
    QProgressBar *progress;
    QLabel *balance;
    QLabel *pending;
    QVBoxLayout *history;
    QLineEdit *destination;
    QLineEdit *amount;
    QPushButton *prepare;
    QPushButton *classic;
    QPushButton *quantum;
    QPushButton *copy;
    QLabel *receiveAddress;
    QLabel *receiveQr;
    QLabel *storage;
    QLabel *stakeStatus;
    QPushButton *stakeButton;
    QPushButton *backup;
    QPushButton *words;
    QPushButton *encrypt;
    bool ready = false;
    bool loaded = false;
    bool busy = false;
    bool polling = false;
    bool synced = false;
    bool closing = false;
    bool staking = false;
    bool encrypted = true;
    bool hasWords = false;
    QString currentAddress;
    Sheet *sheet = nullptr;

    void addWelcome()
    {
        QVBoxLayout *layout;
        page(stack, layout);
        layout->addWidget(text("Il tuo wallet Kotia", "title"));
        layout->addWidget(text("Nodo e chiavi sul telefono. Il nodo scarica e conserva l’intera blockchain: usa il Wi‑Fi e assicurati di avere diversi GB liberi."));
        walletSetup = new QWidget;
        auto *setup = new QVBoxLayout(walletSetup);
        setup->setContentsMargins(0, 0, 0, 0);
        auto *create = action("Crea un wallet", true);
        auto *restore = action("Ripristina da 12 parole");
        auto *restoreFile = action("Importa un backup SQLite");
        setup->addWidget(create);
        setup->addWidget(restore);
        setup->addWidget(restoreFile);
        layout->addWidget(walletSetup);
        layout->addWidget(text("Usa le parole di qKotia 2.0.29. Le parole delle versioni precedenti non recuperano lo stesso wallet.", "muted"));
        auto *quit = action("Chiudi wallet e nodo");
        layout->addWidget(quit);
        layout->addStretch();
        connect(create, &QPushButton::clicked, this, [this] { setupWallet(false); });
        connect(restore, &QPushButton::clicked, this, [this] { setupWallet(true); });
        connect(restoreFile, &QPushButton::clicked, this, [this] { importBackup(); });
        connect(quit, &QPushButton::clicked, this, [this] { stopNode(); });
    }

    void addOverview()
    {
        QVBoxLayout *layout;
        page(stack, layout);
        layout->addWidget(text("Saldo disponibile", "tag"));
        balance = text("— KOT", "balance");
        layout->addWidget(balance);
        pending = text("", "muted");
        layout->addWidget(pending);
        layout->addWidget(text("Movimenti recenti", "title"));
        history = new QVBoxLayout;
        history->setSpacing(6);
        layout->addLayout(history);
        layout->addStretch();
    }

    void addSend()
    {
        QVBoxLayout *layout;
        page(stack, layout);
        layout->addWidget(text("Invia KOT", "title"));
        layout->addWidget(text("Inserisci l’indirizzo e l’importo. Vedrai la commissione prima della conferma.", "muted"));
        destination = field("Indirizzo del destinatario", Qt::ImhNoPredictiveText | Qt::ImhNoAutoUppercase);
        amount = field("Importo in KOT", Qt::ImhFormattedNumbersOnly);
        amount->setMaxLength(30);
        layout->addWidget(destination);
        layout->addWidget(amount);
        prepare = action("Controlla pagamento", true);
        layout->addWidget(prepare);
        layout->addStretch();
        connect(prepare, &QPushButton::clicked, this, [this] { preparePayment(); });
    }

    void addReceive()
    {
        QVBoxLayout *layout;
        page(stack, layout);
        layout->addWidget(text("Ricevi KOT", "title"));
        layout->addWidget(text("Scegli un indirizzo classico oppure un indirizzo Q con firma ML‑DSA‑44.", "muted"));
        classic = action("Nuovo indirizzo classico");
        quantum = action("Nuovo indirizzo Q", true);
        receiveAddress = text({}, "address");
        receiveAddress->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        receiveAddress->hide();
        receiveAddress->setTextInteractionFlags(Qt::TextSelectableByMouse);
        receiveQr = new QLabel;
        receiveQr->setAlignment(Qt::AlignCenter);
        receiveQr->setAccessibleName("Codice QR dell’indirizzo");
        receiveQr->hide();
        copy = action("Copia indirizzo");
        layout->addWidget(classic);
        layout->addWidget(quantum);
        layout->addWidget(receiveAddress);
        layout->addWidget(receiveQr);
        layout->addWidget(copy);
        layout->addStretch();
        connect(classic, &QPushButton::clicked, this, [this] { newAddress(false); });
        connect(quantum, &QPushButton::clicked, this, [this] { newAddress(true); });
        connect(copy, &QPushButton::clicked, this, [this] {
            QApplication::clipboard()->setText(currentAddress);
            showNotice("Indirizzo copiato.");
        });
    }

    void addSettings()
    {
        QVBoxLayout *layout;
        page(stack, layout);
        layout->addWidget(text("Impostazioni", "title"));
        storage = text("Nodo locale · sincronizzazione P2P", "muted");
        layout->addWidget(storage);
        backup = action("Esporta backup wallet");
        words = action("Mostra le 12 parole");
        encrypt = action("Cifra un wallet importato");
        stakeStatus = text("Staking disattivato. Per partecipare servono fondi idonei e il nodo sincronizzato.", "muted");
        stakeButton = action("Attiva staking per 15 min");
        auto *quit = action("Chiudi wallet e nodo");
        layout->addWidget(backup);
        layout->addWidget(words);
        layout->addWidget(encrypt);
        layout->addWidget(stakeStatus);
        layout->addWidget(stakeButton);
        layout->addWidget(quit);
        layout->addWidget(text("Conserva una copia del wallet fuori dal telefono. L’app non sincronizza le chiavi con il cloud.", "muted"));
        layout->addStretch();
        connect(backup, &QPushButton::clicked, this, [this] { exportBackup(); });
        connect(words, &QPushButton::clicked, this, [this] { revealWords(); });
        connect(encrypt, &QPushButton::clicked, this, [this] { encryptWallet(); });
        connect(stakeButton, &QPushButton::clicked, this, [this] {
            if (staking) stopStaking();
            else startStaking();
        });
        connect(quit, &QPushButton::clicked, this, [this] { stopNode(); });
    }

    void selectPage(int index)
    {
        stack->setCurrentIndex(index);
        for (int i = 0; i < navButtons.size(); ++i) navButtons[i]->setChecked(i + 1 == index);
        notice->hide();
        updateControls();
    }

    void updateControls()
    {
        walletSetup->setEnabled(ready && !busy);
        nav->setVisible(loaded);
        nav->setEnabled(!busy && !closing);
        prepare->setEnabled(ready && loaded && synced && !busy);
        classic->setEnabled(ready && loaded && !busy);
        quantum->setEnabled(ready && loaded && !busy);
        copy->setEnabled(!currentAddress.isEmpty());
        backup->setEnabled(ready && loaded && !busy);
        words->setVisible(hasWords);
        words->setEnabled(ready && loaded && !busy && !staking);
        encrypt->setVisible(!encrypted);
        encrypt->setEnabled(ready && loaded && !busy);
        stakeButton->setEnabled(ready && loaded && !busy && (staking || (synced && encrypted)));
    }

    void setBusy(bool value)
    {
        busy = value;
        updateControls();
    }

    void showNotice(const QString &message)
    {
        notice->setText(message);
        notice->setVisible(!message.isEmpty());
    }

    void showError(const QString &message)
    {
        showNotice(message);
    }

    void complete(const QString &error = {})
    {
        setBusy(false);
        if (!error.isEmpty()) showError(error);
    }

    void refresh()
    {
        if (polling || busy || closing || qApp->applicationState() != Qt::ApplicationActive) return;
        polling = true;
        node.request("getblockchaininfo", QJsonArray{}, [this](QJsonValue value, const QString &error) {
            if (!error.isEmpty()) {
                polling = false;
                if (ready) status->setText("Nodo locale non disponibile");
                ready = false;
                synced = false;
                updateControls();
                return;
            }
            ready = true;
            const auto info = value.toObject();
            synced = !info.value("initialblockdownload").toBool(true);
            progress->setValue(qBound(0, qRound(info.value("verificationprogress").toDouble() * 1000), 1000));
            progress->setVisible(!synced);
            const int blocks = info.value("blocks").toInt();
            const int headers = info.value("headers").toInt();
            if (synced) {
                status->setText("Nodo sincronizzato · Blocco " + QString::number(blocks));
            } else {
                node.request("getpeerinfo", QJsonArray{}, [this, blocks, headers](QJsonValue value, const QString &error) {
                    if (!error.isEmpty() || closing) return;
                    const auto peers = value.toArray();
                    int presynced = 0;
                    int target = headers;
                    for (const auto &entry : peers) {
                        const auto peer = entry.toObject();
                        presynced = qMax(presynced, peer.value("presynced_headers").toInt());
                        target = qMax(target, peer.value("startingheight").toInt());
                    }
                    if (peers.isEmpty()) {
                        status->setText("In attesa di peer · Blocco " + QString::number(blocks));
                    } else if (presynced > headers) {
                        status->setText(QString("Verifica intestazioni · %1 / %2").arg(presynced).arg(qMax(presynced, target)));
                    } else {
                        status->setText(QString("Sincronizzazione P2P · %1 / %2").arg(blocks).arg(qMax(blocks, target)));
                    }
                });
            }
            if (stack->currentIndex() == 4) {
                const auto free = QStorageInfo(node.dataDirectory()).bytesAvailable();
                storage->setText(free > 0 ? QString("Blockchain completa · %1 GB liberi").arg(free / 1e9, 0, 'f', 1)
                                          : "Nodo locale · blockchain completa");
            }
            updateControls();
            if (loaded) {
                refreshBalance();
            } else {
                node.request("listwallets", QJsonArray{}, [this](QJsonValue wallets, const QString &rpcError) {
                    polling = false;
                    if (rpcError.isEmpty() && wallets.toArray().contains(walletName)) opened();
                });
            }
        });
    }

    void refreshBalance()
    {
        node.request("getwalletinfo", QJsonArray{}, [this](QJsonValue result, const QString &error) {
            if (!error.isEmpty()) return;
            const auto info = result.toObject();
            encrypted = info.contains("unlocked_until");
            hasWords = info.value("mnemonic").toBool();
            updateControls();
        }, true);
        node.request("getbalances", QJsonArray{}, [this](QJsonValue result, const QString &error) {
            if (error.isEmpty()) {
                const auto mine = result.toObject().value("mine").toObject();
                balance->setText(kot(mine.value("trusted")));
                pending->setText(QString("In attesa: %1  ·  Immaturi: %2  ·  Stake in maturazione: %3")
                                     .arg(kot(mine.value("untrusted_pending")), kot(mine.value("immature")),
                                          kot(mine.value("stake"))));
            }
            node.request("listtransactions", QJsonArray{"*", 20, 0}, [this](QJsonValue result, const QString &error) {
                polling = false;
                if (!error.isEmpty()) return;
                while (auto *item = history->takeAt(0)) {
                    delete item->widget();
                    delete item;
                }
                const auto transactions = result.toArray();
                if (transactions.isEmpty()) history->addWidget(text("Nessun movimento.", "muted"));
                for (qsizetype i = transactions.size(); i > 0; --i) {
                    const auto tx = transactions.at(i - 1).toObject();
                    const auto category = tx.value("category").toString();
                    QString label;
                    if (category == "send") label = "Invio";
                    else if (category == "receive") label = "Ricezione";
                    else if (category == "orphan") label = "Orfana";
                    else if (category == "immature") label = "Ricompensa in maturazione";
                    else label = "Ricompensa";
                    const int confirmations = tx.value("confirmations").toInt();
                    QString detail;
                    if (category == "orphan") detail = "esclusa dal saldo";
                    else if (tx.value("abandoned").toBool()) detail = "abbandonata";
                    else if (confirmations < 0) detail = "in conflitto";
                    else detail = QString("%1 conf.").arg(confirmations);
                    const auto when = QDateTime::fromSecsSinceEpoch(tx.value("time").toInteger()).toString("dd/MM/yyyy HH:mm");
                    history->addWidget(text(QString("%1   %2\n%3 · %4")
                                             .arg(label, kot(tx.value("amount")), when, detail), "transaction"));
                }
            }, true);
        }, true);
    }

    void opened()
    {
        loaded = true;
        selectPage(1);
        refresh();
    }

    QString askPassword(const QString &title, bool create)
    {
        if (create) {
            Sheet prompt(this, title, "Scegli una passphrase di almeno 10 caratteri. Senza passphrase non puoi recuperare il wallet.");
            auto *password = prompt.addField("Passphrase", QLineEdit::Password);
            auto *repeat = prompt.addField("Ripeti la passphrase", QLineEdit::Password);
            sheet = &prompt;
            const bool ok = prompt.exec("Continua", "Annulla", [&] {
                if (password->text().size() < 10) {
                    prompt.showError("Scegli una passphrase di almeno 10 caratteri.");
                    return false;
                }
                if (repeat->text() != password->text()) {
                    prompt.showError("Le passphrase non coincidono.");
                    return false;
                }
                return true;
            });
            sheet = nullptr;
            return ok ? password->text() : QString{};
        }
        Sheet prompt(this, title, "Inserisci la passphrase del wallet.");
        auto *password = prompt.addField("Passphrase del wallet", QLineEdit::Password);
        sheet = &prompt;
        const bool ok = prompt.exec("Sblocca", "Annulla", [&] {
            if (password->text().isEmpty()) {
                prompt.showError("Inserisci la passphrase.");
                return false;
            }
            return true;
        });
        sheet = nullptr;
        return ok ? password->text() : QString{};
    }

    void setupWallet(bool restore)
    {
        if (!ready || busy) return;
        const QString title = restore ? "Ripristina wallet" : "Crea wallet cifrato";
        QString words;
        if (restore) {
            Sheet prompt(this, title, "Inserisci le 12 parole di qKotia 2.0.29 nell’ordine originale, separate da spazi.");
            auto *input = prompt.addField("12 parole qKotia 2.0.29", QLineEdit::Normal);
            sheet = &prompt;
            const bool ok = prompt.exec("Continua", "Annulla", [&] {
                if (input->text().simplified().split(' ', Qt::SkipEmptyParts).size() != 12) {
                    prompt.showError("Inserisci esattamente 12 parole, nell’ordine originale.");
                    return false;
                }
                return true;
            });
            sheet = nullptr;
            if (!ok) return;
            words = input->text().toLower().simplified();
        }
        const auto password = askPassword(title, true);
        if (password.isEmpty()) return;
        setBusy(true);
        showNotice(restore ? "Ripristino in corso…" : "Creazione del wallet cifrato…");
        const QJsonObject params{{"wallet_name", walletName}, {"passphrase", password}, {"load_on_startup", true}};
        auto options = params;
        if (restore) options.insert("words", words);
        else options.insert("mnemonic", true);
        node.request(restore ? "restoremnemonic" : "createwallet", options,
                     [this, restore](QJsonValue result, const QString &error) {
            complete(error);
            if (!error.isEmpty()) return;
            opened();
            const auto warnings = result.toObject().value("warnings").toArray();
            const auto message = warnings.isEmpty()
                ? (restore ? "Wallet ripristinato. Attendi la sincronizzazione." : "Wallet creato. In Impostazioni salva le 12 parole e un backup.")
                : warnings.first().toString();
            showNotice(message);
        }, false, 180000);
    }

    void newAddress(bool pq)
    {
        setBusy(true);
        node.request(pq ? "getnewpqaddress" : "getnewaddress", QJsonArray{"", pq ? "q-legacy" : "legacy"},
                     [this](QJsonValue result, const QString &error) {
            if (error.isEmpty()) {
                currentAddress = result.toString();
                receiveAddress->setText(currentAddress);
                receiveAddress->show();
                const auto qr = qrcodegen::QrCode::encodeText(currentAddress.toLatin1().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
                const int scale = 200 / (qr.getSize() + 8);
                const int side = (qr.getSize() + 8) * scale;
                QPixmap image(side, side);
                image.fill(Qt::white);
                QPainter painter(&image);
                for (int y = 0; y < qr.getSize(); ++y) {
                    for (int x = 0; x < qr.getSize(); ++x) {
                        if (qr.getModule(x, y)) painter.fillRect((x + 4) * scale, (y + 4) * scale, scale, scale, Qt::black);
                    }
                }
                painter.end();
                receiveQr->setPixmap(image);
                receiveQr->show();
            }
            complete(error);
        }, true);
    }

    void preparePayment()
    {
        if (!synced || busy) return;
        const auto address = destination->text().trimmed();
        auto value = amount->text().trimmed().replace(',', '.');
        static const QRegularExpression decimal("^[0-9]{1,14}(?:\\.[0-9]{1,8})?$");
        if (address.isEmpty() || !decimal.match(value).hasMatch() || value.toDouble() <= 0) {
            showError("Controlla l’indirizzo e inserisci un importo positivo con al massimo 8 decimali.");
            return;
        }
        showNotice({});
        setBusy(true);
        node.request("walletcreatefundedpsbt", QJsonArray{QJsonArray{}, QJsonObject{{address, value}}},
                     [this, address, value](QJsonValue result, const QString &error) {
            if (!error.isEmpty()) return complete(error);
            const auto preview = result.toObject();
            const auto psbt = preview.value("psbt").toString();
            if (psbt.isEmpty() || !preview.value("fee").isDouble()) return complete("Anteprima pagamento non valida.");
            Sheet confirm(this, "Conferma pagamento",
                          QString("Destinatario:\n%1\n\nImporto: %2 KOT\nCommissione: %3")
                              .arg(address, value, kot(preview.value("fee"))));
            sheet = &confirm;
            const bool ok = confirm.exec("Invia", "Annulla");
            sheet = nullptr;
            if (!ok) return complete();
            unlock("Conferma invio", [this, psbt] {
                node.request("walletprocesspsbt", QJsonArray{psbt}, [this](QJsonValue signedTx, const QString &error) {
                    node.request("walletlock", QJsonArray{}, [](QJsonValue, const QString &) {}, true);
                    if (!error.isEmpty()) return complete(error);
                    const auto tx = signedTx.toObject();
                    const auto hex = tx.value("hex").toString();
                    if (!tx.value("complete").toBool() || hex.isEmpty()) return complete("Firma del pagamento incompleta.");
                    node.request("sendrawtransaction", QJsonArray{hex}, [this](QJsonValue txid, const QString &error) {
                        complete(error);
                        if (!error.isEmpty()) return;
                        destination->clear();
                        amount->clear();
                        selectPage(1);
                        const auto id = txid.toString();
                        showNotice("Pagamento trasmesso.\nID: " + id.left(32) + "\n" + id.mid(32));
                        refresh();
                    });
                }, true);
            });
        }, true);
    }

    void unlock(const QString &title, std::function<void()> callback)
    {
        if (staking) return complete("Ferma lo staking da Impostazioni prima di usare le chiavi per un’altra operazione.");
        if (!encrypted) return callback();
        const auto password = askPassword(title, false);
        if (password.isEmpty()) return complete();
        node.request("walletpassphrase", QJsonArray{password, 45}, [this, callback](QJsonValue, const QString &error) {
            if (!error.isEmpty()) return complete(error);
            callback();
        }, true);
    }

    void startStaking()
    {
        const auto password = askPassword("Sblocca solo per lo staking", false);
        if (password.isEmpty()) return;
        setBusy(true);
        node.request("walletpassphrase", QJsonArray{password, 900, true}, [this](QJsonValue, const QString &error) {
            if (!error.isEmpty()) return complete(error);
            stakeUntil = QDateTime::currentDateTimeUtc().addSecs(900);
            node.request("staking", QJsonArray{true}, [this](QJsonValue result, const QString &error) {
                const auto status = result.toObject();
                if (!status.value("staking").toBool()) {
                    node.request("walletlock", QJsonArray{}, [](QJsonValue, const QString &) {}, true);
                    return complete(!error.isEmpty() ? error : status.value("error").toString("Staking non avviato."));
                }
                staking = true;
                stakeTimer.start(qMax<qint64>(0, QDateTime::currentDateTimeUtc().msecsTo(stakeUntil)));
                stakeButton->setText("Ferma staking");
                stakeStatus->setText("Sessione di staking abilitata. Tieni aperta l’app; le ricompense non sono garantite.");
                complete();
            }, true);
        }, true);
    }

    void stopStaking()
    {
        if (!staking || closing) return;
        stakeTimer.stop();
        node.request("walletlock", QJsonArray{}, [](QJsonValue, const QString &) {}, true);
        node.request("staking", QJsonArray{false}, [this](QJsonValue, const QString &error) {
            if (!error.isEmpty()) return showError(error);
            staking = false;
            stakeButton->setText("Attiva staking per 15 min");
            stakeStatus->setText("Staking disattivato.");
            updateControls();
        }, true);
    }

    void revealWords()
    {
        if (busy) return;
        setBusy(true);
        unlock("Mostra le 12 parole", [this] {
            node.request("dumpmnemonic", QJsonArray{}, [this](QJsonValue result, const QString &error) {
                node.request("walletlock", QJsonArray{}, [](QJsonValue, const QString &) {}, true);
                complete(error);
                if (!error.isEmpty()) return;
                Sheet info(this, "Frase di recupero",
                           "Scrivi le parole nell’ordine indicato. Chi le conosce può spendere i tuoi fondi.\n\n" +
                               result.toString());
                sheet = &info;
                info.exec("Ho scritto le parole", {});
                sheet = nullptr;
            }, true);
        });
    }

    void encryptWallet()
    {
        if (busy) return;
        const auto password = askPassword("Cifra wallet importato", true);
        if (password.isEmpty()) return;
        setBusy(true);
        node.request("encryptwallet", QJsonArray{password}, [this](QJsonValue, const QString &error) {
            complete(error);
            if (error.isEmpty()) {
                encrypted = true;
                updateControls();
                showNotice("Wallet cifrato. Esporta un nuovo backup.");
            }
        }, true, 60000);
    }

    bool saveBackup(const QString &source, const QString &destination)
    {
        QFile input(source);
        // Qt's Android document provider does not support QSaveFile's rename step.
        QFile output(destination);
        if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        qint64 copied = 0;
        while (!input.atEnd()) {
            const auto bytes = input.read(65536);
            copied += bytes.size();
            if (bytes.isEmpty() || copied > 128 * 1024 * 1024 || output.write(bytes) != bytes.size()) return false;
        }
        return copied > 0 && output.flush();
    }

    bool copyBackup(const QString &source, const QString &destination)
    {
        QFile input(source);
        QFile output(destination);
        if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
        qint64 copied = 0;
        while (!input.atEnd()) {
            const auto bytes = input.read(65536);
            copied += bytes.size();
            if (bytes.isEmpty() || copied > 128 * 1024 * 1024 || output.write(bytes) != bytes.size()) return false;
        }
        return copied > 0 && output.flush();
    }

    void importBackup()
    {
        if (!ready || busy) return;
        const auto path = QFileDialog::getOpenFileName(this, "Apri backup wallet SQLite");
        if (path.isEmpty()) return;
        const auto temp = std::make_shared<QTemporaryDir>(node.dataDirectory() + "/backup-XXXXXX");
        const auto file = temp->filePath("restore.dat");
        if (!temp->isValid() || !copyBackup(path, file)) return showError("Impossibile leggere il backup.");
        setBusy(true);
        showNotice("Importazione in corso…");
        node.request("restorewallet", QJsonArray{walletName, file, true}, [this, temp](QJsonValue, const QString &error) {
            complete(error);
            if (error.isEmpty()) {
                opened();
                showNotice("Backup importato. Se il wallet non è cifrato, usa Impostazioni → Cifra un wallet importato.");
            }
        }, false, 180000);
    }

    void exportBackup()
    {
        if (busy) return;
        setBusy(true);
        const auto temp = std::make_shared<QTemporaryDir>(node.dataDirectory() + "/backup-XXXXXX");
        if (!temp->isValid()) return complete("Spazio non disponibile per il backup.");
        const auto file = temp->filePath("wallet.dat");
        node.request("backupwallet", QJsonArray{file}, [this, temp, file](QJsonValue, const QString &error) {
            if (!error.isEmpty()) return complete(error);
            const auto target = QFileDialog::getSaveFileName(this, "Salva backup wallet", "qkotia-wallet.dat");
            if (target.isEmpty()) return complete();
            if (!saveBackup(file, target)) return complete("Impossibile salvare il backup.");
            complete();
            showNotice("Backup esportato.");
        }, true, 60000);
    }

    void stopNode()
    {
        if (closing || busy) return;
        Sheet confirm(this, "Chiudi qKotia", "Vuoi fermare il nodo e chiudere il wallet?");
        sheet = &confirm;
        const bool ok = confirm.exec("Chiudi", "Annulla");
        sheet = nullptr;
        if (!ok) return;
        closing = true;
        poller.stop();
        setEnabled(false);
        status->setText("Chiusura del nodo e salvataggio dei dati…");
        node.stop();
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    app.setApplicationName("qKotia");
    app.setStyle("Fusion");
    app.setStyleSheet(R"(
        QWidget { background: #10191e; color: #eef5f1; font-size: 15px; }
        QLabel { background: transparent; }
        QLabel#brand { font-size: 30px; font-weight: 700; }
        QLabel#title { font-size: 23px; font-weight: 700; }
        QLabel#balance { font-size: 30px; font-weight: 700; color: #a7efba; }
        QLabel#tag, QLabel#muted { color: #adbfba; }
        QLabel#status, QLabel#notice, QLabel#transaction, QLabel#address {
            background: #1d2c32; border-radius: 8px; padding: 9px;
        }
        QLabel#notice { color: #f7d8a2; }
        QWidget#sheetOverlay { background: rgba(4, 11, 14, 205); }
        QFrame#sheetCard { background: #1a2a30; border: 1px solid #50716f; border-radius: 14px; }
        QLabel#sheetTitle { font-size: 22px; font-weight: 700; }
        QLabel#sheetText { font-size: 16px; }
        QLabel#sheetError { color: #f7d8a2; }
        QLineEdit, QAbstractSpinBox {
            background: #1a272e; border: 1px solid #587372; border-radius: 8px; padding: 8px;
        }
        QPushButton {
            background: #25393e; border: 1px solid #50716f; border-radius: 8px;
            padding: 4px; font-weight: 600;
        }
        QPushButton#primary, QPushButton:checked { background: #a7efba; color: #14251b; }
        QPushButton:disabled { background: #263237; color: #9baaab; }
        QProgressBar { max-height: 7px; border: none; background: #293d3c; border-radius: 3px; }
        QProgressBar::chunk { background: #a7efba; border-radius: 3px; }
    )");
    WalletWindow window;
    window.showMaximized();
    return app.exec();
}
