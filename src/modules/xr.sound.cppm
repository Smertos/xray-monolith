module;
#include "xrModules.h"
#include <vorbis/vorbisfile.h>
export module xr.sound;
import std.compat;
export import xr.cdb;
export import xr.game.server4;
import xr.core;
export extern "C++"
{
#include "xrSound/SoundRender_Core.h"
#include "xrSound/SoundRender_Emitter.h"
#include "xrSound/SoundRender_Target.h"
#include "xrSound/SoundRender_CoreA.h"
#include "xrSound/SoundRender_TargetA.h"
}
