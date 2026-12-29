#pragma once

#include <QObject>

class AcquisitionTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void realPortProtocolRejectsSimulator();
    void configurationValidationAndStoredRoundTrip();
    void snapshotsAreVersionedPersistentAndImmutable();
    void simulatorIsDeterministicAndCoversAllScenarios();
    void simulatorRateControlsDeliveryAndDropoutsAreRecorded();
    void replayRejectsInvalidOrMislabeledFilesAndPlaysPausedData();
    void connectionPagePersistsHardwareSettings();
};
