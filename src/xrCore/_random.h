#ifndef _LOCAL_RAND
#define _LOCAL_RAND

/*
u32 dwRandSeed;
IC u32 dwfRandom(u32 dwRange)
{
u32 dwResult;
__asm {
mov eax,dwRange _eax = dwRange
imul edx,dwRandSeed,08088405H
inc edx
mov dwRandSeed,edx dwRandSeed = (dwRandSeed * 08088405H)+1
mul edx return (u64(dwRange) * u64(dwRandSeed)) >> 32
mov dwResult,edx
}
return(dwResult);
}
*/

class CRandom
{
private:
	s32 holdrand;
public:
	constexpr CRandom() : holdrand(1)
	{
	};

	constexpr CRandom(s32 _seed) : holdrand(_seed)
	{
	};

	IC void seed(s32 val) { holdrand = val; }
	IC s32 maxI() { return 32767; }

	// Unsigned, because the product is meant to wrap around.
	ICN s32 randI()
	{
		holdrand = s32(u32(holdrand) * 214013U + 2531011U);
		return (holdrand >> 16) & 0x7fff;
	}
	IC s32 randI(s32 max)
	{
        if (max <= 0)
            return 0;

		return randI() % max;
	}

	IC s32 randI(s32 min, s32 max) { return min + randI(max - min); }
	IC s32 randIs(s32 range) { return randI(-range, range); }
	IC s32 randIs(s32 range, s32 offs) { return offs + randIs(range); }

	IC float maxF() { return 32767.f; }
	IC float randF() { return float(randI()) / maxF(); }
	IC float randF(float max) { return randF() * max; }
	IC float randF(float min, float max) { return min + randF(max - min); }
	IC float randFs(float range) { return randF(-range, range); }
	IC float randFs(float range, float offs) { return offs + randFs(range); }
};

// Each thread has its own. The second thread uses it for bullets, sounds and new
// objects while the main thread uses it for the picture.
XRCORE_API extern constinit thread_local CRandom Random;

#endif
