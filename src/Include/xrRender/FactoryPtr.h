#ifndef FactoryPtr_included
#define FactoryPtr_included
#pragma once

#ifndef XR_MODULES
#include "RenderFactory.h"
#include "../../Include/xrAPI/xrAPI.h"
#endif

#define FACTORY_PTR_INSTANCIATE(Class) \
    template <> \
    inline void FactoryPtr<I##Class>::CreateObject(void) \
    { \
        IRenderFactory* factory = RenderFactory; \
        R_ASSERT2(factory, "No renderer factory has been selected"); \
        if (!factory) FATAL("No renderer factory has been selected"); \
        I##Class* object = factory->Create##Class(); \
        R_ASSERT2(object, "The selected renderer factory did not create " #Class); \
        if (!object) FATAL("The selected renderer factory returned no product"); \
        m_factory = factory; \
        m_pObject = object; \
    } \
    template <> \
    inline void FactoryPtr<I##Class>::DestroyObject(void) \
    { \
        if (!m_pObject) return; \
        R_ASSERT2(m_factory, "The creating renderer factory is unavailable during " #Class " destruction"); \
        if (!m_factory) FATAL("The creating renderer factory is unavailable during product destruction"); \
        m_factory->Destroy##Class(m_pObject); \
        m_pObject = NULL; \
        m_factory = NULL; \
    }

template <class T>
class FactoryPtr
{
public:
    FactoryPtr() { CreateObject(); }
    ~FactoryPtr() { DestroyObject(); }

    FactoryPtr(const FactoryPtr<T>& _in)
    {
        CreateObject();
        m_pObject->Copy(*_in.m_pObject);
    }

    FactoryPtr& operator=(const FactoryPtr& _in)
    {
        m_pObject->Copy(*_in.m_pObject);
        return *this;
    }

    T& operator*() const { return *m_pObject; }
    T* operator->() const { return m_pObject; }

    typedef T const* (FactoryPtr::*unspecified_bool_type)() const;
    operator unspecified_bool_type() const { return (!m_pObject ? 0 : &FactoryPtr::get); }
    bool operator!() const { return m_pObject == 0; }

private:
    void CreateObject();
    void DestroyObject();
    T const* get() const { return m_pObject; }

private:
    IRenderFactory* m_factory = NULL;
    T* m_pObject = NULL;
};

#ifdef XR_MODULE_UNIT
} extern "C++" {
#endif
FACTORY_PTR_INSTANCIATE(UISequenceVideoItem)
FACTORY_PTR_INSTANCIATE(UIShader)
FACTORY_PTR_INSTANCIATE(StatGraphRender)
FACTORY_PTR_INSTANCIATE(ConsoleRender)
FACTORY_PTR_INSTANCIATE(RenderDeviceRender)
#ifdef DEBUG
FACTORY_PTR_INSTANCIATE(ObjectSpaceRender)
#endif
FACTORY_PTR_INSTANCIATE(ApplicationRender)
FACTORY_PTR_INSTANCIATE(WallMarkArray)
FACTORY_PTR_INSTANCIATE(StatsRender)

FACTORY_PTR_INSTANCIATE(FlareRender)
FACTORY_PTR_INSTANCIATE(ThunderboltRender)
FACTORY_PTR_INSTANCIATE(ThunderboltDescRender)
FACTORY_PTR_INSTANCIATE(LensFlareRender)
FACTORY_PTR_INSTANCIATE(ImGuiRender)
FACTORY_PTR_INSTANCIATE(RainRender)
FACTORY_PTR_INSTANCIATE(EnvironmentRender)
FACTORY_PTR_INSTANCIATE(EnvDescriptorRender)
FACTORY_PTR_INSTANCIATE(EnvDescriptorMixerRender)
FACTORY_PTR_INSTANCIATE(FontRender)
#ifdef XR_MODULE_UNIT
} export extern "C++" {
#endif

#undef FACTORY_PTR_INSTANCIATE

#endif // FactoryPtr_included
