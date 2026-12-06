// OrbiCore 占位编译单元
// 这个库之后会放：HID 读写、BLE 传输、协议编解码、配置模型、轴处理、输出层
// 现在只为了让 CMake 有个源文件能编过。

namespace orbi::core {

const char* version() { return "0.1.0"; }

}  // namespace orbi::core
