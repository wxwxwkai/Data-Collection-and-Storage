#include "domain/acquisition_config.h"

#include <QJsonDocument>
#include <QJsonParseError>

#include <cmath>
#include <limits>

namespace pulselab::domain {
namespace {

bool readStoredInt(const QJsonValue &value, int *result)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    if (!std::isfinite(number) || std::floor(number) != number
        || number < static_cast<double>(std::numeric_limits<int>::min())
        || number > static_cast<double>(std::numeric_limits<int>::max())) {
        return false;
    }
    if (result) {
        *result = static_cast<int>(number);
    }
    return true;
}

bool readExactInt(const QJsonObject &object, const QString &key, int expected)
{
    int actual = 0;
    return readStoredInt(object.value(key), &actual) && actual == expected;
}

} // namespace

AcquisitionConfig defaultAcquisitionConfig()
{
    return AcquisitionConfig{};
}

QString filterMethodKey(FilterMethod method)
{
    switch (method) {
    case FilterMethod::None:
        return QStringLiteral("NONE");
    case FilterMethod::MovingAverage:
        return QStringLiteral("MOVING_AVERAGE");
    case FilterMethod::MovingMedian:
        return QStringLiteral("MOVING_MEDIAN");
    }
    return {};
}

bool filterMethodFromKey(const QString &key, FilterMethod *method)
{
    if (key == QStringLiteral("NONE")) {
        if (method) {
            *method = FilterMethod::None;
        }
        return true;
    }
    if (key == QStringLiteral("MOVING_AVERAGE")) {
        if (method) {
            *method = FilterMethod::MovingAverage;
        }
        return true;
    }
    if (key == QStringLiteral("MOVING_MEDIAN")) {
        if (method) {
            *method = FilterMethod::MovingMedian;
        }
        return true;
    }
    return false;
}

QString filterMethodLabel(FilterMethod method)
{
    switch (method) {
    case FilterMethod::None:
        return QStringLiteral("不滤波");
    case FilterMethod::MovingAverage:
        return QStringLiteral("移动平均");
    case FilterMethod::MovingMedian:
        return QStringLiteral("移动中值");
    }
    return {};
}

QJsonObject filterParamsJson(const AcquisitionConfig &config)
{
    if (config.filterMethod == FilterMethod::None) {
        return QJsonObject{{QStringLiteral("window_samples"), 1}};
    }
    return QJsonObject{{QStringLiteral("window_samples"), config.filterWindowSamples}};
}

QJsonObject heartRateParamsJson(const AcquisitionConfig &config)
{

    return QJsonObject{
        {QStringLiteral("min_bpm"), config.hrLowerBpm},
        {QStringLiteral("max_bpm"), config.hrUpperBpm},
        {"calibration",QJsonObject{{"settle_s",config.settleSeconds},{"check_s",config.checkSeconds},
                                    {"min_span",config.minSpan},{"rate_error_pct",config.rateTolerance}}}
    };
}

ConfigValidation validateAcquisitionConfig(const AcquisitionConfig &config)
{
    if (config.samplingRateHz < kMinSamplingRateHz
        || config.samplingRateHz > kMaxSamplingRateHz) {
        return {ConfigError::SamplingRate,
                QStringLiteral("采样率须在 %1–%2 Hz 之间。")
                    .arg(kMinSamplingRateHz).arg(kMaxSamplingRateHz)};
    }
    if (filterMethodKey(config.filterMethod).isEmpty()) {
        return {ConfigError::FilterMethod, QStringLiteral("请选择受支持的滤波方法。")};
    }
    if (config.filterMethod == FilterMethod::None) {
        if (config.filterWindowSamples != 1) {
            return {ConfigError::FilterWindow,
                    QStringLiteral("不滤波时窗口长度必须为 1。")};
        }
    } else if (config.filterWindowSamples < kMinFilterWindowSamples
               || config.filterWindowSamples > kMaxFilterWindowSamples
               || config.filterWindowSamples % 2 == 0) {
        return {ConfigError::FilterWindow,
                QStringLiteral("移动平均/中值的窗口须为 %1–%2 的奇数。")
                    .arg(kMinFilterWindowSamples).arg(kMaxFilterWindowSamples)};
    }
    if (config.settleSeconds < 1 || config.settleSeconds > 10 || config.checkSeconds < 5
        || config.checkSeconds > 30 || config.minSpan < 20 || config.minSpan > 2048
        || config.rateTolerance < 1 || config.rateTolerance > 5)
        return {ConfigError::Calibration, QStringLiteral("校准参数超出允许范围。")};
    if (config.hrWindowMs < kMinHrWindowMs || config.hrWindowMs > kMaxHrWindowMs) {
        return {ConfigError::HrWindow,
                QStringLiteral("心率计算时间窗须在 %1–%2 ms 之间。")
                    .arg(kMinHrWindowMs).arg(kMaxHrWindowMs)};
    }
    if (config.hrLowerBpm < kMinHeartRateBpm
        || config.hrUpperBpm > kMaxHeartRateBpm
        || config.hrUpperBpm - config.hrLowerBpm < 20) {
        return {ConfigError::HrRange,
                QStringLiteral("心率边界须在 %1–%2 bpm 内，且上下限至少相差 20 bpm。")
                    .arg(kMinHeartRateBpm).arg(kMaxHeartRateBpm)};
    }
    return {};
}

