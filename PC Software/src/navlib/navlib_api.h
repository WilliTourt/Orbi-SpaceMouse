#pragma once

// ============================================================================
//  navlib 的二进制接口（自己按公开头文件写的等价声明）
//
//  KiCad 的 3d-viewer / pcbnew 会用 LoadLibrary(L"TDxNavLib") 动态加载这个 DLL，
//  然后 GetProcAddress 五个函数。应用把自己那套「读相机 / 写相机」的回调表
//  通过 NlCreate 交进来，由我们负责算新相机再回调回去。
//
//  结构体布局必须和 3Dconnexion 的头文件完全一致，一个字节都不能差，
//  否则应用读到的就是垃圾。这里所有类型都是 POD。
// ============================================================================

#include <cstddef>
#include <cstdint>

namespace orbi::navlib {

using param_t    = std::uint64_t;
using property_t = const char*;
using nlHandle_t = std::uint64_t;
using bool_t     = std::uint32_t;

enum PropertyType : std::int32_t
{
    auto_type = -2,
    unknown_type = -1,
    voidptr_type = 0,
    bool_type,
    long_type,
    float_type,
    double_type,
    point_type,
    vector_type,
    matrix_type,
    string_type,
    actionnodeexptr_type,
    plane_type,
    box_type,
    frustum_type,
    cstr_type,
    imagearray_type,
};

struct point_t   { double x, y, z; };
struct vector_t  { double x, y, z; };
struct plane_t   { double x, y, z, d; };
struct box_t     { double min_x, min_y, min_z, max_x, max_y, max_z; };
struct frustum_t { double left, right, bottom, top, near_value, far_value; };
struct matrix_t  { double m[16]; };          // 默认列主序
struct string_t  { char* text; std::size_t length; };
struct cstr_t    { const char* text; std::size_t length; };
struct imagearray_t { const void* images; std::size_t count; };

struct SiActionNodeEx_t;

union ValueStorage
{
    void*                    pointer;
    bool_t                   boolean;
    long                     integer;
    float                    real32;
    double                   real64;
    point_t                  point;
    vector_t                 vector;
    plane_t                  plane;
    box_t                    box;
    frustum_t                frustum;
    matrix_t                 matrix;
    const SiActionNodeEx_t*  node;
    string_t                 string;
    cstr_t                   cstring;
    imagearray_t             imagearray;
};

// 布局：type(4) + 填充(4) + union(128) = 136 字节，8 字节对齐
struct value_t
{
    PropertyType type;
    std::int32_t padding;
    ValueStorage storage;
};

using fnGetProperty_t = long (__cdecl*)(const param_t param, const property_t name, value_t* value);
using fnSetProperty_t = long (__cdecl*)(const param_t param, const property_t name, const value_t* value);

struct accessor_t
{
    property_t       name;
    fnGetProperty_t  get;
    fnSetProperty_t  set;
    param_t          param;
};

struct nlCreateOptions_t
{
    std::uint32_t size;
    std::int8_t   multithreaded;
    std::int32_t  options;
};

static_assert(sizeof(value_t) == 136, "value_t 布局必须和 navlib 一致");
static_assert(sizeof(accessor_t) == 32, "accessor_t 布局必须和 navlib 一致");
static_assert(sizeof(nlCreateOptions_t) == 12, "nlCreateOptions_t 布局必须和 navlib 一致");

// ------------------------------------------------------------------ 错误码
//
// 返回值约定：0 = 成功。错误码按 navlib 的规则打包：
//   (code & 0xFFFF) | (FACILITY_NAVLIB << 16) | 0x80000000，FACILITY_NAVLIB = 4

namespace errc {
constexpr unsigned long error                    = 5;
constexpr unsigned long not_enough_memory        = 12;
constexpr unsigned long permission_denied        = 13;
constexpr unsigned long invalid_argument         = 22;
constexpr unsigned long function_not_supported   = 40;
constexpr unsigned long already_connected        = 113;
constexpr unsigned long insufficient_buffer      = 119;
constexpr unsigned long no_data_available        = 120;
constexpr unsigned long invalid_operation        = 1;
constexpr unsigned long property_not_found       = 0x201;
constexpr unsigned long invalid_function         = 0x202;
}  // namespace errc

inline long makeResultCode(unsigned long code)
{
    if (code == 0)
        return 0;
    if (static_cast<long>(code) < 0)
        return static_cast<long>(code);
    return static_cast<long>((code & 0x0000FFFFul) | (4ul << 16) | 0x80000000ul);
}

// 创建选项里的位
constexpr std::int32_t option_row_major = 2;

}  // namespace orbi::navlib
