#include "datasource/simulated_data_source.h"

#include <QDateTime>

#include <algorithm>
#include <cmath>

namespace pulselab::datasource {
namespace {

constexpr double kTwoPi = 6.28318530717958647692;

quint64 mix64(quint64 value)
{
    quint64 z = value + 0x9e3779b97f4a7c15ULL;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

double unitNoise(quint64 seed, qint64 sequence, quint64 channel, int draw)
{
    const quint64 key = seed ^ (static_cast<quint64>(sequence) * 0xd1b54a32d192ed03ULL)
                        ^ (channel * 0x94d049bb133111ebULL)
                        ^ (static_cast<quint64>(draw) * 0xbf58476d1ce4e5b9ULL);
    return static_cast<double>((mix64(key) >> 11) & ((1ULL << 53) - 1ULL))
           / 9007199254740992.0;
}

struct WaveProfile {
    double bpm;
    double baseline;
    double amplitude;
    double noiseStd;
    double drift;
    double contactDepth;
};

WaveProfile profileFor(SimulationScenario scenario)
{
    switch (scenario) {
    case SimulationScenario::NormalRest:
        return {72.0, 1860.0, 640.0, 12.0, 6.0, 0.0};
    case SimulationScenario::NormalFast:
        return {112.0, 1880.0, 560.0, 12.0, 6.0, 0.0};
    case SimulationScenario::PoorContact:
        return {74.0, 1750.0, 145.0, 65.0, 85.0, 0.62};
    case SimulationScenario::Noisy:
        return {78.0, 1880.0, 580.0, 190.0, 14.0, 0.0};
    case SimulationScenario::NoSignal:
        return {72.0, 2048.0, 0.0, 3.0, 0.0, 0.0};
    case SimulationScenario::Dropouts:
        return {72.0, 1860.0, 640.0, 12.0, 6.0, 0.0};
    }
    return {72.0, 1860.0, 640.0, 12.0, 6.0, 0.0};
}

} // namespace

QString scenarioKey(SimulationScenario scenario)
{
    switch (scenario) {
    case SimulationScenario::NormalRest:
        return QStringLiteral("NORMAL_REST");
    case SimulationScenario::NormalFast:
        return QStringLiteral("NORMAL_FAST");
    case SimulationScenario::PoorContact:
        return QStringLiteral("POOR_CONTACT");
    case SimulationScenario::Noisy:
        return QStringLiteral("NOISY");
    case SimulationScenario::NoSignal:
        return QStringLiteral("NO_SIGNAL");
    case SimulationScenario::Dropouts:
        return QStringLiteral("DROPOUTS");
    }
    return {};
}

QString scenarioLabel(SimulationScenario scenario)
{
    switch (scenario) {
    case SimulationScenario::NormalRest:
        return QStringLiteral("正常脉搏 · 静息");
    case SimulationScenario::NormalFast:
        return QStringLiteral("不同心率 · 较快");
    case SimulationScenario::PoorContact:
        return QStringLiteral("接触不良");
    case SimulationScenario::Noisy:
        return QStringLiteral("高噪声");
    case SimulationScenario::NoSignal:
        return QStringLiteral("无信号");
    case SimulationScenario::Dropouts:
        return QStringLiteral("波形缺段");
    }
    return {};
}

QVector<SimulationScenario> allScenarios()
{
    return {
        SimulationScenario::NormalRest,
        SimulationScenario::NormalFast,
        SimulationScenario::PoorContact,
        SimulationScenario::Noisy,
        SimulationScenario::NoSignal,
        SimulationScenario::Dropouts
    };
}

SimulatedDataSource::SimulatedDataSource(const SimulationOptions &options, QObject *parent)
    : DataSource(parent)
    , m_options(options)
{
    m_timer.setInterval(10);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &SimulatedDataSource::pump);
    qRegisterMetaType<SourceState>();
    qRegisterMetaType<DataBatch>();
}

SimulatedDataSource::~SimulatedDataSource()
{
    m_timer.stop();
}

QString SimulatedDataSource::origin() const
{
    return QStringLiteral("SIMULATED");
}

QString SimulatedDataSource::inputMode() const
{
    return QStringLiteral("GENERATED");
}

QString SimulatedDataSource::sourceLabel() const
{
    return QStringLiteral("SIMULATED · %1").arg(scenarioLabel(m_options.scenario));
}

bool SimulatedDataSource::isSynthetic() const
{
    return true;
}

SourceState SimulatedDataSource::state() const
{
    return m_state;
}

int SimulatedDataSource::sampleValue(qint64 sequence, bool *isGap) const
{
    if (isGap) {
        *isGap = false;
    }
    if (m_options.scenario == SimulationScenario::Dropouts) {
        const qint64 cycle = std::max<qint64>(1, m_options.samplingRateHz * 8LL);
        const qint64 gapStart = (cycle * 62) / 100;
        const qint64 gapLength = std::max<qint64>(1, m_options.samplingRateHz / 5LL);
        const qint64 position = sequence % cycle;
        if (position >= gapStart && position < gapStart + gapLength) {
            if (isGap) {
                *isGap = true;
            }
            return 0;
        }
    }

    const WaveProfile profile = profileFor(m_options.scenario);
    const double seconds = static_cast<double>(sequence) / m_options.samplingRateHz;
    const double phase = std::fmod(seconds * profile.bpm / 60.0, 1.0);
    const double systole = std::exp(-0.5 * std::pow((phase - 0.18) / 0.045, 2.0));
    const double diastole = 0.42 * std::exp(-0.5 * std::pow((phase - 0.43) / 0.095, 2.0));
    const double notch = -0.12 * std::exp(-0.5 * std::pow((phase - 0.68) / 0.10, 2.0));
    double pulse = systole + diastole + notch;
    if (m_options.scenario == SimulationScenario::PoorContact) {
        const double contact = 0.5 + 0.5 * std::sin(kTwoPi * seconds * 0.83);
        pulse *= 1.0 - profile.contactDepth * contact;
    }

    const double drift = profile.drift * std::sin(kTwoPi * seconds * 0.37);
    double noise = 0.0;
    for (int draw = 0; draw < 4; ++draw) {
        noise += unitNoise(m_options.seed, sequence, 1, draw);
    }
    noise = (noise - 2.0) * 1.7320508075688772 * profile.noiseStd;
    const double value = profile.baseline + profile.amplitude * pulse + drift + noise;
    return static_cast<int>(std::clamp<qint64>(std::llround(value), 0, 4095));
}

bool SimulatedDataSource::start()
{
    if (m_state == SourceState::Running || m_state == SourceState::Paused) {
        return false;
    }
    m_accumulatedActiveNs = 0;
    m_nextSeq = 0;
    m_gapSampleCount = 0;
    m_batchIndex = 0;
    m_startedAtUtcMs = m_options.startUtcMs > 0 ? m_options.startUtcMs
                                                : QDateTime::currentMSecsSinceEpoch();
    m_elapsed.start();
    m_timer.start();
    setState(SourceState::Running, QStringLiteral("模拟采集已开始 · SIMULATED"));
    pump();
    return true;
}

void SimulatedDataSource::pause()
{
    if (m_state != SourceState::Running) {
        return;
    }
    m_accumulatedActiveNs += m_elapsed.nsecsElapsed();
    m_timer.stop();
    setState(SourceState::Paused, QStringLiteral("模拟采集已暂停"));
}

void SimulatedDataSource::resume()
{
    if (m_state != SourceState::Paused) {
        return;
    }
    m_elapsed.start();
    m_timer.start();
    setState(SourceState::Running, QStringLiteral("模拟采集已继续"));
    pump();
}

void SimulatedDataSource::stop()
{
    if (m_state == SourceState::Stopped) {
        return;
    }
    if (m_state == SourceState::Running) {
        m_accumulatedActiveNs += m_elapsed.nsecsElapsed();
    }
    m_timer.stop();
    setState(SourceState::Stopped, QStringLiteral("模拟采集已停止"));
}

void SimulatedDataSource::pump()
{
    if (m_state != SourceState::Running) {
        return;
    }
    const qint64 activeNs = m_accumulatedActiveNs + m_elapsed.nsecsElapsed();
    const qint64 dueCount = (activeNs * m_options.samplingRateHz) / 1000000000LL + 1;
    if (dueCount <= m_nextSeq) {
        return;
    }
    const qint64 count = dueCount - m_nextSeq;
    if (count > 100000) {
        setState(SourceState::Error, QStringLiteral("模拟批次超出安全上限。"));
        m_timer.stop();
        emit sourceError(QStringLiteral("模拟采样批次过大，已暂停以避免界面阻塞。"));
        return;
    }
    const DataBatch batch = makeBatch(m_nextSeq, static_cast<int>(count));
    m_nextSeq = dueCount;
    emit batchGenerated(batch);
}

DataBatch SimulatedDataSource::makeBatch(qint64 firstSequence, int count)
{
    DataBatch batch;
    batch.origin = origin();
    batch.inputMode = inputMode();
    batch.sourceLabel = sourceLabel();
    batch.scenarioKey = scenarioKey(m_options.scenario);
    batch.synthetic = true;
    batch.samplingRateHz = m_options.samplingRateHz;
    batch.batchIndex = m_batchIndex++;
    for (int index = 0; index < count; ++index) {
        const qint64 sequence = firstSequence + index;
        const qint64 sampledAt = m_startedAtUtcMs + (sequence * 1000LL) / m_options.samplingRateHz;
        bool isGap = false;
        const int raw = sampleValue(sequence, &isGap);
        if (isGap) {
            ++m_gapSampleCount;
            if (!batch.gaps.isEmpty() && batch.gaps.last().missingToSeq + 1 == sequence) {
                batch.gaps.last().missingToSeq = sequence;
                batch.gaps.last().endedAtUtcMs = sampledAt;
            } else {
                batch.gaps.append({sequence, sequence, sampledAt, sampledAt});
            }
            continue;
        }
        batch.samples.append({
            sequence,
            sampledAt,
            raw,
            QStringLiteral("SIMULATED_%1").arg(scenarioKey(m_options.scenario))
        });
    }
    return batch;
}

void SimulatedDataSource::setState(SourceState state, const QString &reason)
{
    if (m_state == state) {
        return;
    }
    m_state = state;
    emit stateChanged(state, reason);
}

} // namespace pulselab::datasource
