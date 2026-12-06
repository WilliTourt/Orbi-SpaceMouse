#include "OrbiSharedState.h"

#include <windows.h>

#include <cstring>
#include <string>

namespace orbi::core {

namespace {

std::wstring widen(const char* s)
{
    if (!s)
        return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1)
        return {};
    std::wstring w(size_t(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, w.data(), n);
    return w;
}

std::string mappingName(const char* name)
{
    // 同一用户会话内共享即可，不需要 Global\（那要额外权限）
    return std::string("Local\\") + (name ? name : "OrbiRuntime");
}

}  // namespace

// ------------------------------------------------------------------ Writer

SharedStateWriter::~SharedStateWriter()
{
    close();
}

bool SharedStateWriter::open(const char* name)
{
    close();

    const std::wstring wname = widen(mappingName(name).c_str());
    if (wname.empty())
        return false;

    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr,
                                    PAGE_READWRITE, 0,
                                    sizeof(OrbiSharedState),
                                    wname.c_str());
    if (!map)
        return false;

    void* view = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(OrbiSharedState));
    if (!view) {
        CloseHandle(map);
        return false;
    }

    m_map  = map;
    m_view = view;

    // 初始化一次
    auto* s = static_cast<OrbiSharedState*>(m_view);
    if (s->magic != OrbiSharedState::kMagic) {
        std::memset(m_view, 0, sizeof(OrbiSharedState));
        s->magic   = OrbiSharedState::kMagic;
        s->version = OrbiSharedState::kVersion;
    }
    return true;
}

void SharedStateWriter::close()
{
    if (m_view) {
        UnmapViewOfFile(m_view);
        m_view = nullptr;
    }
    if (m_map) {
        CloseHandle(static_cast<HANDLE>(m_map));
        m_map = nullptr;
    }
}

void SharedStateWriter::publish(const OrbiSharedState& s)
{
    if (!m_view)
        return;
    auto* dst = static_cast<OrbiSharedState*>(m_view);
    const uint32_t nextSeq = dst->seq + 1;
    std::memcpy(dst, &s, sizeof(OrbiSharedState));
    dst->magic   = OrbiSharedState::kMagic;
    dst->version = OrbiSharedState::kVersion;
    dst->seq     = nextSeq;
    // 保证别的进程能立刻看到
    MemoryBarrier();
}

// ------------------------------------------------------------------ Reader

SharedStateReader::~SharedStateReader()
{
    close();
}

bool SharedStateReader::open(const char* name)
{
    close();

    const std::wstring wname = widen(mappingName(name).c_str());
    if (wname.empty())
        return false;

    HANDLE map = OpenFileMappingW(FILE_MAP_READ, FALSE, wname.c_str());
    if (!map)
        return false;

    void* view = MapViewOfFile(map, FILE_MAP_READ, 0, 0, sizeof(OrbiSharedState));
    if (!view) {
        CloseHandle(map);
        return false;
    }

    m_map  = map;
    m_view = view;
    return true;
}

void SharedStateReader::close()
{
    if (m_view) {
        UnmapViewOfFile(m_view);
        m_view = nullptr;
    }
    if (m_map) {
        CloseHandle(static_cast<HANDLE>(m_map));
        m_map = nullptr;
    }
}

bool SharedStateReader::read(OrbiSharedState& out) const
{
    if (!m_view)
        return false;
    const auto* src = static_cast<const OrbiSharedState*>(m_view);
    if (src->magic != OrbiSharedState::kMagic || src->version != OrbiSharedState::kVersion)
        return false;
    std::memcpy(&out, src, sizeof(OrbiSharedState));
    return true;
}

uint32_t SharedStateReader::sequence() const
{
    if (!m_view)
        return 0;
    return static_cast<const OrbiSharedState*>(m_view)->seq;
}

}  // namespace orbi::core
