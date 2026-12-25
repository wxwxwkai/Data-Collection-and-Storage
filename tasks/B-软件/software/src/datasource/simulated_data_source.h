#pragma once

#include "datasource/data_source.h"

#include <QElapsedTimer>
#include <QTimer>

namespace pulselab::datasource {

enum class SimulationScenario {
    NormalRest,
    NormalFast,
    PoorContact,
    Noisy,
    NoSignal,
    Dropouts
};

QString scenarioKey(SimulationScenario scenario);
QString scenarioLabel(SimulationScenario scenario);
QVector<SimulationScenario> allScenarios();

struct SimulationOptions {
    int samplingRateHz = 100;
    quint64 seed = 20261225ULL;
    SimulationScenario scenario = SimulationScenario::NormalRest;
    // Zero means wall-clock start at start(). A positive value is useful for
    // deliberately reproducible tests.
    qint64 startUtcMs = 0;
};

// Deterministic, explicitly synthetic ADC generator. No serial port, network,
// real sensor or real subject is accessed.
class SimulatedDataSource final : public DataSource {
    Q_OBJECT
public:
    explicit SimulatedDataSource(const SimulationOptions &options, QObject *parent = nullptr);
    ~SimulatedDataSource() override;

    QString origin() const override;
    QString inputMode() const override;
    QString sourceLabel() const override;
    bool isSynthetic() const override;
    SourceState state() const override;

    bool start() override;
    void pause() override;
    void resume() override;
    void stop() override;

    const SimulationOptions &options() const { return m_options; }
    qint64 generatedSampleCount() const { return m_nextSeq - m_gapSampleCount; }
    int generatedGapSampleCount() const { return m_gapSampleCount; }
    qint64 nextSequence() const { return m_nextSeq; }

    // Pure value function used by the timer and exposed for cross-run
    // reproducibility checks. isGap is set when this sequence is dropped.
    int sampleValue(qint64 sequence, bool *isGap = nullptr) const;

private:
    void pump();
    void setState(SourceState state, const QString &reason);
    DataBatch makeBatch(qint64 firstSequence, int count);

    SimulationOptions m_options;
    QTimer m_timer;
    QElapsedTimer m_elapsed;
    qint64 m_accumulatedActiveNs = 0;
    qint64 m_nextSeq = 0;
    qint64 m_gapSampleCount = 0;
    qint64 m_startedAtUtcMs = 0;
    quint64 m_batchIndex = 0;
    SourceState m_state = SourceState::Stopped;
};

} // namespace pulselab::datasource
