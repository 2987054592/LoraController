#ifndef TOASTDIALOG_H
#define TOASTDIALOG_H

#include <QDialog>

// 轻量提示弹窗（toast）：非阻塞、无边框、不抢焦点、2s 后自动消失。
// 出现位置：水平居中，垂直贴屏幕上方——顶部边缘落在 1/8 屏高处；
// 入场从屏幕正中心向上滑到该位置并淡入，停留 2s 后继续向上滑出并淡出。
// 生命周期自管理（WA_DeleteOnClose），调用方只管 showToast()，不用持有对象。
class ToastDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ToastDialog(const QString &text, bool success = true,
                         QWidget *parent = nullptr);

    // 非阻塞弹出：内部 show() 后立即返回，不等待用户操作
    static void showToast(const QString &text, bool success = true,
                          QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;

private:
    QRect screenRect() const;      // 父窗口所在屏幕的可用区域
    QPoint enterStartPos() const;  // 入场起点：屏幕正中心
    QPoint settledPos() const;     // 停留位置：屏幕垂直 1/4 处
    void playEnter();
    void playExit();
};

#endif // TOASTDIALOG_H