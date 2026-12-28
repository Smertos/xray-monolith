#ifdef XR_MODULES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx-presets.h>
#include <AL/efx.h>
#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.engine2;
import xr.engine22;
import xr.game.server4;
import xr.sound;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#ifndef XR_MODULES
#include "SoundRender_CoreA.h"
#include "SoundRender_TargetA.h"
#include "SoundRender_Environment.h"

#include "../xrEngine/pure.h"
#include "../xrEngine/XR_IOConsole.h"
#endif

#include <AL/efx.h>

BOOL reverb_overwrite = FALSE;

float psReverbDensity                = AL_EAXREVERB_DEFAULT_DENSITY;
float psReverbDiffusion              = AL_EAXREVERB_DEFAULT_DIFFUSION;
float psReverbGain                   = AL_EAXREVERB_DEFAULT_GAIN;
float psReverbGainHF                 = AL_EAXREVERB_DEFAULT_GAINHF;
float psReverbGainLF                 = AL_EAXREVERB_DEFAULT_GAINLF;
float psReverbDecayTime              = AL_EAXREVERB_DEFAULT_DECAY_TIME;
float psReverbDecayHFRatio           = AL_EAXREVERB_DEFAULT_DECAY_HFRATIO;
float psReverbDecayLFRatio           = AL_EAXREVERB_DEFAULT_DECAY_LFRATIO;
float psReverbReflectionsGain        = AL_EAXREVERB_DEFAULT_REFLECTIONS_GAIN;
float psReverbReflectionsDelay       = AL_EAXREVERB_DEFAULT_REFLECTIONS_DELAY;
float psReverbLateReverbGain         = AL_EAXREVERB_DEFAULT_LATE_REVERB_GAIN;
float psReverbLateReverbDelay        = AL_EAXREVERB_DEFAULT_LATE_REVERB_DELAY;
float psReverbEchoTime               = AL_EAXREVERB_DEFAULT_ECHO_TIME;
float psReverbEchoDepth              = AL_EAXREVERB_DEFAULT_ECHO_DEPTH;
float psReverbModulationTime         = AL_EAXREVERB_DEFAULT_MODULATION_TIME;
float psReverbModulationDepth        = AL_EAXREVERB_DEFAULT_MODULATION_DEPTH;
float psReverbAirAbsorptionGainHF    = AL_EAXREVERB_DEFAULT_AIR_ABSORPTION_GAINHF;
float psReverbHFReference            = AL_EAXREVERB_DEFAULT_HFREFERENCE;
float psReverbLFReference            = AL_EAXREVERB_DEFAULT_LFREFERENCE;
float psReverbRoomRolloffFactor      = AL_EAXREVERB_DEFAULT_ROOM_ROLLOFF_FACTOR;
BOOL  psReverbDecayHFLimit           = AL_EAXREVERB_DEFAULT_DECAY_HFLIMIT;

namespace soundSmoothingParams {
	float distanceBasedDelayPower = 1.f;
	float distanceBasedDelayMinDistance = 50.f;
	float pitchVariationPower = 0.f;
	float power = 1.8;
	int steps = 15;
	float alpha = getAlpha();
		float getAlpha() {
			return 2.0f / (steps + 1);
		}
		float getTimeDeltaSmoothing() {
			return alpha;
			//return min(1.0f, alpha * (Device.fTimeDelta / steps));
		}
		float getSmoothedValue(float target, float current, float smoothing) {
			return current + smoothing * (target - current);
		}
};

extern CConsole* Console;

CSoundRender_CoreA* SoundRenderA = nullptr;

CSoundRender_CoreA::CSoundRender_CoreA() : CSoundRender_Core()
{
	pDevice = nullptr;
	pDeviceList = nullptr;
	pContext = nullptr;
}

CSoundRender_CoreA::~CSoundRender_CoreA()
{
	DestroyEffect();
}

