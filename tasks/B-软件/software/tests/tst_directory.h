#pragma once

#include <QObject>

class DirectoryTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void serviceValidatesPersistsAndReopensDirectory();
    void directoryPageManagesRegisteredHardware();
    void personalProfilePersistsAndBmiThresholds();
};
