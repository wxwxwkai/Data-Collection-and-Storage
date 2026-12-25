#pragma once

#include <QObject>

// The QtTest meta-object is generated explicitly into tst_storage_moc.cpp.
// This keeps the test build independent of AUTOMOC on non-ASCII source paths.
class StorageTest : public QObject {
    Q_OBJECT

private slots:
    void migrationIsAtomicAndRepeatable();
    void pathsPragmasAndIndexes();
    void repositoryRoundTripAndQueries();
    void constraintsRejectInvalidFacts();
    void batchesRollbackWithoutPartialRows();
    void alertsAndAcknowledgementsAreAppendOnly();
    void backupRestoreRoundTripAndIsolation();
    void backupRejectsTamperingAndUnsafeTargets();
};