void CSoundRender_CoreA::DestroyEffect()
{
	if (m_is_supported)
	{
		alDeleteEffects(1, &effect);
		if (alIsAuxiliaryEffectSlot(slot))
			alDeleteAuxiliaryEffectSlots(1, &slot);
	}
}

void CSoundRender_CoreA::LoadEffect()
{
	alGenEffects(1, &effect);

	load_reverb(effect, &reverbs[0]);

	// Check if an error occured, and clean up if so.
	ALenum err = alGetError();

	if (psSoundFlags.test(ss_EFX))
	{
		if (err == AL_NO_ERROR)
		{
			Msg("SOUND: OpenAL: EFX supported");
			m_is_supported = true;
			alGenAuxiliaryEffectSlots(1, &slot);
		}
		else
		{
			Msg("SOUND: OpenAL: Failed to init EFX: %s", alGetString(err));
			if (alIsEffect(effect))
				alDeleteEffects(1, &effect);
		}
	}
	else
	{
		Msg("SOUND: OpenAL: EFX disabled");
		m_is_supported = false;
	}
}

// load_reverb loads the given initial reverb properties into the given OpenAL
//  effect object, and returns non-zero on success.
int CSoundRender_CoreA::load_reverb(ALuint effect_, const EFXEAXREVERBPROPERTIES* reverb)
{
	ALenum err;

	// Prepare the effect for EAX Reverb.
	alEffecti(effect_, AL_EFFECT_TYPE, AL_EFFECT_EAXREVERB);
	if ((err = alGetError()) != AL_NO_ERROR)
	{
		Msg("Failed to load the EAX reverb effect: %s (0x%04x)\n", alGetString(err), err);
		return 0;
	}

	// Load the reverb properties.
	A_CHK(alEffectf(effect_, AL_EAXREVERB_DENSITY, reverb->flDensity));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_DIFFUSION, reverb->flDiffusion));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_GAIN, reverb->flGain));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_GAINHF, reverb->flGainHF));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_GAINLF, reverb->flGainLF));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_DECAY_TIME, reverb->flDecayTime));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_DECAY_HFRATIO, reverb->flDecayHFRatio));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_DECAY_LFRATIO, reverb->flDecayLFRatio));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_REFLECTIONS_GAIN, reverb->flReflectionsGain));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_REFLECTIONS_DELAY, reverb->flReflectionsDelay));
	A_CHK(alEffectfv(effect_, AL_EAXREVERB_REFLECTIONS_PAN, reverb->flReflectionsPan));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_LATE_REVERB_GAIN, reverb->flLateReverbGain));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_LATE_REVERB_DELAY, reverb->flLateReverbDelay));
	A_CHK(alEffectfv(effect_, AL_EAXREVERB_LATE_REVERB_PAN, reverb->flLateReverbPan));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_ECHO_TIME, reverb->flEchoTime));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_ECHO_DEPTH, reverb->flEchoDepth));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_MODULATION_TIME, reverb->flModulationTime));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_MODULATION_DEPTH, reverb->flModulationDepth));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, reverb->flAirAbsorptionGainHF));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_HFREFERENCE, reverb->flHFReference));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_LFREFERENCE, reverb->flLFReference));
	A_CHK(alEffectf(effect_, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, reverb->flRoomRolloffFactor));
	A_CHK(alEffecti(effect_, AL_EAXREVERB_DECAY_HFLIMIT, reverb->iDecayHFLimit));

	// Check if an error occured, and return failure if so.
	if ((err = alGetError()) != AL_NO_ERROR)
	{
		Msg("Error setting up reverb effect: %s\n", alGetString(err));
		return 0;
	}

	return 1;
}

void CSoundRender_CoreA::commit()
{
	// Tell the effect slot to use the loaded effect object. Note that this
	// effectively copies the effect properties. You can modify or delete the
	// effect object afterward without affecting the effect slot.
	A_CHK(alAuxiliaryEffectSlotf(slot, AL_EFFECTSLOT_GAIN, 1.f));
	A_CHK(alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_AUXILIARY_SEND_AUTO, false));
	A_CHK(alAuxiliaryEffectSloti(slot, AL_EFFECTSLOT_EFFECT, effect));
}

