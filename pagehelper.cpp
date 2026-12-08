#include "pagehelper.h"
#include "ui_pagehelper.h"

pagehelper::pagehelper(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::pagehelper)
{
    ui->setupUi(this);
    connect(ui->comboBox, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) {
                emit pageSizeChanged(getComboxItemPayload());
            });
    connect(ui->toolButton, &QToolButton::clicked,
            this, &pagehelper::preVPageRequested);
    connect(ui->toolButton_2, &QToolButton::clicked,
            this, &pagehelper::nextPageRequested);
    connect(ui->spinBox, QOverload<int>::of(&QSpinBox::valueChanged),
            this, &pagehelper::pageJumpRequested);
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

