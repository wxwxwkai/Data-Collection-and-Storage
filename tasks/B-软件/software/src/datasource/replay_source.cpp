#include "datasource/replay_source.h"

#include "domain/acquisition_config.h"

#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

#include <algorithm>
#include <cmath>

namespace pulselab::datasource {
namespace {

bool readInteger(const QJsonValue &value, qint64 *result)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number
        || number < -9007199254740992.0 || number > 9007199254740992.0) {
        return false;
    }
    if (result) {
        *result = static_cast<qint64>(number);
    }
    return true;
}

std::unique_ptr<ReplaySource> failed(const QString &message, QString *error)
{
    if (error) {
        *error = message;
    }
    return nullptr;
}

} // namespace

ReplaySource::ReplaySource(QObject *parent)
    : DataSource(parent)
{
    m_timer.setInterval(10);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &ReplaySource::pump);
    qRegisterMetaType<SourceState>();
    qRegisterMetaType<DataBatch>();
}

ReplaySource::~ReplaySource()
{
    m_timer.stop();
}

std::unique_ptr<ReplaySource> ReplaySource::fromFile(const QString &path, QString *error,
                                                       QObject *parent)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return failed(QStringLiteral("无法读取回放文件：%1").arg(file.errorString()), error);
    }
    constexpr qint64 maximumBytes = 32 * 1024 * 1024;
    if (file.size() <= 0 || file.size() > maximumBytes) {
        return failed(QStringLiteral("回放文件为空或超过 32 MB 上限。"), error);
    }
    const QByteArray bytes = file.readAll();
    if (bytes.size() != file.size()) {
        return failed(QStringLiteral("回放文件未完整读取。"), error);
    }
    return fromJson(bytes, error, parent);
}

