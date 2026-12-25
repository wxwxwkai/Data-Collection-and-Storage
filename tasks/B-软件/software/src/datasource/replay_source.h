#pragma once

#include "datasource/data_source.h"

#include <QByteArray>
#include <QElapsedTimer>
#include <QTimer>

#include <memory>

namespace pulselab::datasource {

// Replays only recorded *synthetic* data in this step. It never relabels a
// replay as a real measurement and never talks to hardware.
class ReplaySource final : public DataSource {
    Q_OBJECT
public:
    static std::unique_ptr<ReplaySource> fromFile(const QString &path,
                                                  QString *error = nullptr,
                                                  QObject *parent = nullptr);
    static std::unique_ptr<ReplaySource> fromJson(const QByteArray &json,
                                                 QString *error = nullptr,
                                                 QObject *parent = nullptr);
    ~ReplaySource() override;

    QString origin() const override;
    QString inputMode() const override;
    QString sourceLabel() const override;
    bool isSynthetic() const override;
    SourceState state() const override;

    bool start() override;
    void pause() override;
    void resume() override;
    void stop() override;

    int samplingRateHz() const { return m_samplingRateHz; }
    int totalSamples() const { return m_samples.size(); }
    int emittedSamples() const { return m_nextSample; }
    int totalGaps() const { return m_gaps.size(); }
    QString scenarioKey() const { return m_scenarioKey; }

private:
    struct ReplaySample {
        qint64 sequence = 0;
        qint64 offsetMs = 0;
        qint64 rawAdc = 0;
        QString status;
    };
    struct ReplayGap {
        qint64 missingFromSeq = 0;
        qint64 missingToSeq = 0;
        qint64 startOffsetMs = 0;
        qint64 endOffsetMs = 0;
    };

    explicit ReplaySource(QObject *parent = nullptr);
    void pump();
    void setState(SourceState state, const QString &reason);

    int m_samplingRateHz = 0;
    QString m_scenarioKey;
    QString m_sourceLabel;
    QVector<ReplaySample> m_samples;
    QVector<ReplayGap> m_gaps;
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    qint64 m_accumulatedActiveNs = 0;
    qint64 m_startedAtUtcMs = 0;
    quint64 m_batchIndex = 0;
    int m_nextSample = 0;
    int m_nextGap = 0;
    SourceState m_state = SourceState::Stopped;

    friend class ReplaySourceParser;
};

} // namespace pulselab::datasource
