#pragma once

#include <QJsonValue>
#include <QObject>
#include <QProcess>
#include <functional>

class NodeRpc final : public QObject
{
    Q_OBJECT

public:
    using Result = std::function<void(QJsonValue, QString)>;
    explicit NodeRpc(QObject *parent = nullptr);
    ~NodeRpc() override;

    void start();
    void stop();
    void request(const QString &method, QJsonValue params, Result callback, bool wallet = false, int timeoutMs = 20000);
    QString dataDirectory() const { return directory; }

signals:
    void failure(const QString &message);
    void stopped();

private:
    QProcess process;
    QString directory;
    QString socketPath;
    QString cookiePath;
    QByteArray startupErrors;
    bool stopping = false;
};
