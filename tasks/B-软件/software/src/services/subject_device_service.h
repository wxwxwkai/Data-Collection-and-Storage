#pragma once

#include "storage/database.h"
#include "storage/storage_repository.h"
#include "storage/storage_types.h"

#include <QString>
#include <QVector>

namespace pulselab::services {

enum class DirectoryError {
    None,
    InvalidSubjectAlias,
    DuplicateSubjectAlias,
    SubjectNotFound,
    InvalidDeviceName,
    DuplicateDeviceCode,
    DeviceNotFound,
    Storage
};

struct DirectoryResult {
    DirectoryError error = DirectoryError::None;
    QString message;

    bool succeeded() const { return error == DirectoryError::None; }
    explicit operator bool() const { return succeeded(); }
};

/**
 * Local teaching directory used by the management page.
 *
 * Validation and conflict messages are returned as values so the native UI
 * can keep the form open and explain how to correct the input. Only simulated
 * devices are authored here; real-device connection is a separate concern.
 */
struct SubjectProfile {
    int age=0;
    QString gender,note;
    int measurements=0;
    qint64 lastTime=0;
    double heightCm=0.0;
    double weightKg=0.0;
};

enum class BmiCategory { Unavailable, Underweight, Normal, Overweight, Obese };

struct BmiAssessment {
    BmiCategory category=BmiCategory::Unavailable;
    double bmi=0.0;
    QString label;
    QString rangeHint;
    bool available() const { return category!=BmiCategory::Unavailable; }
};

/** Chinese adult screening reference for teaching only; never a diagnosis. */
BmiAssessment assessAdultBmi(double heightCm,double weightKg);

class SubjectDeviceService final {
public:
    explicit SubjectDeviceService(storage::Database &database);

    std::optional<SubjectProfile> profile(qint64 subjectId) const;
    bool saveProfile(qint64 subjectId,const SubjectProfile &value);
    QString lastConnection(qint64 deviceId) const;
    DirectoryResult createSubject(const QString &rawAlias,
                                  qint64 nowUtcMs);
    DirectoryResult renameSubject(qint64 subjectId, const QString &rawAlias,
                                  qint64 nowUtcMs);
    DirectoryResult setSubjectActive(qint64 subjectId, bool active,
                                     qint64 nowUtcMs);

    DirectoryResult registerPulseDevice(qint64 nowUtcMs);
    DirectoryResult registerSimulatedDevice(const QString &rawDisplayName,
                                            qint64 nowUtcMs);
    DirectoryResult renameDevice(qint64 deviceId, const QString &rawDisplayName,
                                 qint64 nowUtcMs);
    DirectoryResult setDeviceActive(qint64 deviceId, bool active,
                                    qint64 nowUtcMs);

    QVector<storage::Subject> subjects(QString *errorMessage = nullptr) const;
    QVector<storage::Device> devices(QString *errorMessage = nullptr) const;

private:
    storage::Database &m_database;
    storage::StorageRepository m_repository;
};

} // namespace pulselab::services