void CSoundRender_CoreA::set_listener(const CSoundRender_Environment& env)
{
    // Reverb overwrite
    if (reverb_overwrite) {
		A_CHK(alEffectf(effect, AL_EAXREVERB_DENSITY, psReverbDensity));
        A_CHK(alEffectf(effect, AL_EAXREVERB_DIFFUSION, psReverbDiffusion));
        A_CHK(alEffectf(effect, AL_EAXREVERB_GAIN, psReverbGain));
        A_CHK(alEffectf(effect, AL_EAXREVERB_GAINHF, psReverbGainHF));
        A_CHK(alEffectf(effect, AL_EAXREVERB_GAINLF, psReverbGainLF));
        A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_TIME, psReverbDecayTime));
        A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, psReverbDecayHFRatio));
        A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, psReverbDecayLFRatio));
        A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, psReverbReflectionsGain));
        A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, psReverbReflectionsDelay));
        A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, psReverbLateReverbGain));
        A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, psReverbLateReverbDelay));
        A_CHK(alEffectf(effect, AL_EAXREVERB_ECHO_TIME, psReverbEchoTime));
        A_CHK(alEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, psReverbEchoDepth));
        A_CHK(alEffectf(effect, AL_EAXREVERB_MODULATION_TIME, psReverbModulationTime));
        A_CHK(alEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, psReverbModulationDepth));
        A_CHK(alEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, psReverbAirAbsorptionGainHF));
        A_CHK(alEffectf(effect, AL_EAXREVERB_HFREFERENCE, psReverbHFReference));
        A_CHK(alEffectf(effect, AL_EAXREVERB_LFREFERENCE, psReverbLFReference));
        A_CHK(alEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, psReverbRoomRolloffFactor));
        A_CHK(alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, psReverbDecayHFLimit));
    }
    ////
    else 
    {
        A_CHK(alEffectf(effect, AL_EAXREVERB_DIFFUSION, env.EnvironmentDiffusion));
        A_CHK(alEffectf(effect, AL_EAXREVERB_GAIN, env.Room));
        A_CHK(alEffectf(effect, AL_EAXREVERB_GAINHF, env.RoomHF));
        A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_TIME, env.DecayTime));
        A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, env.DecayHFRatio));
        A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, env.Reflections));
        A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, env.ReflectionsDelay));
        A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, env.Reverb));
        A_CHK(alEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, env.AirAbsorptionHF));
        A_CHK(alEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, env.RoomRolloffFactor));

        if (env.version == sndenv_ver_extended)
        {
                A_CHK(alEffectf(effect, AL_EAXREVERB_GAINLF, env.RoomLF));
                //A_CHK(alEffectf(effect, AL_EAXREVERB_REFLECTIONS_PAN, *env.ReflectionsPan));
                //A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_PAN, *env.ReverbPan));
                A_CHK(alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, env.DecayHFLimit));
                A_CHK(alEffectf(effect, AL_EAXREVERB_ECHO_TIME, env.EchoTime));
                A_CHK(alEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, env.EchoDepth));
                A_CHK(alEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, env.ReverbDelay));
                A_CHK(alEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, env.DecayLFRatio));
                A_CHK(alEffectf(effect, AL_EAXREVERB_MODULATION_TIME, env.ModulationTime));
                A_CHK(alEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, env.ModulationDepth));
                A_CHK(alEffectf(effect, AL_EAXREVERB_HFREFERENCE, env.HFReference));
                A_CHK(alEffectf(effect, AL_EAXREVERB_LFREFERENCE, env.LFReference));
                A_CHK(alEffectf(effect, AL_EAXREVERB_DENSITY, env.Density));
        }
    }

}

