#include "daterangeedit.h"
#include "ui_daterangeedit.h"

#include <QApplication>
#include <QCalendarWidget>
#include <QColor>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScreen>
#include <QTextCharFormat>
#include <QTimer>

namespace {

const char kDayFormat[] = "yyyy:MM:dd";     // 区间文本里单个日期的格式
const char kRangeSeparator[] = " -- ";      // 起止日期之间的分隔

QString dayText(const QDate &date)
{
    return date.toString(QString::fromLatin1(kDayFormat));
}

// 区间内每天的底色：逐日 setDateTextFormat，够用且跨月翻页后依然保留
QTextCharFormat rangeFormat()
{
    QTextCharFormat fmt;
    fmt.setBackground(QColor(0x2f, 0x6f, 0xd0));
    fmt.setForeground(Qt::white);
    return fmt;
}

} // namespace

DateRangeEdit::DateRangeEdit(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::DateRangeEdit)
{
    ui->setupUi(this);
    initPopup();
    refreshText();
}

DateRangeEdit::~DateRangeEdit()
{
    // 应用级过滤器要在 qApp 上摘掉；弹窗挂在 this 上，随本对象一起析构
    if (qApp) {
        qApp->removeEventFilter(this);
    }
    delete ui;
}

QDate DateRangeEdit::startDate() const
{
    return m_start;
}

QDate DateRangeEdit::endDate() const
{
    return m_end;
}

bool DateRangeEdit::isComplete() const
{
    return m_start.isValid() && m_end.isValid();
}

void DateRangeEdit::setStartDate(const QDate &date)
{
    m_pendingStart = QDate();
    if (date.isValid() && m_end.isValid() && date > m_end) {
        m_start = m_end;
        m_end = date;
    } else {
        m_start = date;
    }
    refreshText();
    if (ui->dateRangePopup->isVisible()) {
        applyHighlight();
        refreshHint();
    }
}

void DateRangeEdit::setEndDate(const QDate &date)
{
    m_pendingStart = QDate();
    if (date.isValid() && m_start.isValid() && date < m_start) {
        m_end = m_start;
        m_start = date;
    } else {
        m_end = date;
    }
    refreshText();
    if (ui->dateRangePopup->isVisible()) {
        applyHighlight();
        refreshHint();
    }
}

void DateRangeEdit::setDateRange(const QDate &start, const QDate &end)
{
    if (!start.isValid() || !end.isValid()) {
        clearRange();
        return;
    }
    m_pendingStart = QDate();
    if (start <= end) {
        m_start = start;
        m_end = end;
    } else {
        m_start = end;
        m_end = start;
    }
    refreshText();
    if (ui->dateRangePopup->isVisible()) {
        ui->calendarWidget->setSelectedDate(m_end);
        applyHighlight();
        refreshHint();
    }
}

void DateRangeEdit::clearRange()
{
    m_start = QDate();
    m_end = QDate();
    m_pendingStart = QDate();
    clearHighlight();
    refreshText();
    refreshHint();
}

void DateRangeEdit::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton) {
        handleActivate();
        event->accept();
        return;
    }
    QWidget::mousePressEvent(event);
}

