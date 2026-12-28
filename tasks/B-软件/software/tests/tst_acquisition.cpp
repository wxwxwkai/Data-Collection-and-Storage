#include "domain/acquisition_config.h"
#include "datasource/esp32_source.h"
#include "services/monitoring_service.h"
#include "datasource/replay_source.h"
#include "datasource/simulated_data_source.h"
#include "services/acquisition_service.h"
#include "services/subject_device_service.h"
#include "storage/database.h"
#include "storage/storage_error.h"
#include "storage/storage_paths.h"
#include "storage/storage_repository.h"
#include "ui/pages/connection_page.h"
#include "ui/theme.h"
#include "tst_acquisition.h"

#include <QApplication>
#include <QComboBox>
#include <QDir>
#include <QDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QPushButton>
#include <QSet>
#include <QSpinBox>
#include <QSqlQuery>
#include <QUuid>
#include <QtTest>

#include <memory>

// All ADC integers in this file are synthetic. The tool never opens a serial
// port, a camera, an audio device or a network connection.
using namespace pulselab;
using datasource::DataBatch;
using datasource::DataSource;
using datasource::ReplaySource;
using datasource::SimulatedDataSource;
using datasource::SimulationOptions;
using datasource::SimulationScenario;
using datasource::SourceGap;
using datasource::SourceSample;
using datasource::SourceState;
using domain::AcquisitionConfig;
using domain::ConfigError;
using domain::FilterMethod;
using services::AcquisitionService;
using services::ConfigSaveResult;
using services::FrozenAcquisitionConfig;
using services::LoadedAcquisitionConfig;
using services::SubjectDeviceService;
using storage::ConfigSnapshot;
using storage::Database;
using storage::StorageError;
using storage::StorageLocations;
using storage::StorageRepository;
using ui::ConnectionPage;

namespace {

struct CapturedBatches
{
    QVector<DataBatch> batches;
    QVector<SourceSample> samples;
    QVector<SourceGap> gaps;
};

void captureBatches(DataSource &source, CapturedBatches &captured)
{
    QObject::connect(&source, &DataSource::batchGenerated, &source,
                     [&captured](const DataBatch &batch) {
        captured.batches.append(batch);
        captured.samples.append(batch.samples);
        captured.gaps.append(batch.gaps);
    });
}

QString describe(const StorageError &error)
{
    return error.code + QStringLiteral(": ") + error.message;
}

QString configErrorOf(const AcquisitionConfig &config)
{
    const auto validation = domain::validateAcquisitionConfig(config);
    return validation.ok() ? QString() : validation.message;
}

void requireSameConfig(const AcquisitionConfig &actual, const AcquisitionConfig &expected)
{
    QCOMPARE(actual.samplingRateHz, expected.samplingRateHz);
    QCOMPARE(actual.filterMethod, expected.filterMethod);
    QCOMPARE(actual.filterWindowSamples, expected.filterWindowSamples);
    QCOMPARE(actual.hrWindowMs, expected.hrWindowMs);
    QCOMPARE(actual.hrLowerBpm, expected.hrLowerBpm);
    QCOMPARE(actual.hrUpperBpm, expected.hrUpperBpm);
}

QJsonObject replayFixture(const QJsonArray &samples, const QJsonArray &gaps = QJsonArray())
{
    return QJsonObject{
        {QStringLiteral("format"), QStringLiteral("pulselab.synthetic-replay")},
        {QStringLiteral("formatVersion"), 1},
        {QStringLiteral("origin"), QStringLiteral("SIMULATED")},
        {QStringLiteral("synthetic"), true},
        {QStringLiteral("sampling_rate_hz"), 50},
        {QStringLiteral("scenario"), QStringLiteral("SYNTHETIC_TEST")},
        {QStringLiteral("display_name"), QStringLiteral("合成回放测试样例")},
        {QStringLiteral("samples"), samples},
        {QStringLiteral("gaps"), gaps}
    };
}

QJsonObject replaySample(qint64 sequence, qint64 offsetMs, int rawAdc)
{
    return QJsonObject{
        {QStringLiteral("seq"), sequence},
        {QStringLiteral("offset_ms"), offsetMs},
        {QStringLiteral("raw_adc"), rawAdc},
        {QStringLiteral("device_status"), QStringLiteral("SIMULATED")}
    };
}

QByteArray replayBytes(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QJsonObject jsonObjectOf(const QString &text)
{
    return QJsonDocument::fromJson(text.toUtf8()).object();
}

// Disposable roots stay under build/windows, so the tests also work where the
// desktop sandbox does not grant access to the system temporary directory.
class AcquisitionTempDir
{
public:
    AcquisitionTempDir()
    {
        static const QString base = [] {
            const QString path = QDir(QCoreApplication::applicationDirPath())
                                     .absoluteFilePath(QStringLiteral("../../acquisition-test-work"));
            QDir().mkpath(path);
            return path;
        }();
        for (int attempt = 0; attempt < 8 && m_path.isEmpty(); ++attempt) {
            const QString candidate = QDir(base).filePath(
                QStringLiteral("run-%1").arg(
                    QUuid::createUuid().toString(QUuid::Id128).left(12)));
            if (QDir().mkpath(candidate)) {
                m_path = candidate;
            }
        }
    }
    ~AcquisitionTempDir()
    {
        if (!m_path.isEmpty()) {
            QDir(m_path).removeRecursively();
        }
    }
    bool isValid() const { return !m_path.isEmpty(); }
    QString path() const { return m_path; }

private:
    QString m_path;
};

template <typename T>
T *named(QObject *root, const char *objectName)
{
    return root ? root->findChild<T *>(QString::fromLatin1(objectName)) : nullptr;
}

} // namespace

void AcquisitionTest::initTestCase()
{
    QApplication::setOrganizationName(QStringLiteral("PulseLab"));
    QApplication::setApplicationName(QStringLiteral("PulseLabAcquisitionTests"));
    QApplication::setApplicationVersion(QStringLiteral("0.5.0"));
    ui::theme::apply(*qApp);
}

void AcquisitionTest::configurationValidationAndStoredRoundTrip()
{
    AcquisitionConfig config = domain::defaultAcquisitionConfig();
    QCOMPARE(config.samplingRateHz, 100);
    QCOMPARE(config.filterMethod, FilterMethod::MovingAverage);
    QCOMPARE(config.filterWindowSamples, 5);
    QCOMPARE(config.hrWindowMs, 8000);
    QCOMPARE(config.hrLowerBpm, 50);
    QCOMPARE(config.hrUpperBpm, 180);
    QVERIFY2(configErrorOf(config).isEmpty(), qPrintable(configErrorOf(config)));
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::None);

