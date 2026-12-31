#include "noderpc.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QStandardPaths>
#include <QThread>
#include <QTimer>

#include <memory>
#include <utility>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#include <QtCore/qcoreapplication_platform.h>
#endif

NodeRpc::NodeRpc(QObject *parent) : QObject(parent)
{
    process.setStandardOutputFile(QProcess::nullDevice());
#ifdef Q_OS_ANDROID
    connect(&process, &QProcess::started, this, [] {
        QNativeInterface::QAndroidApplication::context().callMethod<void>("setNodeRunning", jboolean{true});
    });
#endif
    connect(&process, &QProcess::readyReadStandardError, this, [this] {
        startupErrors.append(process.readAllStandardError());
        if (startupErrors.size() > 4096) startupErrors = startupErrors.right(4096);
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) emit failure(tr("Impossibile avviare il nodo: %1").arg(process.errorString()));
    });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this, [this](int, QProcess::ExitStatus) {
#ifdef Q_OS_ANDROID
        QNativeInterface::QAndroidApplication::context().callMethod<void>("setNodeRunning", jboolean{false});
#endif
        if (!stopping) {
            const auto details = QString::fromUtf8(startupErrors).trimmed();
            emit failure(details.isEmpty() ? tr("Il nodo si è chiuso. Riapri l’app per riprovare.") : details);
        }
        emit stopped();
    });
}

NodeRpc::~NodeRpc()
{
    if (process.state() == QProcess::NotRunning) return;
    process.terminate();
    if (!process.waitForFinished(4000)) {
        process.kill();
        process.waitForFinished(1000);
    }
}

void NodeRpc::start()
{
    QString binary;
    int dbCache = 96;
#ifdef Q_OS_ANDROID
    const QJniObject context = QNativeInterface::QAndroidApplication::context();
    const auto info = context.callObjectMethod("getApplicationInfo", "()Landroid/content/pm/ApplicationInfo;");
    binary = info.getObjectField<jstring>("nativeLibraryDir").toString() + "/libkotia_node.so";
    directory = context.callObjectMethod("getFilesDir", "()Ljava/io/File;")
                    .callObjectMethod("getAbsolutePath", "()Ljava/lang/String;").toString() + "/node";
    dbCache = qBound(96, context.callMethod<jint>("nodeCacheMiB"), 512);
#else
    // Useful only for development with the Android RPC transport enabled.
    binary = QCoreApplication::applicationDirPath() + "/kotiad";
    directory = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/node";
#endif
    if (!QDir().mkpath(directory) || !QFileInfo::exists(binary)) {
        emit failure(tr("Dati privati o binario del nodo non disponibili."));
        return;
    }
    socketPath = directory + "/rpc.sock";
    cookiePath = directory + "/rpc.cookie";
    QStringList flags{
        "-datadir=" + directory, "-rpcunix=" + socketPath, "-rpccookiefile=" + cookiePath,
        "-listen=0", "-listenonion=0", "-server=1", "-rest=0", "-printtoconsole=0",
        "-maxconnections=16", QString("-dbcache=%1").arg(dbCache), "-maxmempool=32",
        QString("-par=%1").arg(qBound(2, QThread::idealThreadCount(), 4)), "-staking=1", "-txindex=0",
    };
#ifdef QKOTIA_REGTEST
    flags << "-regtest" << "-testlowdifficulty" << "-connect=0";
#else
    // Try the published mainnet seed nodes directly without restricting normal peer discovery.
    flags << "-addnode=node1.kotia.cash" << "-addnode=liteworlds.quest";
#endif
    process.setWorkingDirectory(directory);
    process.start(binary, flags, QIODevice::ReadOnly);
}

void NodeRpc::stop()
{
    stopping = true;
    if (process.state() == QProcess::NotRunning) {
        emit stopped();
        return;
    }
    process.terminate();
}

void NodeRpc::request(const QString &method, QJsonValue params, Result callback, bool wallet, int timeoutMs)
{
    QFile cookie(cookiePath);
    if (process.state() != QProcess::Running || !cookie.open(QIODevice::ReadOnly)) {
        callback({}, tr("Nodo in avvio. Riprova tra poco."));
        return;
    }
    const auto credentials = cookie.read(512).trimmed();
    const QJsonObject command{{"jsonrpc", "2.0"}, {"id", 1}, {"method", method}, {"params", params}};
    const auto body = QJsonDocument(command).toJson(QJsonDocument::Compact);
    const QByteArray path = wallet ? "/wallet/mobile" : "/";
    const QByteArray frame = "POST " + path + " HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n"
        "Content-Type: application/json\r\nAuthorization: Basic " + credentials.toBase64() +
        "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body;

    auto *socket = new QLocalSocket(this);
    auto *timer = new QTimer(socket);
    timer->setSingleShot(true);
    auto response = std::make_shared<QByteArray>();
    auto done = std::make_shared<bool>(false);
    const auto finish = [socket, timer, done, callback](QJsonValue result, const QString &error) {
        if (std::exchange(*done, true)) return;
        timer->stop();
        socket->deleteLater();
        callback(result, error);
    };
    const auto read = [socket, response, finish] {
        if (socket->isOpen()) response->append(socket->readAll());
        if (response->size() > 4 * 1024 * 1024) {
            finish({}, tr("Risposta del nodo troppo grande."));
            return;
        }
        const auto boundary = response->indexOf("\r\n\r\n");
        if (boundary < 0) return;
        const auto header = response->left(boundary).toLower();
        for (const auto &line : header.split('\n')) {
            if (!line.startsWith("content-length:")) continue;
            bool validLength = false;
            const int length = line.mid(15).trimmed().toInt(&validLength);
            if (!validLength || length < 0 || length > 4 * 1024 * 1024) {
                finish({}, tr("Risposta del nodo non valida."));
                return;
            }
            if (response->size() - boundary - 4 < length) return;
            const auto json = QJsonDocument::fromJson(response->mid(boundary + 4, length)).object();
            if (json.contains("error") && !json.value("error").isNull()) {
                finish({}, json.value("error").toObject().value("message").toString(tr("Errore del nodo.")));
            } else if (json.value("id") != 1 || !json.contains("result")) {
                finish({}, tr("Risposta del nodo non valida."));
            } else {
                finish(json.value("result"), {});
            }
            return;
        }
    };
    connect(socket, &QLocalSocket::connected, socket, [socket, frame] { socket->write(frame); });
    connect(socket, &QLocalSocket::readyRead, socket, read);
    connect(socket, &QLocalSocket::disconnected, socket, [read, finish] {
        read();
        finish({}, tr("Il nodo ha chiuso la connessione."));
    });
    connect(socket, &QLocalSocket::errorOccurred, socket, [read, finish](QLocalSocket::LocalSocketError) {
        read();
        finish({}, tr("Il nodo locale non risponde."));
    });
    connect(timer, &QTimer::timeout, socket, [finish] {
        finish({}, tr("Il nodo non ha risposto in tempo. Controlla lo stato prima di ripetere l’operazione."));
    });
    timer->start(timeoutMs);
    socket->connectToServer(socketPath);
}
