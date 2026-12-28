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
class SubjectDeviceService final {
public:
    explicit SubjectDeviceService(storage::Database &database);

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
    storage::StorageRepository m_repository;
};

} // namespace pulselab::services
