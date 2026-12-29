#pragma once

#include "domain/acquisition_config.h"

#include <QString>
#include <QVector>

#include <cstdint>
#include <deque>
#include <optional>

namespace pulselab::processing {

// Version of the pure C++ processing contract and reference algorithms. A
// persisted result carries this exact string; changing thresholds or formulas
// requires a new version instead of silently reinterpreting old results.
inline constexpr char kLiveAlgorithmVersion[] = "PulseLab.PPG.Live/1.2.0";
inline constexpr char kSignalAlgorithmVersion[] = "PulseLab.PPG.Reference/1.0.0";

// Plain ADC sample for the processing layer. The UI/service adapter copies
// rawAdc without scaling or replacing it. contactGood is the source/device's
// explicit contact indication; all waveform checks are derived from rawAdc.
struct AdcSample {
    qint64 sourceSeq = 0;
    qint64 sampledAtUtcMs = 0;
    qint64 rawAdc = 0;
    bool contactGood = true;
};

// Immutable identity of the saved configuration used to build a processor.
struct ProcessingContext {
    qint64 configSnapshotId = 0;
    qint64 configVersionNo = 0;
    domain::AcquisitionConfig config;
    bool liveChecks = false;
};

enum class SignalIssue {
    None,
    Collecting,
    DataGap,
    ContactLost,
    Saturation,
    NoSignal,
    WeakSignal,
    ExcessiveNoise,
    FewBeats,
    IrregularRhythm,
    RateOutOfBounds,
    LowQuality
};

QString signalIssueKey(SignalIssue issue);
QString signalIssueLabel(SignalIssue issue);

enum class QualityLevel {
    Unknown,
    Good,
    Fair,
    Poor,
    Unacceptable
};

QString qualityLevelKey(QualityLevel level);
QString qualityLevelLabel(QualityLevel level);

// score is 0..100. acRms, noiseRatio and rhythmConsistency are diagnostic
// numbers from the same trailing analysis window as the attached reading.
struct SignalQuality {
    double score = 0.0;
    QualityLevel level = QualityLevel::Unknown;
    QVector<SignalIssue> issues;
    QString message;
    double acRms = 0.0;
    double noiseRatio = 0.0;
    double rhythmConsistency = 0.0;
    int detectedBeats = 0;
    int intervalCount = 0;

    bool acceptable() const
    {
        return level == QualityLevel::Good || level == QualityLevel::Fair;
    }
};

enum class HeartRateStatus {
    Calculating,
    Valid,
    Invalid
};

QString heartRateStatusKey(HeartRateStatus status);
QString heartRateStatusLabel(HeartRateStatus status);

struct HeartRateReading {
    HeartRateStatus status = HeartRateStatus::Calculating;
    // A number exists only for Valid. No default/placeholder BPM is emitted.
    std::optional<double> bpm;
    SignalIssue issue = SignalIssue::Collecting;
    QString message;
    int intervalCount = 0;
};

// Inclusive source range used for a computation. sourceSeq values locate the
// original samples in the source stream; sampledAt values are copied unchanged.
// Gaps are never interpolated, so a current analysis window is contiguous.
struct RawWindowRef {
    qint64 firstSourceSeq = 0;
    qint64 lastSourceSeq = 0;
    qint64 firstSampledAtUtcMs = 0;
    qint64 lastSampledAtUtcMs = 0;
    int sampleCount = 0;

    bool isValid() const { return sampleCount > 0; }
};

struct ProcessingResult {
    bool resetWindow = false;
    int transientMs = 0;
    quint64 resultIndex = 0;
    qint64 sourceSeq = 0;
    qint64 sampledAtUtcMs = 0;
    qint64 rawAdc = 0;
    double filteredAdc = 0.0;
    SignalQuality quality;
    HeartRateReading heartRate;
    RawWindowRef filterWindow;
    RawWindowRef analysisWindow;
    QString algorithmVersion;
    qint64 configSnapshotId = 0;
    qint64 configVersionNo = 0;
    domain::AcquisitionConfig config;
};

// Stateful, single-thread-confined reference processor. Each call consumes one
// raw sample and returns a result containing the causal filter value, quality
// analysis and heart-rate reading for that same trailing window.
//
// MovingAverage / MovingMedian use only the current and earlier samples.
// Heart rate becomes Calculating before the configured window is full, Valid
// only for an acceptable periodic signal inside the configured BPM bounds,
// and Invalid with a reason otherwise. A sequence/time discontinuity or noteGap
// discards partial history; the next valid number requires a full new window.
class SignalProcessor {
public:
    static std::optional<SignalProcessor> create(const ProcessingContext &context,
                                                 QString *error = nullptr);

    SignalProcessor(SignalProcessor &&) noexcept = default;
    SignalProcessor &operator=(SignalProcessor &&) noexcept = default;
    SignalProcessor(const SignalProcessor &) = delete;
    SignalProcessor &operator=(const SignalProcessor &) = delete;

    ProcessingResult processSample(const AdcSample &sample);

    // Call when the source reports a missing segment. No zero/interpolated
    // sample is inserted; partial history is discarded. Calling it more than
    // once before the next sample is harmless.
    void noteGap();

    // Restarts from an empty stream while keeping the same frozen context.
    void reset();

    const ProcessingContext &context() const { return m_context; }
    int windowSampleCount() const { return m_windowSamples; }
    int filterWindowSampleCount() const { return m_filterSamples; }
    RawWindowRef currentFilterWindow() const;
    RawWindowRef currentAnalysisWindow() const;

private:
    struct FilteredSample {
        AdcSample input;
        double filtered = 0.0;
        bool artifact = false;
    };

    SignalProcessor(const ProcessingContext &context, int filterSamples, int windowSamples);

    ProcessingResult processContiguous(const AdcSample &sample);
    void discardPartialHistory();
    double filter(const AdcSample &sample);
    HeartRateReading evaluate(SignalQuality *quality) const;

    static RawWindowRef makeWindow(const std::deque<AdcSample> &samples);
    static RawWindowRef makeWindow(const std::deque<FilteredSample> &samples);

    struct LiveGuard {
        std::deque<int> raw;
        std::deque<double> smooth;
        int flat = 0;
        bool armed = true;
        qint64 lastPeak = -1;
        qint64 interval = 0;
    } m_guard;
    QString checkLive(const AdcSample &sample, SignalIssue &issue);
    ProcessingContext m_context;
    int m_filterSamples = 1;
    int m_windowSamples = 0;
    bool m_liveReady = false;
    int m_consecutiveBad = 0;
    int m_artifactTail = 0;
    std::deque<AdcSample> m_filterHistory;
    std::deque<FilteredSample> m_analysisHistory;
    AdcSample m_previous;
    bool m_hasPrevious = false;
    bool m_recoveringGap = false;
    quint64 m_nextResultIndex = 0;
};

} // namespace pulselab::processing
