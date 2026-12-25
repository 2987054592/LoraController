#ifndef BASEDIALOG_H
#define BASEDIALOG_H

#include <QDialog>

namespace Ui {
class BaseDialog;
}

// 弹窗统一外壳：无边框、不可拖动、固定尺寸（父窗口 80%）居中。
// 布局与控件（标题 / 内容容器 / 底部按钮）由 basedialog.ui 定义；
// 内容区的布局结构由子类自行决定，外壳不干预。
// 关闭即取消：Esc、取消按钮都走 requestClose()。
class BaseDialog : public QDialog
{
    Q_OBJECT
public:
    explicit BaseDialog(QWidget *parent = nullptr);
    ~BaseDialog() override;

    void setTitle(const QString &text);

    // 内容容器：子类在其上自建布局（基类不预设任何布局结构）
    QWidget *contentWidget() const;

public slots:
    void requestClose();          // 取消 / 关闭：canClose() 通过后 reject()

protected:
    // 只读弹窗（如状态展示）可隐藏“取消”，只留一个关闭按钮
    void setCancelVisible(bool visible);
    void setConfirmText(const QString &text);
    // 内容区自带标题 / 底部按钮时，可隐藏外壳的标题与整个按钮区
    void setTitleVisible(bool visible);
    void setFooterVisible(bool visible);
    // 调整弹窗尺寸占父窗口的比例（默认 0.8）；轻量表单弹窗可用 0.4 之类的小尺寸
    void setSizeRatio(qreal ratio);

    // 返回 false 时保持弹窗打开（子类可在此提示“有未保存修改”）
    virtual bool canClose() const;
    // 确定按钮：默认 accept()；子类覆写后自行完成校验与落库，
    // 校验或落库失败时不要调用 accept()，弹窗保持打开
    virtual void onConfirm();

    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void clearDimOverlay();

    Ui::BaseDialog *ui = nullptr;
    QWidget *m_dimOverlay = nullptr;   // 弹窗景深遮罩（覆盖父窗口，随弹窗关闭销毁）
};

#endif // BASEDIALOG_H