void CSoundRender_CoreA::get_listener(CSoundRender_Environment& env)
{
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_DENSITY, &env.Density));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_DIFFUSION, &env.EnvironmentDiffusion));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_GAIN, &env.Room));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_GAINHF, &env.RoomHF));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_GAINHF, &env.RoomLF));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_DECAY_TIME, &env.DecayTime));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_DECAY_HFRATIO, &env.DecayHFRatio));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_DECAY_LFRATIO, &env.DecayLFRatio));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_REFLECTIONS_GAIN, &env.Reflections));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_REFLECTIONS_DELAY, &env.ReflectionsDelay));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_LATE_REVERB_GAIN, &env.Reverb));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_REFLECTIONS_PAN, env.ReflectionsPan));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_LATE_REVERB_DELAY, &env.ReverbDelay));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_ECHO_TIME, &env.EchoTime));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_ECHO_DEPTH, &env.EchoDepth));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_LATE_REVERB_PAN, env.ReverbPan));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_MODULATION_TIME, &env.ModulationTime));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_MODULATION_DEPTH, &env.ModulationDepth));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_AIR_ABSORPTION_GAINHF, &env.AirAbsorptionHF));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_HFREFERENCE, &env.HFReference));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_LFREFERENCE, &env.LFReference));
	A_CHK(alGetEffectf(effect, AL_EAXREVERB_ROOM_ROLLOFF_FACTOR, &env.RoomRolloffFactor));
	A_CHK(alEffecti(effect, AL_EAXREVERB_DECAY_HFLIMIT, (ALint)env.DecayHFLimit));
}

static bool open_device(LPCSTR name_al, ALCdevice*& device, ALCcontext*& context)
{
	device = alcOpenDevice(name_al);
	context = device ? alcCreateContext(device, nullptr) : nullptr;
	if (context)
		return true;

	Msg("! SOUND: OpenAL: Failed to %s: %s", device ? "create a context for the device" : "open the device", name_al);
	if (device)
		alcCloseDevice(device);
	device = nullptr;
	return false;
}

// Tries the chosen device, then the default one, then the others.
static const ALDeviceDesc* open_any_device(const xr_vector<ALDeviceDesc>& devices, LPCSTR chosen, ALCdevice*& device,
                                           ALCcontext*& context)
{
	for (const bool try_chosen : {true, false})
	{
		for (const ALDeviceDesc& desc : devices)
		{
			if ((_stricmp(desc.name, chosen) == 0) == try_chosen && open_device(desc.name_al, device, context))
				return &desc;
		}
	}
	return nullptr;
}

// Changes whenever a device appears or disappears.
static xr_string available_devices()
{
	xr_string names;
	const ALCchar* name = alcIsExtensionPresent(nullptr, "ALC_ENUMERATE_ALL_EXT")
		                      ? alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER)
		                      : nullptr;
	for (; name && *name; name += xr_strlen(name) + 1)
	{
		names += name;
		names += '\n';
	}
	return names;
}

static constexpr int silent_frequency = 8000;

bool CSoundRender_CoreA::open_silent_device(ALCdevice*& device, ALCcontext*& context)
{
	if (!alcIsExtensionPresent(nullptr, "ALC_SOFT_loopback"))
		return false;

	const auto open_loopback = FUNCTION_CAST(LPALCLOOPBACKOPENDEVICESOFT, alcGetProcAddress(nullptr, "alcLoopbackOpenDeviceSOFT"));
	alcRenderSamplesSOFT = FUNCTION_CAST(LPALCRENDERSAMPLESSOFT, alcGetProcAddress(nullptr, "alcRenderSamplesSOFT"));
	const ALCint format[] = {ALC_FORMAT_CHANNELS_SOFT, ALC_MONO_SOFT, ALC_FORMAT_TYPE_SOFT, ALC_SHORT_SOFT,
	                         ALC_FREQUENCY, silent_frequency, 0};
	device = open_loopback(nullptr);
	context = device ? alcCreateContext(device, format) : nullptr;
	if (context)
	{
		sTriedDevices.clear();
		Msg("! SOUND: No usable sound device. The game runs silently until one appears.");
		return true;
	}

	if (device)
		alcCloseDevice(device);
	device = nullptr;
	return false;
}

