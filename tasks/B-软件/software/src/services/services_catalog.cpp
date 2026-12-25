#include "services/services_catalog.h"

#include "datasource/data_source.h"
#include "processing/signal_processing.h"
#include "storage/storage_service.h"

namespace pulselab::services {

QVector<domain::ModuleDescriptor> moduleCatalog()
{
    using domain::ModuleDescriptor;
    return {
        storage::descriptor(),
        datasource::descriptor(),
        processing::descriptor(),
        ModuleDescriptor{
            QStringLiteral("services"),
            QStringLiteral("业务服务与报告"),
            QStringLiteral("档案、监测、告警、查询与导出规则"),
            QStringLiteral("步骤 04、07–10"),
            false
        },
        ModuleDescriptor{
            QStringLiteral("ui"),
            QStringLiteral("Qt Widgets 界面"),
            QStringLiteral("六页导航与无数据设计预览"),
            QStringLiteral("步骤 02 · 当前"),
            true
        }
    };
}

} // namespace pulselab::services
