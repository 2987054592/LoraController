#include "pagehelper.h"
#include "ui_pagehelper.h"

#include <QKeyEvent>
#include <QSignalBlocker>

pagehelper::pagehelper(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::pagehelper)
{
    ui->setupUi(this);
    // 自定义 QWidget 子类作为子控件时，需开启该属性 QSS 的 background 才会实际绘制
    setAttribute(Qt::WA_StyledBackground, true);
    connect(ui->comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                emit pageSizeChanged(getComboxItemPayload());
            });
    connect(ui->toolButton, &QToolButton::clicked,
            this, &pagehelper::preVPageRequested);
    connect(ui->toolButton_2, &QToolButton::clicked,
            this, &pagehelper::nextPageRequested);
    // keyboardTracking 已关掉（见 .ui），valueChanged 只在回车/失焦提交时发一次
    connect(ui->spinBox, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &pagehelper::pageJumpRequested);
}

/* 回车由 spinBox 先处理（提交输入值），但它不消费事件，会继续沿父链冒泡到
 * 外层 QDialog，被当成"默认按钮"触发 accept() 把弹窗关掉。这里 accept 掉即可，
 * 跳页仍由 spinBox 的 valueChanged 发出，不用再手动发一次。 */
void pagehelper::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

pagehelper::~pagehelper()
{
    delete ui;
}

void pagehelper::setComboxItem(const QString &text, int payload) {
    ui->comboBox->addItem(text, payload);
}

int pagehelper::getComboxItemPayload() const {
    return ui->comboBox->currentData().toInt();
}

void pagehelper::setLabel(const QString &text) {
    ui->label->setText(text);
}

void pagehelper::setPageRange(int current, int total) {
    // 空结果也按一页算，避免跳页框出现 1..0 这种非法区间
    const int pages = qMax(1, total);
    QSignalBlocker blocker(ui->spinBox);
    ui->spinBox->setRange(1, pages);
    ui->spinBox->setValue(qBound(1, current, pages));
    ui->label->setText(QStringLiteral("总共 %1 页").arg(pages));
}