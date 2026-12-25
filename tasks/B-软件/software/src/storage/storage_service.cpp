#include "storage/storage_service.h"

namespace pulselab::storage {

domain::ModuleDescriptor descriptor()
{
    return {
        QStringLiteral("storage"),
        QStringLiteral("数据库与存储"),
        QStringLiteral("数据字典、约束、事务与备份恢复"),
        QStringLiteral("步骤 03"),
        false
    };
}

} // namespace pulselab::storage