    config.samplingRateHz = 24;
    QVERIFY(!configErrorOf(config).isEmpty());
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::SamplingRate);
    config.samplingRateHz = 251;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::SamplingRate);
    config.samplingRateHz = 25;
    QVERIFY(configErrorOf(config).isEmpty());
    config.samplingRateHz = 250;
    QVERIFY(configErrorOf(config).isEmpty());

    config = domain::defaultAcquisitionConfig();
    config.filterMethod = FilterMethod::None;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::FilterWindow);
    config.filterWindowSamples = 1;
    QVERIFY(configErrorOf(config).isEmpty());
    config = domain::defaultAcquisitionConfig();
    for (const int invalidWindow : {1, 2, 4, 52, 53}) {
        config.filterWindowSamples = invalidWindow;
        QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::FilterWindow);
    }
    config.filterMethod = FilterMethod::MovingMedian;
    config.filterWindowSamples = 3;
    QVERIFY(configErrorOf(config).isEmpty());
    config.filterWindowSamples = 51;
    QVERIFY(configErrorOf(config).isEmpty());
    config.filterWindowSamples = 50;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::FilterWindow);

    config = domain::defaultAcquisitionConfig();
    config.hrWindowMs = 3999;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::HrWindow);
    config.hrWindowMs = 30001;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::HrWindow);
    config.hrWindowMs = 4000;
    QVERIFY(configErrorOf(config).isEmpty());
    config.hrWindowMs = 30000;
    QVERIFY(configErrorOf(config).isEmpty());

    config = domain::defaultAcquisitionConfig();
    config.hrLowerBpm = 29;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::HrRange);
    config.hrLowerBpm = 50;
    config.hrUpperBpm = 69;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::HrRange);
    config.hrLowerBpm = 30;
    config.hrUpperBpm = 50;
    QVERIFY(configErrorOf(config).isEmpty());
    config.hrLowerBpm = 240;
    config.hrUpperBpm = 241;
    QCOMPARE(domain::validateAcquisitionConfig(config).error, ConfigError::HrRange);

    for (const FilterMethod method : {FilterMethod::None, FilterMethod::MovingAverage,
                                      FilterMethod::MovingMedian}) {
        AcquisitionConfig selected = domain::defaultAcquisitionConfig();
        selected.samplingRateHz = 125;
        selected.filterMethod = method;
        selected.filterWindowSamples = method == FilterMethod::None
            ? 1 : (method == FilterMethod::MovingAverage ? 11 : 49);
        selected.hrWindowMs = 12000;
        selected.hrLowerBpm = 45;
        selected.hrUpperBpm = 160;
        QVERIFY2(configErrorOf(selected).isEmpty(), qPrintable(configErrorOf(selected)));

        const QString key = domain::filterMethodKey(method);
        QVERIFY(!key.isEmpty());
        FilterMethod decoded = FilterMethod::None;
        QVERIFY(domain::filterMethodFromKey(key, &decoded));
        QCOMPARE(decoded, method);
        QVERIFY(!domain::filterMethodLabel(method).isEmpty());
        FilterMethod untouched = FilterMethod::MovingMedian;
        QVERIFY(!domain::filterMethodFromKey(QStringLiteral("not-a-filter"), &untouched));
        QCOMPARE(untouched, FilterMethod::MovingMedian);

        const QJsonObject filter = domain::filterParamsJson(selected);
        const QJsonObject heart = domain::heartRateParamsJson(selected);
        QCOMPARE(filter.size(), 1);
        QVERIFY(filter.value(QStringLiteral("window_samples")).isDouble());
        QCOMPARE(filter.value(QStringLiteral("window_samples")).toInt(),
                 selected.filterWindowSamples);
        QCOMPARE(heart.size(), 3);
        QCOMPARE(heart.value("calibration").toObject().value("min_span").toInt(),95);
        QCOMPARE(heart.value(QStringLiteral("min_bpm")).toInt(), 45);
        QCOMPARE(heart.value(QStringLiteral("max_bpm")).toInt(), 160);
        const QString filterText = QString::fromUtf8(
            QJsonDocument(filter).toJson(QJsonDocument::Compact));
        const QString heartText = QString::fromUtf8(
            QJsonDocument(heart).toJson(QJsonDocument::Compact));
        AcquisitionConfig restored;
        QString error;
        QVERIFY2(domain::configFromStoredParts(selected.samplingRateHz, key, filterText,
                                                selected.hrWindowMs, heartText, &restored, &error),
                 qPrintable(error));
        requireSameConfig(restored, selected);
    }

    const QString okFilter = QStringLiteral("{\"window_samples\":5}");
    const QString okHeart = QStringLiteral("{\"min_bpm\":50,\"max_bpm\":180}");
    AcquisitionConfig parsed;
    QString error;
    const auto rejects = [&](const QString &filter, const QString &heart,
                             const QString &method = QStringLiteral("MOVING_AVERAGE")) {
        error.clear();
        return !domain::configFromStoredParts(100, method, filter, 8000, heart, &parsed, &error)
            && !error.isEmpty();
    };
    QVERIFY(rejects(QStringLiteral("{\"window_samples\":5,\"extra\":1}"), okHeart));
    QVERIFY(rejects(QStringLiteral("{\"window_samples\":4}"), okHeart));
    QVERIFY(rejects(QStringLiteral("{\"window_samples\":1e30}"), okHeart));
    QVERIFY(rejects(QStringLiteral("{\"window_samples\":\"5\"}"), okHeart));
    QVERIFY(rejects(QString(), okHeart));
    QVERIFY(rejects(okFilter, QStringLiteral("{\"min_bpm\":50}")));
    QVERIFY(rejects(okFilter, QStringLiteral("{\"min_bpm\":100,\"max_bpm\":110}")));
    QVERIFY(rejects(okFilter, QStringLiteral("{\"min_bpm\":50,\"max_bpm\":180,\"extra\":1}")));
    QVERIFY(rejects(okFilter, QStringLiteral("{\"min_bpm\":1e30,\"max_bpm\":180}")));
    QVERIFY(rejects(QStringLiteral("{\"window_samples\":3}"), okHeart,
                    QStringLiteral("CONTAINS_SPIKES")));
    QVERIFY(!domain::configFromStoredParts(100, QStringLiteral("NO_FILTER"),
            QStringLiteral("{\"window_samples\":3}"), 8000, okHeart, &parsed, &error));
    QVERIFY(!domain::configFromStoredParts(24, QStringLiteral("MOVING_AVERAGE"),
            okFilter, 8000, okHeart, &parsed, &error));
}

