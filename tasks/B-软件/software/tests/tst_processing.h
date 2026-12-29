#pragma once

#include <QObject>

class ProcessingTest final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void liveWindowSurvivesBriefDisturbancesAfterWarmup();
    void factoryHonorsFrozenConfigurationAndWindowSizes();
    void causalFiltersAndResultMetadataAreTraceable();
    void warmupRequiresAFullWindowBeforeAnyHeartRate();
    void representativeScenariosAndFiltersRejectUnreliableSignals();
    void configuredHeartRateBoundsAreNeverBypassed();
    void sineBoundaryHeartRatesStayWithinTolerance();
    void gapsTimestampDiscontinuitiesAndResetDiscardPartialHistory();
    void contactLossAndSaturationAreExplicitReasons();
    void sameContextAndRawWindowAreDeterministic();
    void changingFrozenContextChangesMetadataAndOutput();
};
