#include "domain/domain_types.h"

namespace pulselab::domain {

QString originLabel(DataOrigin origin)
{
    switch (origin) {
    case DataOrigin::Simulated:
        return QStringLiteral("模拟");
    case DataOrigin::Real:
        return QStringLiteral("真实设备");
    case DataOrigin::Unknown:
    default:
        return QStringLiteral("未选择");
    }
}

} // namespace pulselab::domain