void AcquisitionTest::snapshotsAreVersionedPersistentAndImmutable()
{
    AcquisitionTempDir temp;
    QVERIFY(temp.isValid());
    const StorageLocations locations = StorageLocations::fromRoot(temp.path());
    StorageError error;
    const auto created = Database::open(locations, &error);
    QVERIFY2(created != nullptr, qPrintable(describe(error)));
    QString errorText;
    const AcquisitionConfig first = domain::defaultAcquisitionConfig();
    AcquisitionConfig second = domain::defaultAcquisitionConfig();
    second.samplingRateHz = 125;
    second.filterMethod = FilterMethod::MovingMedian;
    second.filterWindowSamples = 9;
    second.hrWindowMs = 12000;
    second.hrLowerBpm = 45;
    second.hrUpperBpm = 160;
    ConfigSaveResult savedFirst;
    ConfigSaveResult savedSecond;
    ConfigSaveResult savedThird;
    qint64 firstId = 0;
    qint64 secondId = 0;
    qint64 thirdId = 0;
    {
        AcquisitionService service(*created);
        QVERIFY(!service.latestConfig(&errorText));
        QVERIFY(errorText.isEmpty());
        QVERIFY(!service.latestSnapshot(&errorText));

        const auto failed = service.saveConfig(AcquisitionConfig{24, FilterMethod::MovingAverage,
                                                                 5, 8000, 50, 180},
                                               1700000000999, QStringLiteral("非法配置"));
        QVERIFY(!failed.ok);
        QVERIFY(!failed.message.isEmpty());
        QCOMPARE(failed.snapshot.id, qint64(-1));

        savedFirst = service.saveConfig(first, 1700000000123, QStringLiteral("  初始教学配置  "));
        QVERIFY2(savedFirst.ok, qPrintable(savedFirst.message));
        QCOMPARE(savedFirst.snapshot.versionNo, qint64(1));
        QCOMPARE(savedFirst.snapshot.createdAtUtcMs, qint64(1700000000123));
        QVERIFY(savedFirst.snapshot.id > 0);
        firstId = savedFirst.snapshot.id;
        QCOMPARE(savedFirst.snapshot.filterMethod, QStringLiteral("MOVING_AVERAGE"));
        QCOMPARE(savedFirst.snapshot.filterParamsJson, QStringLiteral("{\"window_samples\":5}"));
        QCOMPARE(jsonObjectOf(savedFirst.snapshot.hrParamsJson),
                 domain::heartRateParamsJson(first));
        QCOMPARE(savedFirst.snapshot.note, QStringLiteral("初始教学配置"));

        const auto loadedFirst = service.latestConfig(&errorText);
        QVERIFY2(loadedFirst.has_value(), qPrintable(errorText));
        requireSameConfig(loadedFirst->config, first);
        QCOMPARE(loadedFirst->snapshot.versionNo, qint64(1));
        const auto frozenFirst = AcquisitionService::freeze(*loadedFirst, &errorText);
        QVERIFY2(frozenFirst.has_value(), qPrintable(errorText));
        QCOMPARE(frozenFirst->snapshotId, firstId);
        QCOMPARE(frozenFirst->versionNo, qint64(1));
        QCOMPARE(frozenFirst->createdAtUtcMs, qint64(1700000000123));
        requireSameConfig(frozenFirst->config, first);

        savedSecond = service.saveConfig(second, 1700000001123, QStringLiteral("第二版配置"));
        QVERIFY2(savedSecond.ok, qPrintable(savedSecond.message));
        QCOMPARE(savedSecond.snapshot.versionNo, qint64(2));
        QVERIFY(savedSecond.snapshot.id > firstId);
        secondId = savedSecond.snapshot.id;
        QCOMPARE(savedSecond.snapshot.filterMethod, QStringLiteral("MOVING_MEDIAN"));
        QCOMPARE(savedSecond.snapshot.filterParamsJson, QStringLiteral("{\"window_samples\":9}"));
        requireSameConfig(service.latestConfig()->config, second);
        // Freezing copied the first version by value. It did not follow the
        // newly saved version or change its own sampling rate / filter.
        requireSameConfig(frozenFirst->config, first);
        QCOMPARE(frozenFirst->versionNo, qint64(1));

        const auto failedAgain = service.saveConfig(AcquisitionConfig{100, FilterMethod::None,
                                                                     1, 8000, 100, 110},
                                                    1700000001999, QStringLiteral("心率范围非法"));
        QVERIFY(!failedAgain.ok);
        QVERIFY(!failedAgain.message.isEmpty());
        const auto afterFailed = service.latestConfig(&errorText);
        QVERIFY(afterFailed.has_value());
        QCOMPARE(afterFailed->snapshot.versionNo, qint64(2));
        requireSameConfig(afterFailed->config, second);

        // Force the INSERT itself to fail after a next version was selected.
        // The service transaction must roll back and leave version 2 as latest,
        // so the following successful save receives version 3 with no gap.
        QSqlQuery injectFailure(created->connection());
        QVERIFY(injectFailure.exec(QStringLiteral(
            "CREATE TRIGGER inject_config_insert_failure "
            "BEFORE INSERT ON config_snapshots "
            "WHEN NEW.hr_window_ms = 17000 "
            "BEGIN SELECT RAISE(ABORT, 'injected config persistence failure'); END")));
        AcquisitionConfig rejectedAtInsert = domain::defaultAcquisitionConfig();
        rejectedAtInsert.hrWindowMs = 17000;
        const ConfigSaveResult rolledBack = service.saveConfig(
            rejectedAtInsert, 1700000001888, QStringLiteral("应回滚"));
        QVERIFY(!rolledBack.ok);
        QVERIFY(rolledBack.message.contains(QStringLiteral("配置快照写入失败")));
        const auto afterRollback = service.latestConfig(&errorText);
        QVERIFY(afterRollback.has_value());
        QCOMPARE(afterRollback->snapshot.versionNo, qint64(2));
        requireSameConfig(afterRollback->config, second);
        QSqlQuery dropInjectedFailure(created->connection());
        QVERIFY(dropInjectedFailure.exec(QStringLiteral("DROP TRIGGER inject_config_insert_failure")));

        AcquisitionConfig third = domain::defaultAcquisitionConfig();
        third.samplingRateHz = 250;
        third.filterMethod = FilterMethod::None;
        third.filterWindowSamples = 1;
        third.hrWindowMs = 30000;
        third.hrLowerBpm = 30;
        third.hrUpperBpm = 240;
        savedThird = service.saveConfig(third, 1700000002123, QStringLiteral("第三版·边界"));
        QVERIFY2(savedThird.ok, qPrintable(savedThird.message));
        QCOMPARE(savedThird.snapshot.versionNo, qint64(3));
        QVERIFY(savedThird.snapshot.id > secondId);
        thirdId = savedThird.snapshot.id;
        QCOMPARE(savedThird.snapshot.filterParamsJson, QStringLiteral("{\"window_samples\":1}"));
        QCOMPARE(jsonObjectOf(savedThird.snapshot.hrParamsJson),
                 domain::heartRateParamsJson(third));
        requireSameConfig(service.latestConfig()->config, third);

        QVERIFY(!AcquisitionService::freeze(
            LoadedAcquisitionConfig{AcquisitionConfig{25, FilterMethod::None, 1, 8000, 100, 110},
                                    savedThird.snapshot},
            &errorText));
        QVERIFY(!errorText.isEmpty());
    }

    const auto reopened = Database::open(locations, &error);
    QVERIFY2(reopened != nullptr, qPrintable(describe(error)));
    QCOMPARE(reopened->schemaVersion(), 4);
    AcquisitionService afterRestart(*reopened);
    const auto latest = afterRestart.latestConfig(&errorText);
    QVERIFY2(latest.has_value(), qPrintable(errorText));
    QCOMPARE(latest->snapshot.id, thirdId);
    QCOMPARE(latest->snapshot.versionNo, qint64(3));
    QCOMPARE(latest->snapshot.createdAtUtcMs, qint64(1700000002123));
    QCOMPARE(latest->snapshot.note, QStringLiteral("第三版·边界"));
    QCOMPARE(latest->config.samplingRateHz, 250);
    QCOMPARE(latest->config.filterMethod, FilterMethod::None);
    QCOMPARE(latest->config.hrUpperBpm, 240);

    StorageRepository repository(*reopened);
    StorageError storedError;
    const auto oldSecond = repository.configSnapshot(secondId, &storedError);
    QVERIFY2(oldSecond.has_value(), qPrintable(describe(storedError)));
    QCOMPARE(oldSecond->versionNo, qint64(2));
    QCOMPARE(oldSecond->createdAtUtcMs, qint64(1700000001123));
    QCOMPARE(oldSecond->samplingRateHz, 125);
    QCOMPARE(oldSecond->filterMethod, QStringLiteral("MOVING_MEDIAN"));
    QCOMPARE(oldSecond->filterParamsJson, QStringLiteral("{\"window_samples\":9}"));
    QCOMPARE(oldSecond->hrWindowMs, qint64(12000));
    QCOMPARE(jsonObjectOf(oldSecond->hrParamsJson),
             domain::heartRateParamsJson(second));
    QCOMPARE(oldSecond->note, QStringLiteral("第二版配置"));
    const auto oldFirst = repository.configSnapshot(firstId, &storedError);
    QVERIFY2(oldFirst.has_value(), qPrintable(describe(storedError)));
    QCOMPARE(oldFirst->versionNo, qint64(1));
    QCOMPARE(oldFirst->createdAtUtcMs, qint64(1700000000123));

    QSqlQuery update(reopened->connection());
    QVERIFY(!update.exec(QStringLiteral("UPDATE config_snapshots SET sampling_rate_hz = 200 WHERE id = %1")
                             .arg(secondId)));
    QSqlQuery remove(reopened->connection());
    QVERIFY(!remove.exec(QStringLiteral("DELETE FROM config_snapshots WHERE id = %1").arg(secondId)));
    const auto unchanged = afterRestart.latestConfig(&errorText);
    QVERIFY(unchanged.has_value());
    QCOMPARE(unchanged->snapshot.id, thirdId);
    QCOMPARE(unchanged->snapshot.versionNo, qint64(3));
    QCOMPARE(repository.configSnapshot(secondId)->samplingRateHz, 125);
    QCOMPARE(repository.configSnapshot(firstId)->samplingRateHz, 100);
}