void DateRangeEdit::keyPressEvent(QKeyEvent *event)
{
    if (handleKey(event)) {
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void DateRangeEdit::hideEvent(QHideEvent *event)
{
    // 所属对话框被隐藏/关闭时把弹窗一起收掉，避免留下孤儿窗口
    hidePopup();
    QWidget::hideEvent(event);
}

void DateRangeEdit::changeEvent(QEvent *event)
{
    if (event->type() == QEvent::EnabledChange && !isEnabled()) {
        hidePopup();
    }
    QWidget::changeEvent(event);
}

bool DateRangeEdit::eventFilter(QObject *watched, QEvent *event)
{
    // 鼠标和键盘都落在内部输入框上，这里把它转发给控件的统一逻辑；
    // 点击直接吞掉：不让 QLineEdit 自己抢焦点，焦点统一由 handleActivate 安排
    if (watched == ui->dateLineEdit) {
        if (event->type() == QEvent::MouseButtonPress) {
            if (static_cast<QMouseEvent *>(event)->button() == Qt::LeftButton) {
                handleActivate();
                return true;
            }
        }
        if (event->type() == QEvent::KeyPress
                && handleKey(static_cast<QKeyEvent *>(event))) {
            return true;
        }
    }

    // 弹窗是无边框顶层窗口，没有 Qt::Popup 的键盘抓取；
    // 焦点跑到别的控件时 Esc 也收不到，所以挂在 qApp 上兜住
    if (ui->dateRangePopup->isVisible()
            && event->type() == QEvent::KeyPress
            && static_cast<QKeyEvent *>(event)->key() == Qt::Key_Escape) {
        hidePopup();        // Esc 取消：不写入数据，输入框回到已提交的区间
        return true;
    }
    return QWidget::eventFilter(watched, event);
}

/* 弹窗已经在 .ui 里建好，这里只做运行时配置：改成无边框 Tool 窗口并接线 */
void DateRangeEdit::initPopup()
{
    // 无边框 Tool 窗口，故意不用 Qt::Popup：
    // Qt::Popup 点外面会自动收起，和"两个都选完才消失"冲突，这里自己掌握生命周期
    ui->dateRangePopup->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
    ui->dateRangePopup->hide();

    connect(ui->calendarWidget, &QCalendarWidget::clicked, this, &DateRangeEdit::onDayClicked);

    // 输入框上的点击/按键都要经过 eventFilter，统一走 handleActivate / handleKey
    ui->dateLineEdit->installEventFilter(this);

    if (qApp) {
        qApp->installEventFilter(this);
    }
}

void DateRangeEdit::showPopup()
{
    if (!isEnabled()) {
        return;
    }

    resetPending();     // 每次打开都从"选起点"开始
    ui->calendarWidget->setSelectedDate(isComplete() ? m_end : QDate::currentDate());
    applyHighlight();   // 有完整区间就先把旧区间画出来
    refreshHint();

    ui->dateRangePopup->adjustSize();
    movePopupIntoView(ui->dateLineEdit->mapToGlobal(QPoint(0, ui->dateLineEdit->height() + 2)));
    ui->dateRangePopup->show();
    ui->dateRangePopup->raise();
    ui->dateRangePopup->activateWindow();
    ui->calendarWidget->setFocus();
}

void DateRangeEdit::hidePopup()
{
    // 没选完就收起（Esc / 控件隐藏 / 禁用）：丢掉半成品，输入框回到已提交的区间
    resetPending();
    clearHighlight();
    if (ui->dateRangePopup->isVisible()) {
        ui->dateRangePopup->hide();
    }
    // 日历窗口一收，焦点悬空；还给输入框，之后 Space/Delete 才有落点
    if (isVisible() && isEnabled()) {
        ui->dateLineEdit->setFocus();
    }
}

/* 点击输入框：没选完时点它不收起，否则就绕过了"两个都选"的约束 */
void DateRangeEdit::handleActivate()
{
    if (ui->dateRangePopup->isVisible()) {
        if (isComplete()) {
            hidePopup();
        }
        return;
    }
    showPopup();        // 打开时焦点交给日历
}

/* Space/Enter 打开弹窗，Delete 清空，Esc 取消；其余键交给输入框自己处理 */
bool DateRangeEdit::handleKey(QKeyEvent *event)
{
    switch (event->key()) {
    case Qt::Key_Space:
    case Qt::Key_Return:
    case Qt::Key_Enter:
        if (!ui->dateRangePopup->isVisible()) {
            showPopup();
        }
        return true;
    case Qt::Key_Delete:
        clearRange();
        return true;
    case Qt::Key_Escape:
        if (ui->dateRangePopup->isVisible()) {
            hidePopup();
            return true;
        }
        break;
    default:
        break;
    }
    return false;
}

void DateRangeEdit::resetPending()
{
    m_pendingStart = QDate();
    refreshText();
}

/* 日历上的一天被点：第一次记起点，第二次配终点并提交 */
void DateRangeEdit::onDayClicked(const QDate &date)
{
    if (!date.isValid()) {
        return;
    }

    if (!m_pendingStart.isValid()) {
        // 已有完整区间时，这一天就是新起点，旧终点作废
        m_pendingStart = date;
        refreshText();      // 选点中，输入框留空
        applyHighlight();
        refreshHint();
        return;
    }

    // 起点早、终点晚；点得比起点早就把两者交换
    const QDate start = qMin(m_pendingStart, date);
    const QDate end = qMax(m_pendingStart, date);
    commitRange(start, end);
    ui->calendarWidget->setSelectedDate(end);   // 下次打开停在最后选的这天

    emit dateRangeChanged(m_start, m_end);

    // 延后一帧再收起：此刻日历还在处理这次鼠标事件
    QTimer::singleShot(0, this, &DateRangeEdit::hidePopup);
}

void DateRangeEdit::commitRange(const QDate &start, const QDate &end)
{
    m_pendingStart = QDate();
    m_start = start;
    m_end = end;
    refreshText();
    applyHighlight();
    refreshHint();
}

/* 选点中只标起点；区间完整时标整段（逐日 setDateTextFormat，跨月翻页也保留） */
void DateRangeEdit::applyHighlight()
{
    clearHighlight();

    if (m_pendingStart.isValid()) {
        ui->calendarWidget->setDateTextFormat(m_pendingStart, rangeFormat());
        m_highlighted.append(m_pendingStart);
        return;
    }

    if (!isComplete()) {
        return;
    }

    const QTextCharFormat fmt = rangeFormat();
    for (QDate d = m_start; d <= m_end; d = d.addDays(1)) {
        ui->calendarWidget->setDateTextFormat(d, fmt);
        m_highlighted.append(d);
    }
}

void DateRangeEdit::clearHighlight()
{
    const QList<QDate> dates = m_highlighted;
    m_highlighted.clear();
    for (const QDate &d : dates) {
        ui->calendarWidget->setDateTextFormat(d, QTextCharFormat());
    }
}

void DateRangeEdit::refreshText()
{
    // 选点没完成时输入框留空：上层永远拿不到半成品区间
    if (m_pendingStart.isValid() || !isComplete()) {
        ui->dateLineEdit->setText(QString());
        return;
    }
    ui->dateLineEdit->setText(dayText(m_start) + QString::fromLatin1(kRangeSeparator) + dayText(m_end));
}

void DateRangeEdit::refreshHint()
{
    if (m_pendingStart.isValid()) {
        ui->hintLabel->setText(QStringLiteral("起点 %1，请选择终止日期").arg(dayText(m_pendingStart)));
    } else if (isComplete()) {
        ui->hintLabel->setText(QStringLiteral("当前区间 %1 -- %2，点任意日期重新选起点")
                                   .arg(dayText(m_start), dayText(m_end)));
    } else {
        ui->hintLabel->setText(QStringLiteral("请选择起始日期"));
    }
}

/* 贴着输入框下沿放；下方放不下就翻到上方，右侧溢出就左移，最后收进屏幕可用区 */
void DateRangeEdit::movePopupIntoView(const QPoint &anchor)
{
    const QSize size = ui->dateRangePopup->size();

    QScreen *screen = QGuiApplication::screenAt(anchor);
    if (!screen) {
        screen = QGuiApplication::primaryScreen();
    }
    const QRect avail = screen->availableGeometry();

    QPoint pos = anchor;
    if (pos.y() + size.height() > avail.bottom() + 1) {
        pos.setY(ui->dateLineEdit->mapToGlobal(QPoint(0, -size.height() - 2)).y());
    }
    if (pos.x() + size.width() > avail.right() + 1) {
        pos.setX(avail.right() + 1 - size.width());
    }
    pos.setX(qMax(pos.x(), avail.left()));
    pos.setY(qMax(pos.y(), avail.top()));
    ui->dateRangePopup->move(pos);
}