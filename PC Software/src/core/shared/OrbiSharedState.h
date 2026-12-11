#pragma once

#include <cstdint>

namespace orbi::core {

// 主程序与插件之间的共享内存契约。
//
// 生产者：OrbiStudio.exe，每次轴数据更新后 publish()
// 消费者：Orbi-SolidWorks.dll 等插件，按 seq 判断是否是新数据
//
// 布局必须两侧一致。改这个结构要同时升 kVersion。
#pragma pack(push, 8)
struct OrbiSharedState
{
    static constexpr uint32_t kMagic   = 0x4F524249u;  // 'ORBI'
    static constexpr uint32_t kVersion = 1;
    static constexpr int      kMaxAxes = 6;

    uint32_t magic    = kMagic;
    uint32_t version  = kVersion;
    uint32_t seq      = 0;        // 每次 publish 递增，读者用来判断新数据
    uint32_t flags    = 0;        // bit0 = 已连接, bit1 = 输出已启用

    float    axis[kMaxAxes] = {0};   // X Y Z Rx Ry Rz，±1 为标准满量程
    uint32_t buttons = 0;            // 8 位按键位图
    float    period  = 0.0f;         // 当前采样周期（秒）
    uint32_t rateHz  = 0;            // 上报频率

    char     deviceName[64] = {};    // UTF-8
};

enum SharedFlags : uint32_t
{
    FlagConnected   = 1u << 0,
    FlagOutputOn    = 1u << 1,
};
#pragma pack(pop)

static_assert(sizeof(OrbiSharedState) <= 256, "shared state should stay small");

// 生产者
class SharedStateWriter
{
public:
    SharedStateWriter() = default;
    ~SharedStateWriter();

    SharedStateWriter(const SharedStateWriter&)            = delete;
    SharedStateWriter& operator=(const SharedStateWriter&) = delete;

    bool open(const char* name = "OrbiRuntime");
    void close();
    bool isOpen() const { return m_view != nullptr; }

    // 写入并自增 seq
    void publish(const OrbiSharedState& s);
    void publish(std::nullptr_t) = delete;

private:
    void* m_map  = nullptr;
    void* m_view = nullptr;
};

// 消费者
class SharedStateReader
{
public:
    SharedStateReader() = default;
    ~SharedStateReader();

    SharedStateReader(const SharedStateReader&)            = delete;
    SharedStateReader& operator=(const SharedStateReader&) = delete;

    // 打不开说明主程序没在跑（或者名字不对）
    bool open(const char* name = "OrbiRuntime");
    void close();
    bool isOpen() const { return m_view != nullptr; }

    // 读到一份快照。返回 false 表示 magic/version 不对。
    bool read(OrbiSharedState& out) const;

    // 只取 seq，便宜
    uint32_t sequence() const;

    // 调试用：看当前映射地址
    const void* viewForDebug() const { return m_view; }

private:
    void* m_map  = nullptr;
    void* m_view = nullptr;
};

}  // namespace orbi::core
