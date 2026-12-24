#include "ui/pages/monitoring_page.h"

#include "ui/theme.h"
#include "ui/widgets/icon_label.h"
#include "ui/widgets/page_header.h"
#include "ui/widgets/ui_kit.h"
#include "ui/widgets/visual_widgets.h"

#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>

namespace pulselab::ui {

namespace {

QWidget *makeMetricCell(QWidget *parent,
                        const QString &iconName,
                        const QString &iconColor,
                        const QString &iconBackground,
                        const QString &label,
                        const QString &value,
                        const QString &unit)
{
    auto *cell = new QWidget(parent);
    auto *layout = new QHBoxLayout(cell);
    layout->setContentsMargins(15, 10, 14, 10);
    layout->setSpacing(12);
    layout->addWidget(makeIconTile(iconName, iconColor, iconBackground, 42, 13, cell),
                      Qt::AlignVCenter);
    auto *text = new QVBoxLayout;
    text->setContentsMargins(0, 0, 0, 0);
    text->setSpacing(2);
    text->addWidget(makeLabel(label, QStringLiteral("metricLabel"), cell));
    auto *valueRow = new QHBoxLayout;
    valueRow->setContentsMargins(0, 0, 0, 0);
    valueRow->setSpacing(6);
    valueRow->addWidget(makeLabel(value, QStringLiteral("metricValue"), cell), 0, Qt::AlignBaseline);
    if (!unit.isEmpty()) {
        valueRow->addWidget(makeLabel(unit, QStringLiteral("metricUnit"), cell), 0, Qt::AlignBaseline);
    }
    valueRow->addStretch();
    text->addLayout(valueRow);
    layout->addLayout(text, 1);
    return cell;
}

QLabel *makeLegendDot(const QString &color, QWidget *parent)
{
    auto *dot = new QLabel(QStringLiteral("●"), parent);
    dot->setStyleSheet(QStringLiteral("color: %1; font-size: 9px;").arg(color));
    return dot;
}

} // namespace

MonitoringPage::MonitoringPage(QWidget *parent)
    : PreviewPage(QStringLiteral("page_monitoring"), parent)
{
    auto *header = new PageHeader(
        QStringLiteral("实时脉搏监测"),
        QStringLiteral("原始波形、心率与信号质量在这里同步呈现"),
        this);
    auto *startButton = makeButton(QStringLiteral("开始监测"), QStringLiteral("primary"),
                                   QStringLiteral("play"), this);
    startButton->setMinimumWidth(124);
    auto *stopButton = makeButton(QStringLiteral("结束监测"), QStringLiteral("ghost"),
                                  QStringLiteral("stop"), this);
    stopButton->setEnabled(false);
    stopButton->setCursor(Qt::ArrowCursor);
    header->addAction(startButton);
    header->addAction(stopButton);
    contentLayout()->addWidget(header);

    auto *mainRow = new QHBoxLayout;
    mainRow->setContentsMargins(0, 0, 0, 0);
    mainRow->setSpacing(18);

    // ---- Heart-rate ring placeholder --------------------------------------
    auto *heartCard = makeCard(QStringLiteral("card"), this);
    heartCard->setMinimumWidth(345);
    auto *heartLayout = new QVBoxLayout(heartCard);
    heartLayout->setContentsMargins(24, 21, 24, 21);
    heartLayout->setSpacing(0);
    auto *heartTop = new QHBoxLayout;
    heartTop->setContentsMargins(0, 0, 0, 0);
    heartTop->addWidget(makeLabel(QStringLiteral("实时心率"), QStringLiteral("cardTitle"), heartCard));
    heartTop->addStretch();
    heartTop->addWidget(makePill(QStringLiteral("等待测量"), QStringLiteral("neutral"), heartCard));
    heartLayout->addLayout(heartTop);
    heartLayout->addStretch(1);
    heartLayout->addWidget(new HeartRing(heartCard), 0, Qt::AlignHCenter);
    heartLayout->addSpacing(4);
    auto *heartTitle = makeLabel(QStringLiteral("等待首次有效心率"),
                                 QStringLiteral("emptyTitle"), heartCard);
    heartTitle->setAlignment(Qt::AlignHCenter);
    heartLayout->addWidget(heartTitle);
    heartLayout->addSpacing(5);
    auto *heartBody = makeLabel(QStringLiteral("开始监测并接收数据后显示"),
                                QStringLiteral("emptyBody"), heartCard);
    heartBody->setAlignment(Qt::AlignHCenter);
    heartLayout->addWidget(heartBody);
    heartLayout->addStretch(1);
    mainRow->addWidget(heartCard, 4);

    // ---- PPG waveform placeholder -----------------------------------------
    auto *waveCard = makeCard(QStringLiteral("card"), this);
    auto *waveLayout = new QVBoxLayout(waveCard);
    waveLayout->setContentsMargins(24, 21, 24, 19);
    waveLayout->setSpacing(0);
    auto *waveTop = new QHBoxLayout;
    waveTop->setContentsMargins(0, 0, 0, 0);
    waveTop->setSpacing(12);
    auto *waveTitles = new QVBoxLayout;
    waveTitles->setContentsMargins(0, 0, 0, 0);
    waveTitles->setSpacing(3);
    waveTitles->addWidget(makeLabel(QStringLiteral("PPG 原始波形"),
                                    QStringLiteral("cardTitle"), waveCard));
    waveTitles->addWidget(makeLabel(QStringLiteral("光电容积脉搏波 · 原始采样区"),
                                    QStringLiteral("muted"), waveCard));
    waveTop->addLayout(waveTitles);
    waveTop->addStretch();
    waveTop->addWidget(makePill(QStringLiteral("示意 · 尚未采样"),
                                QStringLiteral("amber"), waveCard), 0, Qt::AlignTop);
    waveLayout->addLayout(waveTop);
    waveLayout->addSpacing(12);
    waveLayout->addWidget(new WaveformPreview(waveCard), 1);
    waveLayout->addSpacing(11);

    auto *legend = new QHBoxLayout;
    legend->setContentsMargins(2, 0, 2, 0);
    legend->setSpacing(7);
    legend->addWidget(makeLegendDot(QStringLiteral("#698FF5"), waveCard));
    legend->addWidget(makeLabel(QStringLiteral("原始采样示意"), QStringLiteral("muted"), waveCard));
    legend->addSpacing(13);
    legend->addWidget(makeLegendDot(QStringLiteral("#28BFB6"), waveCard));
    legend->addWidget(makeLabel(QStringLiteral("处理波形示意"), QStringLiteral("muted"), waveCard));
    legend->addStretch();
    legend->addWidget(makeLabel(QStringLiteral("采样频率  -- Hz"),
                                QStringLiteral("muted"), waveCard));
    waveLayout->addLayout(legend);
    mainRow->addWidget(waveCard, 7);
    contentLayout()->addLayout(mainRow, 1);

    // ---- Compact metric strip ---------------------------------------------
    auto *metrics = makeCard(QStringLiteral("card"), this);
    metrics->setFixedHeight(98);
    auto *metricLayout = new QHBoxLayout(metrics);
    metricLayout->setContentsMargins(5, 8, 5, 8);
    metricLayout->setSpacing(0);
    metricLayout->addWidget(makeMetricCell(
        metrics, QStringLiteral("activity"), QStringLiteral("#346FF4"), QStringLiteral("#EAF2FF"),
        QStringLiteral("信号质量"), QStringLiteral("--"), QStringLiteral("待评估")), 1);
    metricLayout->addWidget(makeVerticalRule(metrics));
    metricLayout->addWidget(makeMetricCell(
        metrics, QStringLiteral("database"), QStringLiteral("#149BAC"), QStringLiteral("#E1F7FA"),
        QStringLiteral("数据来源"), QStringLiteral("未选择"), QString()), 1);
    metricLayout->addWidget(makeVerticalRule(metrics));
    metricLayout->addWidget(makeMetricCell(
        metrics, QStringLiteral("heart-pulse"), QStringLiteral("#6A66DB"), QStringLiteral("#EEEFFF"),
        QStringLiteral("当前会话"), QStringLiteral("未开始"), QString()), 1);
    metricLayout->addWidget(makeVerticalRule(metrics));
    metricLayout->addWidget(makeMetricCell(
        metrics, QStringLiteral("clock"), QStringLiteral("#D78748"), QStringLiteral("#FFF0E3"),
        QStringLiteral("采集时长"), QStringLiteral("--:--"), QString()), 1);
    contentLayout()->addWidget(metrics);

    // ---- Planned processing pipeline --------------------------------------
    auto *pipeline = makeCard(QStringLiteral("softBlueCard"), this);
    auto *pipelineLayout = new QHBoxLayout(pipeline);
    pipelineLayout->setContentsMargins(17, 10, 17, 10);
    pipelineLayout->setSpacing(8);
    pipelineLayout->addWidget(new IconLabel(QStringLiteral("activity"),
                                            QColor(QStringLiteral("#3E76E8")), 18, pipeline));
    pipelineLayout->addWidget(makeLabel(QStringLiteral("数据流程"), QStringLiteral("bodyDark"),
                                        pipeline));
    pipelineLayout->addSpacing(6);
    const QList<QPair<QString, QString>> stages = {
        {QStringLiteral("原始采样"), QStringLiteral("blue")},
        {QStringLiteral("滤波处理"), QStringLiteral("cyan")},
        {QStringLiteral("心率计算"), QStringLiteral("violet")},
        {QStringLiteral("质量评估"), QStringLiteral("mint")}
    };
    for (int i = 0; i < stages.size(); ++i) {
        pipelineLayout->addWidget(makePill(stages.at(i).first, stages.at(i).second, pipeline));
        if (i + 1 < stages.size()) {
            pipelineLayout->addWidget(new IconLabel(QStringLiteral("arrow-right"),
                                                    QColor(QStringLiteral("#9CB1CF")), 15, pipeline));
        }
    }
    pipelineLayout->addStretch();
    pipelineLayout->addWidget(makeLabel(QStringLiteral("步骤 02 仅展示界面与流程"),
                                        QStringLiteral("muted"), pipeline));
    contentLayout()->addWidget(pipeline);

    theme::addShadow(heartCard, 34, 9, 20);
    theme::addShadow(waveCard, 34, 9, 20);

    connect(startButton, &QPushButton::clicked, this, [this] {
        notifyPreview(QStringLiteral("实时采样与波形显示"));
    });
}

} // namespace pulselab::ui
