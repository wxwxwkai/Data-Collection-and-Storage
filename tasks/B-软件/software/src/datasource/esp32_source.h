#pragma once
#include "datasource/data_source.h"
#include <QElapsedTimer>
#include <QTimer>

namespace pulselab::datasource {
class Esp32Source final : public DataSource {
public:
    Esp32Source(QString port, int hz);
    ~Esp32Source() override;
    bool open(QString expected, QString *error);
    bool start() override;
    void stop() override;
    void pause() override;
    void resume() override;
    QString origin() const override { return QStringLiteral("REAL"); }
    QString inputMode() const override { return QStringLiteral("LIVE"); }
    QString sourceLabel() const override { return m_port + "/" + m_boot; }
    bool isSynthetic() const override { return false; }
    SourceState state() const override { return m_state; }
    QString firmware;
    QString error;
    static QByteArray encode(const QByteArray &body);
    static QList<QByteArray> decode(QByteArray line);
private:
    bool openPort(QString *why);
    bool sendWire(const QByteArray &wire);
    void closePort();
    bool transfer(const QByteArray &command, QList<QByteArray> &reply);
    bool readAvailable();
    bool halt();
    void pump();
    void fail(QString reason);
    void *handle = nullptr;
    QString m_port;
    int rate;
    QByteArray m_boot,buffer;
    QTimer poll;
    QElapsedTimer silence;
    SourceState m_state = SourceState::Stopped;
    quint32 id = 0;
    qint64 next = 0, anchor = 0, lastUs = -1;
    bool ownsStream = false;
};
}
