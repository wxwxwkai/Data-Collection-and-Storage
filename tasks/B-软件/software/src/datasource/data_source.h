#pragma once

#include "domain/module_descriptor.h"

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QVector>

#include <memory>

namespace pulselab::datasource {

domain::ModuleDescriptor descriptor();

enum class SourceState {
    Stopped,
    Running,
    Paused,
    Finished,
    Error
};

QString sourceStateLabel(SourceState state);

// One unmodified synthetic ADC reading. sourceSeq is a source-local sample
// suffix, never a measurement identity or a replacement for sampledAtUtcMs.
struct SourceSample {
    qint64 sourceSeq = 0;
    qint64 sampledAtUtcMs = 0;
    qint64 rawAdc = 0;
    QString deviceStatus;
    qint64 deviceUs = -1;
    bool reliable = true;
};

// Inclusive sequence range with wall-clock bounds of its first/last missing
// sample. A gap describes absence of data; it is never converted to a zero.
struct SourceGap {
    qint64 missingFromSeq = 0;
    qint64 missingToSeq = 0;
    qint64 startedAtUtcMs = 0;
    qint64 endedAtUtcMs = 0;
};

struct DataBatch {
    QString origin;
    QString inputMode;
    QString sourceLabel;
    QString scenarioKey;
    bool synthetic = true;
    int samplingRateHz = 0;
    quint64 batchIndex = 0;
    QVector<SourceSample> samples;
    QVector<SourceGap> gaps;
};

// Common, toolkit-native source contract. All state changes are synchronous
// Qt signals; callers must inspect state() and may ignore late timer events.
class DataSource : public QObject {
    Q_OBJECT
public:
    explicit DataSource(QObject *parent = nullptr);
    ~DataSource() override;

    virtual QString origin() const = 0;
    virtual QString inputMode() const = 0;
    virtual QString sourceLabel() const = 0;
    virtual bool isSynthetic() const = 0;
    virtual SourceState state() const = 0;

    virtual bool start() = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual void stop() = 0;

signals:
    void batchGenerated(const pulselab::datasource::DataBatch &batch);
    void stateChanged(pulselab::datasource::SourceState state, const QString &reason);
    void sourceError(const QString &message);
};

} // namespace pulselab::datasource

Q_DECLARE_METATYPE(pulselab::datasource::SourceState)
Q_DECLARE_METATYPE(pulselab::datasource::DataBatch)
