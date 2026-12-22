"""Declarative content for the six placeholder pages shown in the step-2 shell.

Nothing on these pages is a working feature. They document the planned scope
and the current boundary so that a placeholder is never mistaken for real data.
"""

from __future__ import annotations

from dataclasses import dataclass


@dataclass(frozen=True)
class PageSpec:
    key: str
    number: str
    nav_title: str
    title: str
    priority: str
    status: str
    summary: str
    planned: tuple[str, ...]
    boundary: str


PAGE_SPECS: tuple[PageSpec, ...] = (
    PageSpec(
        key="subject_device",
        number="01",
        nav_title="受测者与设备管理",
        title="受测者与设备管理",
        priority="第三优先",
        status="占位页面 · 待实现",
        summary="管理教学假名受测者和设备档案，只收集教学所需的最少信息。",
        planned=(
            "教学假名受测者的新增、查看与必要修改",
            "设备登记、查看与合规关联",
            "空值、重复、超长和非法状态校验",
        ),
        boundary=(
            "当前没有可用的受测者或设备数据，也没有连接真实设备。"
            "不会收集真实身份、病历或人脸；无实测数据时，设备状态将显示“未知”。"
        ),
    ),
    PageSpec(
        key="acquisition",
        number="02",
        nav_title="连接、采集与校准",
        title="连接、采集与校准",
        priority="依赖 A · 当前仅外壳",
        status="界面外壳 · 等待协议与校准文档冻结",
        summary="未来在这里查看设备连接状态、采样状态、采样频率确认与校准留痕。",
        planned=(
            "真实串口源与明确标注 SIMULATED 的合成/回放入口",
            "按冻结协议设置并确认采样频率",
            "按 A 的校准流程执行并保存校准记录",
        ),
        boundary=(
            "当前不会打开任何串口，不解析未知帧，也不执行或编造校准步骤。"
            "等待 hardware/protocol/serial-v1.md 与 hardware/docs/calibration.md 冻结。"
        ),
    ),
    PageSpec(
        key="monitoring",
        number="03",
        nav_title="实时脉搏监测",
        title="实时脉搏监测",
        priority="第二优先",
        status="占位页面 · 待实现",
        summary="用 Qt 原生绘图显示原始与处理后脉搏波形、当前心率或“计算中/无效”、信号质量与采集状态。",
        planned=(
            "可配置的滤波方法、参数与心率计算参数",
            "原始/处理后波形、心率状态与信号质量",
            "带来源标识、可追溯的处理结果持久化",
        ),
        boundary=(
            "当前没有采集流，也没有算法结果；不显示虚构心率或诊断结论。"
            "后续合成数据必须醒目标注 SIMULATED，无有效信号时不得强行报心率。"
        ),
    ),
    PageSpec(
        key="alarms",
        number="04",
        nav_title="异常告警与确认",
        title="异常告警与确认",
        priority="第二优先",
        status="占位页面 · 待实现",
        summary="配置阈值与规则，在异常时形成持久告警，并记录确认人和处理备注。",
        planned=(
            "阈值/规则配置与实时判定",
            "告警触发记录、确认处理记录与筛选",
            "重复触发、冷却或去重策略及边界测试",
        ),
        boundary=(
            "当前不会产生任何告警。后续确认操作不会删除触发事实；"
            "无信号不得误报为心率异常，告警用语不构成医疗诊断。"
        ),
    ),
    PageSpec(
        key="history",
        number="05",
        nav_title="历史趋势分析",
        title="历史趋势分析",
        priority="第三优先",
        status="占位页面 · 待实现",
        summary="按时间范围、教学假名和设备/会话查询数据，用 Qt 原生趋势图、汇总和明细复核结果。",
        planned=(
            "时间范围、受测者假名、设备/会话筛选",
            "Qt 原生趋势图、汇总统计与明细表",
            "时区边界、非法范围与缺失段处理",
        ),
        boundary=(
            "当前还没有 SQLite 数据模型，也没有历史数据可查询。"
            "后续查询须与数据库口径一致，缺失段不能连成看似连续的曲线。"
        ),
    ),
    PageSpec(
        key="reports",
        number="06",
        nav_title="报告导出",
        title="报告导出",
        priority="第三优先",
        status="占位页面 · 待实现",
        summary="在 Qt 应用内生成 PDF 汇总报告和 CSV 明细，保存导出记录、来源与筛选条件。",
        planned=(
            "Qt 原生打印/PDF 汇总报告与 CSV 明细",
            "范围、配置、质量、告警或明确的“无”",
            "导出记录、编码/转义/空集/失败处理",
        ),
        boundary=(
            "当前未实现导出，也不会生成看似正式的报告。"
            "后续报告仅用于教学观察，不作为诊断依据，并醒目标明数据来源。"
        ),
    ),
)

