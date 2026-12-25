#pragma once

#include <QString>

namespace pulselab::domain {

// Lightweight, honest build-stage metadata. It is not a measurement model.
struct ModuleDescriptor {
    QString key;
    QString title;
    QString responsibility;
    QString plannedMilestone;
    bool ready = false;
};

} // namespace pulselab::domain
