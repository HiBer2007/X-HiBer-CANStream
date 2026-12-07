# X-HiBer-CANStream

把 UART/类 UART/内部产生的字节流经 CAN 透传到对端设备，让远端串口"延伸"到另一块板。

## 特性

- **串口延伸**：A 板 UART6 ↔ CAN ↔ B 板 UART6，字符流透明
- **双向会话**：一条 CAN 链路承载两个方向的流
- **credit 流控**：对端回报缓冲余量，CAN 带宽或对端缓冲不足时暂停源端
- **任意源/汇**：UART 端口、USB CDC，或你自己的回调
- **独立线程**：有 RTOS 时会话独占线程，优先级在 Init 时给定
- 依赖 `X-HiBer-CANP`、`X-HiBer-UART`；可选 `X-HiBer-CCM`

## 快速开始

```cmake
add_subdirectory(submodules/X-HiBer-Base)
add_subdirectory(submodules/X-HiBer-CAN)
add_subdirectory(submodules/X-HiBer-CANP)
add_subdirectory(submodules/X-HiBer-UART)
add_subdirectory(submodules/X-HiBer-CANStream)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE xhiber_canstream)
```

## 文档

| 文档 | 内容 |
| --- | --- |
| [docs/quickstart.md](docs/quickstart.md) | 会话配置、流控、故障处理 |

## 状态

`0.1.0`：接口已定稿（M0 骨架），实现在 M5 里程碑落地并通过双板联调。

## 许可

LGPL-3.0，见 [LICENSE](LICENSE)。