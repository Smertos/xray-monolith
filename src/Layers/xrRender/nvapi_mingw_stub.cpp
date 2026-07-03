#include <nvapi.h>

extern "C" {

NvAPI_Status __cdecl NvAPI_Initialize()
{
    return NVAPI_ERROR;
}

NvAPI_Status __cdecl NvAPI_EnumLogicalGPUs(NvLogicalGpuHandle[NVAPI_MAX_LOGICAL_GPUS], NvU32* pGpuCount)
{
    if (pGpuCount)
        *pGpuCount = 0;
    return NVAPI_ERROR;
}

NvAPI_Status __cdecl NvAPI_EnumPhysicalGPUs(NvPhysicalGpuHandle[NVAPI_MAX_PHYSICAL_GPUS], NvU32* pGpuCount)
{
    if (pGpuCount)
        *pGpuCount = 0;
    return NVAPI_ERROR;
}

NvAPI_Status __cdecl NvAPI_GetPhysicalGPUsFromLogicalGPU(
    NvLogicalGpuHandle,
    NvPhysicalGpuHandle[NVAPI_MAX_PHYSICAL_GPUS],
    NvU32* pGpuCount)
{
    if (pGpuCount)
        *pGpuCount = 0;
    return NVAPI_ERROR;
}

}
