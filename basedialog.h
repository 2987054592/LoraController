#ifndef BASEDIALOG_H
#define BASEDIALOG_H

#include <QDialog>

class QLabel;
class QPushButton;

// 弹窗统一外壳：无边框、不可拖动、固定尺寸（父窗口 80%）居中。
// 只提供标题区 + 内容容器 + 底部“取消 / 确定”按钮；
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
    // 返回 false 时保持弹窗打开（子类可在此提示“有未保存修改”）
    virtual bool canClose() const;
    // 确定按钮：默认 accept()；子类覆写后自行完成校验与落库，
    // 校验或落库失败时不要调用 accept()，弹窗保持打开
    virtual void onConfirm();

    void showEvent(QShowEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private:
    void buildChrome();

    QLabel      *m_titleLabel    = nullptr;
    QWidget     *m_contentWidget = nullptr;
    QPushButton *m_cancelButton  = nullptr;
    QPushButton *m_confirmButton = nullptr;
};

#endif // BASEDIALOG_H