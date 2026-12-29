cmake_minimum_required(VERSION 3.21)
project(OrbiStudio VERSION 1.7.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# ---- Qt 路径（可用 -DQT_ROOT=... 覆盖）----
if(NOT DEFINED QT_ROOT)
    set(QT_ROOT "D:/Qt/6.12.1/msvc2022_64")
endif()
list(PREPEND CMAKE_PREFIX_PATH "${QT_ROOT}")

find_package(Qt6 REQUIRED COMPONENTS Widgets OpenGL OpenGLWidgets Concurrent Network)
qt_standard_project_setup()

# CATIA V5 uses the local Magellan RPC protocol.
add_executable(OrbiRpcBridge
    src/bridge/bridge.cpp
    src/bridge/controller_s.c
)
target_include_directories(OrbiRpcBridge PRIVATE src/bridge)
target_compile_definitions(OrbiRpcBridge PRIVATE _WIN32_WINNT=0x0600)
target_compile_options(OrbiRpcBridge PRIVATE /utf-8)
target_link_libraries(OrbiRpcBridge PRIVATE rpcrt4 advapi32 user32)
set_target_properties(OrbiRpcBridge PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/catia"
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
install(TARGETS OrbiRpcBridge RUNTIME DESTINATION plugins/catia)

# ============================================================
#  OrbiCore —— 纯 C++/Win32，零 Qt 依赖
# ============================================================
add_library(OrbiCore STATIC
    src/core/core_placeholder.cpp
    src/core/device/OrbiFrame.cpp
    src/core/device/HidDevice.cpp
    src/core/engine/AxisProcessor.cpp
    src/core/engine/MappingEngine.cpp
    src/core/output/InputSimulator.cpp
    src/core/config/Profile.cpp
    src/core/app/AppWatcher.cpp
    src/core/shared/OrbiSharedState.cpp
)
target_include_directories(OrbiCore PUBLIC src/core)
target_compile_definitions(OrbiCore PUBLIC
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
if(WIN32)
    target_link_libraries(OrbiCore PUBLIC setupapi hid)
endif()
if(MSVC)
    target_compile_options(OrbiCore PRIVATE /utf-8 /W3)
endif()

# ============================================================
#  OrbiStudio —— Qt Widgets 主程序
# ============================================================
qt_add_executable(OrbiStudio WIN32
    src/app/device.qrc
    src/app/OrbiStudio.rc
    src/app/StudioDialog.cpp
    src/app/main.cpp
    src/app/DeviceConfig.cpp
    src/app/UpdateCheck.cpp
    src/app/AppProfiles.cpp
    src/app/ApplicationIntegrations.cpp
    src/app/MainWindow.cpp
    src/app/MainWindow.h
    src/app/GlView.cpp
    src/app/GlView.h
    src/app/StlModel.cpp
    src/app/StlModel.h
    src/app/CurveView.cpp
    src/app/CurveView.h
    src/app/ProfileStore.cpp
    src/app/ProfileStore.h
    src/app/AxisBar.cpp
    src/app/AxisBar.h
    src/app/Theme.h
)

set_property(SOURCE src/app/MainWindow.cpp src/app/main.cpp APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/Theme.h")
set_property(SOURCE src/app/MainWindow.cpp src/app/GlView.cpp src/app/DeviceConfig.cpp APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/HoverButton.h")
set_property(SOURCE src/app/DeviceConfig.cpp APPEND PROPERTY
    OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/ColorEditor.h")
target_link_libraries(OrbiStudio PRIVATE dwmapi windowsapp Qt6::Concurrent Qt6::Network Qt6::Widgets Qt6::OpenGL Qt6::OpenGLWidgets OrbiCore)
target_compile_options(OrbiStudio PRIVATE /utf-8)
set_property(SOURCE src/app/OrbiStudio.rc APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/app/art/orbi.ico")
target_compile_definitions(OrbiStudio PRIVATE ORBI_VERSION="${PROJECT_VERSION}")

# ---- 部署 Qt 运行时 ----
if(WIN32)
    find_program(WINDEPLOYQT_EXE windeployqt HINTS "${QT_ROOT}/bin")
    if(WINDEPLOYQT_EXE)
        add_custom_command(TARGET OrbiStudio POST_BUILD
            COMMAND "${WINDEPLOYQT_EXE}" --no-translations --no-system-d3d-compiler
                    --no-opengl-sw --no-compiler-runtime "$<TARGET_FILE:OrbiStudio>"
            COMMENT "Deploying Qt runtime..."
        )
    endif()
endif()

# ============================================================
#  SolidWorks 插件（ATL 版）
#  故意不链接 Qt：它要住进 SLDWORKS.exe 里，那边是 MFC/ATL 环境
# ============================================================

# 找 MSVC 的 atlmfc/include
file(GLOB _msvc_dirs "${CMAKE_CXX_COMPILER}/../../..")
file(GLOB _msvc_ver "$ENV{VCToolsInstallDir}" )
if(DEFINED ENV{VCToolsInstallDir})
    set(ATL_INCLUDE "$ENV{VCToolsInstallDir}/atlmfc/include")
else()
    file(GLOB _msvc_roots "D:/Microsoft Visual Studio/Community/VC/Tools/MSVC/*")
    list(SORT _msvc_roots)
    list(GET _msvc_roots -1 _msvc_latest)
    set(ATL_INCLUDE "${_msvc_latest}/atlmfc/include")
endif()
message(STATUS "ATL include: ${ATL_INCLUDE}")

add_library(OrbiSolidWorks SHARED
    src/plugins/solidworks/Atl/OrbiSwAtl.cpp
    src/plugins/solidworks/Atl/OrbiSwAtl.h
    src/plugins/solidworks/Atl/ModuleAtl.cpp
    src/plugins/solidworks/Atl/OrbiSwAtl.def
)

set_target_properties(OrbiSolidWorks PROPERTIES
    OUTPUT_NAME "Orbi-SolidWorks"
    PREFIX ""
)

target_include_directories(OrbiSolidWorks PRIVATE "${ATL_INCLUDE}")

# CAtlDllModuleT 要求 _USRDLL 或 _WINDLL 之一
target_compile_definitions(OrbiSolidWorks PRIVATE _USRDLL)

target_link_libraries(OrbiSolidWorks PRIVATE
    OrbiCore ole32 oleaut32 uuid user32 advapi32
)
target_compile_options(OrbiSolidWorks PRIVATE /utf-8 /W3)

# ============================================================
#  TDxInput 兼容层（「让别人的软件认我们」的钥匙）
#
#  它住在别人的进程里（SolidWorks / SketchUp / Maya …），所以刻意做到极简：
#  零 Qt、零 ATL、不链 OrbiCore，只靠 Win32 + 一块只读共享内存。
#  注册只写 HKCU，不需要管理员，卸载就是删几个键。
# ============================================================
add_library(OrbiTdxShim SHARED
    src/compat/tdxinput/TdxShim.cpp
    src/compat/tdxinput/TdxShim.h
    src/compat/tdxinput/TdxShim.def
)

set_target_properties(OrbiTdxShim PROPERTIES
    OUTPUT_NAME "OrbiTdxInput"
    PREFIX ""
)

target_compile_definitions(OrbiTdxShim PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_link_libraries(OrbiTdxShim PRIVATE ole32 oleaut32)
target_compile_options(OrbiTdxShim PRIVATE /utf-8 /W3)

# ============================================================
#  TDxNavLib.dll —— navlib 兼容层
#
#  KiCad 的 3D 查看器和 PCB 编辑器都走 navlib：它们 LoadLibrary(L"TDxNavLib")
#  然后 NlCreate 交进来一张「读/写相机」的回调表。这个 DLL 顶替 3Dconnexion
#  的导航库，六轴从 OrbiStudio 的共享内存拿，相机数学我们自己算。
#  放进 KiCad 的 bin 目录就生效，删掉就恢复原状。
# ============================================================
add_library(OrbiNavlib SHARED
    src/navlib/navlib_shim.cpp
    src/navlib/navlib_motion.cpp
    src/navlib/navlib_log.cpp
    src/navlib/TDxNavLib.def
)
set_target_properties(OrbiNavlib PROPERTIES
    OUTPUT_NAME "TDxNavLib"
    PREFIX ""
)
target_compile_definitions(OrbiNavlib PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_compile_options(OrbiNavlib PRIVATE /utf-8 /W3)

set(FUSION_NAVLIB_DIR src/plugins/fusion/navlib)
add_library(OrbiFusionNavlib SHARED
    ${FUSION_NAVLIB_DIR}/OrbiNavLib.cpp
    ${FUSION_NAVLIB_DIR}/TDxNavLib.def
)
set_target_properties(OrbiFusionNavlib PROPERTIES
    OUTPUT_NAME "TDxNavLib"
    PREFIX ""
    MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/fusion"
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/fusion"
    PDB_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/plugins/fusion"
)
target_include_directories(OrbiFusionNavlib PRIVATE ${FUSION_NAVLIB_DIR} ${FUSION_NAVLIB_DIR}/navlib)
target_compile_options(OrbiFusionNavlib PRIVATE /utf-8)
target_link_libraries(OrbiFusionNavlib PRIVATE winmm user32)
add_dependencies(OrbiStudio OrbiFusionNavlib OrbiRpcBridge)
install(TARGETS OrbiFusionNavlib RUNTIME DESTINATION plugins/fusion)

# 自检工具：不需要 KiCad、不需要真设备
add_executable(OrbiNavlibTest src/tools/navlibtest/navlibtest.cpp)
target_compile_definitions(OrbiNavlibTest PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_compile_options(OrbiNavlibTest PRIVATE /utf-8 /W3)
add_dependencies(OrbiNavlibTest OrbiNavlib)

# Bambu Studio 那条原生路（Raw Input + VID/PID + 7/13 字节报文）的验证工具
add_executable(OrbiBambuProbe src/tools/bambuprobe/bambuprobe.cpp)
target_compile_definitions(OrbiBambuProbe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_compile_options(OrbiBambuProbe PRIVATE /utf-8 /W3)

# ============================================================
#  OrbiTdxProbe —— 兼容层验收工具
# ============================================================
add_executable(OrbiTdxProbe src/tools/tdxprobe/tdxprobe.cpp)
target_include_directories(OrbiTdxProbe PRIVATE src/compat/tdxinput)
target_compile_definitions(OrbiTdxProbe PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_link_libraries(OrbiTdxProbe PRIVATE ole32 oleaut32)
target_compile_options(OrbiTdxProbe PRIVATE /utf-8 /W3)

# ============================================================
#  OrbiExoDrive —— 从外面遥控 CAD
#
#  不进目标进程、不写插件。连上已经开着的 SolidWorks，
#  用它的自动化接口驱动视图。崩不了对方。
# ============================================================
add_executable(OrbiExoDrive src/tools/exodrive/exodrive.cpp)
target_compile_definitions(OrbiExoDrive PRIVATE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
)
target_link_libraries(OrbiExoDrive PRIVATE ole32 oleaut32)
target_compile_options(OrbiExoDrive PRIVATE /utf-8 /W3)

# Stage the Windows desktop distribution for the installer.
install(TARGETS OrbiStudio OrbiSolidWorks OrbiTdxShim OrbiNavlib RUNTIME DESTINATION .)
set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION .)
include(InstallRequiredSystemLibraries)
