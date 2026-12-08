#ifndef PAGEHELPER_H
#define PAGEHELPER_H

#include <QWidget>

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
signals:
    void pageSizeChanged(int size);
    void preVPageRequested();
    void nextPageRequested();
    void pageJumpRequested(int page);
private:
    Ui::pagehelper *ui;
};

#endif // PAGEHELPER_H
