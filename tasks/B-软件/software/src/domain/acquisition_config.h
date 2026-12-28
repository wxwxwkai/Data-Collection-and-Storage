#pragma once

#include <QJsonObject>
#include <QString>

namespace pulselab::domain {

inline constexpr int kMinSamplingRateHz = 25;
inline constexpr int kMaxSamplingRateHz = 250;
inline constexpr int kDefaultSamplingRateHz = 100;
inline constexpr int kMinFilterWindowSamples = 3;
inline constexpr int kMaxFilterWindowSamples = 51;
inline constexpr int kDefaultFilterWindowSamples = 5;
inline constexpr int kMinHrWindowMs = 4000;
inline constexpr int kMaxHrWindowMs = 30000;
inline constexpr int kDefaultHrWindowMs = 8000;
inline constexpr int kMinHeartRateBpm = 30;
inline constexpr int kMaxHeartRateBpm = 240;
inline constexpr int kDefaultHrLowerBpm = 50;
inline constexpr int kDefaultHrUpperBpm = 180;

enum class FilterMethod {
    None,
    MovingAverage,
    MovingMedian
};

enum class ConfigError {
    None,
    SamplingRate,
    FilterMethod,
    FilterWindow,
    HrWindow,
    Calibration,
    HrRange
};

struct ConfigValidation {
    ConfigError error = ConfigError::None;
    QString message;
    bool ok() const { return error == ConfigError::None; }
};

struct AcquisitionConfig {
    int samplingRateHz = kDefaultSamplingRateHz;
    FilterMethod filterMethod = FilterMethod::MovingAverage;
    int filterWindowSamples = kDefaultFilterWindowSamples;
    int hrWindowMs = kDefaultHrWindowMs;
    int hrLowerBpm = kDefaultHrLowerBpm;
    int hrUpperBpm = kDefaultHrUpperBpm;
    int settleSeconds = 3;
    int checkSeconds = 10;
    int minSpan = 95;
    int rateTolerance = 2;
};

AcquisitionConfig defaultAcquisitionConfig();
ConfigValidation validateAcquisitionConfig(const AcquisitionConfig &config);
QString filterMethodKey(FilterMethod method);
bool filterMethodFromKey(const QString &key, FilterMethod *method);
QString filterMethodLabel(FilterMethod method);
QJsonObject filterParamsJson(const AcquisitionConfig &config);
QJsonObject heartRateParamsJson(const AcquisitionConfig &config);
bool configFromStoredParts(int samplingRateHz, const QString &filterMethod,
                           const QString &filterParamsJson, int hrWindowMs,
                           const QString &hrParamsJson, AcquisitionConfig *config,
                           QString *error = nullptr);

} // namespace pulselab::domain
