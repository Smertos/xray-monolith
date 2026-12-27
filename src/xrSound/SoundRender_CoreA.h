#pragma once

#include "SoundRender_Core.h"
#include "OpenALDeviceList.h"
#include <AL/efx.h>
#include <AL/alext.h>


#ifdef DEBUG
#	define A_CHK(expr)		{ alGetError(); 		expr; ALenum error=alGetError(); 			VERIFY2(error==AL_NO_ERROR, (LPCSTR)alGetString(error)); }
#	define AC_CHK(expr)		{ alcGetError(pDevice); expr; ALCenum error=alcGetError(pDevice); 	VERIFY2(error==ALC_NO_ERROR,(LPCSTR)alcGetString(pDevice,error)); }
#else
#	define A_CHK(expr)		{ expr; }
#	define AC_CHK(expr)		{ expr; }
#endif

#define FUNCTION_CAST(T, ptr) reinterpret_cast<T>(ptr)

class CSoundRender_CoreA : public CSoundRender_Core
{
	typedef CSoundRender_Core inherited;
	friend class CNotificationClient;
	
	ALCdevice* pDevice;
	ALCcontext* pContext;
	ALDeviceList* pDeviceList;

	// Without a usable device, a loopback device takes its place. It is mixed as
	// usual, so that sounds end in time and the AI hears them, but nobody plays it.
	bool bSilent = false;
	LPALCRENDERSAMPLESSOFT alcRenderSamplesSOFT{};
	float fNextDeviceCheck = 0.f;
	xr_string sTriedDevices;

	bool open_silent_device(ALCdevice*& device, ALCcontext*& context);
	void use_device(ALCdevice* device, ALCcontext* context);
	void use_silent_device();
	bool is_device_connected() const;
	void check_device();

	struct SListener
	{
		Fvector position;
		Fvector prevVelocity;
		Fvector curVelocity;
		Fvector accVelocity;
		Fvector orientation[2];
	};

	SListener Listener;

	/* Filter object functions */
	LPALGENFILTERS alGenFilters{};
	LPALDELETEFILTERS alDeleteFilters{};
	LPALISFILTER alIsFilter{};
	LPALFILTERI alFilteri{};
	LPALFILTERIV alFilteriv{};
	LPALFILTERF alFilterf{};
	LPALFILTERFV alFilterfv{};
	LPALGETFILTERI alGetFilteri{};
	LPALGETFILTERIV alGetFilteriv{};
	LPALGETFILTERF alGetFilterf{};
	LPALGETFILTERFV alGetFilterfv{};
	/* Effect object functions */
	LPALGENEFFECTS alGenEffects{};
	LPALDELETEEFFECTS alDeleteEffects{};
	LPALISEFFECT alIsEffect{};
	LPALEFFECTI alEffecti{};
	LPALEFFECTIV alEffectiv{};
	LPALEFFECTF alEffectf{};
	LPALEFFECTFV alEffectfv{};
	LPALGETEFFECTI alGetEffecti{};
	LPALGETEFFECTIV alGetEffectiv{};
	LPALGETEFFECTF alGetEffectf;
	LPALGETEFFECTFV alGetEffectfv;
	/* Auxiliary Effect Slot object functions */
	LPALGENAUXILIARYEFFECTSLOTS alGenAuxiliaryEffectSlots{};
	LPALDELETEAUXILIARYEFFECTSLOTS alDeleteAuxiliaryEffectSlots{};
	LPALISAUXILIARYEFFECTSLOT alIsAuxiliaryEffectSlot{};
	LPALAUXILIARYEFFECTSLOTI alAuxiliaryEffectSloti{};
	LPALAUXILIARYEFFECTSLOTIV alAuxiliaryEffectSlotiv{};
	LPALAUXILIARYEFFECTSLOTF alAuxiliaryEffectSlotf{};
	LPALAUXILIARYEFFECTSLOTFV alAuxiliaryEffectSlotfv{};
	LPALGETAUXILIARYEFFECTSLOTI alGetAuxiliaryEffectSloti{};
	LPALGETAUXILIARYEFFECTSLOTIV alGetAuxiliaryEffectSlotiv{};
	LPALGETAUXILIARYEFFECTSLOTF alGetAuxiliaryEffectSlotf{};
	LPALGETAUXILIARYEFFECTSLOTFV alGetAuxiliaryEffectSlotfv{};

public:
	ALuint effect{};
	ALuint effectfv{};
	ALuint slot{};

	virtual void update(const Fvector& P, const Fvector& D, const Fvector& N) override;
	virtual void update_listener(const Fvector& P, const Fvector& D, const Fvector& N, float dt) override;

	// EFX Slots
	void LoadEffect();
	void DestroyEffect();

public:
	CSoundRender_CoreA();
	virtual ~CSoundRender_CoreA();

	int load_reverb(ALuint effect, const EFXEAXREVERBPROPERTIES* reverb);

	virtual void _initialize(int stage) override;
	virtual void _clear() override;
	virtual void _restart() override;
	bool is_silent() const { return bSilent; }
	virtual void refresh_devices() override;
	virtual void default_device_changed() override;
	virtual void switch_device(LPCSTR device_name) override;

	virtual void set_master_volume(float f) override;

	virtual const Fvector& listener_position() override { return Listener.position; }

	// EFX listener
	void set_listener(const CSoundRender_Environment& env) override;
	void get_listener(CSoundRender_Environment& env) override;
	void commit() override;
};

extern CSoundRender_CoreA* SoundRenderA;
