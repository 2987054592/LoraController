#ifndef PAGEHELPER_H
#define PAGEHELPER_H

#include <QWidget>

QT_BEGIN_NAMESPACE
class QKeyEvent;
QT_END_NAMESPACE

namespace Ui {
class pagehelper;
}

class pagehelper : public QWidget
{
    Q_OBJECT

public:
    explicit pagehelper(QWidget *parent = nullptr);
    ~pagehelper();
    void setComboxItem(const QString &text,int payload);
    int getComboxItemPayload() const;
    void setLabel(const QString &text);
    // 同步跳页框的取值与总页数，同时把"总共 x 页"写进 label
    void setPageRange(int current, int total);
signals:
    void pageSizeChanged(int size);
    void preVPageRequested();
    void nextPageRequested();
    void pageJumpRequested(int page);
protected:
    // 回车在 QSpinBox 里只提交输入、不消费事件，会一路冒泡到外层 QDialog，
    // 触发默认按钮的 accept() 把弹窗关掉，所以在这里截住
    void keyPressEvent(QKeyEvent *event) override;
private:
    Ui::pagehelper *ui;
};

#endif // PAGEHELPER_H