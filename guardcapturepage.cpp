#include "guardcapturepage.h"
#include "ui_guardcapturepage.h"

GuardCapturePage::GuardCapturePage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::GuardCapturePage)
{
    ui->setupUi(this);
}

GuardCapturePage::~GuardCapturePage()
{
    delete ui;
}