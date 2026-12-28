#pragma once

#ifndef XR_MODULES
#include "../../Include/xrRender/StatsRender.h"
#endif

class R5StatsRender final : public IStatsRender
{
public:
    void Copy(IStatsRender& source) override;
    void OutData1(CGameFont& font) override;
    void OutData2(CGameFont& font) override;
    void OutData3(CGameFont& font) override;
    void OutData4(CGameFont& font) override;
    void GuardVerts(CGameFont& font) override;
    void GuardDrawCalls(CGameFont& font) override;
    void SetDrawParams(IRenderDeviceRender* render) override;
};
