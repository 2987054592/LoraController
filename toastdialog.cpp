#include "toastdialog.h"

#include <QFrame>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QParallelAnimationGroup>
#include <QPropertyAnimation>
#include <QScreen>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>

namespace {

constexpr int kEnterMs = 260;     // 入场滑动时长
constexpr int kExitMs = 300;      // 退场滑动时长
constexpr int kHoldMs = 2000;     // 停留时长（到点再向上弹出）
constexpr int kExitRise = 28;     // 退场时再向上移动的距离

} // namespace

ToastDialog::ToastDialog(const QString &text, bool success, QWidget *parent)
    : QDialog(parent)
{
    // 无边框 + 置顶 + 不抢焦点：像系统通知一样浮在窗口上方，不影响继续操作
    setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint
                   | Qt::NoDropShadowWindowHint);
    setAttribute(Qt::WA_TranslucentBackground);     // 圆角需要透明底
    setAttribute(Qt::WA_ShowWithoutActivating);     // 弹出时不抢焦点
    setAttribute(Qt::WA_DeleteOnClose);             // 关闭即销毁，调用方无需管理生命周期

    QFrame *frame = new QFrame(this);
    frame->setObjectName(QStringLiteral("toastFrame"));

    QLabel *label = new QLabel(text, frame);
    label->setObjectName(QStringLiteral("toastText"));
    label->setAlignment(Qt::AlignCenter);

    QHBoxLayout *inner = new QHBoxLayout(frame);
    inner->setContentsMargins(26, 14, 26, 14);
    inner->addWidget(label);

    QVBoxLayout *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(frame);

    // 成功走绿边、失败走橙边；白底深字，与整体浅色界面一致
    const QString accent = success ? QStringLiteral("#22c55e")
                                   : QStringLiteral("#f59e0b");
    setStyleSheet(QStringLiteral(
        "QFrame#toastFrame { background-color: rgba(255, 255, 255, 240);"
        " border: 1px solid %1; border-radius: 10px; }"
        "QLabel#toastText { color: #1f2937; font-size: 14pt; background: transparent; }")
        .arg(accent));

    adjustSize();
    setMinimumWidth(300);
    adjustSize();
}

/* 非阻塞弹出：new 出来 show() 就返回，后续动画与销毁都由弹窗自己完成 */
void ToastDialog::showToast(const QString &text, bool success, QWidget *parent)
{
    ToastDialog *toast = new ToastDialog(text, success, parent);
    toast->show();
}

QRect ToastDialog::screenRect() const
{
    QWidget *ref = parentWidget() ? parentWidget()->window() : nullptr;
    const QScreen *screen = (ref && ref->screen()) ? ref->screen()
                                                   : QGuiApplication::primaryScreen();
    return screen ? screen->availableGeometry() : QRect(0, 0, 1920, 1080);
}

QPoint ToastDialog::enterStartPos() const
{
    const QRect area = screenRect();
    return QPoint(area.left() + (area.width() - width()) / 2,
                  area.top() + (area.height() - height()) / 2);
}

QPoint ToastDialog::settledPos() const
{
    const QRect area = screenRect();
    // 以屏幕顶部为基准下移 1/8 屏高（贴上方但不顶到边），水平保持居中
    return QPoint(area.left() + (area.width() - width()) / 2,
                  area.top() + area.height() / 8);
}

void ToastDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    playEnter();
}

/* 入场：从屏幕正中心向上滑到 1/4 处，同时淡入 */
void ToastDialog::playEnter()
{
    move(enterStartPos());
    setWindowOpacity(0.0);

    QPropertyAnimation *moveAnim = new QPropertyAnimation(this, "pos");
    moveAnim->setDuration(kEnterMs);
    moveAnim->setStartValue(enterStartPos());
    moveAnim->setEndValue(settledPos());
    moveAnim->setEasingCurve(QEasingCurve::OutCubic);

    QPropertyAnimation *fadeAnim = new QPropertyAnimation(this, "windowOpacity");
    fadeAnim->setDuration(kEnterMs);
    fadeAnim->setStartValue(0.0);
    fadeAnim->setEndValue(1.0);

    QParallelAnimationGroup *enter = new QParallelAnimationGroup(this);
    enter->addAnimation(moveAnim);
    enter->addAnimation(fadeAnim);
    connect(enter, &QParallelAnimationGroup::finished, this, [this] {
        // 到位后停留 2s，再向上弹出
        QTimer::singleShot(kHoldMs, this, &ToastDialog::playExit);
    });
    enter->start(QAbstractAnimation::DeleteWhenStopped);
}

/* 退场：在停留位置继续向上滑一段并淡出，结束后关闭（WA_DeleteOnClose 随之销毁） */
void ToastDialog::playExit()
{
    const QPoint from = pos();

    QPropertyAnimation *moveAnim = new QPropertyAnimation(this, "pos");
    moveAnim->setDuration(kExitMs);
    moveAnim->setStartValue(from);
    moveAnim->setEndValue(from - QPoint(0, kExitRise));
    moveAnim->setEasingCurve(QEasingCurve::InCubic);

    QPropertyAnimation *fadeAnim = new QPropertyAnimation(this, "windowOpacity");
    fadeAnim->setDuration(kExitMs);
    fadeAnim->setStartValue(1.0);
    fadeAnim->setEndValue(0.0);

    QParallelAnimationGroup *exit = new QParallelAnimationGroup(this);
    exit->addAnimation(moveAnim);
    exit->addAnimation(fadeAnim);
    connect(exit, &QParallelAnimationGroup::finished, this, &ToastDialog::close);
    exit->start(QAbstractAnimation::DeleteWhenStopped);
}