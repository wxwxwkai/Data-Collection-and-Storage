#include "datasource/data_source.h"

namespace pulselab::datasource {

QString sourceStateLabel(SourceState state)
{
    switch (state) {
    case SourceState::Stopped:
        return QStringLiteral("已停止");
    case SourceState::Running:
        return QStringLiteral("采集中");
    case SourceState::Paused:
        return QStringLiteral("已暂停");
    case SourceState::Finished:
        return QStringLiteral("已完成");
    case SourceState::Error:
        return QStringLiteral("异常");
    }
    return {};
}

DataSource::DataSource(QObject *parent)
    : QObject(parent)
{
}

DataSource::~DataSource() = default;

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
