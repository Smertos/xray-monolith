module;
#include "xrModules.h"
#include "macros/lua.h"
#include <vorbis/codec.h>
#include <vorbis/vorbisfile.h>
export module xr.game.server4;
import std.compat;
export import xr.cdb;
export import xr.core;
export import xr.engine24;
export import xr.engine3;
export import xr.game.base14;
export import xr.game.base19;
export import xr.game.base21;
export import xr.third.lua;
export extern "C++"
{
#include "xrSound/SoundRender.h"
#include "xrSound/SoundRender_Environment.h"
#include "xrSound/SoundRender_Cache.h"
#include "xrSound/SoundRender_Source.h"
#include "xrSound/OpenALDeviceList.h"
#include "xrServerEntities/xrServer_script_macroses.h"
#include "xrSound/stdafx.h"
}
