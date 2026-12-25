#ifndef DATERANGEEDIT_H
#define DATERANGEEDIT_H

#include <QDate>
#include <QList>
#include <QWidget>

QT_BEGIN_NAMESPACE
namespace Ui {
class DateRangeEdit;
}
QT_END_NAMESPACE

class QEvent;
class QHideEvent;
class QKeyEvent;
class QMouseEvent;

// 日期区间控件：本体是 QWidget，里面放一个只读 QLineEdit 负责显示（布局见 daterangeedit.ui）。
// 点击输入框后贴着它下沿弹出 QCalendarWidget（同样在 .ui 里设计，运行时改成无边框 Tool 窗口）。
// 在日历上连续点两天即得到 "yyyy:MM:dd -- yyyy:MM:dd" 的区间：
//   · 先点的一天是起点，再点的一天是终点；终点比起点早时两者自动交换；
//   · 起点和终点都选完，弹窗才收起；中途点弹窗外、再点输入框都不会收起，只有 Esc 能取消；
//   · 已有完整区间后再点一天 = 重新选起点（旧终点作废）；
//   · 未选齐时输入框留空并显示 placeholder，dateRangeChanged 只在区间完整时发出。
// 弹窗用的是无边框 Tool 窗口而不是 Qt::Popup：Qt::Popup 点外面会自动收起，
// 和"两个都选完才消失"的要求冲突，这里自己掌控生命周期。
class DateRangeEdit : public QWidget
{
    Q_OBJECT
    Q_PROPERTY(QDate startDate READ startDate WRITE setStartDate)
    Q_PROPERTY(QDate endDate READ endDate WRITE setEndDate)

public:
    explicit DateRangeEdit(QWidget *parent = nullptr);
    ~DateRangeEdit() override;

    QDate startDate() const;
    QDate endDate() const;
    // 起点和终点都已选好
    bool isComplete() const;

    // 单独写一端：写进来时若和另一端先后颠倒，自动交换（不会发信号）
    void setStartDate(const QDate &date);
    void setEndDate(const QDate &date);
    // 一次性写入完整区间（先后颠倒自动交换；任一端无效等同于 clearRange）
    void setDateRange(const QDate &start, const QDate &end);
    // 清空区间：文本、日历高亮、没选完的半成品一起清掉
    void clearRange();

signals:
    // 只在区间完整（用户点完第二天）时发出
    void dateRangeChanged(const QDate &start, const QDate &end);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void changeEvent(QEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void initPopup();
    void showPopup();
    void hidePopup();
    void handleActivate();
    bool handleKey(QKeyEvent *event);
    void resetPending();
    void onDayClicked(const QDate &date);
    void commitRange(const QDate &start, const QDate &end);
    void applyHighlight();
    void clearHighlight();
    void refreshText();
    void refreshHint();
    void movePopupIntoView(const QPoint &anchor);

    Ui::DateRangeEdit *ui;
    QDate m_start;                      // 已提交的起点（无效 = 没有区间）
    QDate m_end;                        // 已提交的终点
    QDate m_pendingStart;               // 正在选、还没配终点的起点（无效 = 不在选点中）
    QList<QDate> m_highlighted;         // 当前着色的日期，清高亮时按这份清单逐日还原
};

#endif // DATERANGEEDIT_H