bool configFromStoredParts(int samplingRateHz, const QString &filterMethod,
                           const QString &filterParamsJson, int hrWindowMs,
                           const QString &hrParamsJson, AcquisitionConfig *config,
                           QString *error)
{
    auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    if (!config) {
        return fail(QStringLiteral("配置输出指针为空。"));
    }

    AcquisitionConfig parsed;
    parsed.samplingRateHz = samplingRateHz;
    parsed.hrWindowMs = hrWindowMs;
    if (!filterMethodFromKey(filterMethod, &parsed.filterMethod)) {
        return fail(QStringLiteral("未知的滤波方法：%1。").arg(filterMethod));
    }

    QJsonParseError filterError;
    const QJsonDocument filterDocument = QJsonDocument::fromJson(filterParamsJson.toUtf8(), &filterError);
    if (filterError.error != QJsonParseError::NoError || !filterDocument.isObject()) {
        return fail(QStringLiteral("滤波参数不是有效的 JSON 对象。"));
    }
    const QJsonObject filterObject = filterDocument.object();
    if (!readStoredInt(filterObject.value(QStringLiteral("window_samples")),
                       &parsed.filterWindowSamples)) {
        return fail(QStringLiteral("滤波参数缺少整数 window_samples。"));
    }
    if (filterObject.size() != 1) {
        return fail(QStringLiteral("滤波参数包含未识别的字段。"));
    }

    QJsonParseError hrError;
    const QJsonDocument hrDocument = QJsonDocument::fromJson(hrParamsJson.toUtf8(), &hrError);
    if (hrError.error != QJsonParseError::NoError || !hrDocument.isObject()) {
        return fail(QStringLiteral("心率参数不是有效的 JSON 对象。"));
    }
    auto hrObject = hrDocument.object();
    // 历史快照只有脉率上下限。新快照同时保存实板信号检查参数。
    if (hrObject.contains("calibration")) {
        const auto c=hrObject.take("calibration").toObject();
        if (c.size()!=4 || !readStoredInt(c.value("settle_s"),&parsed.settleSeconds)
            || !readStoredInt(c.value("check_s"),&parsed.checkSeconds)
            || !readStoredInt(c.value("min_span"),&parsed.minSpan)
            || !readStoredInt(c.value("rate_error_pct"),&parsed.rateTolerance))
            return fail("校准参数不完整或格式错误。");
    }
    if (hrObject.size() != 2
        || !readStoredInt(hrObject.value(QStringLiteral("min_bpm")), &parsed.hrLowerBpm)
        || !readStoredInt(hrObject.value(QStringLiteral("max_bpm")), &parsed.hrUpperBpm)) {
        return fail(QStringLiteral("脉率参数缺失或含未知字段。"));
    }
    if (parsed.filterMethod == FilterMethod::None) {
        if (!readExactInt(filterObject, QStringLiteral("window_samples"), 1)) {
            return fail(QStringLiteral("不滤波时窗口长度必须为 1。"));
        }
    }
    const ConfigValidation validation = validateAcquisitionConfig(parsed);
    if (!validation.ok()) {
        return fail(validation.message);
    }
    *config = parsed;
    return true;
}

} // namespace pulselab::domain
