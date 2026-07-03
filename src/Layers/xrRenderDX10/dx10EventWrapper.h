#pragma once

#define XR_PIX_WIDEN2(value) L##value
#define XR_PIX_WIDEN(value) XR_PIX_WIDEN2(value)
#define PIX_EVENT(Name) dxPixEventWrapper pixEvent##Name(XR_PIX_WIDEN(#Name))

class dxPixEventWrapper
{
public:
    dxPixEventWrapper(LPCWSTR wszName);
    ~dxPixEventWrapper();
}; 
