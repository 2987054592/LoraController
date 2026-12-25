#ifndef SCANCOVERAGE_H
#define SCANCOVERAGE_H

#include <QtGlobal>
#include <QHash>

// SF 覆盖关联静态组表（P2.14 落盘，QHash 查表方案）：bwIdx 坐标 0=62.5K 1=125K 2=250K 3=500K；
// 项目 BW 用裸字节 0x04/0x05/0x06（=125/250/500K，cf. mcuDevelop/LoraStruct.h lora_bw_t），
// 实际下发只用 idx∈{1,2,3}（62.5K 固件无枚举，组表项照抄 New 仅供语义一致）。
// 单表映射"成员点 → 组头(root)"：少扫 = 勾选点逐点查表映射到组头后下发；
// 计数 = 命中点逐点查表映射到 (rootBwIdx, rootSf)，拼 freq 成三元组计数 key。
// key 用结构体 ScanSfPoint 直接存 (bwIdx, sf) 两字段（非嵌入式，不做位压缩），
// 由 operator==/qHash 支撑 QHash O(1) 查表；root 自身也入表（映射到自己）。
// 组表 9 组照抄 New APQLoraScanCoverage.h（62.5K 项保留）。
// 与原文档 promote+compress 方案差异：无位图变换，关闭关联即"勾什么扫什么"，
// 同组多勾开启关联时映射到同一 root 天然去重（语义 A，见 P2.14 落盘记录）。

static constexpr int SCAN_BW_IDX_62_5 = 0;
static constexpr int SCAN_BW_IDX_125  = 1;
static constexpr int SCAN_BW_IDX_250  = 2;
static constexpr int SCAN_BW_IDX_500  = 3;
static constexpr int SCAN_COVERAGE_BW_COUNT = 4;
static constexpr quint8 SCAN_COVERAGE_SF_MIN = 6;    // SF6
static constexpr quint8 SCAN_COVERAGE_SF_MAX = 12;   // SF12

// 信号档位点：组表坐标 (bwIdx, sf)，两字段分开存
struct ScanSfPoint {
    int    bwIdx = -1;   // 0=62.5K 1=125K 2=250K 3=500K
    quint8 sf    = 0;    // 6..12
};

inline bool operator==(const ScanSfPoint &a, const ScanSfPoint &b)
{
    return a.bwIdx == b.bwIdx && a.sf == b.sf;
}

inline uint qHash(const ScanSfPoint &p, uint seed)
{
    return qHash(static_cast<quint16>(p.bwIdx * 16 + p.sf), seed);
}

class ScanSfCoverageRule
{
public:
    Q_DISABLE_COPY(ScanSfCoverageRule)

    // SF 位掩码（bit0=SF6 … bit6=SF12，与 TemplateScanChannel::chXXXkSfBit 位定义一致）
    static quint8 sfMask(quint8 sf)
    {
        if (sf < SCAN_COVERAGE_SF_MIN || sf > SCAN_COVERAGE_SF_MAX)
            return 0;
        return static_cast<quint8>(1u << (sf - SCAN_COVERAGE_SF_MIN));
    }

    // 命中/勾选点 → 组内根点（组头档位）；不在组表内退回自身——查不到用入参兜底。
    // O(1) 哈希查表：成员点 → 组头点（root 自身也映射到自己），返回整个根点结构体。
    static ScanSfPoint rootOf(int bwIdx, quint8 sf)
    {
        return rootMap().value(ScanSfPoint{bwIdx, sf}, ScanSfPoint{bwIdx, sf});
    }

    // 组表索引 <-> 下发布字节：0x04/0x05/0x06 = 125/250/500K
    static int bwIdxOfByte(quint8 bw)
    {
        switch (bw) {
        case 0x04: return SCAN_BW_IDX_125;
        case 0x05: return SCAN_BW_IDX_250;
        case 0x06: return SCAN_BW_IDX_500;
        default:   return -1;    // 62.5K/未知：调用方退回自身档位
        }
    }
    static quint8 bwByteOf(int bwIdx)
    {
        switch (bwIdx) {
        case SCAN_BW_IDX_125: return 0x04;
        case SCAN_BW_IDX_250: return 0x05;
        case SCAN_BW_IDX_500: return 0x06;
        default:              return 0x00;
        }
    }

private:
    ScanSfCoverageRule() = delete;
    ~ScanSfCoverageRule() = delete;

    // 成员档位点 → 组头档位点 单表；static const 局部量，首次调用构建一次。
    static const QHash<ScanSfPoint, ScanSfPoint> &rootMap()
    {
        static const QHash<ScanSfPoint, ScanSfPoint> map = {
            { {3,  8}, {3,  8} },   // 组1：500K/SF8（单成员，root=自身）
            { {3,  9}, {3,  9} },   // 组2：500K/SF9 覆盖 250K/SF7
            { {2,  7}, {3,  9} },
            { {3, 10}, {3, 10} },   // 组3：500K/SF10 覆盖 250K/SF8
            { {2,  8}, {3, 10} },
            { {3, 11}, {3, 11} },   // 组4：500K/SF11 覆盖 250K/SF9、125K/SF7
            { {2,  9}, {3, 11} },
            { {1,  7}, {3, 11} },
            { {3, 12}, {3, 12} },   // 组5：500K/SF12 覆盖 250K/SF10、125K/SF8
            { {2, 10}, {3, 12} },
            { {1,  8}, {3, 12} },
            { {2, 11}, {2, 11} },   // 组6：250K/SF11 覆盖 125K/SF9
            { {1,  9}, {2, 11} },
            { {2, 12}, {2, 12} },   // 组7：250K/SF12 覆盖 125K/SF10、62.5K/SF8
            { {1, 10}, {2, 12} },
            { {0,  8}, {2, 12} },
            { {1, 11}, {1, 11} },   // 组8：125K/SF11 覆盖 62.5K/SF9
            { {0,  9}, {1, 11} },
            { {1, 12}, {1, 12} },   // 组9：125K/SF12 覆盖 62.5K/SF10
            { {0, 10}, {1, 12} },
        };
        return map;
    }
};

#endif // SCANCOVERAGE_H