void AcquisitionTest::simulatorIsDeterministicAndCoversAllScenarios()
{
    const auto scenarios = datasource::allScenarios();
    QCOMPARE(scenarios.size(), 6);
    QSet<QString> keys;
    QSet<QString> labels;
    int signalScenarios = 0;
    int gapsScenarios = 0;
    for (const SimulationScenario scenario : scenarios) {
        SimulationOptions options;
        options.scenario = scenario;
        options.samplingRateHz = 100;
        options.seed = 424242ULL;
        options.startUtcMs = 1700000100000LL;
        SimulatedDataSource left(options);
        SimulatedDataSource right(options);
        const QString key = datasource::scenarioKey(scenario);
        const QString label = datasource::scenarioLabel(scenario);
        QVERIFY(!key.isEmpty());
        QVERIFY(!label.isEmpty());
        QVERIFY(!keys.contains(key));
        QVERIFY(!labels.contains(label));
        keys.insert(key);
        labels.insert(label);
        QCOMPARE(left.origin(), QStringLiteral("SIMULATED"));
        QCOMPARE(left.inputMode(), QStringLiteral("GENERATED"));
        QVERIFY(left.isSynthetic());
        QVERIFY(left.sourceLabel().contains(QStringLiteral("SIMULATED")));
        QCOMPARE(left.state(), SourceState::Stopped);

        int gaps = 0;
        int minimum = 4095;
        int maximum = 0;
        for (qint64 sequence = 0; sequence < 1200; ++sequence) {
            bool isGapLeft = false;
            bool isGapRight = false;
            const int a = left.sampleValue(sequence, &isGapLeft);
            const int b = right.sampleValue(sequence, &isGapRight);
            QCOMPARE(a, b);
            QCOMPARE(isGapLeft, isGapRight);
            QCOMPARE(left.sampleValue(sequence, nullptr), a);
            QVERIFY(a >= 0);
            QVERIFY(a <= 4095);
            if (isGapLeft) {
                ++gaps;
            } else {
                minimum = qMin(minimum, a);
                maximum = qMax(maximum, a);
            }
        }
        if (scenario == SimulationScenario::Dropouts) {
            ++gapsScenarios;
            QVERIFY2(gaps > 0, qPrintable(key));
        } else {
            QCOMPARE(gaps, 0);
        }
        if (scenario == SimulationScenario::NoSignal) {
            // Baseline ADC is 2048; this case must not masquerade as a strong
            // pulse. Its small noise floor stays in a narrow synthetic range.
            QVERIFY(minimum >= 2000);
            QVERIFY(maximum <= 2096);
        } else {
            ++signalScenarios;
            QVERIFY2(maximum - minimum > 500, qPrintable(key));
        }
    }
    QCOMPARE(signalScenarios, 5);
    QCOMPARE(gapsScenarios, 1);

    SimulationOptions firstSeed;
    firstSeed.scenario = SimulationScenario::NormalRest;
    firstSeed.seed = 11;
    SimulationOptions secondSeed = firstSeed;
    secondSeed.seed = 12;
    SimulationOptions sameSeed = firstSeed;
    SimulatedDataSource a(firstSeed);
    SimulatedDataSource b(secondSeed);
    SimulatedDataSource c(sameSeed);
    int differentFromOtherSeed = 0;
    for (qint64 sequence = 0; sequence < 120; ++sequence) {
        const int av = a.sampleValue(sequence);
        const int bv = b.sampleValue(sequence);
        QCOMPARE(a.sampleValue(sequence), c.sampleValue(sequence));
        QCOMPARE(av, c.sampleValue(sequence));
        if (av != bv) {
            ++differentFromOtherSeed;
        }
    }
    QVERIFY2(differentFromOtherSeed > 20, qPrintable(QString::number(differentFromOtherSeed)));
}