bool CSoundRender_CoreA::is_device_connected() const
{
	ALCint connected = ALC_TRUE;
	if (alcIsExtensionPresent(pDevice, "ALC_EXT_disconnect"))
		alcGetIntegerv(pDevice, ALC_CONNECTED, 1, &connected);
	return connected != ALC_FALSE;
}

CSoundRender_CoreA::FoundDevice CSoundRender_CoreA::find_device(xr_string chosen, xr_string tried_devices, bool retry)
{
	FoundDevice found;
	found.listed = available_devices();
	found.tried = !found.listed.empty() && (retry || found.listed != tried_devices);
	if (found.tried)
	{
		found.devices = ALDeviceList::Probe();
		found.desc = open_any_device(found.devices, chosen.c_str(), found.device, found.context);
	}
	return found;
}

void CSoundRender_CoreA::check_found_device()
{
	if (fFoundDevice.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
		return;

	FoundDevice found = fFoundDevice.get();
	sTriedDevices = found.listed;
	if (found.tried)
		fNextDeviceRetry = Timer.GetElapsed_sec() + fDeviceRetryInterval;
	if (!found.desc)
		return;

	const ALDeviceDesc desc = *found.desc;
	pDeviceList->SetDevices(std::move(found.devices));
	use_device(desc, found.device, found.context);
}

void CSoundRender_CoreA::discard_found_device()
{
	if (!fFoundDevice.valid())
		return;

	const FoundDevice found = fFoundDevice.get();
	if (!found.desc)
		return;
	alcDestroyContext(found.context);
	alcCloseDevice(found.device);
}

// Only Windows builds with Visual Studio get notifications about devices.
void CSoundRender_CoreA::check_device()
{
	if (bSilent && fFoundDevice.valid())
	{
		check_found_device();
		return;
	}

	const float now = Timer.GetElapsed_sec();
	if (now < fNextDeviceCheck)
		return;
	fNextDeviceCheck = now + fDeviceCheckInterval;

	if (bSilent)
	{
		const bool retry = bRetryDevice || now >= fNextDeviceRetry;
		bRetryDevice = false;
		fFoundDevice = std::async(std::launch::async, find_device, snd_device_name, sTriedDevices, retry);
	}
	else if (!is_device_connected())
	{
		Msg("! SOUND: The sound device was removed: %s", snd_device_name.c_str());
		refresh_devices();
	}
}

void CSoundRender_CoreA::update(const Fvector& P, const Fvector& D, const Fvector& N)
{
	xrCriticalSectionGuard guard(update_lock);
	if (bReady)
		check_device();

	inherited::update(P, D, N);

	if (bReady && bSilent)
	{
		s16 samples[silent_frequency / 4];
		const int count = iFloor(fTimer_Delta * silent_frequency);
		alcRenderSamplesSOFT(pDevice, samples, _min(count, int(silent_frequency / 4)));
	}
}

void  CSoundRender_CoreA::_restart()
{
	inherited::_restart();
	// The device may have been in use by another program.
	if (bSilent)
		bPendingDeviceListRefresh = true;
}

void CSoundRender_CoreA::refresh_devices()
{
	if (!pDeviceList)
		return;

	if (bSilent)
	{
		bRetryDevice = true;
		fNextDeviceCheck = 0.f;
		return;
	}

	discard_found_device();
	pDeviceList->Enumerate();
	Msg("SOUND: OpenAL: Device list refreshed, %d devices found", pDeviceList->GetNumDevices());

	const bool listed = pDeviceList->GetDeviceDescByName(snd_device_name.c_str()) != nullptr;
	if (listed && is_device_connected())
		return;
	if (!listed && pDeviceList->GetNumDevices() != 0)
		Msg("! SOUND: Current device not found after refresh: %s. Switching to default", snd_device_name.c_str());

	ALCdevice* newDevice;
	ALCcontext* newContext;
	if (const ALDeviceDesc* desc = open_any_device(pDeviceList->GetDevices(), snd_device_name.c_str(), newDevice, newContext))
		use_device(*desc, newDevice, newContext);
	else if (!is_device_connected())
		use_silent_device();
}

void CSoundRender_CoreA::use_silent_device()
{
	ALCdevice* newDevice;
	ALCcontext* newContext;
	if (!open_silent_device(newDevice, newContext))
		return;
	use_device(newDevice, newContext);
	bSilent = true;
}

void CSoundRender_CoreA::default_device_changed()
{
    if (!pDeviceList)
        return;

    if (pDeviceList->GetNumDevices() == 0)
        return;

    if (_stricmp(snd_device_name.c_str(), pDeviceList->GetDefaultDeviceName()) == 0)
    {
        Msg("SOUND: Default device changed, switching to new default device");
        switch_device(pDeviceList->GetDefaultDeviceName());
    }
}

void CSoundRender_CoreA::switch_device(LPCSTR device_name)
{
	if (!pDevice || !pContext)
		return;

	if (!pDeviceList)
		return;

	const ALDeviceDesc* pDeviceDesc = pDeviceList->GetDeviceDescByName(device_name);
	if (!pDeviceDesc)
	{
		Msg("! SOUND: Device not found: %s", device_name);
		return;
	}

	const ALDeviceDesc& deviceDesc = *pDeviceDesc;
	Msg("SOUND: Attempting to open device: name='%s', name_al='%s'", deviceDesc.name, deviceDesc.name_al);

	ALCdevice* newDevice;
	ALCcontext* newContext;
	if (!open_device(deviceDesc.name_al, newDevice, newContext))
		return;

	use_device(deviceDesc, newDevice, newContext);
}

void CSoundRender_CoreA::use_device(const ALDeviceDesc& desc, ALCdevice* newDevice, ALCcontext* newContext)
{
	use_device(newDevice, newContext);
	bSilent = false;
	snd_device_name = desc.name;

	Msg("SOUND: Switched to device: %s", desc.name);
}

void CSoundRender_CoreA::use_device(ALCdevice* newDevice, ALCcontext* newContext)
{
	bReady = false;
	pause_emitters(true);

	for (u32 it = 0; it < s_targets.size(); it++)
	{
		CSoundRender_TargetA* AlTarget = (CSoundRender_TargetA*)s_targets[it];
		AlTarget->_destroy();
	}

	DestroyEffect();

	ALCdevice* oldDevice = pDevice;
	ALCcontext* oldContext = pContext;

	pDevice = newDevice;
	pContext = newContext;

	alcMakeContextCurrent(pContext);
	alcDestroyContext(oldContext);
	alcCloseDevice(oldDevice);

	for (u32 it = 0; it < s_targets.size(); it++)
	{
		CSoundRender_TargetA* AlTarget = (CSoundRender_TargetA*)s_targets[it];
		AlTarget->_initialize();
	}

	LoadEffect();

	restart_emitters();
	pause_emitters(false);
	bReady = true;
}

void CSoundRender_CoreA::_initialize(int stage)
{
	if (stage == 0)
	{
		pDeviceList = xr_new<ALDeviceList>();
		return;
	}

	if (pDeviceList->GetNumDevices() != 0)
	{
		pDeviceList->SelectBestDevice();
		if (!pDeviceList->GetDeviceDescByName(snd_device_name.c_str()))
		{
			Msg("! SOUND: Saved device not found: %s. Falling back to default.", snd_device_name.c_str());
			snd_device_name = "";
			pDeviceList->SelectBestDevice();
		}
	}

	const ALDeviceDesc* pDeviceDesc = open_any_device(pDeviceList->GetDevices(), snd_device_name.c_str(), pDevice, pContext);
	if (pDeviceDesc)
	{
		if (_stricmp(snd_device_name.c_str(), pDeviceDesc->name) != 0)
			Msg("! SOUND: Using another device: %s", pDeviceDesc->name);
		snd_device_name = pDeviceDesc->name;
	}
	else
	{
		bSilent = open_silent_device(pDevice, pContext);
		if (!bSilent)
		{
			// As with -nosound: scripts and the AI get no sounds either.
			Msg("! SOUND: No usable sound device. The game runs without sound.");
			bPresent = FALSE;
			return;
		}
	}

	// clear errors
	alGetError();
	alcGetError(pDevice);

	// Set active context
	AC_CHK(alcMakeContextCurrent(pContext));

	// initialize listener
	A_CHK(alListener3f (AL_POSITION,0.f,0.f,0.f));
	A_CHK(alListener3f (AL_VELOCITY,0.f,0.f,0.f));
	Fvector orient[2] = {{0.f, 0.f, 1.f}, {0.f, 1.f, 0.f}};
	A_CHK(alListenerfv (AL_ORIENTATION,&orient[0].x));
	A_CHK(alListenerf (AL_GAIN,1.f));

	// Check for EFX extension

	// Define a macro to help load the function pointers.
#define LOAD_PROC(T, x)  ((x) = FUNCTION_CAST(T, alGetProcAddress(#x)))
	// Filter object functions
	LOAD_PROC(LPALGENFILTERS, alGenFilters);
	LOAD_PROC(LPALDELETEFILTERS, alDeleteFilters);
	LOAD_PROC(LPALISFILTER, alIsFilter);
	LOAD_PROC(LPALFILTERI, alFilteri);
	LOAD_PROC(LPALFILTERIV, alFilteriv);
	LOAD_PROC(LPALFILTERF, alFilterf);
	LOAD_PROC(LPALFILTERFV, alFilterfv);
	LOAD_PROC(LPALGETFILTERI, alGetFilteri);
	LOAD_PROC(LPALGETFILTERIV, alGetFilteriv);
	LOAD_PROC(LPALGETFILTERF, alGetFilterf);
	LOAD_PROC(LPALGETFILTERFV, alGetFilterfv);

	// Effect object functions
	LOAD_PROC(LPALGENEFFECTS, alGenEffects);
	LOAD_PROC(LPALDELETEEFFECTS, alDeleteEffects);
	LOAD_PROC(LPALISEFFECT, alIsEffect);
	LOAD_PROC(LPALEFFECTI, alEffecti);
	LOAD_PROC(LPALEFFECTIV, alEffectiv);
	LOAD_PROC(LPALEFFECTF, alEffectf);
	LOAD_PROC(LPALEFFECTFV, alEffectfv);
	LOAD_PROC(LPALGETEFFECTI, alGetEffecti);
	LOAD_PROC(LPALGETEFFECTIV, alGetEffectiv);
	LOAD_PROC(LPALGETEFFECTF, alGetEffectf);

	// Auxiliary effect slot object functions
	LOAD_PROC(LPALGENAUXILIARYEFFECTSLOTS, alGenAuxiliaryEffectSlots);
	LOAD_PROC(LPALDELETEAUXILIARYEFFECTSLOTS, alDeleteAuxiliaryEffectSlots);
	LOAD_PROC(LPALISAUXILIARYEFFECTSLOT, alIsAuxiliaryEffectSlot);
	LOAD_PROC(LPALAUXILIARYEFFECTSLOTI, alAuxiliaryEffectSloti);
	LOAD_PROC(LPALAUXILIARYEFFECTSLOTIV, alAuxiliaryEffectSlotiv);
	LOAD_PROC(LPALAUXILIARYEFFECTSLOTF, alAuxiliaryEffectSlotf);
	LOAD_PROC(LPALAUXILIARYEFFECTSLOTFV, alAuxiliaryEffectSlotfv);
	LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTI, alGetAuxiliaryEffectSloti);
	LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTIV, alGetAuxiliaryEffectSlotiv);
	LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTF, alGetAuxiliaryEffectSlotf);
	LOAD_PROC(LPALGETAUXILIARYEFFECTSLOTFV, alGetAuxiliaryEffectSlotfv);
