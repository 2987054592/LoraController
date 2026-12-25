#include "appmanager.h"
#include "loracommonstruct.h"

#include <QApplication>
#include <QMetaType>

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);

    // 跨线程投递元类型注册（阶段一：T4 业务链 → 主线程 UI 的 queued 连接）。
    // 不注册会在运行时出现 "Cannot queue arguments of type ..." 警告且投递静默失败。
    qRegisterMetaType<lora_ap_hit_t>("lora_ap_hit_t");
    qRegisterMetaType<LoraMessage>("LoraMessage");
    qRegisterMetaType<HitSummary>("HitSummary");
    qRegisterMetaType<TaskSummary>("TaskSummary");

    AppManager app;
    if (!app.start()) {
        return 1;
    }

    return QApplication::exec();
}