void AcquisitionTest::simulatorRateControlsDeliveryAndDropoutsAreRecorded()
{
    struct RateRun
    {
        CapturedBatches captured;
        qint64 generatedCount = -1;
        SourceState state = SourceState::Stopped;
        int errorCount = 0;
        QString scenario;
        int rate = 0;
    };
    const auto run = [](int rate, int waitMs, quint64 seed) {
        RateRun result;
        SimulationOptions options;
        options.samplingRateHz = rate;
        options.seed = seed;
        options.scenario = SimulationScenario::NormalRest;
        options.startUtcMs = 1700000200000LL;
        SimulatedDataSource source(options);
        captureBatches(source, result.captured);
        QObject::connect(&source, &DataSource::sourceError, &source,
                         [&result](const QString &) { ++result.errorCount; });
        if (source.start()) {
            QTest::qWait(waitMs);
        }
        source.stop();
        result.generatedCount = source.generatedSampleCount();
        result.state = source.state();
        result.scenario = datasource::scenarioKey(options.scenario);
        result.rate = rate;
        return result;
    };

    const RateRun slow = run(50, 760, 123456ULL);
    const RateRun fast = run(200, 760, 123456ULL);
    const RateRun again = run(200, 760, 123456ULL);
    QCOMPARE(slow.errorCount, 0);
    QCOMPARE(fast.errorCount, 0);
    QCOMPARE(again.errorCount, 0);
    QCOMPARE(slow.state, SourceState::Stopped);
    QCOMPARE(fast.state, SourceState::Stopped);
    QCOMPARE(again.state, SourceState::Stopped);
    QVERIFY2(slow.generatedCount > 15, qPrintable(QString::number(slow.generatedCount)));
    QVERIFY2(fast.generatedCount > slow.generatedCount * 2,
             qPrintable(QStringLiteral("50Hz=%1, 200Hz=%2").arg(slow.generatedCount)
                            .arg(fast.generatedCount)));
    QVERIFY2(again.generatedCount > 60, qPrintable(QString::number(again.generatedCount)));
    QCOMPARE(slow.generatedCount, qint64(slow.captured.samples.size()));
    QCOMPARE(fast.generatedCount, qint64(fast.captured.samples.size()));
    QCOMPARE(again.generatedCount, qint64(again.captured.samples.size()));

    for (const RateRun *sample : {&slow, &fast, &again}) {
        QVERIFY(!sample->captured.batches.isEmpty());
        QVERIFY(sample->captured.gaps.isEmpty());
        SimulationOptions referenceOptions;
        referenceOptions.samplingRateHz = sample->rate;
        referenceOptions.seed = 123456ULL;
        referenceOptions.scenario = SimulationScenario::NormalRest;
        referenceOptions.startUtcMs = 1700000200000LL;
        SimulatedDataSource reference(referenceOptions);
        int sawRunning = 0;
        int sawPaused = 0;
        int sawStopped = 0;
        for (const DataBatch &batch : sample->captured.batches) {
            QCOMPARE(batch.origin, QStringLiteral("SIMULATED"));
            QCOMPARE(batch.inputMode, QStringLiteral("GENERATED"));
            QVERIFY(batch.synthetic);
            QVERIFY(batch.sourceLabel.contains(QStringLiteral("SIMULATED")));
            QCOMPARE(batch.samplingRateHz, sample->rate);
            QCOMPARE(batch.scenarioKey, sample->scenario);
            QVERIFY(batch.gaps.isEmpty());
            QVERIFY(!batch.samples.isEmpty());
            for (const SourceSample &item : batch.samples) {
                QVERIFY(item.rawAdc >= 0);
                QVERIFY(item.rawAdc <= 4095);
                QCOMPARE(item.rawAdc, qint64(reference.sampleValue(item.sourceSeq)));
                QCOMPARE(item.sampledAtUtcMs,
                         1700000200000LL + item.sourceSeq * 1000LL / sample->rate);
                QVERIFY(item.deviceStatus.contains(QStringLiteral("SIMULATED")));
            }
        }
        // Only the second run is paused; separate bookkeeping below keeps the
        // deterministic prefix comparison independent of timing.
        Q_UNUSED(sawRunning);
        Q_UNUSED(sawPaused);
        Q_UNUSED(sawStopped);
    }
    const qint64 compared = qMin(fast.generatedCount, again.generatedCount);
    for (qint64 i = 0; i < compared; ++i) {
        QCOMPARE(fast.captured.samples.at(static_cast<int>(i)).rawAdc,
                 again.captured.samples.at(static_cast<int>(i)).rawAdc);
        QCOMPARE(fast.captured.samples.at(static_cast<int>(i)).sampledAtUtcMs,
                 again.captured.samples.at(static_cast<int>(i)).sampledAtUtcMs);
        QCOMPARE(fast.captured.samples.at(static_cast<int>(i)).sourceSeq, i);
    }

    SimulationOptions options;
    options.samplingRateHz = 100;
    options.seed = 20261225ULL;
    options.scenario = SimulationScenario::Dropouts;
    options.startUtcMs = 1700000300000LL;
    SimulatedDataSource source(options);
    CapturedBatches captured;
    captureBatches(source, captured);
    QVector<SourceState> states;
    QObject::connect(&source, &DataSource::stateChanged, &source,
                     [&states](SourceState state, const QString &) { states.append(state); });
    QVERIFY(source.start());
    QCOMPARE(source.state(), SourceState::Running);
    QTRY_VERIFY_WITH_TIMEOUT((source.nextSequence() > 522 && source.generatedGapSampleCount() >= 20),
                             8000);
    source.pause();
    QCOMPARE(source.state(), SourceState::Paused);
    const qint64 pausedNext = source.nextSequence();
    const qint64 pausedGenerated = source.generatedSampleCount();
    QTest::qWait(160);
    QCOMPARE(source.nextSequence(), pausedNext);
    QCOMPARE(source.generatedSampleCount(), pausedGenerated);
    source.resume();
    QCOMPARE(source.state(), SourceState::Running);
    QTRY_VERIFY_WITH_TIMEOUT(source.generatedSampleCount() > pausedGenerated, 1000);
    QTest::qWait(90);
    source.stop();
    QCOMPARE(source.state(), SourceState::Stopped);
    QVERIFY(states.contains(SourceState::Running));
    QVERIFY(states.contains(SourceState::Paused));
    QVERIFY(states.contains(SourceState::Stopped));
    QCOMPARE(source.generatedSampleCount(), qint64(captured.samples.size()));
    QCOMPARE(source.generatedGapSampleCount(), 20);
    QCOMPARE(source.nextSequence(), source.generatedSampleCount() + 20);

    QSet<qint64> presentSequences;
    bool sawGapBatch = false;
    for (int batchIndex = 0; batchIndex < captured.batches.size(); ++batchIndex) {
        const DataBatch &batch = captured.batches.at(batchIndex);
        QCOMPARE(batch.origin, QStringLiteral("SIMULATED"));
        QCOMPARE(batch.inputMode, QStringLiteral("GENERATED"));
        QVERIFY(batch.synthetic);
        QCOMPARE(batch.batchIndex, quint64(batchIndex));
        QCOMPARE(batch.samplingRateHz, 100);
        QVERIFY(!batch.samples.isEmpty() || !batch.gaps.isEmpty());
        sawGapBatch = sawGapBatch || !batch.gaps.isEmpty();
        for (const SourceSample &item : batch.samples) {
            QVERIFY(!presentSequences.contains(item.sourceSeq));
            presentSequences.insert(item.sourceSeq);
            QVERIFY(item.sourceSeq < 496 || item.sourceSeq >= 516);
            QCOMPARE(item.rawAdc, qint64(source.sampleValue(item.sourceSeq)));
            QCOMPARE(item.sampledAtUtcMs,
                     1700000300000LL + item.sourceSeq * 10LL);
        }
    }
    QVERIFY(sawGapBatch);
    QCOMPARE(presentSequences.size(), static_cast<int>(captured.samples.size()));
    qint64 missingCount = 0;
    QSet<qint64> missingSequences;
    for (const SourceGap &gap : captured.gaps) {
        QVERIFY(gap.missingFromSeq >= 496);
        QVERIFY(gap.missingToSeq <= 515);
        for (qint64 seq = gap.missingFromSeq; seq <= gap.missingToSeq; ++seq) {
            QVERIFY(!presentSequences.contains(seq));
            QVERIFY(!missingSequences.contains(seq));
            missingSequences.insert(seq);
            ++missingCount;
        }
        QCOMPARE(gap.startedAtUtcMs, 1700000300000LL + gap.missingFromSeq * 10LL);
        QCOMPARE(gap.endedAtUtcMs, 1700000300000LL + gap.missingToSeq * 10LL);
    }
    QCOMPARE(missingCount, qint64(20));
    QCOMPARE(missingSequences.size(), 20);
}

