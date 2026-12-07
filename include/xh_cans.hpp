/**
 * @file    xh_cans.hpp
 * @brief   X-HiBer-CANStream 的权威接口（C++）。
 *
 * 把"源端字节流"（UART/USB CDC/内部产生）经 CAN 透传到对端设备：
 *   源 → 分块 → CANP（分片/重传/重组）→ 对端 → 写入目标端口。
 *
 * 约定：无虚函数、无异常、无 RTTI、无动态分配；会话句柄内嵌在对象里。
 */
#ifndef XH_CANS_HPP
#define XH_CANS_HPP

#include "xh_cans.h"

namespace XH {
namespace CANS {
/** @brief 当前默认 API 版本；将来加 v2 时把 inline 从 v1 换成 v2 即可切换默认版本。 */
inline namespace v1 {

/** @brief 流式子系统的全局初始化与泵。 */
class Core {
 public:
  static XH_Status Init();
  static XH_Status Start();
  /** @brief 周期泵：推进所有会话（无会话线程时由用户线程调用）。 */
  static void Poll();
  static const char *Version();
};

/** @brief 一个流会话（一个方向一条，双向各开一个）。 */
class Session {
 public:
  Session() = default;
  explicit Session(void *handle) : handle_(handle) {}

  static XH_Status Open(const XH_CANS_Config *cfg, Session *out);
  XH_Status Close();
  XH_Status Stats(XH_CANS_Stats *out);

  void *Handle() const { return handle_; }
  explicit operator bool() const { return handle_ != nullptr; }

 private:
  void *handle_ = nullptr;
};

}  // namespace v1
}  // namespace CANS
}  // namespace XH

#endif /* XH_CANS_HPP */
