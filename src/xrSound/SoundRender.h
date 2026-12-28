#ifndef SoundRenderH
#define SoundRenderH
#pragma once

#ifndef XR_MODULES
#include "Sound.h"
#endif

class CSoundRender_Core;
class CSoundRender_Source;
class CSoundRender_Emitter;
class CSoundRender_EmitterParams;
class CSoundRender_Target;
class CSoundRender_Environment;
class SoundEnvironment_LIB;

inline const u32 sdef_target_count = 3; //
inline const u32 sdef_target_block = 400; // ms
inline const u32 sdef_target_size = sdef_target_count * sdef_target_block; // ms
inline const float s_f_def_source_footer = 0.0f; // sec of silence after buffer data, just for rendering
inline const u32 sdef_env_version = 4; // current version of env-def
inline const u32 sndenv_ver_extended = 5; // Extended version for EFX/EAX compatibility (IX-Ray)
inline const u32 sdef_level_version = 1; // current version of level-def
inline const float s_f_def_event_pulse = 0.5f; // sec

#endif