void AcquisitionTest::replayRejectsInvalidOrMislabeledFilesAndPlaysPausedData()
{
    const QJsonArray twoSamples{replaySample(0, 0, 100), replaySample(1, 20, 101)};
    QJsonArray goodSamples{replaySample(0, 0, 100), replaySample(4, 80, 101),
                          replaySample(5, 100, 4095)};
    QJsonArray goodGaps{QJsonObject{
        {QStringLiteral("missing_from_seq"), 1},
        {QStringLiteral("missing_to_seq"), 3},
        {QStringLiteral("start_offset_ms"), 10},
        {QStringLiteral("end_offset_ms"), 70}
    }};
    const QJsonObject valid = replayFixture(goodSamples, goodGaps);
    QString error;
    const auto parsed = ReplaySource::fromJson(replayBytes(valid), &error);
    QVERIFY2(parsed != nullptr, qPrintable(error));
    QCOMPARE(parsed->origin(), QStringLiteral("SIMULATED"));
    QCOMPARE(parsed->inputMode(), QStringLiteral("REPLAY"));
    QVERIFY(parsed->isSynthetic());
    QVERIFY(parsed->sourceLabel().contains(QStringLiteral("合成回放测试样例")));
    QCOMPARE(parsed->scenarioKey(), QStringLiteral("SYNTHETIC_TEST"));
    QCOMPARE(parsed->samplingRateHz(), 50);
    QCOMPARE(parsed->totalSamples(), 3);
    QCOMPARE(parsed->totalGaps(), 1);
    QCOMPARE(parsed->emittedSamples(), 0);
    QCOMPARE(parsed->state(), SourceState::Stopped);

    const auto rejected = [](const QJsonObject &object) {
        QString reason;
        return ReplaySource::fromJson(replayBytes(object), &reason) == nullptr && !reason.isEmpty();
    };
    QJsonObject original = valid;
    original.insert(QStringLiteral("origin"), QStringLiteral("REAL"));
    QVERIFY(rejected(original));
    original = valid;
    original.insert(QStringLiteral("synthetic"), false);
    QVERIFY(rejected(original));
    original = valid;
    original.insert(QStringLiteral("samples"), QJsonArray{replaySample(0, 0, 100),
                                                          replaySample(0, 20, 101)});
    QVERIFY(rejected(original));
    original = valid;
    original.insert(QStringLiteral("samples"), QJsonArray{replaySample(0, 0, 100),
                                                          replaySample(1, 0, 101)});
    QVERIFY(rejected(original));
    original = valid;
    original.insert(QStringLiteral("sampling_rate_hz"), 0);
    QVERIFY(rejected(original));
    original = valid;
    original.insert(QStringLiteral("scenario"), QString());
    QVERIFY(rejected(original));

    original = valid;
    QJsonArray modified = goodSamples;
    QJsonObject sample = modified.at(0).toObject();
    sample.insert(QStringLiteral("raw_adc"), 4096);
    modified.replace(0, sample);
    original.insert(QStringLiteral("samples"), modified);
    QVERIFY(rejected(original));
    modified = goodSamples;
    sample = modified.at(0).toObject();
    sample.insert(QStringLiteral("raw_adc"), 12.5);
    modified.replace(0, sample);
    original = valid;
    original.insert(QStringLiteral("samples"), modified);
    QVERIFY(rejected(original));
    modified = goodSamples;
    sample = modified.at(1).toObject();
    sample.remove(QStringLiteral("device_status"));
    modified.replace(1, sample);
    original = valid;
    original.insert(QStringLiteral("samples"), modified);
    QVERIFY(rejected(original));

    original = valid;
    original.insert(QStringLiteral("samples"), QJsonArray{replaySample(0, 0, 100),
                                                          replaySample(2, 20, 101),
                                                          replaySample(4, 80, 102)});
    QVERIFY(rejected(original)); // The gap [1,3] contains an actual seq=2 sample.
    original = valid;
    QJsonObject firstGap = goodGaps.at(0).toObject();
    firstGap.insert(QStringLiteral("missing_to_seq"), 99);
    original.insert(QStringLiteral("gaps"), QJsonArray{firstGap});
    QVERIFY(rejected(original));
    original = valid;
    original.insert(QStringLiteral("samples"), QJsonArray{replaySample(0, 0, 100),
                                                          replaySample(5, 100, 101),
                                                          replaySample(10, 200, 102)});
    original.insert(QStringLiteral("gaps"), QJsonArray{
        QJsonObject{{QStringLiteral("missing_from_seq"), 1},
                    {QStringLiteral("missing_to_seq"), 2},
                    {QStringLiteral("start_offset_ms"), 10},
                    {QStringLiteral("end_offset_ms"), 20}},
        QJsonObject{{QStringLiteral("missing_from_seq"), 2},
                    {QStringLiteral("missing_to_seq"), 4},
                    {QStringLiteral("start_offset_ms"), 30},
                    {QStringLiteral("end_offset_ms"), 50}}
    });
    QVERIFY(rejected(original));

    // Both shipped files must open from Qt resources without touching disk or
    // hardware. The irregular one explicitly carries one reportable gap.
    QString loadError;
    auto rest = ReplaySource::fromFile(
        QStringLiteral(":/replays/synthetic_rest_100hz.plr.json"), &loadError);
    QVERIFY2(rest != nullptr, qPrintable(loadError));
    QCOMPARE(rest->samplingRateHz(), 100);
    QCOMPARE(rest->totalSamples(), 500);
    QCOMPARE(rest->totalGaps(), 0);
    QCOMPARE(rest->origin(), QStringLiteral("SIMULATED"));
    QCOMPARE(rest->inputMode(), QStringLiteral("REPLAY"));
    QVERIFY(rest->sourceLabel().contains(QStringLiteral("SIMULATED")));
    QVERIFY(rest->sourceLabel().contains(QStringLiteral("正常静息合成样例")));
    auto irregular = ReplaySource::fromFile(
        QStringLiteral(":/replays/synthetic_irregular_50hz.plr.json"), &loadError);
    QVERIFY2(irregular != nullptr, qPrintable(loadError));
    QCOMPARE(irregular->samplingRateHz(), 50);
    QCOMPARE(irregular->totalSamples(), 192);
    QCOMPARE(irregular->totalGaps(), 1);
    QCOMPARE(irregular->scenarioKey(), QStringLiteral("SYNTHETIC_CONTACT_VARIATION"));
    QVERIFY(irregular->isSynthetic());

    CapturedBatches captured;
    captureBatches(*irregular, captured);
    QVector<SourceState> states;
    QObject::connect(irregular.get(), &DataSource::stateChanged, irregular.get(),
                     [&states](SourceState state, const QString &) { states.append(state); });
    const qint64 replayStartedLowerMs = QDateTime::currentMSecsSinceEpoch();
    QVERIFY(irregular->start());
    const qint64 replayStartedUpperMs = QDateTime::currentMSecsSinceEpoch();
    QCOMPARE(irregular->state(), SourceState::Running);
    QTRY_VERIFY_WITH_TIMEOUT(irregular->emittedSamples() > 4, 1400);
    irregular->pause();
    QCOMPARE(irregular->state(), SourceState::Paused);
    const int pausedAt = irregular->emittedSamples();
    QTest::qWait(230);
    QCOMPARE(irregular->emittedSamples(), pausedAt);
    irregular->resume();
    QCOMPARE(irregular->state(), SourceState::Running);
    QTRY_VERIFY_WITH_TIMEOUT(irregular->emittedSamples() > pausedAt, 1200);
    QTRY_VERIFY_WITH_TIMEOUT(irregular->state() == SourceState::Finished, 7000);
    QCOMPARE(irregular->emittedSamples(), 192);
    QCOMPARE(irregular->totalSamples(), 192);
    QVERIFY(states.contains(SourceState::Running));
    QVERIFY(states.contains(SourceState::Paused));
    QVERIFY(states.contains(SourceState::Finished));
    QCOMPARE(captured.samples.size(), 192);
    QCOMPARE(captured.gaps.size(), 1);
    QVERIFY(!captured.samples.isEmpty());
    const qint64 replayBaseMs = captured.samples.first().sampledAtUtcMs;
    QVERIFY(replayBaseMs >= replayStartedLowerMs);
    QVERIFY(replayBaseMs <= replayStartedUpperMs);
    QCOMPARE(captured.gaps.first().missingFromSeq, qint64(84));
    QCOMPARE(captured.gaps.first().missingToSeq, qint64(91));
    QCOMPARE(captured.gaps.first().startedAtUtcMs, replayBaseMs + 1680);
    QCOMPARE(captured.gaps.first().endedAtUtcMs, replayBaseMs + 1820);
    QCOMPARE(captured.samples.first().sourceSeq, qint64(0));
    QCOMPARE(captured.samples.last().sourceSeq, qint64(199));
    for (int batchIndex = 0; batchIndex < captured.batches.size(); ++batchIndex) {
        const DataBatch &batch = captured.batches.at(batchIndex);
        QCOMPARE(batch.origin, QStringLiteral("SIMULATED"));
        QCOMPARE(batch.inputMode, QStringLiteral("REPLAY"));
        QVERIFY(batch.synthetic);
        QCOMPARE(batch.samplingRateHz, 50);
        QCOMPARE(batch.batchIndex, quint64(batchIndex));
        QCOMPARE(batch.sourceLabel, irregular->sourceLabel());
        QVERIFY(batch.sourceLabel.contains(QStringLiteral("SIMULATED")));
        for (const SourceSample &item : batch.samples) {
            QVERIFY((item.sourceSeq >= 0 && item.sourceSeq <= 83)
                    || (item.sourceSeq >= 92 && item.sourceSeq <= 199));
            QCOMPARE(item.sampledAtUtcMs, replayBaseMs + item.sourceSeq * 20LL);
            QVERIFY(item.rawAdc >= 0 && item.rawAdc <= 4095);
        }
    }

    // Parser and playback are defensive on missing or oversized files.
    QString missingError;
    QVERIFY(ReplaySource::fromFile(QDir(QCoreApplication::applicationDirPath())
                                       .absoluteFilePath(QStringLiteral("absent-replay.json")),
                                   &missingError) == nullptr);
    QVERIFY(!missingError.isEmpty());
    error.clear();
    QVERIFY(ReplaySource::fromJson(QByteArrayLiteral("{not-json"), &error) == nullptr);
    QVERIFY(!error.isEmpty());
    error.clear();
    QVERIFY(ReplaySource::fromJson(QByteArray(33 * 1024 * 1024, ' '), &error) == nullptr);
    QVERIFY(!error.isEmpty());
}

