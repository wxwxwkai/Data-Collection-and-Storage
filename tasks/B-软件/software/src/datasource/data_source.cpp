#include "datasource/data_source.h"

namespace pulselab::datasource {

domain::ModuleDescriptor descriptor()
{
    return {
        QStringLiteral("datasource"),
        QStringLiteral("数据源与采集输入"),
        QStringLiteral("模拟数据源、回放与真实设备适配"),
        QStringLiteral("步骤 05"),
        false
    };
}

} // namespace pulselab::datasource
