#pragma once

#include "domain/module_descriptor.h"

#include <QVector>

namespace pulselab::services {

// Returns only build-stage descriptors; calling it has no I/O side effects.
QVector<domain::ModuleDescriptor> moduleCatalog();

} // namespace pulselab::services