std::unique_ptr<ReplaySource> ReplaySource::fromJson(const QByteArray &json, QString *error,
                                                      QObject *parent)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        return failed(QStringLiteral("回放文件不是有效的 JSON 对象：%1")
                          .arg(parseError.errorString()), error);
    }
    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("format")).toString()
            != QStringLiteral("pulselab.synthetic-replay")
        || root.value(QStringLiteral("formatVersion")).toInt(-1) != 1) {
        return failed(QStringLiteral("回放格式须为 pulselab.synthetic-replay v1。"), error);
    }
    if (root.value(QStringLiteral("origin")).toString() != QStringLiteral("SIMULATED")
        || root.value(QStringLiteral("synthetic")).toBool(false) != true) {
        return failed(QStringLiteral("步骤05仅支持 origin=SIMULATED 且 synthetic=true 的合成回放。"),
                      error);
    }
    const QJsonValue rateValue = root.value(QStringLiteral("sampling_rate_hz"));
    qint64 rate = 0;
    if (!readInteger(rateValue, &rate)
        || rate < domain::kMinSamplingRateHz || rate > domain::kMaxSamplingRateHz) {
        return failed(QStringLiteral("回放采样率须为 %1–%2 Hz 的整数。")
                          .arg(domain::kMinSamplingRateHz).arg(domain::kMaxSamplingRateHz), error);
    }
    const QString scenario = root.value(QStringLiteral("scenario")).toString().trimmed();
    if (scenario.isEmpty() || scenario.size() > 48) {
        return failed(QStringLiteral("回放缺少合法的 scenario 标识。"), error);
    }
    const QJsonValue samplesValue = root.value(QStringLiteral("samples"));
    if (!samplesValue.isArray() || samplesValue.toArray().isEmpty()
        || samplesValue.toArray().size() > 1000000) {
        return failed(QStringLiteral("回放 samples 须为非空数组，且不超过 1,000,000 条。"), error);
    }

    auto result = std::unique_ptr<ReplaySource>(new ReplaySource(parent));
    result->m_samplingRateHz = static_cast<int>(rate);
    result->m_scenarioKey = scenario;
    const QString displayName = root.value(QStringLiteral("display_name")).toString().trimmed();
    result->m_sourceLabel = QStringLiteral("SIMULATED · 合成回放 · %1")
                                .arg(displayName.isEmpty() ? scenario : displayName);

    qint64 previousSequence = -1;
    qint64 previousOffset = -1;
    const QJsonArray samples = samplesValue.toArray();
    result->m_samples.reserve(samples.size());
    for (int index = 0; index < samples.size(); ++index) {
        if (!samples.at(index).isObject()) {
            return failed(QStringLiteral("samples[%1] 不是对象。").arg(index), error);
        }
        const QJsonObject item = samples.at(index).toObject();
        qint64 sequence = 0;
        qint64 offset = 0;
        qint64 raw = 0;
        if (!readInteger(item.value(QStringLiteral("seq")), &sequence) || sequence < 0
            || !readInteger(item.value(QStringLiteral("offset_ms")), &offset) || offset < 0
            || !readInteger(item.value(QStringLiteral("raw_adc")), &raw)
            || raw < 0 || raw > 4095 || item.value(QStringLiteral("raw_adc")).toDouble() != raw) {
            return failed(QStringLiteral("samples[%1] 的 seq、offset_ms 或 raw_adc 非法。").arg(index),
                          error);
        }
        if (sequence <= previousSequence) {
            return failed(QStringLiteral("samples[%1] 的 seq 必须严格递增且唯一。").arg(index), error);
        }
        if (offset <= previousOffset) {
            return failed(QStringLiteral("samples[%1] 的 offset_ms 必须严格递增。").arg(index), error);
        }
        const QString status = item.value(QStringLiteral("device_status")).toString();
        if (status.isEmpty()) {
            return failed(QStringLiteral("samples[%1] 缺少 device_status。").arg(index), error);
        }
        previousSequence = sequence;
        previousOffset = offset;
        result->m_samples.append({sequence, offset, raw, status});
    }

    qint64 previousGapEndOffset = -1;
    qint64 previousGapEndSeq = -1;
    const QJsonValue gapsValue = root.value(QStringLiteral("gaps"));
    if (!gapsValue.isUndefined() && !gapsValue.isArray()) {
        return failed(QStringLiteral("回放 gaps 须为数组。"), error);
    }
    const QJsonArray gaps = gapsValue.toArray();
    for (int index = 0; index < gaps.size(); ++index) {
        if (!gaps.at(index).isObject()) {
            return failed(QStringLiteral("gaps[%1] 不是对象。").arg(index), error);
        }
        const QJsonObject item = gaps.at(index).toObject();
        qint64 from = 0;
        qint64 to = 0;
        qint64 start = 0;
        qint64 end = 0;
        if (!readInteger(item.value(QStringLiteral("missing_from_seq")), &from)
            || !readInteger(item.value(QStringLiteral("missing_to_seq")), &to)
            || !readInteger(item.value(QStringLiteral("start_offset_ms")), &start)
            || !readInteger(item.value(QStringLiteral("end_offset_ms")), &end)
            || from < 0 || to < from || start < 0 || end < start
            || start <= previousGapEndOffset || from <= previousGapEndSeq) {
            return failed(QStringLiteral("gaps[%1] 的序号或偏移范围非法。").arg(index), error);
        }
        const auto firstSampleInGap = std::lower_bound(
            result->m_samples.cbegin(), result->m_samples.cend(), from,
            [](const ReplaySample &sample, qint64 sequence) {
                return sample.sequence < sequence;
            });
        if (firstSampleInGap != result->m_samples.cend()
            && firstSampleInGap->sequence <= to) {
            return failed(QStringLiteral("gaps[%1] 与已存在样本序号重叠。").arg(index), error);
        }
        previousGapEndOffset = end;
        previousGapEndSeq = to;
        result->m_gaps.append({from, to, start, end});
    }
    return result;
}

