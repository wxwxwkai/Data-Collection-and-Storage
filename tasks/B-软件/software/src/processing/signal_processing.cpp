#include "processing/signal_processing.h"

namespace pulselab::processing {

domain::ModuleDescriptor descriptor()
{
    return {
        QStringLiteral("processing"),
        QStringLiteral("信号处理"),
        QStringLiteral("滤波、心率计算、信号质量与无效判定"),
        QStringLiteral("步骤 06"),
        false
    };
}

} // namespace pulselab::processing
