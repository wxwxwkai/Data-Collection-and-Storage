#pragma once

#include <QString>

namespace pulselab::domain {

// A retained sample must never be mistaken for a simulated or real reading.
enum class DataOrigin {
    Unknown,
    Simulated,
    Real
};

QString originLabel(DataOrigin origin);

} // namespace pulselab::domain
