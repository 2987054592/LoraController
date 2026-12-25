#ifndef COMMONOPERATION_H
#define COMMONOPERATION_H
#include <QIcon>
class commonoperation
{
public:
    enum Action {
        None,
        Start,  // 启动
        Detail, // 详情
        Edit,   // 编辑
        Delete, // 删除
        ToggleKeyMonitor, // 切换重点检测
        AddToTemplate, // 添加到模板
        GuardCapture // 控守采集
    };
    commonoperation() = default;
    commonoperation(Action action,const QString &text,const QIcon &icon = QIcon())
        : m_action(action), m_text(text), m_icon(icon) {}
    bool operator==(const commonoperation &o) const { return m_action == o.m_action; }

    Action action() const { return m_action; }
    QString text()  const { return m_text; }
    QIcon   icon()  const { return m_icon; }

private:
    Action  m_action = None; //枚举值
    QString m_text; // 文本
    QIcon   m_icon; // 图标
};
Q_DECLARE_METATYPE(commonoperation)

#endif // COMMONOPERATION_H