/**
 * @file    xh_cans.cpp
 * @brief   X-HiBer-CANStream 模块层：流会话、分帧、credit 流控。
 *
 * M0 阶段：接口骨架。M5 阶段实现会话泵线程与流控。
 */
#include "xh_cans.hpp"

const char *XH_CANS_Version(void)
{
  return "0.1.0";
}

XH_Status XH_CANS_Init(void)
{
  return XH_STATUS_NOT_SUPPORT;
}

XH_Status XH_CANS_Start(void)
{
  return XH_STATUS_NOT_SUPPORT;
}

XH_Status XH_CANS_Open(const XH_CANS_Config *cfg, void **out)
{
  (void)cfg;
  if (out != nullptr) {
    *out = nullptr;
  }
  return XH_STATUS_NOT_SUPPORT;
}

XH_Status XH_CANS_Close(void *session)
{
  (void)session;
  return XH_STATUS_NOT_SUPPORT;
}

void XH_CANS_Poll(void)
{
}

XH_Status XH_CANS_GetStats(void *session, XH_CANS_Stats *out)
{
  (void)session;
  if (out == nullptr) {
    return XH_STATUS_PTR_NULL;
  }
  *out = XH_CANS_Stats{};
  return XH_STATUS_NOT_SUPPORT;
}