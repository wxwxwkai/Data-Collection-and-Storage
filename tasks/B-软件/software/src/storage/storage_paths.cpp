#include "storage/storage_paths.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace pulselab::storage {

namespace {

QString absoluteClean(const QString &path)
{
    return QDir::cleanPath(QDir(path).absolutePath());
}

} // namespace

StorageLocations StorageLocations::fromRoot(const QString &rootDir)
{
    const QString root = absoluteClean(rootDir);
    return StorageLocations{
        root,
        QDir(root).filePath(QStringLiteral("db/pulselab.sqlite3")),
        QDir(root).filePath(QStringLiteral("backups")),
        QDir(root).filePath(QStringLiteral("exports")),
        QDir(root).filePath(QStringLiteral("attachments"))
    };
}

QString defaultDataRoot()
{
    const QString fromEnvironment = qEnvironmentVariable("PULSELAB_DATA_DIR").trimmed();
    if (!fromEnvironment.isEmpty()) {
        return absoluteClean(fromEnvironment);
    }
    const QString appLocal = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if (!appLocal.isEmpty()) {
        return absoluteClean(appLocal);
    }
    return absoluteClean(QDir(QDir::homePath()).filePath(QStringLiteral(".pulselab")));
}

StorageLocations StorageLocations::fromEnvironment(const QString &overrideRoot)
{
    return fromRoot(overrideRoot.trimmed().isEmpty() ? defaultDataRoot() : overrideRoot);
}

bool StorageLocations::prepare(StorageError *error) const
{
    if (error) {
        *error = StorageError{};
    }
    if (rootDir.trimmed().isEmpty() || databasePath.trimmed().isEmpty()) {
        setStorageError(error, QStringLiteral("STORAGE_LAYOUT"),
                        QStringLiteral("The storage root and database path must not be empty."));
        return false;
    }
    const QStringList dirs = {
        rootDir,
        QFileInfo(databasePath).absolutePath(),
        backupDir,
        exportDir,
        attachmentDir
    };
    for (const QString &dir : dirs) {
        if (!QDir().mkpath(dir) || !QFileInfo(dir).isDir()) {
            setStorageError(error, QStringLiteral("STORAGE_LAYOUT"),
                            QStringLiteral("Cannot create storage directory: %1").arg(QDir::toNativeSeparators(dir)));
            return false;
        }
    }
    return true;
}

} // namespace pulselab::storage
