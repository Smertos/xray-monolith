#include "stdafx.h"
#pragma hdrstop

#include "cpuid.h"
#if defined(_WIN32)
#include <intrin.h>
#endif

#if defined(__GNUC__) && !defined(_MSC_VER)
static inline void __cpuidex(int cpu_info[4], int function_id, int subfunction_id)
{
	unsigned int eax = 0;
	unsigned int ebx = 0;
	unsigned int ecx = 0;
	unsigned int edx = 0;
	__asm__ __volatile__(
		"cpuid"
		: "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
		: "a"(static_cast<unsigned int>(function_id)), "c"(static_cast<unsigned int>(subfunction_id)));
	cpu_info[0] = static_cast<int>(eax);
	cpu_info[1] = static_cast<int>(ebx);
	cpu_info[2] = static_cast<int>(ecx);
	cpu_info[3] = static_cast<int>(edx);
}

static inline void xray_cpuid(int cpu_info[4], int function_id)
{
	__cpuidex(cpu_info, function_id, 0);
}
#else
#define xray_cpuid __cpuid
#endif

#include <array>
#include <bitset>
#include <memory>

/***
*
* int _cpuid (_p_info *pinfo)
* 
* Entry:
*
*   pinfo: pointer to _p_info, NULL is not allowed!
*
* Exit:
*
*   Returns int with capablity bit set.
*
****************************************************/
#ifdef _EDITOR
int _cpuid ( _processor_info *pinfo )
{
    ZeroMemory(pinfo, sizeof(_processor_info));

    pinfo->feature = _CPU_FEATURE_MMX | _CPU_FEATURE_SSE;
    return pinfo->feature;
}
#else

DWORD countSetBits(ULONG_PTR bitMask)
{
	DWORD LSHIFT = sizeof(ULONG_PTR) * 8 - 1;
	DWORD bitSetCount = 0;
	ULONG_PTR bitTest = static_cast<ULONG_PTR>(1) << LSHIFT;
	DWORD i;

	for (i = 0; i <= LSHIFT; ++i)
	{
		bitSetCount += ((bitMask & bitTest) ? 1 : 0);
		bitTest /= 2;
	}

	return bitSetCount;
}

#undef _CPUID_DEBUG

int _cpuid(_processor_info* pinfo)
{
	ZeroMemory(pinfo, sizeof(_processor_info));

	std::bitset<32> f_1_ECX;
	std::bitset<32> f_1_EDX;
	/*std::bitset<32> f_7_EBX;
	std::bitset<32> f_7_ECX;
	std::bitset<32> f_81_ECX;*/
	std::bitset<32> f_81_EDX;

	xr_vector<std::array<int, 4>> data;
	std::array<int, 4> cpui;

	xray_cpuid(cpui.data(), 0);
	const int nIds = cpui[0];

	for (int i = 0; i <= nIds; ++i)
	{
		__cpuidex(cpui.data(), i, 0);
		data.push_back(cpui);
	}

	memset(pinfo->v_name, 0, sizeof(pinfo->v_name));
	*reinterpret_cast<int*>(pinfo->v_name) = data[0][1];
	*reinterpret_cast<int*>(pinfo->v_name + 4) = data[0][3];
	*reinterpret_cast<int*>(pinfo->v_name + 8) = data[0][2];

	//const bool isIntel = std::strncmp(pinfo->vendor, "GenuineIntel", 12);
	const bool isAmd = strncmp(pinfo->v_name, "AuthenticAMD", 12) != 0;

	// load bitset with flags for function 0x00000001
	if (nIds >= 1)
	{
		f_1_ECX = data[1][2];
		f_1_EDX = data[1][3];
	}

	// load bitset with flags for function 0x00000007
	/*if (nIds >= 7)
	{
	f_7_EBX = data[7][1];
	f_7_ECX = data[7][2];
	}*/

	xray_cpuid(cpui.data(), 0x80000000);
	const int nExIds_ = cpui[0];
	data.clear();

	for (int i = 0x80000000; i <= nExIds_; ++i)
	{
		__cpuidex(cpui.data(), i, 0);
		data.push_back(cpui);
	}

	// load bitset with flags for function 0x80000001
	if (nExIds_ >= 0x80000001)
	{
		//f_81_ECX = data[1][2];
		f_81_EDX = data[1][3];
	}

	memset(pinfo->model_name, 0, sizeof(pinfo->model_name));

	// Interpret CPU brand string if reported
	if (nExIds_ >= 0x80000004)
	{
		memcpy(pinfo->model_name, data[2].data(), sizeof(cpui));
		memcpy(pinfo->model_name + 16, data[3].data(), sizeof(cpui));
		memcpy(pinfo->model_name + 32, data[4].data(), sizeof(cpui));
	}

	if (f_1_EDX[23]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_MMX);
	if (f_1_EDX[25]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_SSE);
	if (f_1_EDX[26]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_SSE2);
	if (isAmd && f_81_EDX[31]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_3DNOW);

	if (f_1_ECX[0]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_SSE3);
	if (f_1_ECX[9]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_SSSE3);
	if (f_1_ECX[19]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_SSE4_1);
	if (f_1_ECX[20]) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_SSE4_2);

	xray_cpuid(cpui.data(), 1);

	const bool hasMWait = (cpui[2] & 0x8) > 0;
	if (hasMWait) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_MWAIT);

	pinfo->family = (cpui[0] >> 8) & 0xf;
	pinfo->model = (cpui[0] >> 4) & 0xf;
	pinfo->stepping = cpui[0] & 0xf;

	// Calculate available processors
#if defined(XR_PLATFORM_POSIX)
	const unsigned logicalProcessorCount = std::max(1u, std::thread::hardware_concurrency());
	const unsigned processorCoreCount = logicalProcessorCount;
	pinfo->n_threads = logicalProcessorCount;
	pinfo->n_cores = processorCoreCount;
	pinfo->affinity_mask = logicalProcessorCount >= 32 ? 0xffffffffu : ((1u << logicalProcessorCount) - 1u);
#else
	ULONG_PTR pa_mask_save, sa_mask_stub = 0;
	GetProcessAffinityMask(GetCurrentProcess(), &pa_mask_save, &sa_mask_stub);

	DWORD returnedLength = 0;
	DWORD byteOffset = 0;
	GetLogicalProcessorInformation(nullptr, &returnedLength);

	auto buffer = std::make_unique<u8[]>(returnedLength);
	auto ptr = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION>(buffer.get());
	GetLogicalProcessorInformation(ptr, &returnedLength);

	auto processorCoreCount = 0u;
	auto logicalProcessorCount = 0u;

	while (byteOffset + sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION) <= returnedLength)
	{
		switch (ptr->Relationship)
		{
		case RelationProcessorCore:
			processorCoreCount++;

			// A hyperthreaded core supplies more than one logical processor.
			logicalProcessorCount += countSetBits(ptr->ProcessorMask);
			break;

		default:
			break;
		}

		byteOffset += sizeof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION);
		ptr++;
	}

	if (logicalProcessorCount != processorCoreCount) pinfo->feature |= static_cast<u32>(_CPU_FEATURE_HTT);

	// All logical processors
	pinfo->n_threads = logicalProcessorCount;
	pinfo->affinity_mask = pa_mask_save;
	pinfo->n_cores = processorCoreCount;
#endif

	return pinfo->feature;
}
#endif
