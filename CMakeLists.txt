# -----------------------------------------------------------------------------
# X-HiBer-CANStream —— 把 UART/类 UART/内部产生的字节流经 CAN 透传到对端设备。
#
# 依赖：X-HiBer-Base、X-HiBer-CAN、X-HiBer-CANP、X-HiBer-UART
# 用法：
#   add_subdirectory(submodules/X-HiBer-Base)
#   add_subdirectory(submodules/X-HiBer-CANStream)
#   target_link_libraries(app PRIVATE xhiber_canstream)
# -----------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.20)

project(X-HiBer-CANStream VERSION 0.1.0 LANGUAGES C CXX)

set(XH_CANS_LIB_TYPE "STATIC" CACHE STRING "xhiber_canstream library type: STATIC or OBJECT")
set_property(CACHE XH_CANS_LIB_TYPE PROPERTY STRINGS STATIC OBJECT)

if(NOT XH_CANS_LIB_TYPE MATCHES "^(STATIC|OBJECT)$")
    message(FATAL_ERROR "X-HiBer-CANStream: XH_CANS_LIB_TYPE must be STATIC or OBJECT")
endif()
set(XH_CANS_USE_CCM "OFF" CACHE BOOL "Enable X-HiBer-CCM accelerated buffers")
add_library(xhiber_canstream ${XH_CANS_LIB_TYPE}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/module/xh_cans.cpp
)

add_library(XH::canstream ALIAS xhiber_canstream)

target_include_directories(xhiber_canstream PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(xhiber_canstream PUBLIC xhiber_base xhiber_base_os xhiber_can xhiber_canp xhiber_uart)

set_target_properties(xhiber_canstream PROPERTIES
    C_STANDARD 23
    C_STANDARD_REQUIRED ON
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    POSITION_INDEPENDENT_CODE OFF
)

if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(xhiber_canstream PRIVATE -Wall -Wextra)
endif()