#undef LOAD_PROC

	LoadEffect();

	// Init listener struct
	Listener.position.set(0.0f, 0.0f, 0.0f);
	Listener.prevVelocity.set(0.0f, 0.0f, 0.0f);
	Listener.curVelocity.set(0.0f, 0.0f, 0.0f);
	Listener.accVelocity.set(0.0f, 0.0f, 0.0f);
	Listener.orientation[0].set(0.0f, 0.0f, 0.0f);
	Listener.orientation[1].set(0.0f, 0.0f, 0.0f);

	inherited::_initialize(stage);

	if (stage == 1) //first initialize
	{
		// Pre-create targets
		CSoundRender_Target* T = nullptr;
		for (u32 tit = 0; tit < u32(psSoundTargets); tit++)
		{
			T = xr_new<CSoundRender_TargetA>();
			if (T->_initialize())
			{
				s_targets.push_back(T);
			}
			else
			{
				char command[256] = {0};
				Log("! SOUND: OpenAL: Max targets - ", tit);
				sprintf(command, "snd_targets %d", tit);
				Console->Execute(command);
				T->_destroy();
				xr_delete(T);
				break;
			}
		}
	}
}

void CSoundRender_CoreA::set_master_volume(float f)
{
	xrCriticalSectionGuard guard(update_lock);
	if (bPresent)
	{
		A_CHK(alListenerf (AL_GAIN,f));
	}
}