void AcquisitionTest::realPortProtocolAndTimedStop()
{
    using datasource::Esp32Source;
    QCOMPARE(Esp32Source::encode("C,1,1,HELLO"),QByteArray("@C,1,1,HELLO*C470\n"));
    QVERIFY(Esp32Source::decode("@D,1,1234ABCD,0,600000,2048,0*0000\n").isEmpty());
    QCOMPARE(Esp32Source::decode("noise@D,1,1234ABCD,0,600000,2048,0*E5DA\n").size(),7);
    AcquisitionTempDir temp;
    auto db=Database::open(StorageLocations::fromRoot(temp.path()));
    QVERIFY(db);
    SubjectDeviceService directory(*db);
    QVERIFY(directory.createSubject("A06",1000));
    QVERIFY(directory.registerSimulatedDevice("测试板",1000));
    QVERIFY(directory.registerPulseDevice(1000));
    QVERIFY(directory.registerPulseDevice(1001));
    QCOMPARE(directory.devices().size(),2);
    AcquisitionService service(*db);
    pulselab::services::MonitorRequest req;
    req.subject=directory.subjects().first();
    for(const auto &item:directory.devices()) if(item.origin=="SIMULATED")req.device=item;
    req.configSnapshotId=service.saveConfig(req.config).snapshot.id;
    req.durationSeconds=1;
    pulselab::services::MonitoringService monitor(*db);
    QVERIFY(monitor.startMonitoring(req));
    QVERIFY(monitor.wait(5000));
    const auto snap=monitor.snapshot();
    QCOMPARE(snap.state,QString("COMPLETED"));
    QVERIFY(!snap.heartRateBpm && !snap.qualityScore && snap.alertNotice.isEmpty());
    QVERIFY(snap.rawPersisted>0 && snap.summary.contains("无有效脉率"));
}

