# 快速开始

> 本页描述目标用法；完整行为在 M5 里程碑实现并验证。

## 1. 引入

```bash
git submodule add https://github.com/HiBer2007/X-HiBer-CANStream.git submodules/X-HiBer-CANStream
```

```cmake
add_subdirectory(submodules/X-HiBer-OS)
add_subdirectory(submodules/X-HiBer-CAN)
add_subdirectory(submodules/X-HiBer-CANP)
add_subdirectory(submodules/X-HiBer-UART)
add_subdirectory(submodules/X-HiBer-CANStream)
target_link_libraries(${CMAKE_PROJECT_NAME} PRIVATE xhiber_canstream)
```

## 2. 初始化时序

所有 X-HiBer 库遵守同一规则：

1. **Init**：在 `main()` 里、外设初始化之后、`osKernelInitialize()` 之前完成。
   只做绑定与注册，不调用任何 RTOS API。
2. **Start**：在 RTOS 启动阶段（`MX_FREERTOS_Init` 的线程创建区）调用，
   按 Init 结构体里给定的优先级与栈创建内部线程。

无 RTOS 时不调用 Start，改在主循环里调用 `XH_CANS_v1_Poll()`。

## 3. 最小示例

```c
#include "xh_cans.hpp"

static void *g_session = nullptr;

void App_Init(void)
{
  XH_CANS_v1_Init();

  XH_CANS_Config cfg = {
      .name = "uart6",
      .src_port = g_uart6,      /* XH_UART 端口 */
      .dst_port = g_uart6,      /* 对端同一条流 */
      .bus_index = 0,
      .type_id = 2,
      .chunk = 6,
      .credit = 8,
      .use_ccm = true,
      .thread = {.name = "cans", .stack_size = 1024,
                 .priority = XH_OS_PRIO_ABOVE_NORMAL},
  };
  XH_CANS_v1_Open(&cfg, &g_session);
}

void App_Start(void) { XH_CANS_v1_Start(); }
```

## 4. 无 RTOS 用法

```c
XH_OS_Config os_cfg = { .tick_fn = HAL_GetTick };
XH_OS_Init(&os_cfg);

XH_CANS_v1_Init(&cfg);          /* 不调用 Start() */

for (;;) {
  XH_CANS_v1_Poll();            /* 时序由你的主循环决定 */
}
```

## 5. 常见问题

| 现象 | 原因 | 处理 |
| --- | --- | --- |
| 字节丢失 | credit 窗口过小、发送过快 | 增大 `credit` 或降低源端速率 |
| 对端无输出 | 目标端口未注册或 `dst_fn` 为空 | 检查 `dst_port` / `dst_fn` |
| 延迟突增 | CAN 被其他高优先级流量占满 | 提高该会话 `type_id` 的发送优先级或降低并发 |
| 会话无法关闭 | 泵线程仍在运行 | 先 `XH_CANS_v1_Close`，再停 RTOS 任务 |