void CSoundRender_CoreA::_clear()
{
	discard_found_device();
	inherited::_clear();
	// remove targets
	CSoundRender_Target* T = nullptr;
	for (u32 tit = 0; tit < s_targets.size(); tit++)
	{
		T = s_targets[tit];
		T->_destroy();
		xr_delete(T);
	}
	// Reset the current context to NULL.
	alcMakeContextCurrent(NULL);
	// Release the context and the device.
	alcDestroyContext(pContext);
	pContext = nullptr;
	alcCloseDevice(pDevice);
	pDevice = nullptr;
	xr_delete(pDeviceList);
}

void CSoundRender_CoreA::update_listener(const Fvector& P, const Fvector& D, const Fvector& N, float dt)
{
	PROF_EVENT("Sound: update_listener");
	inherited::update_listener(P, D, N, dt);

	Listener.curVelocity.sub(P, Listener.position);

	float a = soundSmoothingParams::getTimeDeltaSmoothing();
	int p = soundSmoothingParams::power;
	Listener.accVelocity.x = soundSmoothingParams::getSmoothedValue(Listener.curVelocity.x * p / dt, Listener.accVelocity.x, a);
	Listener.accVelocity.y = soundSmoothingParams::getSmoothedValue(Listener.curVelocity.y * p / dt, Listener.accVelocity.y, a);
	Listener.accVelocity.z = soundSmoothingParams::getSmoothedValue(Listener.curVelocity.z * p / dt, Listener.accVelocity.z, a);
	
	Listener.prevVelocity.set(Listener.accVelocity);

	// Msg("listener sound update delta %.3f, velocity %.3f, %.3f, %.3f, power %.1f, alpha %.3f", dt, Listener.prevVelocity.x, Listener.prevVelocity.y, Listener.prevVelocity.z, soundSmoothingParams::power, soundSmoothingParams::alpha);

	if (!Listener.position.similar(P))
	{
		Listener.position.set(P);
		bListenerMoved = TRUE;
	}
	Listener.orientation[0].set(D.x, D.y, -D.z);
	Listener.orientation[1].set(N.x, N.y, -N.z);

	A_CHK(alListener3f (AL_POSITION,Listener.position.x,Listener.position.y,-Listener.position.z));
	A_CHK(alListener3f (AL_VELOCITY, Listener.prevVelocity.x, Listener.prevVelocity.y, -Listener.prevVelocity.z));
	A_CHK(alListenerfv (AL_ORIENTATION,&Listener.orientation[0].x));
}