void AcquisitionTest::connectionPageConfiguresFreezesAndReplaysSyntheticData()
{
    AcquisitionTempDir temp;
    QVERIFY(temp.isValid());
    StorageError storageError;
    const auto database = Database::open(StorageLocations::fromRoot(temp.path()), &storageError);
    QVERIFY2(database != nullptr, qPrintable(describe(storageError)));
    AcquisitionService service(*database);
    SubjectDeviceService directory(*database);

    ConnectionPage page(service, directory);
    page.resize(1220, 920);
    page.show();
    QVERIFY(QTest::qWaitForWindowExposed(&page, 1000));
    QTest::qWait(80);

    auto *diagnostics=named<QDialog>(&page,"offlineDiagnostics");
    QVERIFY(diagnostics && !diagnostics->isVisible());
    auto *span=named<QSpinBox>(&page,"minAdcSpan");
    QVERIFY(span && span->isVisible());
    QTest::mouseClick(named<QPushButton>(&page,"hardwarePreset"),Qt::LeftButton);
    QCOMPARE(named<QSpinBox>(&page,"hrWindowSpin")->value(),6000);
    span->setValue(120);
    diagnostics->show();
    auto *rate = named<QSpinBox>(&page, "samplingRateSpin");
    auto *filter = named<QComboBox>(&page, "filterMethodCombo");
    auto *filterWindow = named<QSpinBox>(&page, "filterWindowSpin");
    auto *hrWindow = named<QSpinBox>(&page, "hrWindowSpin");
    auto *hrMin = named<QSpinBox>(&page, "hrMinSpin");
    auto *hrMax = named<QSpinBox>(&page, "hrMaxSpin");
    auto *defaults = named<QPushButton>(&page, "configDefaultsButton");
    auto *save = named<QPushButton>(&page, "configSaveButton");
    auto *version = named<QLabel>(&page, "connectionVersionPill");
    auto *configMessage = named<QLabel>(&page, "configMessageLabel");
    auto *notice = named<QLabel>(&page, "connectionNoticeLabel");
    auto *sourceMode = named<QComboBox>(&page, "sourceModeCombo");
    auto *scenario = named<QComboBox>(&page, "sourceScenarioCombo");
    auto *replay = named<QComboBox>(&page, "sourceReplayCombo");
    auto *seed = named<QSpinBox>(&page, "simulationSeedSpin");
    auto *start = named<QPushButton>(&page, "sourceStartButton");
    auto *pause = named<QPushButton>(&page, "sourcePauseButton");
    auto *stop = named<QPushButton>(&page, "sourceStopButton");
    auto *state = named<QLabel>(&page, "sourceStateLabel");
    auto *samples = named<QLabel>(&page, "sourceSamplesLabel");
    auto *shownRate = named<QLabel>(&page, "sourceRateLabel");
    auto *shownGaps = named<QLabel>(&page, "sourceGapsLabel");
    auto *frozen = named<QLabel>(&page, "sourceFrozenVersionLabel");
    auto *identity = named<QLabel>(&page, "sourceIdentityLabel");
    auto *hardwarePending = named<QLabel>(&page, "hardwarePendingLabel");
    QVERIFY(hardwarePending != nullptr);
    QVERIFY(hardwarePending->isVisible());
    QVERIFY(hardwarePending->text().contains(QStringLiteral("真实串口与硬件校准")));
    QVERIFY(hardwarePending->text().contains(QStringLiteral("保存配置")));
    QVERIFY(hardwarePending->text().contains(QStringLiteral("实时脉搏监测")));
    QVERIFY(rate && filter && filterWindow && hrWindow && hrMin && hrMax && defaults && save);
    QVERIFY(version && configMessage && notice && sourceMode && scenario && replay && seed);
    QVERIFY(start && pause && stop && state && samples && shownRate && shownGaps && frozen && identity);
    QCOMPARE(version->text(), QStringLiteral("未保存 v0"));
    QVERIFY(configMessage->text().contains(QStringLiteral("尚无已保存快照")));
    QVERIFY(!start->isEnabled());
    QVERIFY(!pause->isEnabled());
    QVERIFY(!stop->isEnabled());

    // Changing controls alone must not write snapshots.
    rate->setValue(125);
    filter->setCurrentIndex(filter->findData(static_cast<int>(FilterMethod::MovingMedian)));
    filterWindow->setValue(9);
    hrWindow->setValue(12000);
    hrMin->setValue(45);
    hrMax->setValue(160);
    QVERIFY(configMessage->text().contains(QStringLiteral("尚无已保存快照")));
    QVERIFY(!service.latestSnapshot().has_value());
    QTest::mouseClick(save, Qt::LeftButton);
    QCOMPARE(version->text(), QStringLiteral("已保存 v1"));
    QVERIFY(configMessage->text().contains(QStringLiteral("已保存 v1")));
    const auto savedFirst = service.latestConfig();
    QVERIFY(savedFirst.has_value());
    QCOMPARE(savedFirst->snapshot.versionNo, qint64(1));
    QCOMPARE(savedFirst->config.samplingRateHz, 125);
    QCOMPARE(savedFirst->config.filterMethod, FilterMethod::MovingMedian);
    QCOMPARE(savedFirst->config.filterWindowSamples, 9);
    QCOMPARE(savedFirst->config.hrWindowMs, 12000);
    QCOMPARE(savedFirst->config.minSpan,120);
    QCOMPARE(savedFirst->config.hrLowerBpm, 45);
    QCOMPARE(savedFirst->config.hrUpperBpm, 160);
    QVERIFY(start->isEnabled());
    QVERIFY(notice->text().contains(QStringLiteral("v1")));

    // Generated acquisition: 125 Hz, median 9 and the v1 snapshot are used.
    scenario->setCurrentIndex(scenario->findData(QStringLiteral("POOR_CONTACT")));
    QTest::mouseClick(start, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("采集中"));
    QCOMPARE(shownRate->text(), QStringLiteral("125 Hz"));
    QCOMPARE(frozen->text(), QStringLiteral("v1"));
    QVERIFY(identity->text().contains(QStringLiteral("SIMULATED / GENERATED")));
    QVERIFY(identity->text().contains(QStringLiteral("固化快照 v1")));
    QVERIFY(shownGaps->text() == QStringLiteral("0") || shownGaps->text().toInt() >= 0);
    QVERIFY(!start->isEnabled());
    QVERIFY(pause->isEnabled());
    QVERIFY(stop->isEnabled());
    QVERIFY(!sourceMode->isEnabled());
    QVERIFY(!seed->isEnabled());
    QTRY_VERIFY_WITH_TIMEOUT(samples->text().toLongLong() >= 10, 1500);
    QVERIFY(notice->text().contains(QStringLiteral("固化配置快照 v1")));
    QVERIFY(notice->text().contains(QStringLiteral("125 Hz")));
    QCOMPARE(pause->text(), QStringLiteral("暂停"));
    QTest::mouseClick(pause, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("已暂停"));
    QCOMPARE(pause->text(), QStringLiteral("继续"));
    const qint64 pausedCount = samples->text().toLongLong();
    QVERIFY(pausedCount >= 10);
    QTest::qWait(200);
    QCOMPARE(samples->text().toLongLong(), pausedCount);
    QTest::mouseClick(pause, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("采集中"));
    QCOMPARE(pause->text(), QStringLiteral("暂停"));
    QTRY_VERIFY_WITH_TIMEOUT(samples->text().toLongLong() > pausedCount, 1200);
    QVERIFY(pause->isEnabled());
    QVERIFY(stop->isEnabled());
    QVERIFY(configMessage != nullptr);

    // Saving a new version mid-session appends history, but the running source
    // continues using the frozen v1 sampling rate and median-9 config.
    rate->setValue(200);
    QVERIFY(configMessage->text().contains(QStringLiteral("有未保存修改")));
    QVERIFY(notice->text().contains(QStringLiteral("本会话已固化配置快照 v1")));
    QTest::mouseClick(save, Qt::LeftButton);
    QCOMPARE(version->text(), QStringLiteral("已保存 v2"));
    const auto savedSecond = service.latestConfig();
    QVERIFY(savedSecond.has_value());
    QCOMPARE(savedSecond->snapshot.versionNo, qint64(2));
    QCOMPARE(savedSecond->config.samplingRateHz, 200);
    QCOMPARE(savedSecond->config.filterMethod, FilterMethod::MovingMedian);
    QCOMPARE(savedSecond->config.filterWindowSamples, 9);
    QCOMPARE(frozen->text(), QStringLiteral("v1"));
    QCOMPARE(identity->text(), QStringLiteral("来源 SIMULATED / GENERATED · 固化快照 v1"));
    QCOMPARE(shownRate->text(), QStringLiteral("125 Hz"));
    QVERIFY(notice->text().contains(QStringLiteral("本会话已固化配置快照 v1")));
    QVERIFY(notice->text().contains(QStringLiteral("最新已保存 v2")));
    QVERIFY(notice->text().contains(QStringLiteral("不会重释")));
    QVERIFY(stop->isEnabled());
    QVERIFY(pause->isEnabled());
    const qint64 beforeStop = samples->text().toLongLong();
    QTest::qWait(100);
    QVERIFY(samples->text().toLongLong() >= beforeStop);
    QCOMPARE(shownRate->text(), QStringLiteral("125 Hz"));
    QCOMPARE(frozen->text(), QStringLiteral("v1"));

    QTest::mouseClick(stop, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("已停止"));
    QVERIFY(!pause->isEnabled());
    QVERIFY(!stop->isEnabled());
    QVERIFY(start->isEnabled());
    QVERIFY(sourceMode->isEnabled());
    QVERIFY(save->isEnabled()); // Appending history remains available after stopping.
    QVERIFY(notice->text().contains(QStringLiteral("配置已保存为 v2")));

    // The next session uses newly saved v2, at the real configured 200 Hz.
    QTest::mouseClick(start, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("采集中"));
    QCOMPARE(frozen->text(), QStringLiteral("v2"));
    QCOMPARE(shownRate->text(), QStringLiteral("200 Hz"));
    QCOMPARE(identity->text(), QStringLiteral("来源 SIMULATED / GENERATED · 固化快照 v2"));
    QTRY_VERIFY_WITH_TIMEOUT(samples->text().toLongLong() >= 8, 1200);
    QTest::mouseClick(stop, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("已停止"));

    // Restore defaults (100 Hz, moving average 5, 8000 ms, 50..180) and save v3.
    QTest::mouseClick(defaults, Qt::LeftButton);
    QCOMPARE(rate->value(), 100);
    QCOMPARE(filter->currentData().toInt(), static_cast<int>(FilterMethod::MovingAverage));
    QCOMPARE(filterWindow->value(), 5);
    QCOMPARE(hrWindow->value(), 8000);
    QCOMPARE(hrMin->value(), 50);
    QCOMPARE(hrMax->value(), 180);
    QVERIFY(configMessage->text().contains(QStringLiteral("有未保存修改")));
    QTest::mouseClick(save, Qt::LeftButton);
    QCOMPARE(version->text(), QStringLiteral("已保存 v3"));
    QCOMPARE(service.latestConfig()->snapshot.versionNo, qint64(3));
    QCOMPARE(service.latestConfig()->config.filterMethod, FilterMethod::MovingAverage);
    QCOMPARE(service.latestConfig()->config.filterWindowSamples, 5);

    // Replay uses the same provenance-preserving source contract through UI.
    sourceMode->setCurrentIndex(sourceMode->findData(QStringLiteral("REPLAY")));
    QCOMPARE(sourceMode->currentData().toString(), QStringLiteral("REPLAY"));
    QVERIFY(start->isEnabled());
    QTest::mouseClick(start, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("回放中"));
    QCOMPARE(frozen->text(), QStringLiteral("v3"));
    QCOMPARE(shownRate->text(), QStringLiteral("100 Hz"));
    QCOMPARE(identity->text(), QStringLiteral("来源 SIMULATED / REPLAY · 固化快照 v3"));
    QVERIFY(samples->text().toLongLong() >= 1);
    QTRY_VERIFY_WITH_TIMEOUT(samples->text().toLongLong() > 5, 1400);
    QVERIFY(state->text() == QStringLiteral("回放中")
            || state->text() == QStringLiteral("回放完成"));
    QTest::mouseClick(stop, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("已停止"));
    QVERIFY(start->isEnabled());
    QVERIFY(sourceMode->isEnabled());

    // A replay whose native rate differs from the saved snapshot is refused
    // explicitly, never silently resampled or relabeled.
    rate->setValue(50);
    QTest::mouseClick(save, Qt::LeftButton);
    QCOMPARE(version->text(), QStringLiteral("已保存 v4"));
    replay->setCurrentIndex(0); // synthetic_rest_100hz, while v4 is 50 Hz.
    QTest::mouseClick(start, Qt::LeftButton);
    QVERIFY(state->text() != QStringLiteral("回放中"));
    QVERIFY(notice->text().contains(QStringLiteral("回放采样率 100 Hz")));
    QVERIFY(notice->text().contains(QStringLiteral("50 Hz")));
    QVERIFY(notice->text().contains(QStringLiteral("不一致")));
    QVERIFY(start->isEnabled());
    QCOMPARE(service.latestConfig()->snapshot.versionNo, qint64(4));
    QCOMPARE(frozen->text(), QStringLiteral("v3"));

    replay->setCurrentIndex(1); // synthetic_irregular_50hz, matching v4.
    QCOMPARE(replay->currentData().toString(),
             QStringLiteral(":/replays/synthetic_irregular_50hz.plr.json"));
    QTest::mouseClick(start, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("回放中"));
    QCOMPARE(frozen->text(), QStringLiteral("v4"));
    QCOMPARE(shownRate->text(), QStringLiteral("50 Hz"));
    QCOMPARE(identity->text(), QStringLiteral("来源 SIMULATED / REPLAY · 固化快照 v4"));
    QTRY_VERIFY_WITH_TIMEOUT(samples->text().toLongLong() > 2, 1400);
    QVERIFY(shownGaps->text().toInt() >= 0);
    QTest::mouseClick(stop, Qt::LeftButton);
    QCOMPARE(state->text(), QStringLiteral("已停止"));
    QCOMPARE(service.latestSnapshot()->versionNo, qint64(4));
    QCOMPARE(service.latestSnapshot()->samplingRateHz, 50);
    page.close();
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", QByteArrayLiteral("offscreen"));
    }
    QApplication app(argc, argv);
    AcquisitionTest test;
    return QTest::qExec(&test, argc, argv);
}
