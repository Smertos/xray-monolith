#ifndef RenderFactory_included
#define RenderFactory_included
#pragma once

class IWallMarkArray;

#ifdef DEBUG
class IObjectSpaceRender;
#endif

class IFontRender;
class IApplicationRender;
class IEnvDescriptorRender;
class IEnvDescriptorMixerRender;
class IFlareRender;
class ILensFlareRender;
class IRainRender;
class IThunderboltRender;
class IEnvironmentRender;
class IStatsRender;
class IRenderDeviceRender;
class IImGuiRender;
class IThunderboltDescRender;
class IStatGraphRender;
class IConsoleRender;
class IUIShader;
class IUISequenceVideoItem;

#define RENDER_FACTORY_INTERFACE(Class) \
    virtual I##Class* Create##Class() = 0; \
    virtual void Destroy##Class(I##Class* object) = 0;

class IRenderFactory
{
public:
    virtual ~IRenderFactory() = default;

#ifndef _EDITOR
    RENDER_FACTORY_INTERFACE(UISequenceVideoItem)
    RENDER_FACTORY_INTERFACE(UIShader)
    RENDER_FACTORY_INTERFACE(StatGraphRender)
    RENDER_FACTORY_INTERFACE(ConsoleRender)
    RENDER_FACTORY_INTERFACE(RenderDeviceRender)
#ifdef DEBUG
    RENDER_FACTORY_INTERFACE(ObjectSpaceRender)
#endif
    RENDER_FACTORY_INTERFACE(ApplicationRender)
    RENDER_FACTORY_INTERFACE(WallMarkArray)
    RENDER_FACTORY_INTERFACE(StatsRender)

    RENDER_FACTORY_INTERFACE(FlareRender)
    RENDER_FACTORY_INTERFACE(ThunderboltRender)
    RENDER_FACTORY_INTERFACE(ThunderboltDescRender)
    RENDER_FACTORY_INTERFACE(RainRender)
    RENDER_FACTORY_INTERFACE(LensFlareRender)
    RENDER_FACTORY_INTERFACE(ImGuiRender)
    RENDER_FACTORY_INTERFACE(EnvironmentRender)
    RENDER_FACTORY_INTERFACE(EnvDescriptorMixerRender)
    RENDER_FACTORY_INTERFACE(EnvDescriptorRender)
#endif

    RENDER_FACTORY_INTERFACE(FontRender)
};

#undef RENDER_FACTORY_INTERFACE

#endif // RenderFactory_included
