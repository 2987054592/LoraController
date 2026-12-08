#ifndef SCANDETECTPAGE_H
#define SCANDETECTPAGE_H

#include <QWidget>
#include <optional>
#include "commonoperation.h"
#include "loracommonstruct.h"

class lorascanmodel;

QT_BEGIN_NAMESPACE
namespace Ui {
class ScanDetectPage;
}
QT_END_NAMESPACE

// 扫描检测页签：扫描结果表格
class ScanDetectPage : public QWidget
{
    Q_OBJECT
public:
    explicit ScanDetectPage(QWidget *parent = nullptr);
    ~ScanDetectPage() override;

    void addScan(const scanStruct &info);
    void removeScanAt(int row);
    int scanCount() const;
    std::optional<scanStruct> scanAt(int row) const;
    lorascanmodel *scanModel() const;

signals:
    void operationClicked(int row, const commonoperation &operation);

private:
    Ui::ScanDetectPage *ui;
    lorascanmodel *m_scanModel = nullptr;
    void InitPagehelper();
};

#endif // SCANDETECTPAGE_H