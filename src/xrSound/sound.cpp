#ifdef XR_MODULES
#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>
#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>
#include "xrModules.h"
import std.compat;
import xr.core;
import xr.game.server4;
import xr.sound;
#endif
#ifndef XR_MODULES
#include "stdafx.h"
#endif
#pragma hdrstop

#ifndef XR_MODULES
#include "SoundRender_CoreA.h"
#endif

XRSOUND_API xr_token* snd_devices_token = NULL;
XRSOUND_API xr_string snd_device_name;

void CSound_manager_interface::_create(int stage)
{
	if (stage == 0)
	{
		SoundRenderA = xr_new<CSoundRender_CoreA>();
		SoundRender = SoundRenderA;
		Sound = SoundRender;

		if (strstr(Core.Params, "-nosound"))
		{
			SoundRender->bPresent = FALSE;
			return;
		}
		else
			SoundRender->bPresent = TRUE;
	}

	if (!SoundRender->bPresent) return;
	Sound->_initialize(stage);
}

void CSound_manager_interface::_destroy()
{
	Sound->_clear();
	xr_delete(SoundRender);
	Sound = 0;
}
