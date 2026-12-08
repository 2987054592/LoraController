#include "keymonitorpage.h"
#include "ui_keymonitorpage.h"

KeyMonitorPage::KeyMonitorPage(QWidget *parent)
    : QWidget(parent)
    , ui(new Ui::KeyMonitorPage)
{
    ui->setupUi(this);
}

KeyMonitorPage::~KeyMonitorPage()
{
    delete ui;
}