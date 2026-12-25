# LoraController

LoRa 设备一体化上位机（Windows 桌面程序，Qt Widgets）。

本程序同时作为 **TCP Server**，MCU（嵌入式 LoRa 设备）作为客户端主动连入；支持对多台 MCU、多颗 LoRa 芯片通道下发 **扫描（scan）/ 控守 / 坚守** 三类任务，接收命中与状态上报，并提供模板管理、SQLite 落库、历史查询、统计分析、任务报告等完整闭环能力。

## 功能特性

- **多设备接入**：TCP Server 模式，默认监听端口 `23`；设备上线握手、设备信息与芯片通道状态实时查询。
- **三类任务**：扫描（scan）/ 控守 / 坚守；支持跨设备、多芯片并行调度，任务队列 + 老化派发。
- **信号升级链**：扫描命中 → 自动升级重点扫描（MonitorScan）→ 确认数据自动升级控守（闸门阈值可配置）。
- **模板管理**：扫描 / 重点监测 / 控守三类模板的配置管理（通道、条目、自动升级策略全链路）。
- **数据落库**：SQLite 双库——系统配置库 `loraSystem.db`（模板配置）与数据库 `loraData.db`（任务记录 / 命中明细），支持 WAL 并发。
- **历史与统计**：
  - 全局历史页：三类任务勾选 + 筛选条 + 捕获/检测次数统计 + 分页 + 详情弹窗 + 删除；
  - 统计页：9 张 QCustomPlot 柱状图（鼠标悬停显示柱体 x/y 值）；
  - 任务报告页：任务勾选 + 文档预览 + 导出标准 `.doc`（HTML 型，图片内嵌）。
- **多线程架构**：UI 主线程 + T4 实时业务链 + T2 落库单写者 + T1 网络收发四线并行，大查询走查询线程池，界面不卡顿。

## 技术栈

| 项 | 说明 |
|---|---|
| 语言 / 标准 | C++17 |
| UI 框架 | Qt 5.15.2（Core / Gui / Widgets / Network / Sql / PrintSupport / Concurrent） |
| 图表 | QCustomPlot（`3rdparty/qcustomplot`） |
| 数据库 | SQLite（Qt SQL，程序员自建连接池） |
| 构建环境 | Qt 5.15.2 (msvc2019_64) + VS2022，qmake + nmake |
| 对方 MCU 固件 | STM32 + FreeRTOS + LoRa 芯片（SX1262 / LLCC68），固件结构参考 `mcuDevelop/LoraStruct.h` |

## 快速开始

1. 安装 Qt 5.15.2（msvc2019_64）与 VS2022。
2. 用 Qt Creator 打开根目录 `LoraController.pro`，或命令行构建：

   ```bat
   qmake LoraController.pro -spec win32-msvc "CONFIG+=debug"
   nmake
   ```

3. 运行程序（默认监听端口 `23`）；MCU 作为 TCP 客户端连入后自动握手。
4. 数据库文件保存在程序目录 `db/` 下（`loraSystem.db`、`loraData.db`），首次运行自动建表。

## 架构设计

### 分层依赖

```text
MainWindow / 页面
      ↓ 只依赖 AppService / DataService 两个门面
AppService（UI 用例入口 + DTO）          DataService（数据层业务门面）
      ↓                                      ↓
TaskManager（任务唯一所有者）            TemplateService 各记录服务
 ├─ TaskDispatcher（taskId 队列/老化/派发）   └─ DataManager（SQLite 连接池）
 ├─ SignalTaskTracker（信号升级链）            ↑ 由 SessionRecordBridge 桥接落库
 └─ ITaskCommandPort（下发能力）
      ↑ 由 DeviceManager 实现
DeviceManager（设备注册表 + 设备用例）
 ├─ DeviceService（任务组装 + 统一 sendTask）
 │    ├─ IFrameSender（发送能力）
 │    └─ LoraDevice（芯片状态 / 在途请求 / seq）
 └─ LoraDevice × N
TcpService（协议编解码）  ←  TcpTransport（socket / 原始字节）
```

- 依赖方向为**单向**：UI → AppService → 任务/设备层 → TCP 层；数据层不反向依赖设备层。
- 全部对象由组合根 `AppManager` 统一创建与持有，无全局单例；对外只暴露 `AppService` 与 `DataService` 两个门面。
- `TaskManager` 是任务唯一所有者，Queue/运行表只存 `taskId`；派发采用跨设备候选集 `ChipRef{deviceId, chip}`，配合芯片禁止策略与驻守（Garrison）通道管理。

