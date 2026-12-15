#include "basedialog.h"

#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScreen>
#include <QVBoxLayout>

BaseDialog::BaseDialog(QWidget *parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("BaseDialog"));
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

    buildChrome();
}

BaseDialog::~BaseDialog() = default;

void BaseDialog::setTitle(const QString &text)
{
    if (m_titleLabel) {
        m_titleLabel->setText(text);
    }
}

QWidget *BaseDialog::contentWidget() const
{
    return m_contentWidget;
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

void BaseDialog::onConfirm()
{
    accept();
}

void BaseDialog::buildChrome()
{
    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 12, 16, 16);
    root->setSpacing(10);

    // ---- 标题区 ----
    m_titleLabel = new QLabel(this);
    m_titleLabel->setObjectName(QStringLiteral("BaseDialogTitle"));
    root->addWidget(m_titleLabel);

    // ---- 内容区：空容器，布局由子类自建 ----
    m_contentWidget = new QWidget(this);
    m_contentWidget->setObjectName(QStringLiteral("BaseDialogContent"));
    root->addWidget(m_contentWidget, 1);

    // ---- 底部按钮区：取消 / 确定 并排，右对齐 ----
    QHBoxLayout *footer = new QHBoxLayout;
    footer->setContentsMargins(0, 0, 0, 0);
    footer->setSpacing(12);
    footer->addStretch();

    m_cancelButton = new QPushButton(QStringLiteral("取消"), this);
    m_cancelButton->setObjectName(QStringLiteral("BaseDialogCancelButton"));
    m_cancelButton->setFixedSize(112, 44);
    connect(m_cancelButton, &QPushButton::clicked, this, &BaseDialog::requestClose);

    m_confirmButton = new QPushButton(QStringLiteral("确定"), this);
    m_confirmButton->setObjectName(QStringLiteral("BaseDialogConfirmButton"));
    m_confirmButton->setFixedSize(112, 44);
    connect(m_confirmButton, &QPushButton::clicked, this, &BaseDialog::onConfirm);

    footer->addWidget(m_cancelButton);
    footer->addWidget(m_confirmButton);
    root->addLayout(footer);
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