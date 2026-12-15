#include "basedialog.h"
#include "ui_basedialog.h"

#include <QGuiApplication>
#include <QKeyEvent>
#include <QPushButton>
#include <QScreen>

BaseDialog::BaseDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::BaseDialog)
{
    setObjectName(QStringLiteral("BaseDialog"));
    ui->setupUi(this);

    // 无边框 + 模态：不可拖动、无系统标题栏，exec() 阻塞
    setWindowFlags(windowFlags() | Qt::FramelessWindowHint);
    setModal(true);

    // 固定尺寸 = 当前顶层窗口的 80%；无父窗口时退回屏幕可用区域的 80%
    QWidget *ref = parent ? parent->window() : nullptr;
    QSize target;
    if (ref) {
        target = QSize(qRound(ref->width() * 0.8), qRound(ref->height() * 0.8));
    } else {
        const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
        target = QSize(qRound(avail.width() * 0.8), qRound(avail.height() * 0.8));
    }
    setFixedSize(target);

    connect(ui->cancelButton, &QPushButton::clicked,
            this, &BaseDialog::requestClose);
    connect(ui->confirmButton, &QPushButton::clicked,
            this, &BaseDialog::onConfirm);
}

BaseDialog::~BaseDialog()
{
    delete ui;
}

void BaseDialog::setTitle(const QString &text)
{
    ui->titleLabel->setText(text);
}

QWidget *BaseDialog::contentWidget() const
{
    return ui->contentWidget;
}

void BaseDialog::requestClose()
{
    if (!canClose()) {
        return;
    }
    reject();
}

bool BaseDialog::canClose() const
{
    return true;
}

void BaseDialog::setCancelVisible(bool visible)
{
    ui->cancelButton->setVisible(visible);
}

void BaseDialog::setConfirmText(const QString &text)
{
    ui->confirmButton->setText(text);
}

void BaseDialog::onConfirm()
{
    accept();
}

void BaseDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);

    // 居中于父窗口（无父窗口则居中于屏幕可用区域）
    QRect ref;
    if (parentWidget()) {
        ref = parentWidget()->window()->frameGeometry();
    } else {
        ref = QGuiApplication::primaryScreen()->availableGeometry();
    }
    move(ref.center() - rect().center());
}

void BaseDialog::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        requestClose();
        event->accept();
        return;
    }
    QDialog::keyPressEvent(event);
}