### 线程模型

| 线程 | 承载对象 | 职责 |
|---|---|---|
| 主线程（UI） | MainWindow / 全部页面 / 图表 / 文档渲染 | 界面与交互 |
| T4 实时业务链 | DeviceManager / TaskManager / AppService / SignalTaskTracker | 业务处理、任务调度、ACL/超时、升级链 |
| T2 落库单写者 | SessionRecordBridge | 会话/命中批量落库（攒批 flush + 批量事务） |
| T1 网络收发 | TcpTransport / TcpService | socket 读写 / 拆包 / 编解码 |
| 查询线程池（按需） | 大查询任务 | 历史 / 统计 / 报告数据准备 |

跨线程一律走信号槽 / queued 连接与异步门面（`xxxAsync`），结果以回调（代际令牌/`QPointer` 守护防过期覆盖）回投主线程。

### 目录结构

```text
LoraController/
├── LoraController.pro       # qmake 工程文件（含搜索路径 / SOURCES / HEADERS / FORMS / RESOURCES）
├── main.cpp                 # 程序入口（注册跨线程元类型 + 启动 AppManager）
├── common/                  # 应用外壳：AppManager(组合根)、AppService(UI门面)、GlobalConfig、Utils
├── tcp/                     # 传输与协议层：TcpTransport、TcpService、TcpManager（编解码/拆包）
├── device/                  # 设备层：DeviceManager、DeviceService、LoraDevice、协议结构与定长载荷
├── task/                    # 任务核心：TaskManager、TaskDispatcher、AbstractTask、SignalTaskTracker、
│                            #          任务类型、参数源接口、驻守等
├── data/                    # 数据层：DataManager(连接池)、DataService、TemplateService、记录服务、落库桥
├── model/                   # Qt 表格模型：扫描/重点/控守历史模型、命中明细模型等
├── page/                    # 主界面页面：扫描检测页、历史页、统计页、任务报告页、设备状态页等
├── dialog/                  # 对话框：模板管理/新建/编辑、重点监测配置、历史详情、设备状态等
├── commonwidget/           # 复用控件：导航条、图表网格、分页条、日期区间、数据表、模板部件等
├── mcuDevelop/             # 对端固件结构参考（LoraStruct.h）
└── 3rdparty/qcustomplot/    # 第三方图表库 QCustomPlot
```

## 通讯协议摘要

- **上位机 → MCU 帧**：`AP_HEADER(8B) + payload`，`MagicNumber=0x1234 + Length(2B) + PacketType(4B)`。
- **MCU → 上位机帧**：`AP_HEADER(8B) + ap_result_t(3B) + payload`，`MagicNumber=0x5678`。
- 包类型与固件 `LoraStruct.h` 序号一致、不可重排；载荷为 `#pragma pack(1)` 定长结构（如 `lora_ap_cad_req_t` 80B）。
- 语义约定：ACK 先于同任务任何上报；`seq` 为设备层事务号、`taskId` 为任务层 ID，两者独立；对外任务只有扫描 / 控守 / 坚守三类。

> 协议与固件端**必须同版本**，详见 `device/loracommonstruct.h`、`device/lorapayload.h` 与文档中的协议摘要章节。

## 数据库说明

- **系统配置域**（`loraSystem.db`，主线程读写）：模板身份 `template_record` 与扫描/重点/控守的 profile、channel、item 等模板配置表。
- **数据域**（`loraData.db`，T2 单写者 + 查询池异步读）：`task_record`（任务记录）、`scan_data` / `primary_monitor_data` / `guard_data`（主表 + 明细表）、`tx_record`。
- 连接池按"调用线程键"隔离，跨线程不借用连接。

## 随附文档

项目架构、协议细节、开发进度与历史决策记录存放在 `agent/` 目录（尤其是 `20261209_154458.md`，为项目的唯一详细设计文档），可作为阅读源码与继续开发的补充参考。

## 说明

- 第三方库 `3rdparty/qcustomplot` 为开源图表库，版权归其原作者所有。
- `build/`、`.qtcreator/`、`.trae` 等目录已在 `.gitignore` 中排除，不入库。