QString ReplaySource::origin() const
{
    return QStringLiteral("SIMULATED");
}

QString ReplaySource::inputMode() const
{
    return QStringLiteral("REPLAY");
}

QString ReplaySource::sourceLabel() const
{
    return m_sourceLabel;
}

bool ReplaySource::isSynthetic() const
{
    return true;
}

SourceState ReplaySource::state() const
{
    return m_state;
}

bool ReplaySource::start()
{
    if (m_state == SourceState::Running || m_state == SourceState::Paused) {
        return false;
    }
    m_accumulatedActiveNs = 0;
    m_nextSample = 0;
    m_nextGap = 0;
    m_batchIndex = 0;
    m_startedAtUtcMs = QDateTime::currentMSecsSinceEpoch();
    m_elapsed.start();
    m_timer.start();
    setState(SourceState::Running, QStringLiteral("合成回放已开始 · SIMULATED"));
    pump();
    return true;
}

void ReplaySource::pause()
{
    if (m_state != SourceState::Running) {
        return;
    }
    m_accumulatedActiveNs += m_elapsed.nsecsElapsed();
    m_timer.stop();
    setState(SourceState::Paused, QStringLiteral("合成回放已暂停"));
}

void ReplaySource::resume()
{
    if (m_state != SourceState::Paused) {
        return;
    }
    m_elapsed.start();
    m_timer.start();
    setState(SourceState::Running, QStringLiteral("合成回放已继续"));
    pump();
}

void ReplaySource::stop()
{
    if (m_state == SourceState::Stopped) {
        return;
    }
    if (m_state == SourceState::Running) {
        m_accumulatedActiveNs += m_elapsed.nsecsElapsed();
    }
    m_timer.stop();
    setState(SourceState::Stopped, QStringLiteral("合成回放已停止"));
}

void ReplaySource::pump()
{
    if (m_state != SourceState::Running) {
        return;
    }
    const qint64 activeNs = m_accumulatedActiveNs + m_elapsed.nsecsElapsed();
    const qint64 elapsedMs = activeNs / 1000000LL;

    DataBatch batch;
    batch.origin = origin();
    batch.inputMode = inputMode();
    batch.sourceLabel = m_sourceLabel;
    batch.scenarioKey = m_scenarioKey;
    batch.synthetic = true;
    batch.samplingRateHz = m_samplingRateHz;
    batch.batchIndex = m_batchIndex;

    while (m_nextSample < m_samples.size()
           && m_samples.at(m_nextSample).offsetMs <= elapsedMs) {
        const ReplaySample &sample = m_samples.at(m_nextSample);
        batch.samples.append({
            sample.sequence,
            m_startedAtUtcMs + sample.offsetMs,
            sample.rawAdc,
            sample.status
        });
        ++m_nextSample;
    }
    while (m_nextGap < m_gaps.size() && m_gaps.at(m_nextGap).endOffsetMs <= elapsedMs) {
        const ReplayGap &gap = m_gaps.at(m_nextGap);
        batch.gaps.append({
            gap.missingFromSeq,
            gap.missingToSeq,
            m_startedAtUtcMs + gap.startOffsetMs,
            m_startedAtUtcMs + gap.endOffsetMs
        });
        ++m_nextGap;
    }

    if (!batch.samples.isEmpty() || !batch.gaps.isEmpty()) {
        ++m_batchIndex;
        emit batchGenerated(batch);
    }
    if (m_state == SourceState::Running && m_nextSample >= m_samples.size()
        && m_nextGap >= m_gaps.size()) {
        m_timer.stop();
        setState(SourceState::Finished, QStringLiteral("合成回放已完成 · 仍为 SIMULATED 数据"));
    }
}

void ReplaySource::setState(SourceState state, const QString &reason)
{
    if (m_state == state) {
        return;
    }
    m_state = state;
    emit stateChanged(state, reason);
}

} // namespace pulselab::datasource
